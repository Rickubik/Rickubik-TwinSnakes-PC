// MGSTT: boots the recompiled game.
//
//   MGSTT.exe [--disc <GGSEA4.iso>] [--trace] [--import-dolphin[=saves,textures,codes]]
//
// Environment: MGSTT_IO_LOG=1 (every hardware register access), MGSTT_DVD_LOG=1, MGSTT_DSP_LOG=1,
// MGSTT_ARAM_LOG=1, MGSTT_TRACE=1 (record guest function entries; ring dumped on fatal errors).
#include "game_id.h"
#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>  // (CommandLineToArgvW, the region relaunch)
#include <io.h>
#include <dbghelp.h>
#pragma comment(lib, "shell32.lib")
#else
#include <dlfcn.h>
#if defined(__ANDROID__)
#include <unwind.h>

#include "../android/app.h"
#else
#include <execinfo.h>
#endif
#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <unistd.h>
#endif

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_messagebox.h>

#include <algorithm>
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <iterator>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <exception>
#include <filesystem>
#include <mutex>
#include <thread>
#include <string>
#include <string_view>
#include <vector>

#include "gfx/gx_bridge.h"
#include "hw/gx_fifo.h"
#include "mods.h"
#include "achievements.h"
#include "content/content.h"
#include "cpu_speed.h"
#include "discord_presence.h"
#include "runtime.h"
#include "update.h"
#include "settings.h"
#include "../common/disc_image.h"
#include "hw/ax_dsp.h"
#include "log_writer.h"
#include "os.h"
#include "sysinfo.h"
#include "hw/musyx_dsp.h"
#include "savestate.h"
#include "table.h"
#include "code_patch.h"
#include "file_mods.h"


