// What the letters, marks and icons drawn by the port are made of: strokes, thick lines between two points.
#pragma once
#include <algorithm>
#include <cmath>

namespace rt::gfx {

// how far (px, py) is from the stroke's middle line, (ax, ay) to (bx, by)
inline float strokeDistance(float px, float py, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    const float t = l2 > 0.f ? std::clamp(((px - ax) * dx + (py - ay) * dy) / l2, 0.f, 1.f) : 0.f;
    const float ex = px - (ax + t * dx), ey = py - (ay + t * dy);
    return std::sqrt(ex * ex + ey * ey);
}

}  // namespace rt::gfx
