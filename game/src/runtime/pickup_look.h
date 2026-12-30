// How much higher an item is shown and how its own light goes (pickups.cpp)
#pragma once

#include <algorithm>
#include <cmath>

namespace rt {

inline constexpr float kPickupHeights = 1;  // as it comes: by its own height
inline constexpr float kPickupRoom = 900;  // how far up of it a ceiling matters
inline constexpr double kPickupBeat = 2;  // seconds from one rise of its light to the next
inline constexpr float kPickupGlow = 70;  // of 255, at most

// `half`: from the item's foot to its middle; `room`: from its middle to what is over it; both of the game's lengths
inline float pickupLift(float half, float room, float heights) {
    const float up = 2 * half * std::max(heights, 0.f);
    return std::clamp(up, 0.f, std::max(room - half - 40, 0.f));  // (its top and a little air stay under it)
}
inline float pickupGlow(double seconds) {
    return kPickupGlow * float(.5 - .5 * std::cos(seconds * 6.283185307179586 / kPickupBeat));
}

}  // namespace rt