namespace rt {

// --- logging ----------------------------------------------------------------------------
static std::mutex s_logMu;
static u64 s_t0Tb = 0;

void logf(const char* tag, const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    std::lock_guard lk(s_logMu);
    const double t = double(tbNow() - s_t0Tb) / double(kTbClock);
    fprintf(stderr, "[%9.3f %-6s] %s\n", t, tag, buf);
    fflush(stderr);
}

void fatal(const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n[%9.3f] FATAL: %s\n", double(tbNow() - s_t0Tb) / double(kTbClock), buf);
    fprintf(stderr, "%s", guestBacktrace().c_str());
    if (g_trace) {
        fprintf(stderr, "recent guest functions (oldest first):\n");
        printTraceRing(stderr, 40);
    }
    fflush(stderr);
    quit(1);
}

// Ends the process at once. ExitProcess runs DLL teardown (Dawn/D3D12, SDL) while other host
// threads may hold locks, which can leave a dead, unclosable window behind.
void quit(int code) {
    fflush(stdout);
    rt::cpuspeed::restore(false);  // (SteamOS: the CPU governor found at start)
    if (code == 0) rt::gfx::msaaCheckCleanExit();  // (no freeze at the game's first pictures)
    if (logw::active()) logw::finish(code);  // the last line ("exit <code> after h:mm:ss"), all of it in the file
    fflush(stderr);
#if defined(_WIN32)
    TerminateProcess(GetCurrentProcess(), UINT(code));
    __assume(false);  // (terminating this process does not return)
#else
#if defined(__ANDROID__)
    if (code == 0) android::leave();
#endif
    _exit(code);
#endif
}


#if !defined(_WIN32)
static std::vector<std::string> s_commandLine;
static std::filesystem::path selfPath() {
    std::error_code ec;
    return std::filesystem::read_symlink("/proc/self/exe", ec);
}
#endif

static std::string s_restartProgram;  // an update put a new program in place: restart into it
void setRestartProgram(const std::string& path) { s_restartProgram = path; }


void quitToDesktop() {
    state::finishWrites();  // a save state still being written
    cardFlushNow();         // (written once a retrace: the last one's writes may be pending)
    quit(0);
}

// After a save import: the game read its save at boot, so a new instance (same program, same
// arguments, same working folder) takes over and this one quits.
void restartGame(bool toLauncher, bool toTitle) {
    // the new instance: straight into the game (a reset, a save import) or to the launcher
    os::setEnv("MGSTT_LAUNCHER", toLauncher ? "1" : "0");
    // (the pause menu's "back to the main menu" went through the loading bar again) toTitle: the
    // new instance goes past the loading scene, the logos and the intro to the title screen (hle_game.cpp bootSkipTick)
    os::setEnv("MGSTT_BOOT_TO_TITLE", toTitle ? "1" : "0");
#if defined(__ANDROID__)
    logf("main", "restarting");
    android::restart(toTitle, toLauncher);
    logf("main", "restart failed");
#elif !defined(_WIN32)
    const std::string program = s_restartProgram.empty() ? selfPath().string() : s_restartProgram;
    std::vector<char*> args;
    for (std::string& a : s_commandLine) args.push_back(a.data());
    args.push_back(nullptr);
    logf("main", "restarting");
    if (logw::active()) logw::finish(0);
    logw::handOver();
    cpuspeed::restore(true);  // (SteamOS: the new instance asks again)
    execv(program.c_str(), args.data());  // (the same process goes on as the new instance)
    logf("main", "restart failed (%s)", strerror(errno));
#else
    wchar_t exe[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return;
    if (!s_restartProgram.empty())  // (an update: the new MGSTT.exe; this one is now MGSTT.exe.old)
        MultiByteToWideChar(CP_UTF8, 0, s_restartProgram.c_str(), -1, exe, MAX_PATH);
    std::wstring cmd = GetCommandLineW();
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        logf("main", "restart failed (error %lu)", GetLastError());
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    logf("main", "restarting");
    quit(0);
#endif
}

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
static int backtrace(void** frames, int room) {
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

static void onHostCrash(int sig, siginfo_t* info, void*) {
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

static LONG WINAPI onHostCrash(EXCEPTION_POINTERS* ep) {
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
static void onAbort(int) {
    fprintf(stderr, "\n[%9.3f] FATAL: abort() called\n", double(tbNow() - s_t0Tb) / double(kTbClock));
    printHostStack(stderr, 1);
    fprintf(stderr, "%s", guestBacktrace().c_str());
    if (g_trace) {
        fprintf(stderr, "recent guest functions (oldest first):\n");
        printTraceRing(stderr, 40);
    }
    quit(4);
}

// envFlag is read on hot paths (a diagnostic asked it on every texture load,
// MGSTT_HUD_ATLAS_TRACE): getenv walks the whole environment, and a test's long one (many MGSTT_ keys) made the
// heliport 26 fps instead of 59 (profiled: strchr/strnicmp). Each thread keeps the answers by
// the name's address (literals); the names the program rewrites while it runs are still read each time.
// MGSTT_ENV_CACHE=0: every call reads the environment again.
// The keys a player's install uses: the launcher passes the data folders, the window and the save
// menu's switches; the game sets the restart ones for itself. Everything else under MGSTT_ is a test or
// diagnostic key and is read only with MGSTT_DEV=1, so nothing left in a player's environment changes
// the game. (DEVELOPMENT.md lists them.)
constexpr const char* kPlayerKeys[] = {
    "MGSTT_MODS_DIR",
    "MGSTT_TEXMODS_DIR",
    "MGSTT_TEXTURES_DIR",
    "MGSTT_CASE3D_DIR",
    "MGSTT_WINDOW",
    "MGSTT_LAUNCHER",
    "MGSTT_BOOT_TO_TITLE",
    "MGSTT_RELAUNCHED",
    "MGSTT_UPDATED_FROM",
    "MGSTT_SAVE_MENU",
    "MGSTT_SAVE_MENU_GLASS",
    "MGSTT_SAVE_MENU_GLASS_ALPHA",
    "MGSTT_SAVE_MENU_SECOND_COVER",
    "MGSTT_SAVE_MENU_PANEL",
    "MGSTT_SAVE_MENU_SCENE",
    "MGSTT_SAVE_MENU_MODEL",
    "MGSTT_SAVE_MENU_CONTINUOUS",
    "MGSTT_SAVE_MENU_COLOR",
    "MGSTT_SAVE_MENU_PACKET_SPLIT",
    "MGSTT_SAVE_MENU_ROW_REVEAL",
    "MGSTT_SAVE_MENU_ENTRY_SLIDE",
};

const char* envGet(const char* name) {
    static const bool dev = [] {
        const char* v = getenv("MGSTT_DEV");
        return v && *v && strcmp(v, "0") != 0;
    }();
    if (!dev && !strncmp(name, "MGSTT_", 6)) {
        bool player = false;
        for (const char* k : kPlayerKeys) player = player || !strcmp(name, k);
        if (!player) return nullptr;
    }
    return getenv(name);
}

bool isTestCard(const std::string& path) {
    const char* card = envGet("MGSTT_TEST_CARD");
    return card && *card && !path.empty() && path == card;
}

static bool envFlagRead(const char* name) {
    const char* v = envGet(name);
    return v && *v && strcmp(v, "0") != 0;
}

bool envFlag(const char* name) {
    static const bool cacheOn = [] {
        const char* v = envGet("MGSTT_ENV_CACHE");
        return !v || atoi(v) != 0;
    }();
    if (!cacheOn) return envFlagRead(name);

    // Stable call-site addresses, bounded probing, and the original 512-entry limit.
    struct Entry {
        const char* name = nullptr;
        signed char value = 0;  // -1 means a live setting
    };
    struct Cache {
        Entry slots[1024]{};
        unsigned count = 0;
    };
    thread_local Cache cache;
    auto key = reinterpret_cast<std::uintptr_t>(name);
    key ^= key >> 10;
    key ^= key >> 20;
    unsigned slot = static_cast<unsigned>(key) & 1023u;
    while (const auto* stored = cache.slots[slot].name) {
        const auto& entry = cache.slots[slot];
        if (stored == name) return entry.value < 0 ? envFlagRead(name) : entry.value != 0;
        slot = (slot + 1u) & 1023u;
    }

    const bool value = envFlagRead(name);
    if (cache.count == 512) return value;
    static constexpr const char* live[] = {"MGSTT_LAUNCHER", "MGSTT_BOOT_TO_TITLE", "MGSTT_RELAUNCHED",
                                           "MGSTT_RESTART_TEST", "MGSTT_CPU_GOVERNOR_RESTORE"};
    const bool refresh =
        std::any_of(std::begin(live), std::end(live), [name](const char* flag) { return strcmp(name, flag) == 0; });
    cache.slots[slot] = {name, static_cast<signed char>(refresh ? -1 : value ? 1 : 0)};
    ++cache.count;
    return value;
}

const char* symName(u32 addr) {
    // The recompiler emits symbols from an ordered map, followed by a null sentinel.
    static const auto* end = [] {
        const auto* p = g_symNames;
        while (p->name) ++p;
        return p;
    }();
    const auto* hit =
        std::lower_bound(g_symNames, end, addr, [](const SymName& symbol, u32 value) { return symbol.addr < value; });
    return hit != end && hit->addr == addr ? hit->name : nullptr;
}

std::string describeAddr(u32 addr) {
    char buf[96];
    if (const char* n = symName(addr)) snprintf(buf, sizeof buf, "%08X (%s)", addr, n);
    else snprintf(buf, sizeof buf, "%08X", addr);
    return buf;
}

// --- disc -----------------------------------------------------------------------------

// The disc: an ISO/GCM, RVZ/WIA or GCZ image (src/common/disc_image.cpp).
static std::unique_ptr<disc::Image> s_image;
static std::mutex s_imageMutex;  // (the drive reads on the game thread; a swap may come from the menu's)

// The two discs: the game starts from disc 1 and asks for disc 2 near the middle of the story
// (and for disc 1 again when a disc-1 save is loaded from disc 2). Both images are found without
// the player: disc 2 is the image next to disc 1 named like it with 2 for 1, else any Twin Snakes
// disc 2 image in that folder; the setting disc2_path wins when it names one.
static std::string s_discPaths[2];  // "" until known
static int s_discNow = 0;  // the disc in the drive (0 = disc 1)

bool discOpen(const std::string& path) {
    std::string err;
    auto img = disc::open(path, err);
    if (!img) {
        logf("disc", "%s", err.c_str());
        return false;
    }
    logf("disc", "%s image %s (%llu MiB)", img->kind(), path.c_str(), (unsigned long long)(img->size() >> 20));
    const bool ok = img->size() > 0x440;
    std::lock_guard lk(s_imageMutex);
    s_image = std::move(img);
    return ok;
}

bool discRead(u64 off, void* dst, u32 len) {
    std::lock_guard lk(s_imageMutex);
    return s_image && filemods::read(*s_image, s_discNow, off, dst, len);  // (the disc with the file mods' files)
}

// The disc number (0 = disc 1) of a Twin Snakes image (USA, revision 0), or -1 for anything else.
static int imageDiscNumber(const std::string& path) {
    std::string err;
    const auto img = disc::open(path, err);
    u8 hdr[8] = {};
    if (!img || !img->read(0, hdr, sizeof hdr) || memcmp(hdr, MGSTT_GAME_ID, 6) != 0 || hdr[7] != 0 || hdr[6] > 1)
        return -1;
    if (memcmp(hdr, "GGSJA4", 6) == 0) {
        std::string dol;
        if (!disc::readDol(*img, dol, err)) return -1;
        u64 fingerprint = 0xCBF29CE484222325ull;
        for (const char ch : dol) fingerprint = (fingerprint ^ u8(ch)) * 0x100000001B3ull;
        const bool korean = fingerprint == 0x27F71E462A5E1335ull;
#if defined(MGSTT_REGION_KOREAN)
        if (!korean) return -1;
#else
        if (korean) return -1;
#endif
    }
    return hdr[6];
}

// One directory scanner for both automatic disc selection and partner discovery.
static bool discImageExtension(const std::filesystem::path& path) {
    auto ext = path.extension().string();
    for (auto& c : ext) c = char(tolower(static_cast<unsigned char>(c)));
    return ext == ".iso" || ext == ".gcm" || ext == ".rvz" || ext == ".wia" || ext == ".gcz";
}

template <class Probe>
static std::string scanDiscDirectory(const std::filesystem::path& directory, Probe&& probe) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::directory_iterator it(directory, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        const auto& path = it->path();
        if (!discImageExtension(path)) continue;
        if (auto match = probe(path); !match.empty()) return match;
    }
    return {};
}

template <class Probe>
static std::string scanDiscDirectories(const std::vector<std::filesystem::path>& directories, Probe&& probe) {
    // Identical paths need not be enumerated twice. Do not canonicalise symlinks.
    std::vector<std::filesystem::path> visited;
    visited.reserve(directories.size());
    for (const auto& directory : directories) {
        if (std::find(visited.begin(), visited.end(), directory) != visited.end()) continue;
        visited.push_back(directory);
        if (auto match = scanDiscDirectory(directory, probe); !match.empty()) return match;
    }
    return {};
}

// The other disc of the set: the same name with the disc's digit changed ("(Disc 1)" -> "(Disc 2)",
// "disc1" -> "disc2", ...), else any image in the same folder that is that disc.
std::string discFindPartner(const std::string& path, int want) {
    namespace fs = std::filesystem;
    if (path.empty() || path.rfind("fd:", 0) == 0) return {};  // (other platform: a picked document, no folder)
    const fs::path p = fs::path(std::u8string(path.begin(), path.end()));
    const std::u8string u8name = p.filename().u8string();
    const std::string name(u8name.begin(), u8name.end());
    std::string lower = name;
    for (char& c : lower) c = char(tolower(static_cast<unsigned char>(c)));
    const auto tryPath = [&](const fs::path& cand) -> std::string {
        std::error_code ec;
        if (!fs::is_regular_file(cand, ec)) return {};
        const std::u8string u = cand.u8string();
        const std::string s(u.begin(), u.end());
        return imageDiscNumber(s) == want ? s : std::string();
    };
    for (size_t at = lower.find("disc"); at != std::string::npos; at = lower.find("disc", at + 4)) {
        size_t d = at + 4;
        while (d < name.size() && (name[d] == ' ' || name[d] == '_' || name[d] == '-' || name[d] == '.')) d++;
        if (d >= name.size() || !isdigit(static_cast<unsigned char>(name[d]))) continue;
        std::string other = name;
        other[d] = char('1' + want);
        if (other == name) continue;
        if (std::string s = tryPath(p.parent_path() / fs::path(std::u8string(other.begin(), other.end()))); !s.empty())
            return s;
    }
    return scanDiscDirectory(p.parent_path(), tryPath);
}

int discNumber() { return s_discNow; }
std::string discPath(int number) { return number == 0 || number == 1 ? s_discPaths[number] : std::string(); }

// Disc 2 as the player chose it (the launcher's disc page; setting disc2_path): "" if it is disc 2
std::string discSecondProblem(const std::string& path) {
    if (path.empty()) return "No disc image chosen.";
    const int n = imageDiscNumber(path);
    if (n == 1) return {};
    if (n == 0) return "This is disc 1. Choose disc 2 here.";
    const std::string problem = discProblem(path);
    return problem.empty() ? "Disc 2 is invalid or belongs to a different edition. Choose the matching disc 2 image."
                           : problem;
}
bool discSetSecond(const std::string& path) {
    if (!discSecondProblem(path).empty()) return false;
    s_discPaths[1] = path;
    logf("disc", "disc 2: %s (chosen)", path.c_str());
    return true;
}

static void loadFst();
static bool logDiscIdentity(const u8* hdr);

// Put disc number (0 = disc 1) in the drive: false if that image is not known or cannot be opened.
bool discInsert(int number) {
    if (number < 0 || number > 1 || s_discPaths[number].empty()) return false;
    if (number == s_discNow) return true;
    if (!discOpen(s_discPaths[number])) return false;
    s_discNow = number;
    loadFst();  // (the debug listing of files: the other disc's)
    u8 hdr[0x60] = {};
    if (discRead(0, hdr, sizeof hdr)) logDiscIdentity(hdr);
    return true;
}

}  // namespace rt
static std::string findDisc(int number = 0);  // (below, outside the namespace)
namespace rt {

// --disc2 <path>: disc 2 for this start (the launcher's Disc 2), before the one chosen before.
static std::string s_disc2Given;

// Disc 2 for this disc 1: the one given with --disc2, else the one the player chose (setting
// disc2_path, any folder), else the image next to disc 1, else one in the usual folders (findDisc).
// *note: why the one given or chosen before is not used.
std::string discFindSecondFor(const std::string& first, std::string* note) {
    if (!s_disc2Given.empty()) {
        const std::string problem = discSecondProblem(s_disc2Given);
        if (problem.empty()) return s_disc2Given;
        if (note) *note = "The disc 2 given with --disc2 (" + s_disc2Given + ") cannot be used: " + problem;
    }
    const std::string& chosen = settings::get().disc2Path;
    if (!chosen.empty()) {
        const std::string problem = discSecondProblem(chosen);
        if (problem.empty()) return chosen;
        if (note && note->empty()) *note = "The disc 2 chosen before (" + chosen + ") cannot be used now: " + problem;
    }
    if (std::string s = discFindPartner(first, 1); !s.empty()) return s;
    return ::findDisc(1);
}

// The discs as given on the command line (MGSTT Launcher passes Disc 1 and Disc 2 as the player
// picked them): an image is taken as the disc it is, so swapped picks, or disc 2 alone, still work.
static void sortGivenDiscs(std::string& d1, std::string& d2) {
    const int n1 = d1.empty() ? -2 : imageDiscNumber(d1), n2 = d2.empty() ? -2 : imageDiscNumber(d2);
    if ((n1 == 1 && (n2 == 0 || n2 == -2)) || (n2 == 0 && n1 == -2)) {
        std::swap(d1, d2);
        logf("disc", "the image given as disc %d is disc %d: taken as that disc", n1 == 1 ? 1 : 2, n1 == 1 ? 2 : 1);
    }
}

// At boot: disc 2 (discFindSecondFor), logged.
static void discFindSecond() {
    std::string note;
    s_discPaths[1] = discFindSecondFor(s_discPaths[0], &note);
    if (!note.empty()) logf("disc", "%s", note.c_str());
    if (!s_discPaths[1].empty()) logf("disc", "disc 2: %s", s_discPaths[1].c_str());
    else
        logf(
            "disc",
            "disc 2 not found: the game asks for it near the middle of the story (choose it on the launcher's disc page; any folder)");
}

// --- one package for every region ------------------------------
// Each region is its own program (the recompiled code is that disc's): MGSTT_<config>.exe next to
// this one (GGSEA4 USA, GGSPA4 Europe, GGSJA4 Japan, GGSJA4-KO the Korean patch). A disc of another
// region starts that program with the same command line and the disc; this one waits and ends with it.
// The Korean patch keeps the Japanese game ID: its main.dol tells it apart.
#if defined(MGSTT_REGION_KOREAN)
static const char* const kConfigName = "GGSJA4-KO";
#else
static const char* const kConfigName = MGSTT_GAME_ID;
#endif

// The config a Twin Snakes image (revision 0) was made for, "" for anything else
static std::string discConfigName(disc::Image& image, const u8* hdr) {
    if (hdr[7] != 0) return {};
    const std::string id(reinterpret_cast<const char*>(hdr), 6);
    if (id == "GGSEA4" || id == "GGSPA4") return id;
    if (id != "GGSJA4") return {};
    std::string dol, err;
    if (disc::readDol(image, dol, err)) {
        u64 h = 0xCBF29CE484222325ull;
        for (const char ch : dol) h = (h ^ u8(ch)) * 0x100000001B3ull;
        // The Korean patch (v1.11 and v1.12: the same one) is identified by its main.dol.
        if (h == 0x27F71E462A5E1335ull) return "GGSJA4-KO";
    }
    return id;
}

static std::string discConfigName(const std::string& path) {
    std::string err;
    auto image = disc::open(path, err);
    u8 hdr[8]{};
    return image && image->read(0, hdr, sizeof hdr) ? discConfigName(*image, hdr) : std::string{};
}

// MGSTT_<config>(.exe) next to this program, empty if it is not there
static std::filesystem::path regionProgram(const std::string& config) {
    namespace fs = std::filesystem;
#if defined(__ANDROID__)
    (void)config;  // (the start screen loads the edition the disc needs)
    return {};
#elif !defined(_WIN32)
    std::error_code found;
    for (const char* kind : {"", "_base"})  // (the second: any x86-64 processor's, host_linux.cpp)
        if (const fs::path other = selfPath().parent_path() / ("mgstt_" + config + kind);
            fs::is_regular_file(other, found))
            return other;
    return {};
#else
    wchar_t self[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, self, MAX_PATH)) return {};
    const fs::path p = fs::path(self).parent_path() / fs::path("MGSTT_" + config + ".exe");
    std::error_code ec;
#if defined(MGSTT_UNIFIED_MODULE) && defined(_WIN32)
    // this code is a region module (mgstt_<config>.dll) inside MGSTT.exe: another region's
    // disc starts MGSTT.exe again with that disc, and it loads that region's module (when it is next to it)
    for (const char* kind : {".dll", "_base.dll"})  // (the second: any x86-64 processor's, host.cpp)
        if (fs::is_regular_file(fs::path(self).parent_path() / fs::path("mgstt_" + config + kind), ec))
            return fs::path(self);
    return fs::path();
#endif
    return fs::is_regular_file(p, ec) ? p : fs::path();
#endif
}

static int relaunchDepth() {
    const char* e = rt::envGet("MGSTT_RELAUNCHED");
    return e ? atoi(e) : 0;
}

// The program for this disc when the disc is another region's (*config: that region, even when its
// program is missing); empty when it is this program's region or not Twin Snakes
static std::filesystem::path otherRegionProgram(const std::string& disc, std::string* config = nullptr,
                                                disc::Image* image = nullptr, const u8* hdr = nullptr) {
    if (disc.empty() || disc.rfind("fd:", 0) == 0 || relaunchDepth() >= 2) return {};
    const std::string c = image && hdr ? discConfigName(*image, hdr) : discConfigName(disc);
    if (c.empty() || c == kConfigName) return {};
    if (config) *config = c;
    return regionProgram(c);
}

// A disc of another region: its program runs the game (this process waits for it and ends with its
// exit code). play: straight into the game (this program's launcher already chose the disc).
static void relaunchForRegion(const std::string& disc, bool play) {
    std::string config;
    const std::filesystem::path prog = otherRegionProgram(disc, &config);
    if (prog.empty()) {
        if (!config.empty())
            logf("disc", "%s is Twin Snakes %s, but MGSTT_%s is not next to this program: it runs here", disc.c_str(),
                 config.c_str(), config.c_str());
        return;
    }
    const std::u8string u8prog = prog.u8string();
    logf("disc", "%s is Twin Snakes %s: starting %s", disc.c_str(), config.c_str(),
         std::string(u8prog.begin(), u8prog.end()).c_str());
    const std::string depth = std::to_string(relaunchDepth() + 1);
    os::setEnv("MGSTT_RELAUNCHED", depth.c_str());  // (the CRT's and the process's environment: the new program's)
#if defined(__ANDROID__)
    (void)play;
#elif !defined(_WIN32)
    std::vector<std::string> line = s_commandLine;
    line[0] = prog.string();
    line.insert(line.end(), {"--disc", disc});
    if (play) line.push_back("--play");
    std::vector<char*> args;
    for (std::string& a : line) args.push_back(a.data());
    args.push_back(nullptr);
    rt::logw::handOver();
    cpuspeed::restore(true);
    execv(prog.c_str(), args.data());  // (this process goes on as that edition's program)
    logf("disc", "starting it failed (%s): it runs here", strerror(errno));
    os::setEnv("MGSTT_RELAUNCHED", "");
#else
    const auto quote = [](const std::wstring& s) {
        std::wstring q = L"\"";
        for (size_t i = 0; i < s.size(); i++) {
            size_t bs = 0;
            while (i < s.size() && s[i] == L'\\') i++, bs++;
            if (i == s.size()) {
                q.append(bs * 2, L'\\');
                break;
            }
            if (s[i] == L'"') q.append(bs * 2 + 1, L'\\');
            else q.append(bs, L'\\');
            q += s[i];
        }
        return q + L"\"";
    };
    std::wstring cmd = quote(prog.wstring());
    int n = 0;
    if (LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &n)) {
        for (int i = 1; i < n; i++) cmd += L" " + quote(wargv[i]);
        LocalFree(wargv);
    }
    const std::filesystem::path wdisc(std::u8string(disc.begin(), disc.end()));
    cmd += L" --disc " + quote(wdisc.wstring());
    if (play) cmd += L" --play";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    const HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE),
                 errh = GetStdHandle(STD_ERROR_HANDLE);
    const bool stdio = (out && out != INVALID_HANDLE_VALUE) || (errh && errh != INVALID_HANDLE_VALUE);
    if (stdio) {  // (a log file or pipe this program was given: the new program writes to it)
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = in;
        si.hStdOutput = out;
        si.hStdError = errh;
    }
    // The new program in a job that ends with this process: closed from outside (a launcher, the Task
    // Manager, a test's time limit), this one takes it along instead of leaving the game running.
    // Its own restarts (a reset, back to the launcher) start inside the job: this process waits for
    // the job to be empty, not only for the first program.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(prog.c_str(), cmd.data(), nullptr, nullptr, stdio ? TRUE : FALSE, CREATE_SUSPENDED, nullptr,
                        nullptr, &si, &pi)) {
        logf("disc", "starting it failed (error %lu): it runs here", GetLastError());
        _putenv_s("MGSTT_RELAUNCHED", "");
        if (job) CloseHandle(job);
        return;
    }
    if (job && !AssignProcessToJobObject(job, pi.hProcess)) {  // (already in a job that forbids it: no job)
        CloseHandle(job);
        job = nullptr;
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    int count = 0;  // (this program's window, if its launcher was up: away)
    if (SDL_Window** ws = SDL_GetWindows(&count)) {
        for (int i = 0; i < count; i++) SDL_HideWindow(ws[i]);
        SDL_free(ws);
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    for (;;) {  // (a restart of it still running: wait for that one too)
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION ai{};
        if (!job || !QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &ai, sizeof ai, nullptr) ||
            ai.ActiveProcesses == 0)
            break;
        Sleep(250);
        code = 0;
    }
    quit(int(code));
#endif
}

