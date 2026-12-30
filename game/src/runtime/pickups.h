// What lies there to be taken, as the camera mod's cameras show it (pickups.cpp)
#pragma once

#include "ctx.h"

namespace rt {
void pickupFlagsApply();  // cpu.cpp: the function that puts an item's models in place is looked in at
bool pickupPlaced(Ctx& c, u32 index);  // cpu.cpp fnEntry: that function was run here, with what the settings ask for
void pickupsSettle();  // savestate.cpp: before the memory is written, what of it is ours goes back
}  // namespace rt
