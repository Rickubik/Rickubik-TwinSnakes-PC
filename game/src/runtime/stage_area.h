#pragma once
// The stage in play and the area it belongs to, for the secret menu's debug overlay.
#include <string>

namespace rt::stagearea {

// The area a stage is in, as the game names it on its save screen ("Cave"); "" when not listed
const char* name(const std::string& stage);

// The stage in play (hle_game.cpp, four times a second) and the last one set ("" none yet)
void setCurrent(const std::string& stage);
std::string current();

}  // namespace rt::stagearea
