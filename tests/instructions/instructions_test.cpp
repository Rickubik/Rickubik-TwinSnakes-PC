// Every instruction form the game uses (forms.txt), translated by mgsrecomp and run by the interpreter from the same
// state: the registers, the memory and the calls to the runtime must come out the same. program.py writes the program,
// mgsrecomp translates it; no disc is needed.
//   instructions_test [states per function]
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#include "runtime.h"
#include "table.h"

struct Case {
    rt::u32 entry;
    int form, base, index, helper;
};
constexpr rt::u32 kScratch = 0x80600000u, kScratchSize = 0x2000;
#include "cases.inc"
#include "known.inc"

namespace {
using rt::u32;
using rt::u64;
using rt::u8;

struct Left {};  // rfi and the like do not come back
std::vector<u64> s_calls;  // what the instruction asked of the runtime, in order
u32 s_spr[1024], s_sr[16];

void called(u32 what, u32 a, u32 b = 0) { s_calls.push_back(u64(what) << 56 ^ u64(a) << 20 ^ b); }

constexpr struct {
    u32 at, size;
} kMemory[] = {{0, 0x10000}, {0x80000000u, 0x01000000u}, {rt::kLockedCache, 0x10000}};

bool reserve() {
#ifdef _WIN32
    rt::g_base = static_cast<u8*>(VirtualAlloc(nullptr, u64(1) << 32, MEM_RESERVE, PAGE_NOACCESS));
    if (!rt::g_base) return false;
    for (const auto& m : kMemory)
        if (!VirtualAlloc(rt::g_base + m.at, m.size, MEM_COMMIT, PAGE_READWRITE)) return false;
#else
    void* p = mmap(nullptr, u64(1) << 32, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) return false;
    rt::g_base = static_cast<u8*>(p);
    for (const auto& m : kMemory)
        if (mprotect(rt::g_base + m.at, m.size, PROT_READ | PROT_WRITE)) return false;
#endif
    return true;
}

struct Random {
    u64 s;
    u32 next() {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        const u32 x = u32((s >> 18 ^ s) >> 27);
        return x >> (s >> 59) | x << (-(s >> 59) & 31);
    }
    u32 below(u32 n) { return next() % n; }
};

u32 edgeWord(Random& r) {
    static constexpr u32 kEdges[] = {0,           1,      2,      0xFFFFFFFFu, 0xFFFFFFFEu, 0x7FFFFFFFu, 0x80000000u,
                                     0x80000001u, 0x7FFF, 0x8000, 0xFFFF,      0x10000,     31,          32,
                                     33,          63,     64,     0xFFFF8000u, 0xFFFF7FFFu, 0x55555555u, 0xAAAAAAAAu};
    const u32 k = r.below(40);
    return k < std::size(kEdges) ? kEdges[k] : k < 30 ? r.next() & 0xFF : r.next();
}

double edgeDouble(Random& r) {
    static constexpr u64 kEdges[] = {0,
                                     0x8000000000000000ull,
                                     0x3FF0000000000000ull,
                                     0xBFF0000000000000ull,  // zeros and ones
                                     0x7FF0000000000000ull,
                                     0xFFF0000000000000ull,
                                     0x7FF8000000000000ull,
                                     0xFFF8000000000000ull,  // infinities, quiet NaNs
                                     0x7FF4000000000000ull,
                                     0x7FF8000020000000ull,  // a signaling NaN, a payload
                                     0x3FE0000000000000ull,
                                     0x3FF8000000000000ull,
                                     0x4004000000000000ull,
                                     0xBFE0000000000000ull,  // halves: ties
                                     0x41DFFFFFFFC00000ull,
                                     0x41E0000000000000ull,
                                     0xC1E0000000000000ull,
                                     0xC1E0000000200000ull,  // around 2^31
                                     0x47EFFFFFE0000000ull,
                                     0x47EFFFFFF0000000ull,
                                     0x3810000000000000ull,
                                     0x36A0000000000000ull,  // the ends of single
                                     0x3FF0000010000000ull,
                                     0x3FF0000030000000ull,
                                     0x3FF0000010000001ull,  // single's rounding: ties and just past one
                                     0x7FEFFFFFFFFFFFFFull,
                                     0x0010000000000000ull,
                                     0x0000000000000001ull};  // the ends of double
    const u32 k = r.below(64);
    if (k < std::size(kEdges)) return rt::bdbl(kEdges[k]);
    if (k < 50) return double(float(rt::s32(r.next())) / float(1 + r.below(1000)));
    return rt::bdbl(u64(r.next()) << 32 | r.next());
}

void fill(rt::Ctx& c, const Case& k, Random& r) {
    memset(static_cast<void*>(&c), 0, sizeof c);
    for (u32& v : c.r) v = edgeWord(r);
    for (double& v : c.f) v = edgeDouble(r);
    for (double& v : c.ps1) v = edgeDouble(r);
    for (u8& v : c.cr) v = u8(r.below(16));
    c.lr = 0x80003F00u, c.ctr = r.below(3) ? r.below(4) : edgeWord(r);
    c.so = r.below(2), c.ov = r.below(2), c.ca = r.below(2), c.xerBytes = r.below(128);
    c.fpscr = r.next() & 0xFFFFFFF8u & ~0x60000000u;  // (rounding to nearest, as the game keeps it)
    for (u32& v : c.gqr) {
        static constexpr u32 kTypes[] = {0, 4, 5, 6, 7};
        v = kTypes[r.below(5)] | r.below(64) << 8 | kTypes[r.below(5)] << 16 | r.below(64) << 24;
    }
    c.msr = r.next();
    if (k.base >= 0) c.r[k.base] = kScratch + 0x1000 + r.below(0x200);
    if (k.index >= 0) c.r[k.index] = r.below(0x400) - 0x200;
    if (k.helper) c.lr = c.ctr = kCases[0].entry - 12;
    for (u32& v : s_spr) v = r.next();
    for (u32& v : s_sr) v = r.next();
}

struct State {
    rt::Ctx c;
    std::vector<u8> memory;
    std::vector<u64> calls;
    std::vector<u32> special;
    bool left;
};

template <class F>
State run(const rt::Ctx& from, const std::vector<u8>& memory, const std::vector<u32>& special, F&& f) {
    State s{from, {}, {}, {}, false};
    memcpy(rt::hp(kScratch), memory.data(), kScratchSize);
    memcpy(rt::hp(rt::kLockedCache), memory.data(), kScratchSize);
    memcpy(s_spr, special.data(), sizeof s_spr), memcpy(s_sr, special.data() + 1024, sizeof s_sr);
    s_calls.clear();
    try {
        f(s.c);
    } catch (const Left&) { s.left = true; }
    s.memory.assign(rt::hp(kScratch), rt::hp(kScratch) + kScratchSize);
    s.memory.insert(s.memory.end(), rt::hp(rt::kLockedCache), rt::hp(rt::kLockedCache) + kScratchSize);
    s.special.assign(s_spr, s_spr + 1024), s.special.insert(s.special.end(), s_sr, s_sr + 16);
    s.calls = s_calls;
    s.c.curFn = 0, s.c.resumeCtxAddr = 0, s.c.fiber = s.c.pendingJmp = nullptr;
    return s;
}

// Arithmetic: a NaN is a NaN - which operand's payload an addition keeps is the host's choice, and the game never looks.
// What moves or converts bits (an integer made by fctiw is a NaN too) must give every bit.
bool s_exact = true;
bool sameDouble(double a, double b) { return rt::dbits(a) == rt::dbits(b) || (!s_exact && a != a && b != b); }
bool arithmetic(const char* form) {
    const std::string f = form;
    return f.rfind("59.", 0) == 0 || f == "mixed" || f == "63.12" || f.find("a", 2) != f.npos;
}

std::string difference(const State& a, const State& b) {
    char t[160];
    const auto say = [&](const char* what, u32 i, u64 x, u64 y) {
        snprintf(t, sizeof t, "%s%u: translated %llX, interpreted %llX", what, i, static_cast<unsigned long long>(x),
                 static_cast<unsigned long long>(y));
        return std::string(t);
    };
    for (u32 i = 0; i < 32; i++) {
        if (a.c.r[i] != b.c.r[i]) return say("r", i, a.c.r[i], b.c.r[i]);
        if (!sameDouble(a.c.f[i], b.c.f[i])) return say("f", i, rt::dbits(a.c.f[i]), rt::dbits(b.c.f[i]));
        if (!sameDouble(a.c.ps1[i], b.c.ps1[i])) return say("ps1_", i, rt::dbits(a.c.ps1[i]), rt::dbits(b.c.ps1[i]));
    }
    for (u32 i = 0; i < 8; i++) {
        if (a.c.cr[i] != b.c.cr[i]) return say("cr", i, a.c.cr[i], b.c.cr[i]);
        if (a.c.gqr[i] != b.c.gqr[i]) return say("gqr", i, a.c.gqr[i], b.c.gqr[i]);
    }
    if (a.c.getxer() != b.c.getxer()) return say("xer", 0, a.c.getxer(), b.c.getxer());
    if (a.c.fpscr != b.c.fpscr) return say("fpscr", 0, a.c.fpscr, b.c.fpscr);
    rt::Ctx x = a.c, y = b.c;
    for (rt::Ctx* c : {&x, &y}) memset(c->f, 0, sizeof c->f), memset(c->ps1, 0, sizeof c->ps1);
    if (memcmp(&x, &y, sizeof x)) return "another register (lr, ctr, msr, srr, sprg...)";
    for (size_t i = 0; i < a.memory.size(); i++)
        if (a.memory[i] != b.memory[i]) return say("memory +", u32(i), a.memory[i], b.memory[i]);
    if (a.special != b.special) return "a special register";
    if (a.calls != b.calls) return say("calls to the runtime ", 0, a.calls.size(), b.calls.size());
    return a.left != b.left ? "one did not come back" : "";
}

// results worked out by hand from the PowerPC manual: the helpers both paths share cannot vouch for each other
int known() {
    int bad = 0;
    for (const Known& k : kKnown) {
        rt::Ctx c{};
        const u64 got = k.run(c);
        if (got == k.want) continue;
        printf("FAIL known answer, %s: %llX, not %llX\n", k.what, static_cast<unsigned long long>(got),
               static_cast<unsigned long long>(k.want));
        bad++;
    }
    return bad;
}
}  // namespace

