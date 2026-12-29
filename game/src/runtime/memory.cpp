// Guest address space: one 4 GiB host reservation, guest address a at g_base + a
// (MEM1 and its heap extension twice, the locked cache; the VM region is translated, see vm.cpp).
//
// Save states keep the host stacks of the guest's threads (threads.cpp), whose recompiled
// frames hold host pointers: return addresses into the exe, the guest contexts, the stacks
// themselves. So the exe is linked at a fixed base (no ASLR), and guest memory and the fiber
// stacks go to fixed addresses too: a state then loads in any later session of the same build.
#if defined(_WIN32)
#include <windows.h>
#else
#include <link.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>
#endif

#include <atomic>
#include <string>

#include <xxhash.h>

#include "runtime.h"
#include "savestate.h"
#include "vr/vr.h"

namespace rt {

u8* g_base = nullptr;
#if defined(_WIN32)
static HANDLE s_mem1 = nullptr;
#else
static int s_mem1 = -1;
#endif
static u8* s_stacks = nullptr;

#if defined(__aarch64__)
// Many ARM systems give a program 39 bits of address space (512 GiB)
constexpr u64 kFixedGuestBase = 0x0000002000000000ull, kFixedStacks = 0x0000002800000000ull;
[[maybe_unused]] constexpr u64 kOtherBases = 1ull << 34, kLastBase = 1ull << 38;
#else
constexpr u64 kFixedGuestBase = 0x0000020000000000ull;  // 2 TiB: free in practice
constexpr u64 kFixedStacks = 0x0000021000000000ull;
[[maybe_unused]] constexpr u64 kOtherBases = 1ull << 40, kLastBase = 1ull << 46;
#endif

// MGSTT_FAULT_DUMP="<spec>[;<spec>...]": on a guest access fault, log guest memory reached from the
// registers. A spec is r<n> followed by steps, +<hex> (add) or * (load the word there), and
// :<hex length>, e.g. "r22:200;r22+130*0*:100" (the object in r22, and what the first entry of
// its pointer array at +0x130 points to). Registers are as the context last stored them.
static void faultDump(const Ctx& c) {
    const char* spec = rt::envGet("MGSTT_FAULT_DUMP");
    if (!spec) return;
    auto readable = [](u32 a) { return a >= 0x80000000u && a < 0x80000000u + kMem1Mapped; };
    for (const char* p = spec; *p;) {
        if (*p != 'r') break;
        char* e = nullptr;
        const int reg = int(strtol(p + 1, &e, 10));
        p = e;
        u32 a = reg >= 0 && reg < 32 ? c.r[reg] : 0;
        bool ok = true;
        std::string path = "r" + std::to_string(reg);
        while (*p == '+' || *p == '*') {
            if (*p == '+') {
                a += u32(strtoul(p + 1, &e, 16));
                p = e;
            } else {
                p++;
                if (!readable(a)) {
                    ok = false;
                    break;
                }
                a = __builtin_bswap32(*reinterpret_cast<const u32*>(g_base + a));
            }
        }
        u32 len = 0x40;
        if (*p == ':') {
            len = u32(strtoul(p + 1, &e, 16));
            p = e;
        }
        while (*p && *p != ';') p++;
        if (*p == ';') p++;
        if (!ok || !readable(a)) {
            logf("fault", "dump: %08X not readable", a);
            continue;
        }
        for (u32 off = 0; off < len && readable(a + off + 15); off += 16) {
            const u8* m = g_base + a + off;
            logf("fault", "%08X: %02X%02X%02X%02X %02X%02X%02X%02X %02X%02X%02X%02X %02X%02X%02X%02X", a + off, m[0],
                 m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]);
        }
    }
}

#if defined(_WIN32)
static DWORD s_guestThread = 0;  // the host thread the guest's fibers run on
static bool onGuestThread() { return GetCurrentThreadId() == s_guestThread; }
static unsigned long hostThreadId() { return GetCurrentThreadId(); }
#else
static pid_t s_guestThread = 0;
static bool onGuestThread() { return gettid() == s_guestThread; }
static unsigned long hostThreadId() { return (unsigned long)gettid(); }
#endif

