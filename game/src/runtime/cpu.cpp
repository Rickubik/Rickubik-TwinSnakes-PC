// CPU helpers called by recompiled code: SPRs, cache ops, paired-single quantization,
// estimates, indirect dispatch.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

#include "runtime.h"
#include "realtime_codec.h"
#include "table.h"
#include "code_patch.h"
#include "file_mods.h"
#include "hw/gx_fifo.h"
#include "vr/vr.h"
#include <string>

namespace rt {

bool g_trace = false;
volatile u32 g_irqPending = 0;

// ---------------------------------------------------------------------------------------
// Function lookup: dense tables over each cluster of code addresses.
// ---------------------------------------------------------------------------------------
namespace {
struct Region {
    u32 base = 0, end = 0;
    std::vector<GuestFn> fns;
};
std::vector<Region> s_regions;
std::vector<std::pair<u32, GuestFn>> s_orig;
}  // namespace

void tableInit() {
    std::vector<FuncEntry> all(g_funcTable, g_funcTable + g_funcCount);
    std::sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.addr < b.addr; });
    for (size_t i = 0; i < all.size();) {
        size_t j = i + 1;
        while (j < all.size() && all[j].addr - all[j - 1].addr < 0x100000) j++;
        Region r;
        r.base = all[i].addr;
        r.end = all[j - 1].addr + 4;
        r.fns.assign((r.end - r.base) / 4, nullptr);
        for (size_t k = i; k < j; k++) r.fns[(all[k].addr - r.base) / 4] = all[k].fn;
        s_regions.push_back(std::move(r));
        i = j;
    }
    for (const FuncEntry* e = g_origTable; e->fn; e++) s_orig.push_back({e->addr, e->fn});
}

GuestFn lookupFn(u32 addr) {
    for (auto& r : s_regions)
        if (addr >= r.base && addr < r.end && !(addr & 3)) return r.fns[(addr - r.base) / 4];
    return addr >= kPortArena && addr < kPortArena + kPortArenaSize ? vr::hostFn(addr) : nullptr;
}

GuestFn lookupOrig(u32 addr) {
    for (auto& [a, f] : s_orig)
        if (a == addr) return f;
    return nullptr;
}

void dispatch(Ctx& c, u32 addr) {
    if (GuestFn f = lookupFn(addr)) [[likely]] {
        f(c);
        return;
    }
    // No recompiled function: code built at runtime (the game's heap modules) or an entry the
    // analysis missed. Interpret it; calls out of it reach recompiled code again.
    if (!isMem1(addr) && !isVm(addr))
        fatal("indirect call to %08X, outside memory (from %s, lr=%08X)", addr, describeAddr(c.curFn).c_str(), c.lr);
    interpret(c, addr);
}

static u32 s_ring[64];
static volatile u32 s_ringPos;
static std::vector<u32> s_logFns;  // MGSTT_LOGFN=addr,addr,...
static std::vector<u32> s_logFnLr;  // the caller filter of each (0: any)
static u32 s_watchLo = 0, s_watchHi = 0;
static u32 s_watchValLo = 0, s_watchValHi = 0;  // MGSTT_WATCH_VALUE: 32-bit stores of such values
static double s_watchValFrom = 0;
static u32 s_watchValMinAddr = 0;
bool g_watch = false;

void debugInit() {
    if (const char* v = rt::envGet("MGSTT_LOGFN")) {  // addr[@lr],...: @lr logs only calls returning there
        for (const char* p = v; *p;) {
            s_logFns.push_back(u32(strtoul(p, const_cast<char**>(&p), 16)));
            u32 lr = 0;
            if (*p == '@') lr = u32(strtoul(p + 1, const_cast<char**>(&p), 16));
            s_logFnLr.push_back(lr);
            while (*p == ',' || *p == ' ') p++;
        }
        if (!s_logFns.empty()) g_trace = true;
    }
    if (const char* v = rt::envGet("MGSTT_WATCH")) {
        char* end = nullptr;
        s_watchLo = u32(strtoul(v, &end, 16));
        u32 len = 4;
        if (end && *end == ',') len = u32(strtoul(end + 1, nullptr, 16));
        s_watchHi = s_watchLo + len;
        g_watch = true;
    }
    // MGSTT_WATCH_VALUE=<lo>,<hi>[,<from seconds>[,<lowest address>]] (hex but the seconds): every
    // 32-bit guest store of a value in [lo, hi), e.g. a pointer past the end of memory (who
    // wrote it), and DMA writes carrying such a word; the first 20 with the guest call chain
    if (const char* v = rt::envGet("MGSTT_WATCH_VALUE")) {
        char* end = nullptr;
        s_watchValLo = u32(strtoul(v, &end, 16));
        s_watchValHi = end && *end == ',' ? u32(strtoul(end + 1, &end, 16)) : s_watchValLo + 1;
        if (end && *end == ',') s_watchValFrom = strtod(end + 1, &end);
        if (end && *end == ',') s_watchValMinAddr = u32(strtoul(end + 1, nullptr, 16));
        g_watch = true;
    }
}

