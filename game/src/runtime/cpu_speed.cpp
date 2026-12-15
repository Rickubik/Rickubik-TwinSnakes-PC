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

#include <string>

namespace rt::cpuspeed {
namespace {
constexpr char kUnavailableStatus[] = "not on SteamOS";
}  // namespace

bool available() { return false; }

std::string statusText() { return kUnavailableStatus; }

void apply(bool) {}

void init() {}

void restore(bool) {}

}  // namespace rt::cpuspeed