// The SDK's BATs map 0x80000000-0x8FFFFFFF (cached) and 0xC0000000-0xCFFFFFFF (uncached) to
// physical 0-0x0FFFFFFF, but MEM1 ends at 24 MiB: on hardware an access past it does not fault
// (reads give nothing useful, Dolphin returns 0). Game code can read there, as in this case: a per-part loop
// (0x7FCF5418, block 0x7FCF58C8) indexes its 20-byte part records with r31, which only its two
// inner loops set, so the paths that jump straight to the block use the caller's r31 (a stack
// address): base + 0x800ABFB4 * 20, 14 MiB past the records (0x8230xxxx), about 30 s into the
// mission. Such pages get committed (zero-filled) when first touched and the access goes on.
// The heap extension (24-32 MiB, runtime.h) is mapped with MEM1: reads there give zeros too
// until the game's heap overflows into it (on hardware it would have stopped then).
static bool pastMem1(u32 guest) {
    return (guest >= 0x80000000u + kMem1Mapped && guest < 0x90000000u) ||
           (guest >= 0xC0000000u + kMem1Mapped && guest < 0xC8000000u);
}

static bool commitPastMem1(u32 guest, bool write) {
    u8* page = g_base + (guest & ~0xFFFFu);
#if defined(_WIN32)
    if (!VirtualAlloc(page, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)) {
        MEMORY_BASIC_INFORMATION mi{};  // another thread may have committed it meanwhile
        if (!VirtualQuery(g_base + guest, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    }
#else
    if (mprotect(page, 0x10000, PROT_READ | PROT_WRITE) != 0) return false;  // (reserved by memInit, zero-filled)
#endif
    static std::atomic<int> n{0};
    if (n++ < 8) {
        const bool guestThread = onGuestThread();
        logf("mem", "%s %08X, past the end of MEM1 (as on hardware: zeros, no fault)%s%s",
             write ? "write to" : "read of", guest, guestThread ? " in " : " by a host thread",
             guestThread ? describeAddr(curCtx().curFn).c_str() : "");
    }
    return true;
}

// A fault in guest memory: pages past MEM1 are committed, anything else is fatal (with the
// guest's registers when it was the game's thread). False: not guest memory.
static bool onGuestFault(u64 host, bool write, const void* at) {
    const u64 b = u64(g_base);
    if (!g_base || host < b || host >= b + 0x100000000ull) return false;
    const u32 guest = u32(host - b);
    if (pastMem1(guest) && commitPastMem1(guest, write)) return true;
    // Another host thread (Aurora's GX worker reading vertex arrays and textures, audio):
    // the guest's registers say nothing about it, its own call stack does.
    if (!onGuestThread()) {
        logf("fault", "host thread %lu %s guest address %08X at %p", hostThreadId(), write ? "wrote" : "read", guest,
             at);
        printHostStack(stderr, 0);
        fatal("host %s of unmapped guest address %08X (not the guest's thread)", write ? "write" : "read", guest);
    }
    const Ctx& c = curCtx();
    faultDump(c);
    if (rt::envGet("MGSTT_FAULT_DUMP")) printHostStack(stderr, 0);
    char regs[600];
    int n = 0;
    for (int i = 0; i < 32; i++)
        n += snprintf(regs + n, sizeof regs - n, "%sr%d=%08X", i % 8 ? " " : "\n  ", i, c.r[i]);
    snprintf(regs + n, sizeof regs - n, "\n  lr=%08X ctr=%08X", c.lr, c.ctr);
    fatal("guest %s of unmapped address %08X (current fn %s)%s", write ? "write" : "read", guest,
          describeAddr(curCtx().curFn).c_str(), regs);
}

#if defined(_WIN32)
static LONG CALLBACK onAccessViolation(EXCEPTION_POINTERS* ep) {
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || !g_base) return EXCEPTION_CONTINUE_SEARCH;
    const u64 host = ep->ExceptionRecord->ExceptionInformation[1];
    const bool write = ep->ExceptionRecord->ExceptionInformation[0] == 1;
    if (onGuestFault(host, write, ep->ExceptionRecord->ExceptionAddress)) return EXCEPTION_CONTINUE_EXECUTION;
    return EXCEPTION_CONTINUE_SEARCH;
}

static bool mapAt(u8* base) {
    void* a = MapViewOfFileEx(s_mem1, FILE_MAP_ALL_ACCESS, 0, 0, kMem1Mapped, base + 0x80000000u);
    void* b = MapViewOfFileEx(s_mem1, FILE_MAP_ALL_ACCESS, 0, 0, kMem1Mapped, base + 0xC0000000u);
    // (0x7E000000-0x7FFFFFFF is translated by vm.cpp and never touched at g_base + a.)
    void* l = VirtualAlloc(base + kLockedCache, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    void* p = VirtualAlloc(base + kPortArena, kPortArenaSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    void* v = VirtualAlloc(base + vr::kMovesRoom, vr::kMovesRoomSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (a && b && l && p && v) {
        g_base = base;
        return true;
    }
    if (a) UnmapViewOfFile(a);
    if (b) UnmapViewOfFile(b);
    if (l) VirtualFree(l, 0, MEM_RELEASE);
    if (p) VirtualFree(p, 0, MEM_RELEASE);
    if (v) VirtualFree(v, 0, MEM_RELEASE);
    return false;
}

#else  // Linux

static struct sigaction s_previousFault[2];  // SIGSEGV, SIGBUS before this handler

static void onAccessViolation(int sig, siginfo_t* info, void* context) {
    const auto& regs = static_cast<ucontext_t*>(context)->uc_mcontext;
#if defined(__x86_64__)
    const bool write = regs.gregs[REG_ERR] & 2;
    const void* at = reinterpret_cast<const void*>(regs.gregs[REG_RIP]);
#else
    const bool write = false;
    const void* at = reinterpret_cast<const void*>(regs.pc);
#endif
    if (onGuestFault(u64(info->si_addr), write, at)) return;
    const struct sigaction& before = s_previousFault[sig == SIGBUS];
    if ((before.sa_flags & SA_SIGINFO) && before.sa_sigaction) {
        before.sa_sigaction(sig, info, context);
        return;
    }
    signal(sig, SIG_DFL);  // (the access runs again and ends the process)
}

// The whole 4 GiB are reserved without access, then the parts in use mapped over them.
static bool mapAt(u8* base) {
    constexpr int rw = PROT_READ | PROT_WRITE;
    void* all = mmap(base, 0x100000000ull, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE,
                     -1, 0);
    if (all == MAP_FAILED) return false;
    const auto map = [&](u32 at, u32 bytes, int fd) {
        return mmap(base + at, bytes, rw, MAP_FIXED | (fd >= 0 ? MAP_SHARED : MAP_PRIVATE | MAP_ANONYMOUS), fd, 0) !=
               MAP_FAILED;
    };
    if (map(0x80000000u, kMem1Mapped, s_mem1) && map(0xC0000000u, kMem1Mapped, s_mem1) &&
        map(kLockedCache, 0x10000, -1) && map(kPortArena, kPortArenaSize, -1) &&
        map(vr::kMovesRoom, vr::kMovesRoomSize, -1)) {
        g_base = base;
        return true;
    }
    munmap(base, 0x100000000ull);
    return false;
}

static void releaseInitResources() {
    if (g_base) munmap(g_base, 0x100000000ull);
    if (s_stacks) munmap(s_stacks, u64(kMaxFibers) * kFiberStackSize);
    if (s_mem1 >= 0) close(s_mem1);
    g_base = s_stacks = nullptr;
    s_mem1 = -1;
}

bool memInit() {
    s_mem1 = memfd_create("mgstt-mem1", MFD_CLOEXEC);
    if (s_mem1 < 0 || ftruncate(s_mem1, kMem1Mapped) != 0) {
        releaseInitResources();
        return false;
    }
    const u64 stacks = u64(kMaxFibers) * kFiberStackSize;
    const auto reserve = [&](void* at, int how) {
        void* p = mmap(at, stacks, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | how, -1, 0);
        return p == MAP_FAILED ? nullptr : static_cast<u8*>(p);
    };
    bool ok = mapAt(reinterpret_cast<u8*>(kFixedGuestBase));
    for (u64 at = kFixedGuestBase + kOtherBases; !ok && at < kLastBase; at += kOtherBases)
        ok = mapAt(reinterpret_cast<u8*>(at));
    if (ok) s_stacks = reserve(reinterpret_cast<void*>(kFixedStacks), MAP_FIXED_NOREPLACE);
    if (ok && !s_stacks) s_stacks = reserve(nullptr, 0);
    if (!s_stacks) {
        releaseInitResources();
        return false;
    }
    if (u64(g_base) != kFixedGuestBase || u64(s_stacks) != kFixedStacks)
        logf("mem",
             "guest memory at %p, stacks at %p (not the fixed addresses: save states of other sessions will not load)",
             g_base, s_stacks);
    s_guestThread = gettid();
    // The handler runs on a stack of its own: the guest's threads have small ones of ours
    static u8 handlerStack[256 * 1024];
    const stack_t ss{.ss_sp = handlerStack, .ss_flags = 0, .ss_size = sizeof handlerStack};
    sigaltstack(&ss, nullptr);
    struct sigaction action {};
    action.sa_sigaction = onAccessViolation;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigaction(SIGSEGV, &action, &s_previousFault[0]);
    sigaction(SIGBUS, &action, &s_previousFault[1]);
    return true;
}

#endif

#if defined(_WIN32)
// Undo the reservations made by memInit when a later initialization step fails.
static void releaseInitResources() {
    if (g_base) {
        UnmapViewOfFile(g_base + 0x80000000u);
        UnmapViewOfFile(g_base + 0xC0000000u);
        VirtualFree(g_base + kLockedCache, 0, MEM_RELEASE);
        VirtualFree(g_base + kPortArena, 0, MEM_RELEASE);
        VirtualFree(g_base + vr::kMovesRoom, 0, MEM_RELEASE);
        g_base = nullptr;
    }
    if (s_stacks) {
        VirtualFree(s_stacks, 0, MEM_RELEASE);
        s_stacks = nullptr;
    }
    if (s_mem1) {
        CloseHandle(s_mem1);
        s_mem1 = nullptr;
    }
}

bool memInit() {
    s_mem1 = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kMem1Mapped, nullptr);
    if (!s_mem1) return false;
    bool ok = mapAt(reinterpret_cast<u8*>(kFixedGuestBase));
    for (int attempt = 0; !ok && attempt < 32; attempt++) {
        u8* base = static_cast<u8*>(VirtualAlloc(nullptr, 0x100000000ull, MEM_RESERVE, PAGE_NOACCESS));
        if (!base) {
            releaseInitResources();
            return false;
        }
        VirtualFree(base, 0, MEM_RELEASE);
        ok = mapAt(base);
    }
    if (!ok) {
        releaseInitResources();
        return false;
    }
    // the guest threads' stacks (committed per fiber, threads.cpp)
    const u64 stacks = u64(kMaxFibers) * kFiberStackSize;
    s_stacks =
        static_cast<u8*>(VirtualAlloc(reinterpret_cast<void*>(kFixedStacks), stacks, MEM_RESERVE, PAGE_NOACCESS));
    if (!s_stacks) s_stacks = static_cast<u8*>(VirtualAlloc(nullptr, stacks, MEM_RESERVE, PAGE_NOACCESS));
    if (!s_stacks) {
        releaseInitResources();
        return false;
    }
    if (u64(g_base) != kFixedGuestBase || u64(s_stacks) != kFixedStacks)
        logf("mem",
             "guest memory at %p, stacks at %p (not the fixed addresses: save states of other sessions will not load)",
             g_base, s_stacks);
    s_guestThread = GetCurrentThreadId();
    AddVectoredExceptionHandler(1, onAccessViolation);
    return true;
}
#endif

u8* fiberStackRegion() { return s_stacks; }

u8* physPtr(u32 phys, u32 len) {
    phys &= 0x3FFFFFFF;
    if (phys >= kMem1Mapped || len > kMem1Mapped - phys) return nullptr;
    return g_base + 0x80000000u + phys;
}

#if !defined(_WIN32)
// The program's identity, as below: the code of the program itself, the first object listed
HostLayout hostLayout() {
    static const auto code = [] {
        std::pair<u64, u64> found{};
        dl_iterate_phdr(
            [](dl_phdr_info* info, size_t, void* out) {
                auto& f = *static_cast<std::pair<u64, u64>*>(out);
                const auto holds = [&](u64 address) {
                    for (int i = 0; i < info->dlpi_phnum; i++) {
                        const auto& part = info->dlpi_phdr[i];
                        const u64 at = info->dlpi_addr + part.p_vaddr;
                        if (part.p_type == PT_LOAD && address >= at && address < at + part.p_memsz) return true;
                    }
                    return false;
                };
                if (!holds(u64(&hostLayout))) return 0;  // (Android: the game is one of the process's libraries)
                for (int i = 0; i < info->dlpi_phnum; i++) {
                    const auto& part = info->dlpi_phdr[i];
                    if (part.p_type != PT_LOAD || !(part.p_flags & PF_X)) continue;
                    const u64 at = info->dlpi_addr + part.p_vaddr;
                    if (!f.first) f.first = at;
                    f.second ^= XXH3_64bits_withSeed(reinterpret_cast<const void*>(at), part.p_memsz, u64(i));
                }
                return 1;
            },
            &found);
        return found;
    }();
    return {code.first, code.second, u64(g_base), u64(s_stacks)};
}
#else
// The exe's identity: its code. A state holds return addresses into it, so it loads only into
// the build that saved it.
#if defined(MGSTT_UNIFIED_MODULE)
// the game code is this region module (mgstt_<config>.dll), not MGSTT.exe: its image
extern "C" IMAGE_DOS_HEADER __ImageBase;
#define MGSTT_CODE_IMAGE reinterpret_cast<HMODULE>(&__ImageBase)
#else
#define MGSTT_CODE_IMAGE GetModuleHandleW(nullptr)
#endif
HostLayout hostLayout() {
    static u64 hash = [] {
        const u8* img = reinterpret_cast<const u8*>(MGSTT_CODE_IMAGE);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(img);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(img + dos->e_lfanew);
        const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        u64 h = 0;
        for (u32 i = 0; i < nt->FileHeader.NumberOfSections; i++)
            if (sec[i].Characteristics & IMAGE_SCN_CNT_CODE)
                h ^= XXH3_64bits_withSeed(img + sec[i].VirtualAddress, sec[i].Misc.VirtualSize, i);
        return h ^ u64(nt->OptionalHeader.SizeOfImage);
    }();
    return {u64(MGSTT_CODE_IMAGE), hash, u64(g_base), u64(s_stacks)};
}
#endif

void memSaveState(state::Writer& w) {
    w.section("MEM1");
    w.bytes(g_base + 0x80000000u, kMem1Mapped);  // with the heap extension
    w.bytes(g_base + kLockedCache, kLockedCacheSize);
    w.bytes(g_base + kPortArena, kPortArenaSize);
    w.bytes(g_base + vr::kMovesRoom, vr::kMovesRoomSize);
}

void memLoadState(state::Reader& r) {
    r.section("MEM1");
    r.bytes(g_base + 0x80000000u, kMem1Mapped);
    r.bytes(g_base + kLockedCache, kLockedCacheSize);
    r.bytes(g_base + kPortArena, kPortArenaSize);
    r.bytes(g_base + vr::kMovesRoom, vr::kMovesRoomSize);
}

}  // namespace rt