// MGSTT_WATCH_PTR (main.cpp): the watched range follows a pointer the game keeps
void watchSet(u32 lo, u32 len) {
    s_watchLo = lo;
    s_watchHi = lo + len;
    g_watch = len != 0;
}

void watchStore(u32 a, u32 v, int size) {
    if (size == 4 && v >= s_watchValLo && v < s_watchValHi && a < 0xCC000000 && a >= s_watchValMinAddr) {
        static int n = 0;
        static const u64 t0 = tbNow();
        if (n < 200 && double(tbNow() - t0) / double(kTbClock) >= s_watchValFrom) {
            const Ctx& c = curCtx();
            logf("watch", "value store %08X = %08X in %s (lr %08X)%s%s", a, v, describeAddr(c.curFn).c_str(), c.lr,
                 n < 20 ? " " : "", n < 20 ? guestBacktrace().c_str() : "");
            n++;
        }
    }
    if (a + u32(size) <= s_watchLo || a >= s_watchHi) return;
    const Ctx& c = curCtx();
    logf("watch", "store%d %08X = %08X in %s (lr %08X)", size * 8, a, v, describeAddr(c.curFn).c_str(), c.lr);
    // MGSTT_WATCH_BT=<n>: the guest call chain with the first n stores (who got there)
    static int bt = rt::envGet("MGSTT_WATCH_BT") ? atoi(rt::envGet("MGSTT_WATCH_BT")) : 0;
    if (bt > 0) {
        bt--;
        logf("watch", "  r1 %08X %s", c.r[1], guestBacktrace().c_str());
    }
}

// Host-side writes into guest memory (DMA, HLE): same MGSTT_WATCH range, physical addresses.
void watchHost(u32 phys, u32 len, const char* who) {
    if (!g_watch) return;
    if (s_watchValHi > s_watchValLo) {  // MGSTT_WATCH_VALUE: words of the DMA'd data
        const u8* d = physPtr(phys & 0x1FFFFFFC, len);
        static int n = 0;
        for (u32 i = 0; d && i + 4 <= len && n < 50; i += 4) {
            const u32 w = u32(d[i] << 24 | d[i + 1] << 16 | d[i + 2] << 8 | d[i + 3]);
            if (w >= s_watchValLo && w < s_watchValHi &&
                (0x80000000u | ((phys & 0x1FFFFFFC) + i)) >= s_watchValMinAddr) {
                logf("watch", "%s wrote %08X at %08X (in %s)", who, w, (phys & 0x1FFFFFFC) + i,
                     describeAddr(curCtx().curFn).c_str());
                n++;
            }
        }
    }
    if (s_watchHi <= s_watchLo) return;
    const u32 lo = s_watchLo & 0x1FFFFFFF, hi = lo + (s_watchHi - s_watchLo);
    phys &= 0x1FFFFFFF;
    if (phys + len <= lo || phys >= hi) return;
    const u8* p = physPtr(lo, 4);
    logf("watch", "%s writes %08X+%X; watched word now %08X (in %s)", who, phys, len,
         p ? u32(p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]) : 0, describeAddr(curCtx().curFn).c_str());
}

#if !defined(MGSTT_REGION_PAL)
// the camera mod's ceilings outside Europe: bit 8 wraps RenderView / ObjDrawList / ObjSelect
// (hle_game.cpp; Europe has hle hooks there instead)
bool roofFlagEntry(Ctx& c, u32 index);
void roofFlagsApply();
#endif

