// Crouching, lying down and getting up on one button, and walking crouched (posture.cpp).
#pragma once
#include "runtime.h"

namespace rt {
// cover.cpp, each frame of Snake's work (me): before his state runs
void postureTick(Ctx& c, u32 me);
// savestate.cpp: another moment of the game is in memory
void postureForget();
// The button is a tap or a hold and he walks crouched (posture=modern); else all of it is the game's own
bool postureModern();
// The Codec's pose (crouched, a hand to his ear) in a live call: whether he can take it where he is, and has taken it
bool callPoseCan();
bool callPoseHeld();
}  // namespace rt
