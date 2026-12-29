// For the log: the host's call stack, the game's threads, and the memory a test asks to see.
#include "../../config/addresses.h"
#include "main_internal.h"

namespace rt {
// The menu's reset, like the console's reset button: the game starts over from the boot screen
// in a new instance (as after a save import); the memory card's last writes and a save state
// still being written reach their files first.
void resetGame(bool toLauncher, bool toTitle) {
    state::finishWrites();
    cardFlushNow();
    restartGame(toLauncher, toTitle);
}

#if !defined(_WIN32)
#if defined(__ANDROID__)
int backtrace(void** frames, int room) {
    struct Walk {
        void** at;
        void** end;
    } walk{frames, frames + room};
    _Unwind_Backtrace(
        [](_Unwind_Context* context, void* to) {
            auto& w = *static_cast<Walk*>(to);
            if (w.at == w.end) return _URC_END_OF_STACK;
            *w.at++ = reinterpret_cast<void*>(_Unwind_GetIP(context));
            return _URC_NO_REASON;
        },
        &walk);
    return int(walk.at - frames);
}
#endif

void printHostStack(FILE* f, int skip) {
    void* frames[48];
    const int n = backtrace(frames, 48);
    fprintf(f, "host call stack (thread %d):\n", int(gettid()));
    for (int i = skip + 1; i < n; i++) {
        Dl_info at{};
        if (dladdr(frames[i], &at) && at.dli_fname) {
            const char* file = strrchr(at.dli_fname, '/');
            fprintf(f, "  %s [%s+0x%llx]\n", at.dli_sname ? at.dli_sname : "?", file ? file + 1 : at.dli_fname,
                    (unsigned long long)(uintptr_t(frames[i]) - uintptr_t(at.dli_fbase)));
        } else {
            fprintf(f, "  %p\n", frames[i]);
        }
    }
}

void onHostCrash(int sig, siginfo_t* info, void*) {
    signal(sig, SIG_DFL);
    fprintf(stderr, "\nFATAL: host signal %d (%s) at %p\n", sig, strsignal(sig), info->si_addr);
    printHostStack(stderr, 1);
    if (g_trace) printTraceRing(stderr, 40);
    quit(3);
}
#else
// An address as module + offset ("MGSTT.exe+0x1a2b3c"): what a crash log can be read with when
// the PDB is not next to the program (the release downloads leave it out; each release's is kept)
static std::string moduleOffset(const void* a) {
    HMODULE mod = nullptr;
    char text[MAX_PATH + 32];
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCWSTR>(a), &mod) &&
        mod) {
        char path[MAX_PATH] = "?";
        GetModuleFileNameA(mod, path, MAX_PATH);
        const char* name = strrchr(path, '\\') ? strrchr(path, '\\') + 1 : path;
        snprintf(text, sizeof text, "%s+0x%llx", name,
                 (unsigned long long)(reinterpret_cast<uintptr_t>(a) - reinterpret_cast<uintptr_t>(mod)));
    } else {
        snprintf(text, sizeof text, "%p", a);
    }
    return text;
}

// The host call stack, symbolized from the PDB if it is there, else as module + offset (fatal errors only).
void printHostStack(FILE* f, int skip) {
    void* frames[48];
    const USHORT n = CaptureStackBackTrace(DWORD(skip + 1), 48, frames, nullptr);
    const HANDLE proc = GetCurrentProcess();
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    SymInitialize(proc, nullptr, TRUE);  // fails harmlessly if the profiler already did it
    fprintf(f, "host call stack (thread %lu):\n", GetCurrentThreadId());
    for (USHORT i = 0; i < n; i++) {
        alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 256];
        auto* si = reinterpret_cast<SYMBOL_INFO*>(buf);
        si->SizeOfStruct = sizeof(SYMBOL_INFO);
        si->MaxNameLen = 255;
        DWORD64 disp = 0;
        const DWORD64 a = DWORD64(frames[i]);
        if (SymFromAddr(proc, a, &disp, si)) {
            IMAGEHLP_LINE64 line{};
            line.SizeOfStruct = sizeof line;
            DWORD ldisp = 0;
            if (SymGetLineFromAddr64(proc, a, &ldisp, &line))
                fprintf(f, "  %s+0x%llx (%s:%lu) [%s]\n", si->Name, (unsigned long long)disp, line.FileName,
                        line.LineNumber, moduleOffset(frames[i]).c_str());
            else fprintf(f, "  %s+0x%llx [%s]\n", si->Name, (unsigned long long)disp, moduleOffset(frames[i]).c_str());
        } else {
            fprintf(f, "  %s\n", moduleOffset(frames[i]).c_str());
        }
    }
}

