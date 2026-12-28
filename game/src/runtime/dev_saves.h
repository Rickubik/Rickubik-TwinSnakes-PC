#pragma once
#include <cstdint>
#include <vector>

namespace rt {
// The read-only DEV saves of this edition, a memory card's image: test-saves/<game>_A.raw next to the program when it is
// there, else the ones built in. Empty: this build has none, and its menus do not offer them.
const std::vector<uint8_t>& devSavesCard();
inline bool devSavesHere() { return !devSavesCard().empty(); }
bool devSavesOn();  // chosen in the menu, and this build has them (MGSTT_DEV_SAVES_OFF: never)
}  // namespace rt