std::string discProblem(const std::string& path, std::string* what, int* number) {
    if (number) *number = -1;
    if (path.empty()) return "No disc image chosen.";
    std::string err;
    const auto img = disc::open(path, err);
    if (!img) return "Cannot read it as a disc image (.iso, .gcm, .rvz, .wia or .gcz): " + err;
    u8 hdr[0x60] = {};
    if (!img->read(0, hdr, sizeof hdr)) return "Cannot read it: the file is too short or damaged.";
    // (the GameCube disc magic word at 0x1C)
    if (hdr[0x1C] != 0xC2 || hdr[0x1D] != 0x33 || hdr[0x1E] != 0x9F || hdr[0x1F] != 0x3D)
        return "This is not a GameCube disc image.";
    const std::string id(reinterpret_cast<const char*>(hdr), 6);
    std::string name(reinterpret_cast<const char*>(hdr + 0x20),
                     strnlen(reinterpret_cast<const char*>(hdr + 0x20), 0x40));
    while (!name.empty() && (name.back() == ' ' || u8(name.back()) < 0x20)) name.pop_back();
    for (char& ch : name)
        if (u8(ch) < 0x20 || u8(ch) > 0x7E) ch = '?';
    if (what) {
        char size[32];
        snprintf(size, sizeof size, "%.2f GiB", double(img->size()) / double(1ull << 30));
        *what = (name.empty() ? std::string("a disc") : name) + " (" + id +
                (hdr[7] ? ", revision " + std::to_string(hdr[7]) : "") + "), " + img->kind() + " image, " + size;
    }
    const auto checkBootDisc = [&]() -> std::string {
        if (hdr[7] != 0)
            return "This is revision " + std::to_string(hdr[7]) + " of the disc; MGSTT was made from revision 0.";
        if (number && hdr[6] <= 1) *number = hdr[6];
        if (hdr[6] != 0)
            return "This is disc " + std::to_string(hdr[6] + 1) + ". Choose disc 1: the game starts from it.";
        return {};
    };
    if (id == MGSTT_GAME_ID) return checkBootDisc();
    if (id.compare(0, 3, "GGS") == 0) {
        // another region's disc: fine when its program is next to this one (it runs the game)
        std::string config;
        if (!otherRegionProgram(path, &config, img.get(), hdr).empty()) return checkBootDisc();
        if (!config.empty())
            return "This is Twin Snakes for another region (" + config + "), and its program (MGSTT_" + config +
                   ") is not next to this one.";
        return "This is Twin Snakes for another region (" + id + "); this program runs the " +
               std::string(MGSTT_REGION_NAME) + " release (" + MGSTT_GAME_ID + ").";
    }
    return "This is " + (name.empty() ? std::string("another game") : name) + " (" + id + "), not Twin Snakes.";
}

