// OS-level hooks: the game's debug output and halts.
#include <cstdio>
#include <cstring>
#include <string>

#include "../../config/addresses.h"
#include "runtime.h"

namespace rt {

namespace {
// The PowerPC EABI's separate register streams meet in the stack parameter area.
struct GuestArgs {
    Ctx& ctx;
    u32 gpr;
    u32 fpr = 1;
    u32 stack;

    GuestArgs(Ctx& context, u32 firstReg) : ctx(context), gpr(firstReg), stack(context.r[1] + 8) {}

    u32 nextInt() {
        if (gpr <= 10) return ctx.r[gpr++];
        const u32 value = rd32(stack);
        stack += 4;
        return value;
    }

    double nextDouble() {
        if (fpr <= 8) return ctx.f[fpr++];
        stack = (stack + 7) & ~7u;
        const double value = bdbl(rd64(stack));
        stack += 8;
        return value;
    }
};

// printf-style formatting of a guest call: integers from r4 (or r3 with fmtReg=3) onward,
// then the stack's parameter area; doubles from f1 onward (PowerPC EABI varargs).
std::string guestFormat(Ctx& c, u32 fmtAddr, u32 firstReg) {
    std::string out;
    GuestArgs args(c, firstReg);
    for (u32 p = fmtAddr; out.size() < 4096; p++) {
        const char ch = char(rd8(p));
        if (!ch) break;
        if (ch != '%') {
            out += ch;
            continue;
        }
        std::string spec = "%";
        char t;
        for (;;) {
            t = char(rd8(++p));
            if (!t) return out;
            if (t == '*') {
                spec += std::to_string(s32(args.nextInt()));
                continue;
            }
            if (strchr("-+ #0123456789.", t)) {
                spec += t;
                continue;
            }
            if (t == 'h' || t == 'l' || t == 'L' || t == 'z' || t == 'j' || t == 't') continue;  // ints are 32-bit
            break;
        }
        char buf[512];
        switch (t) {
        case '%': out += '%'; continue;
        case 'd':
        case 'i':
            spec += 'd';
            snprintf(buf, sizeof buf, spec.c_str(), s32(args.nextInt()));
            break;
        case 'u':
        case 'x':
        case 'X':
        case 'o':
            spec += t;
            snprintf(buf, sizeof buf, spec.c_str(), args.nextInt());
            break;
        case 'c':
            spec += 'c';
            snprintf(buf, sizeof buf, spec.c_str(), int(args.nextInt() & 0xFF));
            break;
        case 'p': snprintf(buf, sizeof buf, "0x%08X", args.nextInt()); break;
        case 'f':
        case 'F':
        case 'e':
        case 'E':
        case 'g':
        case 'G':
        case 'a':
        case 'A':
            spec += t;
            snprintf(buf, sizeof buf, spec.c_str(), args.nextDouble());
            break;
        case 's': {
            const u32 s = args.nextInt();
            std::string str;
            if (!s) str = "(null)";
            else
                for (u32 q = s; str.size() < 1024; q++) {
                    const char k = char(rd8(q));
                    if (!k) break;
                    str += k;
                }
            spec += 's';
            snprintf(buf, sizeof buf, spec.c_str(), str.c_str());
            break;
        }
        default: snprintf(buf, sizeof buf, "%%%c", t); break;
        }
        out += buf;
    }
    return out;
}

void report(const std::string& text) {
    std::string t = text;
    while (!t.empty() && (t.back() == '\n' || t.back() == '\r')) t.pop_back();
    if (!t.empty()) logf("game", "%s", t.c_str());
}
}  // namespace

void hle_OSReport(Ctx& c) { report(guestFormat(c, c.r[3], 4)); }

void hle_OSPanic(Ctx& c) {
    // OSPanic(file, line, fmt, ...)
    std::string file;
    for (u32 q = c.r[3]; q && file.size() < 256; q++) {
        const char k = char(rd8(q));
        if (!k) break;
        file += k;
    }
    fatal("the game panicked at %s:%u: %s", file.c_str(), c.r[4], guestFormat(c, c.r[5], 6).c_str());
}

void hle_PPCHalt(Ctx& c) { fatal("the game halted (PPCHalt, called from %08X)", c.lr); }

// The SDK's __AI_SRC_INIT (AIInit, AISetDSPSampleRate, the stream rate setter): times one tick of
// the streaming sample counter at 48 kHz right after one at 32 kHz with OSGetTime and retries
// until it lands in one of two windows (a check of the audio chip's sample rate converter). The
// guest's clock is the host's, so the time between two register writes is the host's too: under
// arm64 translation (other platform's x86_64 emulators) each try took ~7,000 ticks against the windows'
// 1,155 / 1,580, and the boot never got past AIInit. Nothing comes out of it but the
// AI control register it leaves: sample counter reset, streaming stopped, 32 kHz.
void hle_AISrcInit(Ctx&) {
    constexpr u32 kAiCr = 0xCC006C00;
    static bool logged = false;
    if (!logged) logged = true, logf("audio", "AI sample rate converter check skipped (__AI_SRC_INIT)");
    wr32(kAiCr, (rd32(kAiCr) & ~0x20u) | 0x20u);  // SCRESET
    wr32(kAiCr, rd32(kAiCr) & ~0x03u);           // 32 kHz, PSTAT off
}

// memcpy(dst r3, src r4, n r5) (8000519C, Metrowerks' __mem.c in .init): one byte per iteration,
// forward when src >= dst, else backward (so overlapping copies work, as memmove). Translated, a
// byte took a load, a store and an interrupt poll: ~3% of the game thread in the dock on a Steam
// Deck. Copies within cached MEM1 run natively; anything else (the VM region's pages, hardware,
// MGSTT_WATCH) through the translated body. The registers end as the loop leaves them.
void hle_memcpy(Ctx& c) {
    const u32 dst = c.r[3], src = c.r[4], n = c.r[5];
    // (VR Missions, the game may be told 32 MiB, all of it mapped)
    auto inMem1 = [](u32 a, u32 len) {
        return a >= 0x80000000u && a <= addr::kMem1EndMissions && len <= addr::kMem1EndMissions - a;
    };
    if (g_watch || !inMem1(dst, n) || !inMem1(src, n)) {
        static const GuestFn orig = lookupOrig(addr::kMemcpy);
        if (!orig) fatal("hle_memcpy: memcpy is not hooked at 8000519C");
        orig(c);
        return;
    }
    if (n) {
        memmove(hp(dst), hp(src), n);
        c.r[0] = *hp(src >= dst ? src + n - 1 : src);  // the last byte the loop moved
    }
    if (src >= dst) {
        c.r[4] = src - 1 + n;
        c.r[6] = dst - 1 + n;
    } else {
        c.r[4] = src;
        c.r[6] = dst;
    }
    c.r[5] = 0;
    c.ca = 1;
    c.cr[0] = u8(2 | c.so);
}

// RealMode(addr) (2003 SDK, __OSInitMemoryProtection): turns translation off with an rfi into
// the physical address of a BAT setup routine (Config24MB / Config48MB by the simulated memory
// size), which writes the BATs for that much memory and returns to RealMode's caller with
// another rfi, translation on. The runtime maps memory itself (memory.cpp: MEM1 at 0x80000000
// and 0xC0000000, the rest of the BAT window committed on touch) and never reads the BATs, so
// the setup is left out: back to the caller. (Red Three)
// The SDK VM library's SDR1 setter (msr r3 = the MSR with translation off, SDR1 r4): rfi to its
// own physical address, mtsdr1 r4 between syncs, rfi back with translation on. The runtime has
// no real mode: set SDR1 (vm.cpp walks the page table it names) and return.
void hle_VMSetSdr1(Ctx& c) {
    mtspr(c, 25, c.r[4]);
    logf("vm", "SDR1 = %08X (the VM library's page table)", c.r[4]);
}

void hle_RealMode(Ctx& c) {
    static bool logged = false;
    if (!logged) {
        logged = true;
        logf("os", "BAT setup %08X in real mode (from %08X) left out", c.r[3], c.lr);
    }
}

}  // namespace rt