// The title's functions, per edition in config/<id>/symbols.txt (each checked against its generated routine and
// the negative-fade call site).
static const u32 kGlassDraw = gameSym("TitleGlassDraw"), kGlassGradient = gameSym("TitleGlassGradient");
static const u32 kGlassModel = gameSym("TitleGlassModel"), kGlassModelLR = gameSym("TitleGlassModelLR");
static const u32 kActorDestroy = gameSym("ActorDestroy");
static const u32 kScheduler = gameSym("ActorScheduler");
// (playable characters) What the game keeps from one area to the next, Snake's pack above all, goes down from the top of
// a room of 3.5 MiB it never checks the end of; his own pack leaves about 300 KiB. A person whose textures are bigger
// ran over the game's variables. With one, that room starts at the top of the 8 MiB the port maps after the console's
// 24 (runtime.h kMem1Ext), which the game is not told about. The routine that sets the room up, and where it keeps the top.
#if defined(MGSTT_REGION_PAL)
constexpr u32 kResidentInit = 0x7F0FE528, kResidentTop = 0x805718A4, kStrandTick = 0x7F19B114;
#elif defined(MGSTT_REGION_JAPAN)
constexpr u32 kResidentInit = 0x7F3CA6D0, kResidentTop = 0x805ACC14, kStrandTick = 0x7F301EA0;
#else
constexpr u32 kResidentInit = 0x7F3CA528, kResidentTop = 0x805ACC04, kStrandTick = 0x7F301D2C;
#endif
// The bandana's tails are actors of their own, tied to the player's body (+F8 whose, +158 shown): not for the others
static const u32 kSnakeActor = gameSym("SnakeActorPtr");
static void strandTick(u32 actor) {
    if ((filemods::characterOn() || vr::otherPlayer()) && kSnakeActor && isMem1(actor) && rd32(actor + 0xF8) == rd32(kSnakeActor)) wr32(actor + 0x158, 0);
}
static void residentRoom() {
    if (!filemods::characterOn()) return;
    const u32 top = rd32(kResidentTop);
    if (top < 0x80000000u || top > 0x80000000u + kMem1Size) return;
    wr32(kResidentTop, 0x80000000u + kMem1Mapped);
    logf("mods", "character: what stays between areas goes down from %08X (the game's own: %08X)", rd32(kResidentTop), top);
}
// the title's camera reset, its two callers and the native setup (identified on the European disc only)
static const u32 kCameraReset = gameSym("TitleCameraReset"), kCameraResetLR = gameSym("TitleCameraResetLR");
static const u32 kCameraResetNewLR = gameSym("TitleCameraResetNewLR"), kCameraSetup = gameSym("TitleCameraSetup");
// the card screen ends the title's actor as the save's
// diary opens (card 10 -> 19: the scheduler's actor end - unlink, TitleFree, free; the same 13 instructions found once
// in each region's module). That end is held while the diary is open (hle_game.cpp titleEndHeld): the title goes on
// drawing its snakes (the glass's draw above, state 6 at full) and is ended the same way once the diary closes.
static u32 s_destroyIndex = ~0u;
static std::atomic<u32> s_titleDrawVI{0};
u32 titleDrawnVI() { return s_titleDrawVI.load(); }  // (the stage transition)
static bool s_destroyNow = false;
void titleEndNow(const Ctx& c, u32 actor) {
    if (s_destroyIndex >= g_funcCount) return;
    Ctx t = c;
    t.r[3] = actor;
    s_destroyNow = true;
    g_funcTable[s_destroyIndex].fn(t);
    s_destroyNow = false;
}
bool fnEntry(Ctx& c, u32 addr, u32 index) {
    const u8 f = g_fnFlags[index];
    if (f & kFnTraced) traceEnter(c, addr);
#if !defined(MGSTT_REGION_PAL)
    if ((f & 8) && roofFlagEntry(c, index)) return true;
#endif
    if ((f & vr::kFnVr) && vr::entry(c, addr, index)) return true;
    if (f & kFnChanged) return codepatch::runChanged(c, addr, index);
    if ((f & 16) && addr == kActorDestroy && !s_destroyNow && titleEndHeld(c.r[3])) return true;
    if ((f & 16) && addr == kGlassDraw) s_titleDrawVI.store(viRetraceCount());
    if ((f & 16) && addr == kGlassGradient && cardGlassProbe() && cardTitleLoadActive() &&
        envFlag("MGSTT_SAVE_MENU_COLOR")) {
        const u32 actor = c.r[3];
        if (isMem1(actor) && isMem1(actor + 0x490) && rd32(actor + 0x34) &&
            (rd32(actor + 0x280) == 6 || rd32(actor + 0x280) == 7)) {
            // This native routine computes the title's gradient from its fade alpha.
            // Preserve the gradient while the original fade counter remains available
            // to the native state machine. Only modify the duration of this draw.
            const u32 alpha = rd32(actor + 0x2FC);
            g_fnFlags[index] &= u8(~16u);
            wr32(actor + 0x2FC, 0x3F800000u);
            g_funcTable[index].fn(c);
            wr32(actor + 0x2FC, alpha);
            g_fnFlags[index] |= 16;
            static unsigned n = 0;
            if ([] {
                    static const bool t = envFlag("MGSTT_CARD_GLASS_TRACE");
                    return t;
                }() &&
                n++ < 12)
                logf("card", "glass: native title gradient independent of fade, VI=%u", viRetraceCount());
            return true;
        }
    }
    if ((f & 16) && cardGlassProbe() && addr == kGlassModel && envFlag("MGSTT_SAVE_MENU_MODEL") &&
        cardTitleLoadActive() && c.lr == kGlassModelLR && s32(c.r[4]) < 0) {
        const u32 actor = c.r[3];
        if (isMem1(actor) && isMem1(actor + 0x490) && rd32(actor + 0x34)) {
            const u32 model = rd32(actor + 0xB8);
            if (isMem1(model) && isMem1(model + 0x50)) {
                const u32 before = rd32(model + 0x50);
                g_fnFlags[index] &= u8(~16u);
                g_funcTable[index].fn(c);
                g_fnFlags[index] |= 16;
                // Native fade-out disables the title's own model when alpha reaches zero.
                // Preserve only the two pre-fade visibility bits; native fade/state still advance.
                if (rd32(actor + 0xB8) == model) {
                    const u32 after = rd32(model + 0x50);
                    const u32 restored = (after & ~0x3000u) | (before & 0x3000u);
                    if (after != restored) {
                        wr32(model + 0x50, restored);
                        if ([] {
                                static const bool t = envFlag("MGSTT_CARD_GLASS_TRACE");
                                return t;
                            }())
                            logf("card",
                                 "native snake model: fade hid model %08X flags %08X -> %08X, restored %08X VI=%u",
                                 model, before, after, restored, viRetraceCount());
                    }
                }
                return true;
            }
        }
    }
    if ((f & 16) && cardGlassProbe() && kCameraReset && addr == kCameraReset) {
        const u32 actor = c.r[3], caller = c.lr;
        const bool valid = isMem1(actor) && isMem1(actor + 0x490);
        const bool active = cardTitleLoadActive();
        const u32 camera = valid ? rd32(actor + 0x2B8) : 0;
        const bool camValid = isMem1(camera) && isMem1(camera + 0x98);
        static unsigned traces = 0;
        if (envFlag("MGSTT_CARD_GLASS_TRACE") && traces++ < 24)
            logf("card", "camera reset caller=%08X actor=%08X state=%u init=%u camera=%08X load=%d VI=%u", caller,
                 actor, valid ? rd32(actor + 0x280) : ~0u, valid ? rd32(actor + 0x34) : 0, camera, active,
                 viRetraceCount());
        if (active && valid && camValid && envFlag("MGSTT_CARD_GLASS_CAMERA_PROBE")) {
            if (caller == kCameraResetLR && rd32(actor + 0x34)) {
                logf("card", "camera reset suppressed for existing title, VI=%u", viRetraceCount());
                return true;
            }
            if (caller == kCameraResetNewLR) {
                // A newly constructed title actor needs its own valid native camera
                // initialization, rather than retaining another actor's pointers.
                const GuestFn setup = lookupFn(kCameraSetup);
                if (setup) {
                    setup(c);
                    logf("card", "camera initialized to native main-menu view for LOAD actor, VI=%u",
                         viRetraceCount());
                    return true;
                }
            }
        }
    }
    // (test) MGSTT_CARD_LOAD_TRACE=1: the title's draw callback while a save loads - its actor's state, init, alpha
    if ((f & 16) && addr == kGlassDraw && (saveLoadingPhase() || cardTitleLoadActive()) &&
        envFlag("MGSTT_CARD_LOAD_TRACE")) {
        static unsigned n = 0;
        static u32 last = ~0u;
        const u32 actor = c.r[3];
        const u32 st = isMem1(actor + 0x490) ? rd32(actor + 0x280) : ~0u;
        static unsigned logged = 0;
        if (logged < 300 && (st != last || (n % 30) == 0) && ++logged)
            logf("card", "load trace: title draw actor %08X state %u init %u alpha %08X phase %u active %d VI=%u",
                 actor, st, isMem1(actor + 0x490) ? rd32(actor + 0x34) : 0,
                 isMem1(actor + 0x490) ? rd32(actor + 0x2FC) : 0, saveLoadingPhase(), int(cardTitleLoadActive()),
                 viRetraceCount());
        n++;
        last = st;
    }
    if ((f & 16) && addr == kGlassDraw && cardGlassProbe() && cardTitleLoadActive()) {
        const u32 actor = c.r[3];
        // Leaving the translucent LOAD with B, the title runs its state 8: its scene faded back in from 0 over 8
        // pictures, the snakes going dark and coming back. The return holds the title at full: its fade starts at 1 and
        // ends at once (state 5, as after the ramp). MGSTT_CARD_RETURN_FULL=0: as before (counter-proof).
        static const bool returnFull =
            !rt::envGet("MGSTT_CARD_RETURN_FULL") || atoi(rt::envGet("MGSTT_CARD_RETURN_FULL")) != 0;
        if (returnFull && cardGlassReturning() && isMem1(actor + 0x490) && rd32(actor + 0x280) == 8 &&
            rd32(actor + 0x2FC) != 0x3F800000u)
            wr32(actor + 0x2FC, 0x3F800000u);
        if (isMem1(actor) && isMem1(actor + 0x490) && rd32(actor + 0x34) &&
            (rd32(actor + 0x280) == 7 || (envFlag("MGSTT_SAVE_MENU_SCENE") && rd32(actor + 0x280) == 6) ||
             cardGlassReturning())) {
            titleHeldTick(c, actor);  // (the diary's snakes animated)
            const u32 state = rd32(actor + 0x280), alpha = rd32(actor + 0x2FC);
            g_fnFlags[index] &= u8(~16u);
            wr32(actor + 0x280, 6);
            // Main-menu background at full native opacity; only during this draw.
            wr32(actor + 0x2FC, 0x3F800000u);
            g_funcTable[index].fn(c);
            wr32(actor + 0x2FC, alpha);
            wr32(actor + 0x280, state);
            g_fnFlags[index] |= 16;
            static unsigned frames = 0;
            if ([] {
                    static const bool t = envFlag("MGSTT_CARD_GLASS_TRACE");
                    return t;
                }() &&
                frames++ < 24)
                logf("card", "glass: original title draw callback continued in LOAD, VI=%u", viRetraceCount());
            return true;
        }
    }
    if (f & kFnCodecProbe) {
        if (realtimeCodecObject(addr, c)) return false;
        if (addr == kStrandTick) {
            strandTick(c.r[3]);
            return false;
        }
        if (addr == kResidentInit) residentRoom();
        // the actor scheduler's pass under a live call: its levels without the
        // radio's pause bit, in four passes in the levels' order (realtime_codec.cpp)
        if (addr == kScheduler) realtimeCodecRing(c);
        if (realtimeCodecSchedulerBegin(addr)) {
            g_fnFlags[index] &= u8(~kFnCodecProbe);
            for (int group = 0; group < kCodecSchedulerGroups; ++group) {  // (realtime_codec.cpp)
                realtimeCodecSchedulerGroup(group);
                if (!realtimeCodecSchedulerPass(c, group)) g_funcTable[index].fn(c);
            }
            g_fnFlags[index] |= kFnCodecProbe;
            realtimeCodecSchedulerEnd();
            return true;
        }
        if (realtimeCodecMailBegin(addr)) {
            g_fnFlags[index] &= u8(~kFnCodecProbe);
            g_funcTable[index].fn(c);
            g_fnFlags[index] |= kFnCodecProbe;
            realtimeCodecMailEnd();
            return true;
        }
        if (realtimeCodecSkipsFunction(addr, c)) return true;
        realtimeCodecFunctionEntry(addr, c);
    }
    return false;
}