static u32 be32(const u8* p) { return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | p[3]; }

struct DiscFile {
    std::string path;
    u32 off, size;
};
static std::vector<DiscFile> s_files;
static bool s_filesOrdered = false;

static bool orderDiscFiles(std::vector<DiscFile>& files) {
    files.erase(std::remove_if(files.begin(), files.end(), [](const DiscFile& f) { return f.size == 0; }), files.end());
    auto sorted = files;
    std::sort(sorted.begin(), sorted.end(), [](const DiscFile& a, const DiscFile& b) { return a.off < b.off; });
    for (size_t i = 1; i < sorted.size(); ++i) {
        const auto& prev = sorted[i - 1];
        if (u64(prev.off) + prev.size > sorted[i].off) return false;
    }
    files.swap(sorted);
    return true;
}

static const DiscFile* lookupDiscFile(const std::vector<DiscFile>& files, bool ordered, u64 off) {
    if (!ordered) {
        for (const auto& f : files)
            if (off >= f.off && off - f.off < f.size) return &f;
        return nullptr;
    }
    auto it = std::upper_bound(files.begin(), files.end(), off, [](u64 pos, const DiscFile& f) { return pos < f.off; });
    if (it == files.begin()) return nullptr;
    --it;
    return off - it->off < it->size ? &*it : nullptr;
}


