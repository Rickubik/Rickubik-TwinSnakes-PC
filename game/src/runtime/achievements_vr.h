// The VR Missions' achievements (achievements_vr.cpp): a list of their own, kept in the profile apart from the
// campaign's, in the same page, with the same cards, toasts and sound. RetroAchievements' client (achievements.cpp) knows
// nothing of them, and nothing of them goes to the site. What they go by is in vr/vr_awards.h.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "achievements.h"

namespace rt::vraw {

// --- vr_core.cpp: what becomes of a mission
void missionStarts(bool wholeRun);  // it begins, or begins again; wholeRun: the first of a VR MISSION's ten, as he sets out
struct Victory {
    int place = -1;          // its record's (vr_records.cpp, recordSlot)
    uint32_t time = 0;       // in 1/60 s
    uint32_t hits = 0;       // how many he brought down, in a battle of one minute
    int runPlace = -1;       // the last of a VR MISSION's ten: the whole one's record and its time
    uint32_t runTime = 0;
};
void missionWon(const Victory& v);
void stateLoaded(bool playing, bool briefing, bool wholeRun);  // a save state: with a mission under way, or about to be

// --- achievements.cpp
void frame();  // each retrace: what is new goes to the disk, and then to the screen
constexpr const char* kPictures = "mgstt:vr/";
// one of them as pixels, or as a PNG file's contents: 1 there, 2 there but to be greyed, 0 ask again (only so many a frame), -1 none
int image(const std::string& url, uint32_t& w, uint32_t& h, std::vector<uint8_t>& rgba, std::string& png);

// --- the menu
bool here();   // there is a list to show
int lists();   // 1: the port's own; 2: RetroAchievements' too, from the player's private copy of it
struct Count {
    uint32_t had = 0, total = 0, points = 0, pointsTotal = 0;
};
const std::vector<ra::Achievement>& list(int which, Count& count);
const char* player();  // who has been chosen to play them
bool reset(std::string& message);
void letters(const std::function<void(const char*)>& add);  // the Japanese and Korean texts, for the font

}  // namespace rt::vraw