// --- the runtime, as far as an instruction reaches it ------------------------------------------
namespace rt {
u8* g_base = nullptr;
volatile u32 g_irqPending = 0;
bool g_watch = false, g_trace = false;
u8* g_vmRead[kVmLen >> 12];
u8* g_vmWrite[kVmLen >> 12];
u8* vmMiss(u32 a, bool) { fatal("VM address %08X", a); }
u32 rdSplit(u32 a, int) { fatal("VM address %08X", a); }
void wrSplit(u32 a, u32, int) { fatal("VM address %08X", a); }
u32 ioRead(u32 a, int size) { return called(1, a, u32(size)), a * 0x9E3779B1u; }
void ioWrite(u32 a, u32 v, int size) { called(2, a ^ v, u32(size)); }
void watchStore(u32, u32, int) {}
void logf(const char*, const char*, ...) {}
void fatal(const char* fmt, ...) {
    va_list v;
    va_start(v, fmt);
    vprintf(fmt, v), printf("\n");
    va_end(v);
    exit(3);
}
bool envFlag(const char*) { return false; }
GuestFn lookupFn(u32 addr) {
    static const std::map<u32, GuestFn> all = [] {
        std::map<u32, GuestFn> m;
        for (u32 i = 0; i < g_funcCount; i++) m[g_funcTable[i].addr] = g_funcTable[i].fn;
        return m;
    }();
    const auto it = all.find(addr);
    return it == all.end() ? nullptr : it->second;
}
void dispatch(Ctx& c, u32 addr) {
    if (GuestFn f = lookupFn(addr)) f(c);
    else interpretFunction(c, addr);
}
bool fnEntry(Ctx&, u32, u32) { return false; }
void safepoint(Ctx&, u32) {}
void idleWait(Ctx&, u32) {}
u32 mfspr(Ctx&, u32 spr) { return s_spr[spr & 1023]; }
void mtspr(Ctx&, u32 spr, u32 v) { s_spr[spr & 1023] = v; }
u32 mftb(Ctx&, u32 which) { return 0x12345678u + which; }
void mtmsr(Ctx& c, u32 v, u32) { c.msr = v; }
void mtsr(Ctx&, u32 n, u32 v) { s_sr[n & 15] = v; }
u32 mfsr(Ctx&, u32 n) { return s_sr[n & 15]; }
void tlbie(Ctx&, u32 a) { called(3, a); }
void dcbi(Ctx&, u32 a) { called(4, a); }
void icbi(Ctx&, u32 a) { called(5, a); }
void sc(Ctx&, u32) { called(6, 0); }
void trap(Ctx&, u32) { called(7, 0); }
void rfi(Ctx&, u32) { throw Left{}; }
void illegal(Ctx&, u32 pc, u32 word) { fatal("illegal instruction %08X at %08X", word, pc); }
void ctxResumed(Ctx&) {}
}  // namespace rt