// The debug file index is optional; reject malformed tables without affecting the drive.
static constexpr u32 kFstLimit = 32u << 20;

static bool parseFst(const std::vector<u8>& fst, std::vector<DiscFile>& files) {
    files.clear();
    constexpr u32 stride = 12;
    if (fst.size() < stride || fst[0] != 1) return false;
    const u32 count = be32(fst.data() + 8);
    if (!count || count > fst.size() / stride) return false;
    const size_t tableSize = size_t(count) * stride;
    const char* names = reinterpret_cast<const char*>(fst.data() + tableSize);
    const size_t namesSize = fst.size() - tableSize;
    struct Directory {
        u32 end;
        size_t prefix;
    };
    std::vector<Directory> dirs{{count, 0}};
    std::vector<DiscFile> index;
    index.reserve(std::min<size_t>(count, 65536));
    std::string path;
    size_t pathBudget = 64u << 20;
    for (u32 i = 1; i < count; ++i) {
        while (dirs.size() > 1 && i >= dirs.back().end) {
            path.resize(dirs.back().prefix);
            dirs.pop_back();
        }
        const u8* e = fst.data() + size_t(i) * stride;
        const u32 nameOff = be32(e) & 0xffffffu;
        if (nameOff >= namesSize || e[0] > 1) return false;
        const char* name = names + nameOff;
        const auto* end = static_cast<const char*>(memchr(name, 0, namesSize - nameOff));
        if (!end || end == name) return false;
        const size_t prefix = path.size(), length = size_t(end - name);
        if (prefix + length >= 4096) return false;
        path.append(name, length);
        const u32 off = be32(e + 4), size = be32(e + 8);
        if (e[0]) {
            if (size <= i || size > dirs.back().end) return false;
            path += '/';
            dirs.push_back({size, prefix});
        } else {
            if (path.size() > pathBudget) return false;
            pathBudget -= path.size();
            index.push_back({path, off, size});
            path.resize(prefix);
        }
    }
    files = std::move(index);
    return true;
}

static void loadFst() {
    s_files.clear();
    s_filesOrdered = false;
    u8 hdr[0x440];
    if (!discRead(0, hdr, sizeof hdr)) return;
    const u32 off = be32(hdr + 0x424), size = be32(hdr + 0x428);
    if (size < 12 || size > kFstLimit) {
        logf("disc", "debug file index skipped: invalid FST size %u", size);
        return;
    }
    std::vector<u8> fst(size);
    if (!discRead(off, fst.data(), size) || !parseFst(fst, s_files)) {
        logf("disc", "debug file index skipped: unreadable or malformed FST");
        return;
    }
    for (auto& f : s_files) f.size = filemods::fileLength(s_discNow, f.path, f.size);
    s_filesOrdered = orderDiscFiles(s_files);
}

bool discReadDolData(std::string& out, std::string& err) {
    if (!s_image) {
        err = "no disc";
        return false;
    }
    if (filemods::mainDol(out)) return true;  // (a mod's main.dol, as bootDisc loaded it)
    return disc::readDol(*s_image, out, err);
}
bool discReadFileData(const std::string& path, std::string& out, std::string& err) {
    if (!s_image) {
        err = "no disc";
        return false;
    }
    if (filemods::replacement(s_discNow, path, out)) return true;  // (the game loads a mod's file)
    return disc::readFile(*s_image, path, out, err);
}

std::string discFileAt(u64 off) {
    if (std::string f = filemods::voiceFileAt(s_discNow, off); !f.empty()) return f;  // (the PSX voices' places)
    const auto* file = lookupDiscFile(s_files, s_filesOrdered, off);
    if (!file) return {};
    char suffix[32];
    snprintf(suffix, sizeof suffix, "+0x%llX", (unsigned long long)(off - file->off));
    return file->path + suffix;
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
    u32 t = peekGuest32(0x800000DC);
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
static u64 fnv1a64(const u8* p, size_t n) {
    u64 h = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}
static bool logDiscIdentity(const u8* hdr) {
    const char region = char(hdr[3]);
    const char* rname = region == 'E'   ? "USA"
                        : region == 'P' ? "Europe"
                        : region == 'J' ? "Japan"
                        : region == 'K' ? "Korea"
                                        : "?";
    char title[0x41] = {};
    memcpy(title, hdr + 0x20, 0x40);
    logf("disc", "%.6s \"%s\", %s, disc %u, revision %u", reinterpret_cast<const char*>(hdr), title, rname, hdr[6] + 1u,
         hdr[7]);
    if (!s_image) return true;
    // (with file mods: the files the game loads, a mod's module included)
    std::string data, err, all = "main.dol", differ;
    if (!discReadDolData(data, err) || fnv1a64(reinterpret_cast<const u8*>(data.data()), data.size()) != g_dolHash)
        differ = "main.dol";
    for (const RelModule* m = g_relModules; m->path; m++) {
        all += std::string(", ") + m->path;
        if (!discReadFileData(m->path, data, err) ||
            fnv1a64(reinterpret_cast<const u8*>(data.data()), data.size()) != m->hash)
            differ += (differ.empty() ? "" : ", ") + std::string(m->path);
    }
    if (differ.empty()) logf("disc", "the recompiled code was made from this disc (%s match)", all.c_str());
    else
        logf("disc",
             "this disc's %s %s not the one%s this build was made from%s%s: the functions that differ run in the "
             "interpreter (a patched disc or a file mod?)",
             differ.c_str(), differ.find(',') == std::string::npos ? "is" : "are",
             differ.find(',') == std::string::npos ? "" : "s", err.empty() ? "" : ": ", err.c_str());
    return differ.empty();
}

// Load main.dol and set up low memory the way the IPL and apploader leave it.
// Validate the complete boot layout before copying into mapped guest memory.
static bool bootMemRange(u32 addr, u32 size) {
    if (!isMem1(addr)) return false;
    const u32 offset = addr & 0x1fffffffu;
    return size <= kMem1Mapped - offset;
}

struct BootSection {
    u32 off, addr, size;
};

static BootSection bootSection(const u8* header, int i) {
    return {be32(header + 4 * i), be32(header + 0x48 + 4 * i), be32(header + 0x90 + 4 * i)};
}

static bool validBootSection(BootSection section, u64 sourceSize) {
    return !section.size || (section.off >= 0x100 && bootMemRange(section.addr, section.size) &&
                             u64(section.off) + section.size <= sourceSize);
}

static bool bootFstLayout(u32 top, u32 size, u32 maximum, u32& fst, u32& bi2) {
    constexpr u32 base = 0x80000000u;
    if (top <= base || top - base > kMem1Mapped || size < 12 || size > maximum || maximum > top - base) return false;
    fst = (top - maximum) & ~0x1fu;
    if (fst < base + 0x2000 || !bootMemRange(fst, size)) return false;
    bi2 = (fst - 0x2000) & ~0x1fu;
    return bootMemRange(bi2, 0x2000);
}

static u32 bootDisc() {
    u8 hdr[0x440];
    if (!discRead(0, hdr, sizeof hdr)) fatal("cannot read the disc header");
    if (memcmp(hdr, MGSTT_GAME_ID, 6) != 0)
        fatal("this is not Metal Gear Solid: The Twin Snakes (%s, %s): game ID %.6s", MGSTT_REGION_NAME, MGSTT_GAME_ID,
              (const char*)hdr);
    if (hdr[7] != 0) fatal("unsupported disc revision %u (rev 0 is supported)", hdr[7]);
    // (MGSTT_BOOT_DISC2: a test of the disc change the other way round - booted from disc 2, the game
    // asks for disc 1 when a new game starts at the dock)
    if (hdr[6] != s_discNow) fatal("this is disc %u of The Twin Snakes: the game starts from disc 1", hdr[6] + 1u);
    filemods::gameStarted();
    codepatch::boot(logDiscIdentity(hdr));
    const u32 dolOff = be32(hdr + 0x420), fstOff = be32(hdr + 0x424), fstSize = be32(hdr + 0x428),
              fstMax = be32(hdr + 0x42C);

    u8 dh[0x100]{};
    // a mod's main.dol (the camera mod's) instead of the disc's
    std::string modDol, modName;
    const bool useMod = filemods::mainDol(modDol, &modName);
    if (useMod) {
        if (modDol.size() < sizeof dh) fatal("the mod's main.dol header is cut short");
        logf("mods", "main.dol from the mod %s (%zu bytes)", modName.c_str(), modDol.size());
        memcpy(dh, modDol.data(), sizeof dh);
        filemods::setBootDol(modName, modDol);
    } else if (!discRead(dolOff, dh, sizeof dh)) {
        fatal("cannot read DOL header");
    }

    // FST at the top of MEM1, as the apploader puts it
    // (VR Missions) the VR Missions need more than 24 MiB (on the GameCube line, Dolphin's 48): with the mod on the
    // game is told 32 MiB, which the port maps anyway (runtime.h kMem1Mapped). MGSTT_VR_MEM32=0: 24 MiB.
    // With a playable character too, 27.5: the last 4.5 are theirs (cpu.cpp residentRoom).
    const u32 memTop = !filemods::vrMissionsMem32() ? 0x81800000u : filemods::characterOn() ? 0x81B80000u : 0x82000000u;
    if (memTop != 0x81800000u) logf("vr", "VR Missions: the game told %.1f MiB of memory", (memTop - 0x80000000u) / 1048576.);
    u32 fstAddr = 0, bi2Addr = 0;
    if (!bootFstLayout(memTop, fstSize, fstMax, fstAddr, bi2Addr)) fatal("invalid FST memory layout");

    const u64 sourceSize = useMod ? u64(modDol.size()) : ~u64(0);
    BootSection sections[18];
    for (int i = 0; i < 18; ++i) {
        sections[i] = bootSection(dh, i);
        if (!validBootSection(sections[i], sourceSize)) fatal("invalid DOL section %d", i);
    }
    const u32 entry = be32(dh + 0xE0);
    if (!bootMemRange(entry, 4) || (entry & 3u)) fatal("invalid DOL entry point");

    // BSS is cleared by __init_data, after the initialised data has been loaded.
    for (int i = 0; i < 18; ++i) {
        const auto [off, addr, size] = sections[i];
        if (!size) continue;
        if (useMod) memcpy(hp(addr), modDol.data() + off, size);
        else if (!discRead(u64(dolOff) + off, hp(addr), size)) fatal("cannot read DOL section %d", i);
    }
    if (!discRead(fstOff, hp(fstAddr), fstSize)) fatal("cannot read the FST");
    if (!discRead(0x440, hp(bi2Addr), 0x2000)) fatal("cannot read BI2");

    memcpy(hp(0x80000000), hdr, 0x20);  // disc ID
    wr32(0x80000020, 0x0D15EA5E);  // boot magic
    wr32(0x80000024, 1);
    wr32(0x80000028, memTop - 0x80000000u);  // physical memory size
    wr32(0x8000002C, 3);  // console type: retail
    wr32(0x80000030, 0);  // arena low: from the linker symbol
    wr32(0x80000034, bi2Addr);  // arena high: below bi2/FST
    wr32(0x80000038, fstAddr);
    wr32(0x8000003C, fstMax);
    wr32(0x800000CC, 0);  // video mode: NTSC
    wr32(0x800000D0, 0x01000000);  // ARAM size
    wr32(0x800000EC, memTop);  // debug monitor top (none)
    wr32(0x800000F0, memTop - 0x80000000u);  // simulated memory size
    wr32(0x800000F4, bi2Addr);
    wr32(0x800000F8, u32(kBusClock));
    wr32(0x800000FC, u32(kCpuClock));
    logf("boot", "DOL entry %08X, FST at %08X, arena high %08X", entry, fstAddr, bi2Addr);
    return entry;
}

}  // namespace rt

