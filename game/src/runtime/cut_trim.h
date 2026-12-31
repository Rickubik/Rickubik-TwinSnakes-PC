// The remake's over-the-top cutscene moments, cut (the setting exaggerated_scenes=1, or that scene's own in scene_modes).
//
// A cutscene is a demo stream the game picks by its id (6 << 24 | its first sector in demo.dat) and plays with the
// stream player, whose clock (300 a second) follows the sound. hooks.txt (every region) reports the pick, the player
// taking it and its end; cutTrimTick (each retrace) reads the clock and, inside a stretch the table lists for that
// demo, runs the game unseen and silent at the skip's speed (the boot skip's machinery, hle_game.cpp) until the clock
// leaves it. The game's own code plays every frame of it: what the demo sets (flags, the next area, items) is set as
// in a normal play, only the picture and the sound of those seconds are left out.
#pragma once
#include "runtime.h"
#include "savestate.h"

namespace rt {

enum : u32 {
    kTrimSelect = 1,  // a demo is chosen: subject = its node, value = the stream id (before any 60-frame route)
    kTrimAttach = 2,  // the player takes the node: subject = player, value = node
    kTrimEnd = 3,  // the player ends: subject = player
    kTrimStop = 4,  // the player's decoder stops: subject = player + 0x30
};

void cutTrimEvent(u32 kind, u32 subject, u32 value);
void labProcTick(const Ctx& c);  // (lab) MGSTT_LAB_PROC: a routine of the area's own script run by hand
void cutTrimTick();  // each retrace (hle_controls.cpp gameStateTick)
bool cutTrimActive();  // a stretch is being cut now
bool cutTrimHas(const char* piece);  // that scene (scene_remake.h's list: its stream there) has a stretch to cut
void cutTrimSaveState(state::Writer& w);  // the cutscene that plays (savestate.h)
void cutTrimLoadState(state::Reader& r);
u32 cutTrimClock();  // the demo playing: its clock, 300 a second (0: none)
bool cutTrimNow(u32& stream,
                u32& clock);  // the stream played, and the time in it of what is being drawn (300 a second)
bool cutTrimPlaying();  // a demo was chosen and has not ended (its player may be on its way still)
// A cutscene's movie on a screen (the control room's monitors): its first picture is written through a pointer to that
// screen's own object. Played faster than the drive feeds it (a cut, x4, a slow computer) the movie came before the
// screen, and the game wrote to address 0x44 (seen twice at x10 on 24/12, demo24b's third PAL code): the movie waits.
u32 movieWaitsForScreen(u32 state, u32 screen);  // state: 0 = no picture yet; 4 and up do nothing this time
u32 cutTrimStageRequest(u32 name);  // (lab) MGSTT_STAGE_FORCE: the stage function's name, swapped (hooks.txt)
// The scene library (scene_library.cpp): a script's `load`, read whole (its 0x5C bytes), before the game acts on it; and
// each pass of the game's actors, before the first of them
void sceneLibLoad(u32 command);
void sceneLibFrame(Ctx& c);
bool cinematicFastForward(bool on);  // (hle_game.cpp) unseen, silent, at the skip's speed; false while the boot skips

}  // namespace rt
