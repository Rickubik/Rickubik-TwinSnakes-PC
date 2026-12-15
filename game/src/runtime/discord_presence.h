#pragma once
// Discord Rich Presence: the player's Discord profile shows that MGSTT is running, where Snake is
// and for how long. It talks only to the Discord app on this computer (its local pipe) and only
// while the setting discord_presence is on; builds without MGSTT_DISCORD_APP_ID leave it out.
#include <string>

namespace rt::presence {

enum class Scene : int { Starting, Title, Playing, Cutscene };

// main.cpp, after the settings are read: starts the worker (not in automated runs)
void start();

// gx_bridge.cpp: the launcher window is open or closed
void setLauncher(bool open);

// hle_game.cpp, a few times a second: what the game shows now and the stage it is on
void update(Scene scene, const std::string& stage, bool codec);

// the menu's help line: what the presence is doing right now
std::string statusText();

}  // namespace rt::presence
