// The cigarettes in a mission: a thread of smoke from the one in his mouth, a mouthful of it let out now and then, and the
// ember that glows as he draws. The game's own smoke is a picture of the story's stages, which these rooms have not:
// painted here (gfx/world_paint.h). What it is good for, the infrared beams seen, is in vr_targets.cpp.
#include "vr_core.h"
#include "vr_player.h"

#include "../gfx/world_paint.h"

#include <algorithm>
#include <cmath>

namespace rt::vr {
namespace {
constexpr int kCigarettes = 17, kPuffs = 72;
constexpr u32 kHead = 12;
// from the head's bone, in his own directions: up, and the way he faces
constexpr float kTipUp = 105, kTipOut = 215, kMouthOut = 150;
constexpr int kBreath = 270, kDraws = 50,
              kLetsOut = 26;  // frames: from one to the next, how long he draws and lets out

struct Puff {
    float at[3] = {}, by[3] = {}, radius = 0, grows = 0, strong = 0;
    int age = 0, lasts = 0;
} s_puff[kPuffs];
int s_next = 0, s_t = 0;
u32 s_seed = 0x51F15EED;

float either(float to) {
    s_seed ^= s_seed << 13, s_seed ^= s_seed >> 17, s_seed ^= s_seed << 5;
    return (float(s_seed >> 8) / 8388608.f - 1) * to;
}
void puff(const float at[3], const float by[3], float radius, float grows, float strong, int lasts) {
    Puff& p = s_puff[s_next];
    s_next = (s_next + 1) % kPuffs;
    for (int i = 0; i < 3; i++) p.at[i] = at[i], p.by[i] = by[i];
    p.radius = radius, p.grows = grows, p.strong = strong, p.age = 0, p.lasts = lasts;
}
}  // namespace

// each frame of a mission under way; still while all else is
void smokeFrame(bool moves) {
    const u32 a = snake(), r = record();
    const bool smokes = a && r && rs16(r + kItemNow) == kCigarettes && now.player == kSnakeHimself && inRam(rd32(a));
    if (!smokes) {
        s_t = 0;
        if (std::none_of(std::begin(s_puff), std::end(s_puff), [](const Puff& p) { return p.age < p.lasts; })) return;
    }
    gfx::paintBegin(gfx::PaintOwner::VrSmoke);
    if (smokes) {
        const float turn = float(rs16(a + kSnakeFacing) & 4095) * 0.0015339808f,
                    out[2] = {std::sin(turn), std::cos(turn)};
        const float none[3] = {};
        float head[3];
        onBone(kHead, none, head);
        const float tip[3] = {head[0] + out[0] * kTipOut, head[1] + kTipUp, head[2] + out[1] * kTipOut};
        const int breath = s_t % kBreath;
        s_t += moves;
        const bool draws = breath < kDraws;
        if (moves && s_t % (draws ? 5 : 2) == 0) {
            const float by[3] = {either(.7f), 6.5f + either(.8f), either(.7f)};
            puff(tip, by, 11, .60f, .21f, 84);
        }
        if (const int k = breath - kDraws - 14; moves && k >= 0 && k < kLetsOut && k % 2 == 0) {
            const float mouth[3] = {head[0] + out[0] * kMouthOut, head[1] + kTipUp - 12, head[2] + out[1] * kMouthOut};
            const float quick = 15.f - .22f * float(k),
                        by[3] = {out[0] * quick + either(1.6f), 1.2f + either(1.2f), out[1] * quick + either(1.6f)};
            puff(mouth, by, 20, 2.3f, .11f, 105);
        }
        const float glow =
            draws ? .5f + .5f * std::sin(float(breath) * 3.14159f / kDraws) : .34f + .06f * std::sin(float(s_t) * .21f);
        gfx::paintPoint(tip, 40, {1.f, .34f, .08f, .8f * glow}),
            gfx::paintPoint(tip, 13, {1.f, .80f, .48f, std::min(1.f, 1.5f * glow)});
    }
    for (Puff& p : s_puff) {
        if (p.age >= p.lasts) continue;
        const float t = float(p.age) / float(p.lasts);
        p.age += moves;
        for (int i = 0; moves && i < 3; i++) {
            p.at[i] += p.by[i];
            p.by[i] = i == 1 ? p.by[i] + (5.f - p.by[i]) * .03f : p.by[i] * .955f + either(.16f);
        }
        if (moves) p.radius += p.grows;
        const float strong = p.strong * std::min(1.f, t * 8) * (1 - t) * (1 - t);
        gfx::paintPoint(p.at, p.radius, {.74f, .80f, .80f, strong, .35f});
    }
    gfx::paintEnd(gfx::PaintOwner::VrSmoke);
}
}  // namespace rt::vr
