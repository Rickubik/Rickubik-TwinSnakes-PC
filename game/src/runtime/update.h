#pragma once
// Updates (update.cpp): the game reports its version and never downloads anything; new versions
// come from verified MGSTT packages, installed by the launcher.
#include <string>

#include "runtime.h"

namespace rt::update {

const char* version();  // this build's ("1.2"; the repository's VERSION file)
bool releaseBuild();     // always false: the game does not update itself

// At start (after the settings): what an update just installed left behind is removed, and the
// check starts on a worker thread when the setting allows it.
void init();
void check();  // ask GitHub again (the menu)
// Started from MGSTT Launcher (MGSTTLAUNCHER set): it installs new releases itself (and runs the
// setup step again), so MGSTT neither asks GitHub nor replaces its files under it.
bool launcherManaged();

enum class Phase { Idle, Checking, Current, Available, Downloading, Installing, Ready, Failed, Updated };
struct Status {
    Phase phase = Phase::Idle;
    std::string latest;    // the newest release's version ("1.3")
    std::string from;      // Updated: the version this one replaced
    std::string pageUrl;   // its page on GitHub (the notes)
    std::string asset;     // the file this platform downloads
    std::string error;     // Failed: what went wrong (a sentence)
    u64 got = 0, total = 0;  // Downloading: bytes
    bool canInstall = false;  // this copy can replace itself
};
Status status();

void install();  // Available / Failed: download, check and put in place (a worker); then Ready
// Ready: the program to start instead of this one (main.cpp restartGame takes it from here)
std::string restartProgram();

}  // namespace rt::update