// Every play session writes a log of its own: user\logs\MGSTT_<date>_<time>.log next to
// the program (an install without a user folder: the user data folder's logs), the newest 10
// kept, so a later start never overwrites the one with the problem. It is written whether the
// game was started from Steam, a desktop shortcut, a terminal or MGSTT Launcher: whatever stderr
// there was gets the same lines (log_writer.cpp, which also stamps, cleans and caps them).
// Automated test runs (MGSTT_BACKGROUND / MGSTT_HEADLESS / MGSTT_INPUT) log only to their captured
// stderr, unless MGSTT_LOG_DIR names a folder: they run from the build folder the player may also
// play from, and must not rotate the player's logs away.
static std::string s_sessionLog;

static bool automatedRun() {
    return rt::envGet("MGSTT_BACKGROUND") || rt::envGet("MGSTT_HEADLESS") || rt::envGet("MGSTT_INPUT");
}

static void setupLogOutput(int argc, char** argv) {
    namespace fs = std::filesystem;
#if defined(_WIN32)
    bool console = false;
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--console")) console = true;
    if (console && (AttachConsole(ATTACH_PARENT_PROCESS) || AllocConsole())) {
        // (the console takes the plain lines, the session log the stamped ones)
        freopen("CONOUT$", "w", stderr);
        SetStdHandle(STD_ERROR_HANDLE, HANDLE(_get_osfhandle(_fileno(stderr))));
    }
#else
    (void)argc, (void)argv;
#endif
    std::error_code ec;
    if (rt::envGet("MGSTT_LOG_STDERR")) return;
    std::string dir;
    if (const char* d = rt::envGet("MGSTT_LOG_DIR"); d && *d) {
        dir = d;
        fs::create_directory(dir, ec);
    } else if (automatedRun()) {
        return;
    } else if (const std::string u = rt::mods::userDir(); !u.empty()) {  // (the portable folder or %APPDATA%\MGSTT)
        dir = u + "logs";
        fs::create_directory(dir, ec);
        if (!fs::is_directory(dir, ec)) dir.clear();
    }
    if (dir.empty()) {
        s_sessionLog = "MGSTT.log";
    } else {
        // keep the newest 9 old ones, 10 with this one (names sort by time)
        std::vector<fs::path> old;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string file = it->path().filename().string();
            if (file.starts_with("MGSTT_") && file.ends_with(".log")) old.push_back(it->path());
        }
        std::sort(old.begin(), old.end());
        for (size_t i = 0; i + 9 < old.size(); i++) fs::remove(old[i], ec);
        const tm now = rt::os::localTime(time(nullptr));
        char name[64];
        strftime(name, sizeof name, "MGSTT_%Y-%m-%d_%H-%M-%S.log", &now);
        s_sessionLog = (fs::path(dir) / name).string();
    }
    rt::logw::start(s_sessionLog);
}

#if defined(MGSTT_UNIFIED_MODULE)
extern "C" IMAGE_DOS_HEADER __ImageBase;  // this region module
#endif
// The session log's first lines: which build this is and how it was started (the settings
// follow from settings::load).
static void logSessionHeader(int argc, char** argv) {
    using rt::logf;
#if !defined(_WIN32)
    const auto stamp = [](time_t t) {
        const tm at = rt::os::localTime(t);
        char b[32];
        strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &at);
        return std::string(b);
    };
    const std::filesystem::path program = rt::selfPath();
    std::error_code ec;
    const auto written = std::chrono::file_clock::to_sys(std::filesystem::last_write_time(program, ec));
    std::string line;
    for (int i = 1; i < argc; i++) line += std::string(" ") + argv[i];
    logf("session", "MGSTT %s started %s; program %s (file written %s)%s", rt::update::version(),
         stamp(time(nullptr)).c_str(), program.c_str(),
         ec ? "?" : stamp(std::chrono::system_clock::to_time_t(
                              std::chrono::time_point_cast<std::chrono::system_clock::duration>(written))).c_str(),
         line.c_str());
    logf("session", "working directory %s%s%s", std::filesystem::current_path(ec).c_str(),
         s_sessionLog.empty() ? "" : "; log ", s_sessionLog.c_str());