void traceFlagsApply() {
    if (cardGlassProbe())
        for (u32 i = 0; i < g_funcCount; ++i) {
            const u32 a = g_funcTable[i].addr;
            if (a == kActorDestroy) s_destroyIndex = i;
            if (a == kGlassDraw || a == kGlassModel || a == kGlassGradient || a == kActorDestroy ||
                (kCameraReset && a == kCameraReset))
                g_fnFlags[i] |= 16;
        }
#if !defined(MGSTT_REGION_PAL)
    roofFlagsApply();
#endif
    vr::flagsApply();
    if (g_trace)
        for (u32 i = 0; i < g_funcCount; i++) g_fnFlags[i] |= kFnTraced;
    codecFlagsApply();
}

// Always: the live Codec's switch is read in the game (the secret menu), a handful of functions. Again after a state was
// loaded: that leaves the scheduler's pass under a live call where it was, its flag off, and no call went live any more.
void codecFlagsApply() {
    for (u32 i = 0; i < g_funcCount; i++)
        if (realtimeCodecTracksFunction(g_funcRange[i].lo) || g_funcRange[i].lo == kResidentInit ||
            g_funcRange[i].lo == kStrandTick)
            g_fnFlags[i] |= kFnCodecProbe;
}

void traceEnter(Ctx& c, u32 addr) {
    c.curFn = addr;
    s_ring[s_ringPos & 63] = addr;
    s_ringPos = s_ringPos + 1;
    if (!s_logFns.empty()) [[unlikely]] {
        for (size_t i = 0; i < s_logFns.size(); i++)
            if (s_logFns[i] == addr && (!s_logFnLr[i] || s_logFnLr[i] == c.lr)) {
                logf("call",
                     "%s(r3=%08X r4=%08X r5=%08X r6=%08X r7=%08X f1=%g f2=%g f3=%g) lr=%08X r1=%08X r2=%08X r13=%08X",
                     describeAddr(addr).c_str(), c.r[3], c.r[4], c.r[5], c.r[6], c.r[7], c.f[1], c.f[2], c.f[3], c.lr,
                     c.r[1], c.r[2], c.r[13]);
                break;
            }
    }
}
void printTraceRing(FILE* f, int n) {
    const u32 pos = s_ringPos;
    for (int i = n; i >= 1; i--) {
        const u32 a = s_ring[(pos - u32(i)) & 63];
        if (!a) continue;
        const char* nm = symName(a);
        fprintf(f, "  %08X %s\n", a, nm ? nm : "");
    }
}
std::string traceRing(int n) {
    std::string out;
    const u32 pos = s_ringPos;
    for (int i = n; i >= 1; i--) {
        const u32 a = s_ring[(pos - u32(i)) & 63];
        if (!a) continue;
        out += describeAddr(a);
        out += i > 1 ? " > " : "";
    }
    return out;
}

