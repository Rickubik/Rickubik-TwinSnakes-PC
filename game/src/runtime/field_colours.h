// How strongly and in which colour each of the field mods' marks is painted: what the security cameras see, a claymore's
// area, a throw's way. Each has a switch, an opacity in percent and one of five colours of its own (settings.ini:
// camera_cones, claymore_guide, throw_guide, and each with _opacity and _colour).
#pragma once

#include <algorithm>
#include <cmath>

namespace rt {

struct FieldTint {
    float r, g, b;
};
inline constexpr const char* const kFieldColourWords[] = {"red", "yellow", "green", "blue", "white"};
inline constexpr const char* const kFieldColourNames[] = {"RED", "YELLOW", "GREEN", "BLUE", "WHITE"};
inline constexpr FieldTint kFieldTints[] = {
    {1, .13f, .09f}, {1, .85f, .2f}, {.25f, 1, .35f}, {.25f, .5f, 1}, {1, 1, 1}};
inline constexpr int kFieldColours = 5, kFieldOpacity = 30;  // (as they come)

inline FieldTint fieldTint(int colour) { return kFieldTints[std::clamp(colour, 0, kFieldColours - 1)]; }
inline FieldTint fieldPaler(FieldTint t, float by) {
    return {t.r + (1 - t.r) * by, t.g + (1 - t.g) * by, t.b + (1 - t.b) * by};
}
// deeper, as the camera that has him in sight: what little of the other colours is in it goes
inline FieldTint fieldDeeper(FieldTint t, float by) {
    const auto less = [&](float v) { return v < .5f ? v * (1 - by) : v; };
    return {less(t.r), less(t.g), less(t.b)};
}
// `base` is how much of it covers what is behind it as it comes (30%). More of them is as so many of it one over another:
// 0 nothing, 100 all but solid where it is strongest, and what fades towards its edge still does.
inline float fieldAlpha(float base, int percent) {
    if (percent <= 0 || base <= 0) return 0;
    return 1 - std::pow(1 - std::min(base, .995f), float(std::min(percent, 100)) / float(kFieldOpacity));
}

}  // namespace rt
