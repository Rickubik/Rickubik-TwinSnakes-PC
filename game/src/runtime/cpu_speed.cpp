// Full CPU speed on SteamOS: see cpu_speed.h.
//
// Measured on a Steam Deck OLED (SteamOS 3.8.28), the Cargo Dock with the player's settings
// (~7,600 draws a frame): under "powersave" with the energy preference "balance_performance" a
// busy core ran at 2.41 GHz and the game at 30 fps (the game thread 68% busy at 30: ~22.7 ms of
// work a frame); with "performance" 3.48 GHz and a steady 60 fps (81% busy at 60: ~13.5 ms).
// The game keeps its speed at 30 fps (it steps by the retraces gone by), so the difference is
// smoothness, and the battery: the cores stay at their highest clock while the game runs.
//
// Note: amd-pstate keeps the energy preference "performance" after the governor goes back to
// "powersave" (until the next boot or another change); that is the kernel's, not ours to undo
// (it takes root).
#include "cpu_speed.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "runtime.h"
#include "settings.h"

extern char** environ;
#endif

#include <string>

namespace rt::cpuspeed {

#if defined(__linux__) && !defined(__ANDROID__)

namespace {

constexpr char kTool[] = "steamosctl", kSet[] = "set-cpu-scaling-governor", kFull[] = "performance";

// The governor found at start is given back by a small shell that waits for the game's end (its input closes), so it
// comes back after a crash as well. While that shell runs, the game has the CPU at full speed.
pid_t s_keeper = 0;
int s_hold = -1;

std::string governor() {
    std::string name;
    std::ifstream("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor") >> name;
    return name;
}

bool run(const char* name) {
    const char* argv[] = {kTool, kSet, name, nullptr};
    pid_t pid = 0;
    if (posix_spawnp(&pid, kTool, nullptr, nullptr, const_cast<char**>(argv), environ)) return false;
    int status = 0;
    return waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

bool keep(const std::string& found) {
    int ends[2];
    if (pipe2(ends, O_CLOEXEC)) return false;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, ends[0], STDIN_FILENO);
    posix_spawnattr_t own;  // a session of its own: whoever ends the game's does not end this too
    posix_spawnattr_init(&own);
    posix_spawnattr_setflags(&own, POSIX_SPAWN_SETSID);
    const char* argv[] = {"sh", "-c", "read -r _; exec \"$0\" \"$1\" \"$2\"", kTool, kSet, found.c_str(), nullptr};
    const bool started = !posix_spawnp(&s_keeper, "sh", &actions, &own, const_cast<char**>(argv), environ);
    posix_spawnattr_destroy(&own);
    posix_spawn_file_actions_destroy(&actions);
    close(ends[0]);
    if (!started) {
        close(ends[1]);
        s_keeper = 0;
        return false;
    }
    s_hold = ends[1];
    return true;
}

}  // namespace

bool available() {
    static const bool there = [] {
        const char* path = getenv("PATH");
        std::string folders = path ? path : "/usr/bin";
        for (size_t at = 0; at <= folders.size();) {
            const size_t end = std::min(folders.find(':', at), folders.size());
            if (access((std::filesystem::path(folders.substr(at, end - at)) / kTool).c_str(), X_OK) == 0)
                return !governor().empty();
            at = end + 1;
        }
        return false;
    }();
    return there;
}

std::string statusText() { return available() ? governor() : "not on SteamOS"; }

void apply(bool on) {
    if (!available() || on == (s_keeper != 0)) return;
    if (!on) return restore(false);
    const std::string found = governor();
    if (found == kFull) return;  // (the player's own choice: nothing to give back)
    if (!keep(found)) return logf("cpu", "cannot start the shell that gives the governor back");
    if (!run(kFull)) {
        logf("cpu", "%s refused the governor '%s'", kTool, kFull);
        return restore(false);
    }
    logf("cpu", "full speed: governor '%s', was '%s'", governor().c_str(), found.c_str());
}

void init() {
    if (available()) logf("cpu", "SteamOS governor '%s'", governor().c_str());
    apply(settings::get().fullCpuSpeed);
}

// Waited for, so the next start (a restart of the game) finds the player's own governor
void restore(bool) {
    if (!s_keeper) return;
    close(s_hold);
    waitpid(s_keeper, nullptr, 0);
    s_keeper = 0;
    s_hold = -1;
}

#else

bool available() { return false; }

std::string statusText() { return "not on SteamOS"; }

void apply(bool) {}

void init() {}

void restore(bool) {}

#endif

}  // namespace rt::cpuspeed