#else
    char exe[MAX_PATH] = "";
    GetModuleFileNameA(nullptr, exe, sizeof exe);
    std::string built = "?";
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (GetFileAttributesExA(exe, GetFileExInfoStandard, &fa)) {
        FILETIME local;
        SYSTEMTIME st;
        FileTimeToLocalFileTime(&fa.ftLastWriteTime, &local);
        FileTimeToSystemTime(&local, &st);
        char b[64];
        snprintf(b, sizeof b, "%04u-%02u-%02u %02u:%02u:%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
                 st.wSecond);
        built = b;
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    std::string args;
    for (int i = 1; i < argc; i++) args += std::string(" ") + argv[i];
    char cwd[MAX_PATH] = "";
    GetCurrentDirectoryA(sizeof cwd, cwd);
    logf("session", "MGSTT %s started %04u-%02u-%02u %02u:%02u:%02u; exe %s (file written %s)%s", rt::update::version(),
         now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, exe, built.c_str(), args.c_str());
    logf("session", "working directory %s%s%s", cwd, s_sessionLog.empty() ? "" : "; log ", s_sessionLog.c_str());
#if defined(MGSTT_UNIFIED_MODULE)
    {  // the region module running inside MGSTT.exe
        char mod[MAX_PATH] = "";
        GetModuleFileNameA(reinterpret_cast<HMODULE>(&__ImageBase), mod, sizeof mod);
        logf("session", "unified MGSTT: region module %s (%s)", mod, rt::kConfigName);
    }
#endif
#endif
}

// The disc image when none was given (--disc): the usual names in the working folder and
// orig/, then every .iso / .gcm / .rvz / .wia / .gcz in the folders a player keeps it in - this
// program's, the other platform's, the user data folder (%APPDATA%\MGSTT, ~/.local/share/MGSTT),
// and on other platform EmuDeck's (~/Emulation/roms/gc) - whose disc ID is GGSEA4 and disc number `number`
// (0 = disc 1).
static std::string findDisc(int number) {
    namespace fs = std::filesystem;
    if (number == 0)
        for (const char* p :
             {"orig/" MGSTT_GAME_ID ".iso", "orig/" MGSTT_GAME_ID ".rvz", MGSTT_GAME_ID ".rvz", MGSTT_GAME_ID ".iso"})
            if (FILE* f = fopen(p, "rb")) {
                fclose(f);
                return p;
            }
    std::vector<fs::path> dirs = {fs::current_path()};
    if (const char* base = SDL_GetBasePath()) dirs.push_back(fs::path(std::u8string(base, base + strlen(base))));
    // The portable user folder.
    if (const std::string u = rt::mods::userDir(); !u.empty())
        dirs.push_back(fs::path(std::u8string(u.begin(), u.end())));
    return rt::scanDiscDirectories(dirs, [number](const fs::path& candidate) -> std::string {
        const auto utf8 = candidate.u8string();
        const std::string path(utf8.begin(), utf8.end());
        std::string err;
        auto img = disc::open(path, err);
        char id[8]{};
        if (img && img->read(0, id, sizeof id) && !memcmp(id, MGSTT_GAME_ID, 6) && id[6] == number && id[7] == 0)
            return path;
        return {};
    });
}


// the launcher's setup step (mgsttlauncher.json "prepare", --prepare --disc1=<path> [--disc2=<path>]):
// checks the discs the player picked, remembers them (settings disc_path / disc2_path, for a start
// without the launcher too) and writes settings.ini, with this device's first-start defaults (a Steam
// Deck's) if it is new, before the launcher edits it. No window, no session log. stdout: "progress
// <0..1> <text>" and, for a disc that cannot be used, "wrong-input <disc1|disc2> <reason>". Exit 0
// ready, 1 a disc cannot be used or the settings cannot be written, 2 no disc given.
static int prepareForLauncher(std::string d1, std::string d2) {
    using namespace rt;
    const auto progress = [](double f, const char* text) {
        printf("progress %.2f %s\n", f, text);
        fflush(stdout);
    };
    const auto wrong = [](const char* id, const std::string& why) {
        printf("wrong-input %s %s\n", id, why.c_str());
        fflush(stdout);
        logf("setup", "%s: %s", id, why.c_str());
    };
    if (d1.empty() && d2.empty()) {
        fprintf(stderr, "--prepare needs your disc images: --disc1=<disc 1 image> [--disc2=<disc 2 image>]\n");
        return 2;
    }
    progress(0.1, "Checking your discs");
    const std::string pickedAsFirst = d1;
    sortGivenDiscs(d1, d2);
    if (d1.empty()) {  // (disc 2 alone: disc 1 next to it)
        d1 = discFindPartner(d2, 0);
        if (d1.empty()) {
            wrong("disc1", pickedAsFirst.empty() ? "Choose your disc 1 image."
                                                 : "This is disc 2. Choose disc 1 here (disc 2 goes under Disc 2).");
            return 1;
        }
        logf("setup", "disc 1 found next to disc 2: %s", d1.c_str());
    }
    std::string what;
    if (const std::string problem = discProblem(d1, &what); !problem.empty()) {
        wrong("disc1", problem);
        return 1;
    }
    logf("setup", "disc 1: %s, %s", d1.c_str(), what.c_str());
    if (!d2.empty()) {
        if (const std::string problem = discSecondProblem(d2); !problem.empty()) {
            wrong("disc2", problem);
            return 1;
        }
        logf("setup", "disc 2: %s", d2.c_str());
    } else if (const std::string next = discFindPartner(d1, 1); !next.empty()) {
        logf("setup", "disc 2 not chosen; found next to disc 1: %s", next.c_str());
    } else {
        logf("setup",
             "disc 2 not chosen: the game asks for it near the middle of the story (choose it in MGSTT Launcher)");
    }
    progress(0.6, "Saving your settings");
    settings::load();  // (none yet: this device's first-start defaults)
    settings::Settings& s = settings::get();
    s.discPath = d1;
    if (!d2.empty()) s.disc2Path = d2;
    if (!settings::save()) {
        printf("Cannot write the settings file in %s\n", mods::userDir().c_str());
        fflush(stdout);
        return 1;
    }
    progress(0.95, "Ready");
    return 0;
}

struct LaunchOptions {
    std::string disc1, disc2;
    bool prepare = false;
};

template <class SetData, class EnableTrace>
static LaunchOptions parseLaunchOptions(int argc, char** argv, SetData&& setData, EnableTrace&& enableTrace) {
    LaunchOptions options;
    // --prepare is recognised anywhere, including arguments consumed as values.
    for (int i = 1; i < argc; ++i)
        if (std::string_view(argv[i]) == "--prepare") options.prepare = true;

    enum class Target { Data, Disc1, Disc2 };
    struct Argument {
        std::string_view name;
        Target target;
    };
    constexpr Argument arguments[] = {
        {"--data", Target::Data}, {"--disc", Target::Disc1}, {"--disc1", Target::Disc1}, {"--disc2", Target::Disc2}};
    for (int i = 1; i < argc; ++i) {
        const std::string_view token(argv[i]);
        if (token == "--trace") {
            enableTrace();
            continue;
        }
        const auto equals = token.find('=');
        const auto key = token.substr(0, equals);
        for (const auto& arg : arguments) {
            if (key != arg.name) continue;
            const char* value = nullptr;
            if (equals != std::string_view::npos) value = argv[i] + equals + 1;
            else if (i + 1 < argc) value = argv[++i];
            if (!value) break;
            switch (arg.target) {
            case Target::Data: setData(value); break;
            case Target::Disc1: options.disc1 = value; break;
            case Target::Disc2: options.disc2 = value; break;
            }
            break;
        }
    }
    return options;
}

