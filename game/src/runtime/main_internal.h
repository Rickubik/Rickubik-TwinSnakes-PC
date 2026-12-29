// What the program's start shares: the start itself (main.cpp), the discs it looks for (main_discs.cpp), and what is written when
// something goes wrong or a test asks (main_report.cpp).
#pragma once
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
u32 be32(const u8* p);
u64 fnv1a64(const u8* p, size_t n);

}  // namespace rt
