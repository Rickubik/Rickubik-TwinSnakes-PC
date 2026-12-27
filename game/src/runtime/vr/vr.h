// VR Missions (MGSTT 2.2): the PlayStation game's "VR Missions" (Special Missions), rebuilt inside The Twin Snakes.
//
// Each mission is a stage of this game's own: its heliport's pack (area02a) from the player's disc, with the room, the
// collision, the script and the pictures the converter made from the player's PlayStation disc (the mod folder
// "vr-missions"). What the missions are about - the clock, the targets, the goal, what ends them, the menus, the music
// and the records - is here, run after the game's own actors each frame. Nothing of the game's code changes: the port
// looks in as some of its functions start (cpu.cpp fnEntry, flag 32), the same in the four editions.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "../ctx.h"

namespace rt {
struct PadState;
// hle_controls.cpp: the player has Snake in hand, and the controls go by it: a stage of the story in play (gameInPlay) or
// one of these missions under way
bool inHand();
}  // namespace rt
namespace rt::state {
class Writer;
class Reader;
}  // namespace rt::state

namespace rt::vr {

constexpr u8 kFnVr = 32;  // g_fnFlags: a function the VR Missions look in at
// The motions of the missions' other players, in guest memory of the port's own (memory.cpp): the game has no room for them
constexpr u32 kMovesRoom = 0x8F200000u, kMovesRoomSize = 0x200000u;

void init(const std::string& folder);  // <mod>/vr, once the mods are known ("" or nothing there: off)
bool loaded();                          // the missions are here
void discHasThem(int disc, bool yes);  // and that disc takes them
bool on();                              // both, for the disc in the drive
void flagsApply();                       // the functions' flags (cpu.cpp: after the table is made)
bool entry(Ctx& c, u32 addr, u32 index);  // cpu.cpp fnEntry: true = the function was run or left out here
GuestFn hostFn(u32 addr);                // cpu.cpp lookupFn: the port's own functions handed to the game

bool inPlay();   // a mission's stage is the one loaded
bool running();  // and he who plays it has it in hand: not its briefing, its pause or its ending, whose screens take a menu's buttons
struct PauseLook {
    bool on = false;
    int row = 0;  // 0 go on, 1 again, 2 leave
};
PauseLook pauseLook();  // gfx/vr_pause.cpp draws it
bool otherPlayer();  // and it is not Snake who plays it
void recordsTick();                       // hw.cpp, every retrace: the records to the profile
bool labPad(int port, PadState& pad);     // hw.cpp: (test runs) the controller held from the board
bool soundBlock(u32 frames, u32 rate, std::vector<float>& stereo);  // audio.cpp: what the port itself plays (vr_sound.cpp); false: nothing

// --- the disc (file_mods.cpp) ---------------------------------------------------------------
// The two VR stages' names in stage.dat's table: one is loaded while the other is on, so the game always loads anew
constexpr const char* kStageNames[2] = {"vr_a", "vr_b"};
// The missions' other players (vr_people.cpp), each an outfit of Snake's more: only the missions ask for them, so
// nobody else ever comes into the game's own story
constexpr int kOutfits = 3;
constexpr const char* kOutfitNames[kOutfits] = {"vr_fox", "vr_oce", "vr_man"};
constexpr u64 kTitleRoom = 24ull << 20, kStageRoom = 20ull << 20, kOutfitRoom = 12ull << 20;
// The rooms past the end of the disc: the title's pack (0), the two stages' (1, 2), the outfits' (3...)
constexpr int kRooms = 3 + kOutfits;
constexpr const char* roomName(int k) { return !k ? "n_title" : k < 3 ? kStageNames[k - 1] : kOutfitNames[k - 3]; }
constexpr u64 roomSize(int k) { return !k ? kTitleRoom : k < 3 ? kStageRoom : kOutfitRoom; }
bool readPack(int which, u64 at, u8* to, u32 n);
struct Song {
    u32 at[2] = {}, size[2] = {};  // left and right, on the disc as the game sees it
};
void songsAre(std::vector<Song> songs);
std::vector<std::pair<std::string, std::string>> songFiles();

// --- the title screen, for the port to draw it in HD (gfx/vr_title.cpp) ----------------------
enum TitleState { kTitleOff, kTitleComes, kTitlePress, kTitleWheel, kTitleChosen, kTitleLeaves };
struct TitleLook {
    bool menu = false;  // the game's main menu is on
    int state = kTitleOff, wheel = 0;
    u32 idle = 0;  // frames without a key
    u64 at = 0;    // when it was so (ms)
};
TitleLook titleLook();
std::string folder();  // the converter's files
bool folderIsNew();    // once after each folder read: its textures are to be loaded

void saveState(state::Writer& w);
void loadState(state::Reader& r);

}  // namespace rt::vr
namespace rt::gfx {
void vrTitleDraw();  // menu_letters.cpp, each frame
void vrPauseDraw();
}