#if defined(__ANDROID__)
int mgsttMain(int argc, char** argv) {  // (SDL_main, android/app.cpp, calls it)
#else
int main(int argc, char** argv) {
#endif
    using namespace rt;
#if !defined(_WIN32)
    s_commandLine.assign(argv, argv + argc);
#endif
    // The command line: --disc <path> (or --disc1, --disc=, --disc1=: disc 1 for this start),
    // --disc2 <path> (disc 2), --play (straight into the game: the launcher's Play,
    // gx_bridge launcherWanted), --prepare (the launcher's setup step, above), --data <folder>
    // (everything of the player's there: mods::userDir; MGSTT Launcher passes MGSTTLAUNCHER_DATA),
    // --trace.
    auto options =
        parseLaunchOptions(argc, argv, [](const char* value) { mods::setDataDir(value); }, [] { g_trace = true; });
    const bool prepare = options.prepare;
    std::string disc = std::move(options.disc1);
    s_disc2Given = std::move(options.disc2);
    if (!prepare) setupLogOutput(argc, argv);  // (the setup step: its lines go to MGSTT Launcher only)
    if (envFlag("MGSTT_TRACE")) g_trace = true;
#if !defined(_WIN32)
    {
        struct sigaction crash {};
        crash.sa_sigaction = onHostCrash;
        crash.sa_flags = SA_SIGINFO | SA_ONSTACK;
        for (const int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE}) sigaction(sig, &crash, nullptr);
        struct sigaction stop {};
        stop.sa_handler = [](int) { quit(0); };
        for (const int sig : {SIGINT, SIGTERM, SIGHUP}) sigaction(sig, &stop, nullptr);
        prctl(PR_SET_TIMERSLACK, 50000);  // (50 us: the pacing and the guest's timer wake on time)
    }
#else
    // A crash must end the process, not wait behind an error-reporting dialog.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    // A game: no EcoQoS. Windows 11 otherwise throttles the process (efficiency cores, coarse
    // timers) whenever its window is in the background or covered, e.g. on a second screen.
    {
        PROCESS_POWER_THROTTLING_STATE pt{};
        pt.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        pt.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
        pt.StateMask = 0;
        SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pt, sizeof pt);
    }
    SetUnhandledExceptionFilter(onHostCrash);
#endif
    signal(SIGABRT, onAbort);
#if defined(_WIN32)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    std::set_terminate([] { onAbort(SIGABRT); });
#if defined(_WIN32)
    SetConsoleCtrlHandler(
        [](DWORD) -> BOOL {
            quit(0);
            return TRUE;
        },
        TRUE);  // Ctrl+C / console closed
#endif
    debugInit();
    if (const char* w = rt::envGet("MGSTT_WATCHDOG")) {
        const int secs = atoi(w) > 0 ? atoi(w) : 2;
        g_trace = true;
        std::thread([secs] {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::seconds(secs));
                logf("watch", "%s", traceRing(12).c_str());
                dumpThreads();
            }
        }).detach();
    }
    traceFlagsApply();
    eventsInit();
    if (prepare) quit(prepareForLauncher(disc, s_disc2Given));
    logSessionHeader(argc, argv);
    rt::sysinfo::logStart();
    settings::load();  // after eventsInit: logging needs the time base
    content::init();  // (Linux, Android: the controller mappings the extra content brought)
    // --import-dolphin[=saves,textures,codes]: bring this game's things over from Dolphin, exit
    for (int i = 1; i < argc; i++) {
        if (!strncmp(argv[i], "--import-dolphin", 16) && (argv[i][16] == 0 || argv[i][16] == '='))
            quit(mods::importCommandLine(argv[i][16] ? argv[i] + 17 : ""));
    }
    mods::codesInit();  // cheat codes (codes.ini), applied every retrace
    filemods::init();  // file mods (user/mods): the disc's files they replace
    rt::gfx::launcherPresetEarly();  // the launcher's preset before anything reads the mods
    rt::update::init();  // a newer release on GitHub? (setting check_updates; a worker thread)
    rt::presence::start();  // Discord Rich Presence (setting discord_presence; a worker thread)
    rt::cpuspeed::init();  // SteamOS: full CPU speed while the game runs (setting full_cpu_speed)
    viSetRate(settings::appliedFps(settings::get().fps));
    profilerStart();
    diagStart();  // stall reports and perf lines in the log (profiler.cpp)
    s_t0Tb = tbNow();
    if (!memInit()) fatal("could not reserve the guest address space");
    tableInit();
    // The disc: --disc, else the one chosen in the launcher before (setting disc_path), else the
    // usual places (findDisc: next to the program, the user folder, ...). None, or one that is not
    // Twin Snakes (USA, revision 0): the launcher (gfx::init) asks for it before anything boots.
    const bool gfxOn = !envFlag("MGSTT_NO_GFX");
    std::string discNote;  // why the launcher asks
    sortGivenDiscs(disc, s_disc2Given);
    if (!disc.empty()) {
        if (const std::string problem = discProblem(disc); !problem.empty()) {
            logf("disc", "--disc %s: %s", disc.c_str(), problem.c_str());
            if (!gfxOn) fatal("--disc %s: %s", disc.c_str(), problem.c_str());
            discNote = "The disc image given with --disc (" + disc + ") cannot be used: " + problem;
            disc.clear();
        }
    } else if (const std::string saved = settings::get().discPath; !saved.empty()) {
        if (const std::string problem = discProblem(saved); problem.empty()) {
            disc = saved;
        } else {
            logf("disc", "the disc chosen before, %s: %s", saved.c_str(), problem.c_str());
            discNote = "The disc image chosen before (" + saved + ") cannot be used now: " + problem;
        }
    }
    if (disc.empty() && !s_disc2Given.empty() &&
        discSecondProblem(s_disc2Given).empty())  // (only disc 2 given: disc 1 next to it)
        disc = discFindPartner(s_disc2Given, 0);
    if (disc.empty()) disc = findDisc();
    if (disc.empty())  // (only disc 2 chosen before: disc 1 next to it)
        if (const std::string d2 = settings::get().disc2Path; !d2.empty() && discSecondProblem(d2).empty())
            disc = discFindPartner(d2, 0);
    if (disc.empty() && !gfxOn) fatal("no disc image: pass --disc <your Twin Snakes .iso or .rvz>");
    relaunchForRegion(disc, false);  // (another region's disc - its program, before any window)
    ra::init(disc);  // RetroAchievements: logs in meanwhile, hashes the disc once it is known (if enabled)
    // the window first: its launcher asks for the disc if there is none (and the game boots after it)
    if (gfxOn) {
        if (!gfx::init(argc, argv, disc, discNote) && disc.empty()) fatal("no window, and no disc image to start");
        relaunchForRegion(disc, true);  // (the launcher chose another region's disc)
        ra::setDisc(disc);  // (the launcher's choice)
    } else {
        input::init(false);  // scripted input still works without a renderer
    }
    if (!discOpen(disc)) fatal("cannot open the disc image %s", disc.c_str());
    s_discPaths[0] = disc;
    // MGSTT_CRASH_TEST=host|abort (tests): a crash right here, to see what the log says about one
    if (const char* c = rt::envGet("MGSTT_CRASH_TEST")) {
        if (!strcmp(c, "abort")) abort();
        if (!strcmp(c, "host")) *static_cast<volatile int*>(nullptr) = 1;
    }
    discFindSecond();
    // Disc at start (setting start_disc, GAME > GAMEPLAY; MGSTT_BOOT_DISC2 in tests): disc 2 when its
    // image is found. The game asks for the other disc when it needs it (a save from disc 1, the story
    // moving on) and the drive gets it by itself (hle DVDChangeDiskAsync).
    if (envFlag("MGSTT_BOOT_DISC2") || settings::get().startDisc == 2) {
        if (discInsert(1))
            logf("disc", "starting from disc 2 (%s)",
                 envFlag("MGSTT_BOOT_DISC2") ? "MGSTT_BOOT_DISC2" : "the setting Disc at start");
        else if (envFlag("MGSTT_BOOT_DISC2")) fatal("MGSTT_BOOT_DISC2: no disc 2 image");
        else logf("disc", "Disc at start is disc 2, but no disc 2 image was found: starting from disc 1");
    }
    loadFst();
    Ctx* boot = nullptr;
    threadsInit(boot);
    Ctx& c = *boot;
    const u32 entry = bootDisc();
    if (envFlag("MGSTT_RESTART_TEST")) {  // the save importer's restart, once (the new instance runs on)
        os::setEnv("MGSTT_RESTART_TEST", "");
        restartGame();
    }
    audio::init();
    hwInit();
    c.msr = 0x2032;  // FP, IR, DR, RI; interrupts off until the OS enables them
    // the codes once before the game starts, as a Gecko loader applies them on the console (some
    // change code that runs before the first retrace), and the code they changed checked at once
    mods::codesBoot();
    codepatch::checkNow();
    logf("boot", "%u recompiled functions; jumping to %s", g_funcCount, describeAddr(entry).c_str());
    threadsRun(entry);  // the boot fiber runs the game; this thread only takes save states now
}