LONG WINAPI onHostCrash(EXCEPTION_POINTERS* ep) {
    fprintf(stderr, "\nFATAL: host exception %08lX at %p (%s)\n", ep->ExceptionRecord->ExceptionCode,
            ep->ExceptionRecord->ExceptionAddress, moduleOffset(ep->ExceptionRecord->ExceptionAddress).c_str());
    printHostStack(stderr, 1);  // (who called: this filter runs on the thread that failed)
    if (g_trace) printTraceRing(stderr, 40);
    quit(3);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

// abort (Aurora's and the C++ library's last resort, std::terminate) ends the process through
// __fastfail, past the unhandled-exception filter: say where it came from first.
void onAbort(int) {
    fprintf(stderr, "\n[%9.3f] FATAL: abort() called\n", double(tbNow() - s_t0Tb) / double(kTbClock));
    printHostStack(stderr, 1);
    fprintf(stderr, "%s", guestBacktrace().c_str());
    if (g_trace) {
        fprintf(stderr, "recent guest functions (oldest first):\n");
        printTraceRing(stderr, 40);
    }
    quit(4);
}

// --- guest thread dump (debugging; races with the guest, reads memory without faulting) ---
u32 peekGuest32(u32 a) {
    u8* p;
    if (isVm(a)) {
        p = g_vmRead[(a - kVmStart) >> 12];
        if (!p) return 0;
        p += a & 0xFFF;
    } else if (isMem1(a)) {
        p = hp(a);
    } else {
        return 0;
    }
    return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | p[3];
}

void dumpThreads() {
    // OSThread: context 0x000, state u16 0x2C8, priority 0x2D0, queue 0x2DC, linkActive 0x2FC
    static const char* states[] = {"?", "ready", "running", "?", "waiting", "?", "?", "?", "moribund"};
    u32 t = peekGuest32(addr::kThreadList);
    for (int n = 0; t && n < 32; n++) {
        const u32 state = peekGuest32(t + 0x2C8) >> 16;
        std::string chain;
        u32 sp = peekGuest32(t + 4);
        for (int d = 0; d < 10 && sp; d++) {
            sp = peekGuest32(sp);
            const u32 lr = sp ? peekGuest32(sp + 4) : 0;
            if (!lr) break;
            char b[16];
            snprintf(b, sizeof b, " %08X", lr);
            chain += b;
        }
        logf("thread", "%08X %-8s prio %2u waits on %08X ctx lr %08X srr0 %08X | stack:%s", t,
             state < 9 ? states[state] : "?", peekGuest32(t + 0x2D0), peekGuest32(t + 0x2DC), peekGuest32(t + 0x84),
             peekGuest32(t + 0x198), chain.c_str());
        t = peekGuest32(t + 0x2FC);
    }
}

// --- frame hook -------------------------------------------------------------------------
static u32 s_frames = 0;
// Parse the optional diagnostic schedule once; keep equal-frame requests in input order.
struct FrameDump {
    u32 frame, addr, len;
};

static std::vector<FrameDump> parseFrameDumps(const char* spec) {
    std::vector<FrameDump> requests;
    for (const char* p = spec; p && *p;) {
        char* end;
        const u32 frame = u32(strtoul(p, &end, 10));
        if (end == p || *end != ',') break;
        p = end + 1;
        const u32 raw = u32(strtoul(p, &end, 16));
        if (end == p || *end != ',') break;
        p = end + 1;
        const u32 len = u32(strtoul(p, &end, 16));
        if (end == p || (*end && *end != ';')) break;
        requests.push_back({frame, isVm(raw) ? raw : raw & 0x1fffffffu, len});
        p = *end ? end + 1 : end;
    }
    std::stable_sort(requests.begin(), requests.end(),
                     [](const FrameDump& a, const FrameDump& b) { return a.frame < b.frame; });
    return requests;
}

static auto frameDumpStart(const std::vector<FrameDump>& requests, u32 frame) {
    return std::lower_bound(requests.begin(), requests.end(), frame,
                            [](const FrameDump& request, u32 value) { return request.frame < value; });
}

// Keep diagnostic ranges bounded and parse the immutable startup configuration once.
struct PeekRange {
    u32 addr, len;
};

static std::vector<PeekRange> parsePeekRanges(const char* spec) {
    constexpr u32 maxBytes = 1u << 20;
    constexpr size_t maxRanges = 1024;
    std::vector<PeekRange> ranges;
    for (const char* p = spec; p && *p && ranges.size() < maxRanges;) {
        char* end;
        const auto addr = strtoull(p, &end, 16);
        if (end == p || addr > 0xffffffffull) break;
        unsigned long long len = 4;
        if (*end == ':') {
            p = end + 1;
            len = strtoull(p, &end, 16);
            if (end == p || len > maxBytes) break;
        }
        if (*end && *end != ',') break;
        ranges.push_back({u32(addr), u32(len)});
        p = *end ? end + 1 : end;
    }
    return ranges;
}

static std::string formatPeekRange(PeekRange range) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string line;
    const size_t words = (size_t(range.len) + 3) / 4;
    line.reserve(words * 10);
    for (u32 o = 0; o < range.len; o += 4) {
        if (o) line += o % 32 ? " " : " | ";
        const u32 value = peekGuest32(range.addr + o);
        for (int shift = 28; shift >= 0; shift -= 4) line += hex[(value >> shift) & 15u];
    }
    return line;
}

