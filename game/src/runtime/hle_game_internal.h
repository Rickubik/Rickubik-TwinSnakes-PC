#pragma once
// Shared by the game module's parts: hle_game.cpp (the hooks' entry points, the boot and the stage)
// and hle_options.cpp, hle_hud_text.cpp, hle_memory_card.cpp, hle_title_camera.cpp and hle_controls.cpp.
// What one part keeps to itself stays in that part; what the others use is declared here.
#include "code_patch.h"
#include "mods.h"
#include "cut60_route.h"
#include "cut_trim.h"
#include "scene_library.h"
#include "runtime.h"
#include "file_mods.h"
#include "card_image.h"
#include "game_id.h"
#include "achievements.h"
#include "cheat_list.h"
#include "discord_presence.h"
#include "stage_area.h"
#include "gyro.h"
#include "realtime_codec.h"
#include "settings.h"
#include "gfx/lang.h"
#include "table.h"
#include "title_exit.h"

#include <SDL3/SDL_timer.h>
#include <initializer_list>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <mutex>
#include <set>
#include <string>
#include <vector>

void AuroraSetStretchColumns(bool on);  // (our Aurora, command_processor.cpp: the briefing's full-height columns)
void AuroraSetHudInset(
    float ndc);  // (the same: what the display keeps at its sides, the anchored HUD stops short of it)
void AuroraSetEfbKeep(bool on);  // (our Aurora, recording.cpp: the EFB kept between frames, the pre-intro)

namespace rt {
namespace hle {}  // namespace hle
using namespace hle;

// hle_game.cpp
std::string stageName(const char* sym);
const char* stageKind(const std::string& n);
void bootSkipTick();

// hle_options.cpp: the stage and the status record
extern bool s_inPlay, s_inScene, s_inTitle, s_codec, s_sceneCalls;
bool callStage();  // a stage the game opens Codec calls in: the areas and the scenes
extern u32 s_codecAt;
extern std::mutex s_stageMutex;
extern std::string s_stageNow;
// More of the status record (Dolphin's code list names them): the grip level (s16), the alert phase
// (s16: 0 sneaking, 1 alert, 2 evasion, 3 caution), and the figures the end-of-game rank counts
constexpr u32 kGripLevel = 0x154, kAlertPhase = 0x13E, kGameTime = 0x160 /* u32 */, kSaves = 0x15E, kContinues = 0x158,
              kKills = 0x16C, kRationsUsed = 0x15B8;
inline s16 rd16s(u32 a) { return s16(rd16(a)); }
u32 statusRecord();
void gameOptionsOnScreen();
void gameOptionsTick();
void cheatsTick();
std::string areaText();

// hle_hud_text.cpp
extern std::atomic<bool> s_missionLogSeen;
void textLangTick();

// hle_memory_card.cpp
extern std::atomic<u32> s_titleEndHeld;

namespace hle {
u32 gameOptionsRecord();               // hle_options.cpp
void hudWordsLinked(u32 module);       // hle_hud_text.cpp
void hudWordsTick();
struct CardListState {
    u32 actor = 0, prev = ~0u;
    bool seen = false, entered = false, back = false, idTraced = false, noFile = false;
    int pages = 0, said = 0, devCount = 0;
};
extern CardListState s_cardList;   // hle_memory_card.cpp
extern std::atomic<u64> s_titleLoadIntentUntil;
extern u32 s_tenPoisonBlock, s_tenPoisonSize;
u32 cardGuestCall(const Ctx& c, u32 addr, std::initializer_list<u32> args);
}  // namespace hle

}  // namespace rt
