// VR Missions (MGSTT 2.2): the PlayStation game's "VR Missions" (Special Missions), rebuilt inside The Twin Snakes.
//
// Each mission is a stage of this game's own: its heliport's pack (area02a) from the player's disc, with the room, the
// collision, the script and the pictures the converter made from the player's PlayStation disc (the mod folder
// "vr-missions"). What the missions are about - the clock, the targets, the goal, what ends them, the menus, the music
// and the records - is here, run after the game's own actors each frame. Nothing of the game's code changes: the port
// looks in as some of its functions start (cpu.cpp fnEntry, flag 32), the same in the four editions.
#pragma once
#include <functional>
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
struct Writer;
struct Reader;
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
// The window a mission ends with, cleared or failed, and the curtain between one screen and the next (gfx/vr_end.cpp
// draws both)
struct EndLook {
    bool on = false, won = false, next = false, record = false, score = false;
    int why = 0;  // failed: 0 seen, 1 fell, 2 a soldier hurt, 3 the time, 4 its rule
    int row = 0;  // 0 the next one, 1 again, 2 leave
    u32 now = 0, best = 0;  // sixtieths of a second, or how many (score); best ~0: none yet
};
EndLook endLook();
struct BriefLook {
    bool on = false;
    int stage = 0, variant = 0;
};
BriefLook briefLook();  // a mission's orders are on the screen (gfx/vr_brief.cpp)
struct HudLine {
    int x, y;  // on a screen of 640x448
    u32 color;
    std::string text;
};
std::vector<HudLine> hudLines();  // the words over the mission in play (gfx/vr_hud.cpp)
std::vector<u8> contentAdded(const std::string& name);  // vr_changes.cpp: a file this version adds to the content, empty if it is not there
float showWhite();   // vr_show.cpp: how white the picture is as he comes in
bool curtainOn();  // something else is being read: nothing of what comes and goes meanwhile is to be seen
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

// --- the selection screen, EXTRA and OPTIONS, for the port to draw (gfx/vr_select.cpp) --------
enum class RowState : u8 { Shut, Open, Done };
struct SelectLook {
    enum Kind { List, People, Options, Records };
    struct Row {
        std::string name, value;  // keys of the languages' table
        RowState state = RowState::Open;
        int won = 0, all = 0;  // of the missions it leads to
        int bar = -1;          // 0-100, or none
    };
    bool on = false, leaves = false, going = false;  // back to the title; to a mission
    int kind = List;
    u32 page = 0, row = 0, turns = 0, refused = 0, saved = 0;
    int way = 1;  // the last turn of a page: 1 deeper, -1 back
    std::vector<std::string> path;
    std::vector<Row> rows;
    int percent = 0;
    std::string who;
    bool discs = true;  // the backdrop is the disc's own
    int needs = 0;      // the row chosen is shut: how much of the whole opens it, -1 the missions before it
    // the mission chosen
    bool level = false, match = false;
    std::string weapon;
    std::vector<std::string> aims;
    u32 limit = 0, best[3] = {~0u, ~0u, ~0u};  // sixtieths of a second, or how many (match)
    int soldiers = 0, targets = 0;
    u64 at = 0;
};
SelectLook selectLook();
std::string folder();  // the converter's files
bool folderIsNew();    // once after each folder read: its textures are to be loaded

void saveState(state::Writer& w);
void loadState(state::Reader& r);

}  // namespace rt::vr
namespace rt::gfx {
bool vrBriefHas(int stage, int variant);  // vr_brief.cpp: the words of a mission's orders are there
void vrBriefLetters(const std::function<void(const char*)>& add);  // every word of them, for the menu's Japanese and Korean letters
void vrBriefDraw();
void vrHudDraw();
void vrTitleDraw();  // menu_letters.cpp, each frame
void vrSelectDraw();
void vrPauseDraw();
void vrEndDraw();  // the ending's window and the curtain, over the others
}