void viFrameHook() {
    static const bool noGfx = envFlag("MGSTT_NO_GFX"), gxLog = envFlag("MGSTT_GX_LOG");
    s_frames++;
    if (noGfx) input::poll();  // otherwise the renderer polls (Aurora pads)
    else gfx::vblank();
    state::scriptTick();  // MGSTT_STATE_SCRIPT (tests)
    state::autosaveTick();  // (setting autosave)
    if (s_frames % 120 == 0) vmAramReport();
    // MGSTT_WATCH_PTR=<addr>[,<offset>,<len>[,<from seconds>]] (hex): MGSTT_WATCH on what the pointer at addr points to,
    // offset -0x20 len 0x20 by default (the game's heap block header: who corrupts it?)
    if (static const char* wp = rt::envGet("MGSTT_WATCH_PTR"); wp) {
        static u32 at = 0, last = 0;
        static s32 off = -0x20;
        static u32 len = 0x20;
        static double from = 0;  // ,<seconds>: start following then
        if (!at) {
            char* end;
            at = u32(strtoul(wp, &end, 16));
            if (*end == ',') off = s32(strtol(end + 1, &end, 16));
            if (*end == ',') len = u32(strtoul(end + 1, &end, 16));
            if (*end == ',') from = strtod(end + 1, &end);
        }
        const u32 p = double(tbNow() - s_t0Tb) / double(kTbClock) >= from ? peekGuest32(at) : 0;
        if (p != last) {
            last = p;
            extern void watchSet(u32 lo, u32 len);
            watchSet(p ? p + u32(off) : 0, p ? len : 0);
            logf("watch", "%08X now points to %08X: watching %08X+%X (header %08X %08X %08X %08X %08X %08X %08X %08X)",
                 at, p, p + u32(off), len, peekGuest32(p - 32), peekGuest32(p - 28), peekGuest32(p - 24),
                 peekGuest32(p - 20), peekGuest32(p - 16), peekGuest32(p - 12), peekGuest32(p - 8), peekGuest32(p - 4));
        }
    }
    // MGSTT_MEM_DUMP=<vblank>,<phys addr>,<len>[;...]: guest memory -> build/mem_<vblank>_<addr>.bin.
    static const auto dumps = parseFrameDumps(rt::envGet("MGSTT_MEM_DUMP"));
    for (auto it = frameDumpStart(dumps, s_frames); it != dumps.end() && it->frame == s_frames; ++it) {
        const auto [at, addr, len] = *it;
        if (isVm(addr)) {
            // VM addresses: the pages mapped right now (others read as zero)
            std::vector<u8> buf(len & ~3u);
            for (u32 o = 0; o < buf.size(); o += 4) {
                const u32 w = peekGuest32(addr + o);
                buf[o] = u8(w >> 24), buf[o + 1] = u8(w >> 16), buf[o + 2] = u8(w >> 8), buf[o + 3] = u8(w);
            }
            char name[64];
            snprintf(name, sizeof name, "build/mem_%u_%08X.bin", at, addr);
            if (FILE* f = fopen(name, "wb")) {
                fwrite(buf.data(), 1, buf.size(), f);
                fclose(f);
                logf("dump", "wrote %s", name);
            }
        } else if (const u8* p = physPtr(addr, len)) {
            char name[64];
            snprintf(name, sizeof name, "build/mem_%u_%08X.bin", at, addr);
            if (FILE* f = fopen(name, "wb")) {
                fwrite(p, 1, len, f);
                fclose(f);
                logf("dump", "wrote %s", name);
            }
        }
    }
    // MGSTT_PEEK=<addr>:<len>[,...] (hex; virtual VM addresses work while their page is mapped):
    // log those guest words every MGSTT_PEEK_EVERY vblanks (default 30).
    static const auto peekRanges = parsePeekRanges(rt::envGet("MGSTT_PEEK"));
    static const u32 peekEvery = [] {
        const char* value = rt::envGet("MGSTT_PEEK_EVERY");
        return value ? u32(atoi(value)) : 30u;
    }();
    if (!peekRanges.empty() && peekEvery && s_frames % peekEvery == 0) {
        for (const auto& range : peekRanges)
            logf("peek", "v%u %08X: %s", s_frames, range.addr, formatPeekRange(range).c_str());
    }
    if (gxLog && s_frames % 60 == 0) {
        const GxStats& g = gxStats();
        logf("gx",
             "vblank %u, presented %llu: fifo %llu bytes, %llu draws, %llu verts, %llu BP, %llu XF, %llu CP, %llu DL",
             s_frames, (unsigned long long)gfx::frames(), (unsigned long long)g.bytes, (unsigned long long)g.draws,
             (unsigned long long)g.vertices, (unsigned long long)g.bp, (unsigned long long)g.xf,
             (unsigned long long)g.cp, (unsigned long long)g.dl);
        logf("gx", "%s", gfx::stats().c_str());
        extern u64 g_viLateMaxTb, g_viLateSumTb;
        logf("gx", "retrace lateness: avg %.2f ms, max %.2f ms",
             double(g_viLateSumTb) * 1000.0 / 60.0 / double(kTbClock),
             double(g_viLateMaxTb) * 1000.0 / double(kTbClock));
        g_viLateMaxTb = g_viLateSumTb = 0;
        extern u64 g_safepoints, g_timerFlags, g_idleWaits;
        logf("gx", "safepoints %llu, timer flags %llu, idle waits %llu", (unsigned long long)g_safepoints,
             (unsigned long long)g_timerFlags, (unsigned long long)g_idleWaits);
        g_safepoints = g_timerFlags = g_idleWaits = 0;
        logf("gx", "dsp: %s", axDspActive() ? axDspStats().c_str() : musyxDspStats().c_str());
#if defined(_WIN32)
        static const bool memLog = envFlag("MGSTT_MEM_LOG");
        if (memLog) {  // large committed regions of this process
            MEMORY_BASIC_INFORMATION mbi;
            u64 privTotal = 0;
            for (u8* p = nullptr; VirtualQuery(p, &mbi, sizeof mbi) == sizeof mbi;
                 p = static_cast<u8*>(mbi.BaseAddress) + mbi.RegionSize) {
                if (mbi.State != MEM_COMMIT) continue;
                if (mbi.Type == MEM_PRIVATE) privTotal += mbi.RegionSize;
                if (mbi.RegionSize >= (64u << 20))
                    logf("mem", "  %p %6llu MiB %s %s prot %lX", mbi.BaseAddress,
                         (unsigned long long)(mbi.RegionSize >> 20),
                         mbi.Type == MEM_PRIVATE  ? "private"
                         : mbi.Type == MEM_MAPPED ? "mapped"
                                                  : "image",
                         mbi.AllocationBase == mbi.BaseAddress ? "(alloc base)" : "", mbi.Protect);
            }
            logf("mem", "committed private total %llu MiB", (unsigned long long)(privTotal >> 20));
        }
#endif
    }
}

// --- boot -------------------------------------------------------------------------------
// The session log: which disc this is, and whether the recompiled code was made from it - the
// build records FNV-1a 64 hashes of main.dol and of each module it linked (gen/table.cpp).
u64 fnv1a64(const u8* p, size_t n) {
    u64 h = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}

}  // namespace rt
