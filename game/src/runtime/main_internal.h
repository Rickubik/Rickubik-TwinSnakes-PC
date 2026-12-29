// What the program's start shares: the start itself (main.cpp), the discs it looks for (main_discs.cpp), and what is written when
// something goes wrong or a test asks (main_report.cpp).
#pragma once
#include "game_id.h"
#include "bytes.h"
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
#include "audio.h"
#include "savestate.h"
#include "table.h"
#include "code_patch.h"
#include "file_mods.h"

namespace rt {
extern u64 s_t0Tb;

#if !defined(_WIN32)
extern std::vector<std::string> s_commandLine;
std::filesystem::path selfPath();
#endif

#if defined(_WIN32)
LONG WINAPI onHostCrash(EXCEPTION_POINTERS* ep);
#else
void onHostCrash(int sig, siginfo_t* info, void*);
#endif

void onAbort(int);

extern std::unique_ptr<disc::Image> s_image;
extern std::mutex s_imageMutex;
extern std::string s_discPaths[2];
extern int s_discNow;
bool discImageExtension(const std::filesystem::path& path);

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

void loadFst();
bool logDiscIdentity(const u8* hdr);

}  // namespace rt
std::string findDisc(int number = 0);  // (below, outside the namespace)
namespace rt {
extern std::string s_disc2Given;
void sortGivenDiscs(std::string& d1, std::string& d2);
void discFindSecond();

// --- one package for every region ------------------------------
// Each region is its own program (the recompiled code is that disc's): MGSTT_<config>.exe next to
// this one (GGSEA4 USA, GGSPA4 Europe, GGSJA4 Japan, GGSJA4-KO the Korean patch). A disc of another
// region starts that program with the same command line and the disc; this one waits and ends with it.
// The Korean patch keeps the Japanese game ID: its main.dol tells it apart.
#if defined(MGSTT_REGION_KOREAN)
constexpr const char* kConfigName = "GGSJA4-KO";
#else
constexpr const char* kConfigName = MGSTT_GAME_ID;
#endif

void relaunchForRegion(const std::string& disc, bool play);
u64 fnv1a64(const u8* p, size_t n);

}  // namespace rt