int main(int argc, char** argv) {
    const u32 states = argc > 1 ? u32(atoi(argv[1])) : 60;
    if (!states) return printf("0 states: nothing tested\n"), 2;
    if (!reserve()) return printf("no address space\n"), 2;
    std::ifstream f("main.dol", std::ios::binary);
    const std::string dol(std::istreambuf_iterator<char>(f), {});
    if (dol.size() < 0x200) return printf("no main.dol here\n"), 2;
    memcpy(rt::hp(kCases[0].entry - 12), dol.data() + 0x100, dol.size() - 0x100);
    for (u32 a : {0x100u, 0x80003F00u}) rt::wr32(a, 0x4E800020u);
    std::vector<int> tested(std::size(kForms)), failed(std::size(kForms));
    int bad = known();
    u64 runs = 0;
    Random r{2115};
    for (const Case& k : kCases) {
        const rt::GuestFn translated = rt::lookupFn(k.entry);
        if (!translated) {
            printf("FAIL %s: %08X was not translated\n", kForms[k.form], k.entry);
            bad++;
            continue;
        }
        s_exact = !arithmetic(kForms[k.form]);
        for (u32 n = 0; n < states; n++) {
            rt::Ctx c;
            fill(c, k, r);
            std::vector<u8> memory(kScratchSize);
            for (size_t i = 0; i < memory.size(); i += 4) {
                const u32 v = i % 32 < 8 ? edgeWord(r) : rt::fbits(float(edgeDouble(r)));
                memcpy(&memory[i], &v, 4);
            }
            std::vector<u32> special(s_spr, s_spr + 1024);
            special.insert(special.end(), s_sr, s_sr + 16);
            const State a = run(c, memory, special, translated);
            const State b = run(c, memory, special, [&](rt::Ctx& x) { rt::interpretFunction(x, k.entry); });
            runs++;
            const std::string why = difference(a, b);
            if (why.empty()) continue;
            if (!failed[size_t(k.form)]++)
                printf("FAIL %s at %08X (%08X): %s\n", kForms[k.form], k.entry, rt::rd32(k.entry), why.c_str());
            bad++;
            break;
        }
        tested[size_t(k.form)]++;
    }
    size_t forms = 0;
    for (int n : tested) forms += n > 0;
    if (forms != std::size(kForms)) printf("FAIL %zu forms were not tested\n", std::size(kForms) - forms), bad++;
    printf("%zu forms, %zu functions, %llu runs, %zu known answers\n", forms, std::size(kCases),
           static_cast<unsigned long long>(runs), std::size(kKnown));
    printf("%zu checks, %d fail\n", std::size(kCases) + std::size(kKnown), bad);
    return bad ? 1 : 0;
}
