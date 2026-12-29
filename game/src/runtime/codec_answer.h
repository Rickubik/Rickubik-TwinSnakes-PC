#pragma once

#include "ctx.h"

namespace rt {

// a call rings and waits for an answer: one the game's codec got, or one a chase stopped (realtime_codec.cpp)
bool codecCallWaits();
// the codec's daemon, as it begins its frame (realtime_codec.cpp realtimeCodecFunctionEntry)
void codecCallTick(u32 daemon);
void codecCallForget();  // a save state was loaded

}  // namespace rt
