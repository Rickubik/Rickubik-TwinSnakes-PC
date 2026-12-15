// Updates: the game itself never downloads anything. New versions come from verified MGSTT
// packages, installed by the launcher; the game only reports its version.
#include "update.h"
namespace rt::update {
const char* version() { return MGSTT_VERSION; }
bool releaseBuild() { return false; }
bool launcherManaged() { return false; }
void init() { logf("update", "MGSTT %s: local package, automatic updates disabled", version()); }
void check() {}
Status status() { return Status{}; }
void install() {}
std::string restartProgram() { return {}; }
} // namespace rt::update
