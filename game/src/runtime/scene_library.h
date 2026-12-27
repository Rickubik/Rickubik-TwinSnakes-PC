// The scene library: a chapter of SPECIAL > DEMO THEATER as a list of cards, any part of it played alone, then back to
// its card (the page itself: gfx/menu_theater.cpp).
//
// The game's theater plays a chapter as the story does: its title stage loads the first stage, each stage the next, and
// between two parts the title stage comes back to tell the story so far (CONTINUE / EXIT). Those parts are the cards.
// Every one of these steps is a `load` of the game's scripts (a stage, the module and the models that go with it, the
// disc it is on). When a chapter is chosen its `load` is held right there and the page shown; a card chosen puts that
// part's own `load` in its place - as the title's script has it, with the marks it sets - and the game goes on with it,
// the change of discs too. The part's end is the next `load` of the title stage: the page again, at the same card. The
// game's own code plays every picture, sound and caption; no save and no progress of the player's is touched (the
// theater is a mode of the title: nothing of its record is written to a card).
//
// Off -> Page (held) -> Starting (unseen until its first picture) -> Playing, or Whole (played on to the chapter's end,
// with the game's own pages between the parts) -> Page. Leaving: Back during a part (a `load` of the title stage, as the
// game's own way out; a Codec call is hung up first). Pictures: the cards' pictures made one after the other, unseen.
#pragma once
#include "runtime.h"

#include <string>
#include <vector>

namespace rt {

enum class LibKind : u8 { Scenes, Codec, Credits };

struct LibPart {
    const char* id;           // the log's name and the picture's file ("p05"; the two endings' own parts "m43", "o43")
    LibKind kind;
    u8 chapters;              // kLibMeryl, kLibOtacon
    u8 disc;                  // 1 or 2
    u8 page;                  // the theater's own number of it (its title stage counts them)
    const char* stage;        // its first stage ("n_title": it begins with a call the title stage plays itself)
    const char* module[2];    // the module that goes with it; in the costume chapters
    u16 mark;                 // the story's mark
    const char* models[2];    // the models that go with it
    const char* dressed[2];   // the same in the costume chapters
    u16 seconds;              // its scenes' length (their streams' own clocks, 300 a second)
    u8 calls;                 // Codec calls in it
    u8 shotScene;             // its picture: during this scene of the part (1 = the first) ...
    float shotAt;             // ... at this second of it
    const char* title;        // a key of lang.h
    bool inTitle() const { return stage[0] == 'n'; }
};
enum : u8 { kLibMeryl = 1, kLibOtacon = 2, kLibBoth = 3 };

enum class LibState { Off, Page, Starting, Playing, Whole, Leaving, Pictures };

// --- the game's side ---
// (hooks.txt, declared in cut_trim.h: sceneLibLoad, sceneLibFrame)
void sceneLibStageSet(const std::string& stage);  // the stage of a `load` as it goes into the record (cut_trim.cpp)
void sceneLibDemoPicked(u32 stream, const std::string& stage);
void sceneLibCodecOpened();             // a Codec call's screen (gfx/gx_bridge.cpp)
void sceneLibTick();                    // each retrace
void sceneLibPad(u16& buttons);         // port 1's buttons as the game is about to get them (input.cpp)
bool demoTheaterOn();                   // the DEMO THEATER, by its cards or as the game plays it: the areas and the ending
                                        // seen there are not the player's (achievements.cpp, savestate.cpp)
bool sceneLibHidden();                  // a part is being gone to, unseen: no disc change animation (gfx/intro4k.cpp)

// --- the page's side ---
bool sceneLibPageOpen();                // the page is up: the game is held (gx_frames.cpp)
LibState sceneLibState();
struct LibChapter {
    bool otacon = false, costume = false;
    bool operator==(const LibChapter&) const = default;
};
LibChapter sceneLibChapter();
const std::vector<const LibPart*>& sceneLibParts();   // the chapter's cards, in order
int sceneLibCursor();                                 // the card the page opens at
bool sceneLibDiscHere(const LibPart& part);           // its disc is in the drive or can be put in
void sceneLibPlay(int card, bool onward);             // (the page) this card alone, or from it to the chapter's end
void sceneLibMakePictures();                          // (the page) every missing picture
void sceneLibClose();                                 // (the page) back to the game's chapters
void sceneLibStateLoaded();                           // a save state was loaded: none is made in the theater, so it is left
std::string sceneLibPictureFile(const LibPart& part); // where a card's picture is kept ("" without a cache folder)
int sceneLibPicturesDone();                           // counts up with every picture made

// what is drawn over the game (gfx/menu_theater.cpp)
struct LibOverlay {
    bool cover = false;       // the picture is hidden: black, the part's name
    bool playing = false;     // a part is shown
    int speed = 1;
    float hold = 0.f;         // Back held, 0..1
    double shownFor = 0.0;    // seconds since the part (or the speed) changed
    int card = -1;
    int made = 0, toMake = 0; // Pictures
};
LibOverlay sceneLibOverlay();

}  // namespace rt
