// Cover on a button with the camera mod's cameras (cover.cpp).
#pragma once
#include "runtime.h"

namespace rt {
namespace state {
struct Writer;
struct Reader;
}  // namespace state

// hooks.txt, each frame of Snake's work (me): after the game's probe of the wall he is pushed into, before his state runs
// (declared there in place)
void coverTick(Ctx& c, u32 me);
// input.cpp, gfx/touch.cpp: the Cover button, key or touch control went down
void coverPress();
// hle_controls.cpp: a screen of the game's own came up (the Codec): the button's name does not stay over it
void coverHintGone();
// Cover is on its button now: the player's camera is one of the camera mod's and the setting (mod_cover) says so
bool coverOnButton();
// Snake is flat against a wall, however he got there (the game's own state)
bool snakeInCover();
// savestate.cpp: a state saved against a wall comes back against it
void coverSaveState(state::Writer& w);
void coverLoadState(state::Reader& r);
// input.cpp, for the Controls page: the button (pad) or key of cover is one the camera mod's switch has, or another's
namespace input {
bool coverTaken(bool pad);
}

}  // namespace rt