// ---------------------------------------------------------------------------------------
// Special purpose registers
// ---------------------------------------------------------------------------------------
namespace {
u32 s_spr[1024];
u64 s_tbOffset = 0;  // guest TB = host TB + offset (TBL/TBU writes)

void lockedCacheDma() {
    const u32 u = s_spr[922], l = s_spr[923];
    u32 lines = ((u & 0x1F) << 2) | ((l >> 2) & 3);
    if (!lines) lines = 128;
    const u32 mem = u & ~0x1Fu;
    const u32 lc = l & ~0x1Fu;
    const bool load = (l >> 4) & 1;
    const u32 bytes = lines * 32;
    // MEM_ADDR is physical; LC_ADDR is the locked cache's effective address (0xE00xxxxx).
    u8* lcp = g_base + kLockedCache + (lc & (kLockedCacheSize - 1));
    if ((lc & (kLockedCacheSize - 1)) + bytes > kLockedCacheSize)
        fatal("locked cache DMA past the cache: lc=%08X len=%u", lc, bytes);
    u8* mp = physPtr(mem, bytes);
    if (!mp) fatal("locked cache DMA to unmapped memory %08X (len %u)", mem, bytes);
    if (load) memcpy(lcp, mp, bytes);
    else memcpy(mp, lcp, bytes);
    s_spr[923] &= ~3u;  // T and F clear: done
}
}  // namespace

