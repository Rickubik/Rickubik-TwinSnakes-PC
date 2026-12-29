// Snake in the player's camera's picture, worked out from distances alone (camera_style.cpp keepInPicture; tests/camera-frame).
// The camera looks past him, not at him: with a wall behind it comes close and up, and he falls below the picture; with a run
// to the side it is left behind, and he leaves it there.
#pragma once
#include <algorithm>
#include <cmath>

namespace rt {
// How far the camera goes to his side, units: `off` he is beside the way it looks (either sign), `far` ahead of it; `share` of
// `far` is as far beside as he may be
inline float towardHim(float off, float far, float share) {
    const float most = std::max(far, 100.f) * share;
    return off > most ? off - most : off < -most ? off + most : 0.f;
}
// That share, by the picture's own width: `across` is its horizontal scale (1 over the tangent of half its angle, 1.2 in 16:9 over
// the shoulder). Half of `far` there; less in a narrower picture (4:3), where half would put his head past the edge; never more
inline float besideShare(float across) { return across > 0.3f && across < 20.f ? std::min(0.5f, 0.6f / across) : 0.5f; }
// The same by turning it instead, radians (the sign of `off`), for where a wall keeps it from going there: how far past that share
// he is, half a right angle at the most
inline float turnToHim(float off, float far, float share) {
    const float at = std::atan2(off, std::max(far, 100.f)), most = std::atan(share);
    return std::clamp(at > most ? at - most : at < -most ? at + most : 0.f, -0.785f, 0.785f);
}
// How far below the middle of the picture something is, radians: `high` the camera over it, `far` away; it looks at a point
// `rise` below it, `flat` away
inline float belowMiddle(float high, float far, float rise, float flat) {
    return std::atan2(high, far) - std::atan2(rise, flat);
}
// The camera looking `down` radians lower: how far below it the point it looks at is then (75 degrees at the most)
inline float lookLower(float rise, float flat, float down) {
    return down <= 0.f ? rise : std::tan(std::min(std::atan2(rise, flat) + down, 1.31f)) * flat;
}
}  // namespace rt