u32 mfspr(Ctx& c, u32 spr) {
    switch (spr) {
    case 18: return c.dsisr;
    case 19: return c.dar;
    case 22: return decRead();
    case 26: return c.srr0;
    case 27: return c.srr1;
    case 272:
    case 273:
    case 274:
    case 275: return c.sprg[spr - 272];
    case 268: return u32(tbNow() + s_tbOffset);
    case 269: return u32((tbNow() + s_tbOffset) >> 32);
    case 287: return 0x00083214;  // PVR: Gekko
    case 920: return s_spr[920] & ~0x0F000000u;  // HID2: DMA queue length 0
    case 921: return s_spr[921] & ~1u;           // WPAR: buffer empty
    default: return s_spr[spr & 1023];
    }
}

void mtspr(Ctx& c, u32 spr, u32 v) {
    switch (spr) {
    case 18: c.dsisr = v; return;
    case 19: c.dar = v; return;
    case 22: decWrite(v); return;
    case 26: c.srr0 = v; return;
    case 27: c.srr1 = v; return;
    case 272:
    case 273:
    case 274:
    case 275: c.sprg[spr - 272] = v; return;
    case 284: s_tbOffset = (s_tbOffset & ~0xFFFFFFFFull) + v - u32(tbNow()); return;  // TBL write (approximate)
    case 285: return;                                                                // TBU write
    case 25:
        s_spr[25] = v;
        vmSetSdr1(v);
        return;
    case 921:
        s_spr[921] = v;
        gxResetGatherPipe();
        return;
    case 923:
        s_spr[923] = v;
        if (v & 2) lockedCacheDma();
        return;
    default: s_spr[spr & 1023] = v; return;
    }
}

u32 mftb(Ctx&, u32 which) {
    const u64 t = tbNow() + s_tbOffset;
    return which == 269 ? u32(t >> 32) : u32(t);
}

extern volatile u32 g_irqLine;
void mtmsr(Ctx& c, u32 v, u32 pc) {
    c.msr = v;
    if ((v & 0x8000) && (g_irqPending || g_irqLine)) safepoint(c, pc);
}

void dcbz(Ctx&, u32 a) {
    a &= ~31u;
    if (isIo(a)) return;
    memset(hpw(a), 0, 32);
}
void dcbzl(Ctx&, u32 a) {
    a &= ~31u;
    memset(g_base + kLockedCache + (a & (kLockedCacheSize - 1)), 0, 32);
}
void dcbi(Ctx&, u32) {}
// The instruction cache: nothing to keep coherent, but code-installing mods invalidate the lines
// they patched - checked at once for changed game code while mods run (code_patch.cpp).
extern bool g_codeWatch;
void icbi(Ctx&, u32 a) {
    if (g_codeWatch) [[unlikely]]
        codepatch::touched(a & ~31u, 32);
}

// System call (PPCSync): nothing to do. Draining a partly filled gather buffer here was tried
// for the post-menu stall and did not help; the SDK pads with NOPs (GXFlush) before syncing.
void sc(Ctx&, u32) {}

void trap(Ctx& c, u32 pc) { logf("cpu", "trap at %08X (lr=%08X)", pc, c.lr); }

void illegal(Ctx& c, u32 pc, u32 word) {
    fatal("illegal instruction %08X at %08X (fn %s)", word, pc, describeAddr(c.curFn).c_str());
}

void rfi(Ctx& c, u32 pc) { fatal("rfi at %08X outside the HLE'd context switch (srr0=%08X)", pc, c.srr0); }

void lswi(Ctx& c, u32 rd, u32 ea, u32 n) {
    u32 r = rd - 1, sh = 0;
    for (u32 i = 0; i < n; i++) {
        if (sh == 0) {
            r = (r + 1) & 31;
            c.r[r] = 0;
            sh = 32;
        }
        sh -= 8;
        c.r[r] |= rd8(ea + i) << sh;
    }
}
void stswi(Ctx& c, u32 rs, u32 ea, u32 n) {
    u32 r = rs - 1, sh = 0;
    for (u32 i = 0; i < n; i++) {
        if (sh == 0) {
            r = (r + 1) & 31;
            sh = 32;
        }
        sh -= 8;
        wr8(ea + i, (c.r[r] >> sh) & 0xFF);
    }
}

// ---------------------------------------------------------------------------------------
// Floating point
// ---------------------------------------------------------------------------------------
double fres(double v) { return double(float(1.0 / v)); }
double frsqrte(double v) { return 1.0 / std::sqrt(v); }

u32 fctiw(Ctx& c, double v, bool truncate) {
    if (v != v) return 0x80000000u;
    double r;
    if (truncate) r = std::trunc(v);
    else {
        switch (c.fpscr & 3) {
        case 0: r = std::nearbyint(v); break;  // host default: round to nearest even
        case 1: r = std::trunc(v); break;
        case 2: r = std::ceil(v); break;
        default: r = std::floor(v); break;
        }
    }
    if (r >= 2147483648.0) return 0x7FFFFFFFu;
    if (r < -2147483648.0) return 0x80000000u;
    return u32(s32(r));
}

static inline s32 sext6(u32 v) { return (v & 0x20) ? s32(v | ~0x3Fu) : s32(v); }

// GQR scale fields (6-bit signed exponents) -> 2^-e for loads, 2^e for stores. A table: ldexp
// was a hot spot (psq_l runs for most float loads in the game's vector code).
struct QuantScales {
    float load[64], store[64];
    QuantScales() {
        for (u32 i = 0; i < 64; i++) {
            load[i] = std::ldexp(1.0f, -sext6(i));
            store[i] = std::ldexp(1.0f, sext6(i));
        }
    }
};
static const QuantScales s_quant;

void psqLoadQ(Ctx& c, u32 fd, u32 a, bool w, u32 gqr) {
    const u32 type = (gqr >> 16) & 7;
    double p0, p1 = 1.0;
    const float scale = s_quant.load[(gqr >> 24) & 0x3F];
    switch (type) {
    case 4:
        p0 = float(rd8(a)) * scale;
        if (!w) p1 = float(rd8(a + 1)) * scale;
        break;
    case 5:
        p0 = float(rd16(a)) * scale;
        if (!w) p1 = float(rd16(a + 2)) * scale;
        break;
    case 6:
        p0 = float(s8(rd8(a))) * scale;
        if (!w) p1 = float(s8(rd8(a + 1))) * scale;
        break;
    case 7:
        p0 = float(s16(rd16(a))) * scale;
        if (!w) p1 = float(s16(rd16(a + 2))) * scale;
        break;
    default:
        p0 = s2d(rd32(a));
        if (!w) p1 = s2d(rd32(a + 4));
        break;
    }
    c.f[fd] = p0;
    c.ps1[fd] = p1;
}

template <typename T>
static T quantize(double v, float scale) {
    float f = float(v) * scale;
    const float lo = float(std::numeric_limits<T>::min()), hi = float(std::numeric_limits<T>::max());
    if (!(f >= lo)) f = lo;  // also NaN
    if (f > hi) f = hi;
    return T(f);
}

void psqStoreQ(Ctx& c, u32 fs, u32 a, bool w, u32 gqr) {
    const u32 type = gqr & 7;
    const float scale = s_quant.store[(gqr >> 8) & 0x3F];
    const double p0 = c.f[fs], p1 = c.ps1[fs];
    switch (type) {
    case 4:
        wr8(a, quantize<u8>(p0, scale));
        if (!w) wr8(a + 1, quantize<u8>(p1, scale));
        break;
    case 5:
        wr16(a, quantize<u16>(p0, scale));
        if (!w) wr16(a + 2, quantize<u16>(p1, scale));
        break;
    case 6:
        wr8(a, u8(quantize<s8>(p0, scale)));
        if (!w) wr8(a + 1, u8(quantize<s8>(p1, scale)));
        break;
    case 7:
        wr16(a, u16(quantize<s16>(p0, scale)));
        if (!w) wr16(a + 2, u16(quantize<s16>(p1, scale)));
        break;
    default:
        wr32(a, d2s(p0));
        if (!w) wr32(a + 4, d2s(p1));
        break;
    }
}

}  // namespace rt

// --- save states ----------------------------------------------------------------------------
#include "savestate.h"
namespace rt {
void vmSaveState(state::Writer& w);
void vmLoadState(state::Reader& r);

void cpuSaveState(state::Writer& w) {
    w.section("CPU ");
    w.pod(s_spr);
    w.pod(s_tbOffset);
    vmSaveState(w);
}

void cpuTimeShift(s64 d) { s_tbOffset = u64(s64(s_tbOffset) - d); }

void cpuLoadState(state::Reader& r) {
    r.section("CPU ");
    r.pod(s_spr);
    r.pod(s_tbOffset);
    // the guest's time base goes on from where it was saved (host time moved on by tbDelta)
    s_tbOffset = u64(s64(s_tbOffset) - r.tbDelta);
    vmLoadState(r);
}
}  // namespace rt
