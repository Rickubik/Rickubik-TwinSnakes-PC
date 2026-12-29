// What is left of a target as it breaks ("splashvr.c"): sixty four little plates out of the whole of its box (half of them
// with a bomb's, which has its fire), thrown apart, falling, and going out by flickers in the last of their second and a
// half. The disc's were a picture each, coarse and grey at the edge: here plates of light with a fine edge, turning as they
// fall and once off the floor (gfx/world_paint.h), as fine as the window.
#include "vr_core.h"

#include "../gfx/world_paint.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace rt::vr {
namespace {
constexpr int kLasts = 90, kFlickers = 34, kMost = 6;  // frames: the disc's 45 and 17 of thirty a second

struct Plate {
    float at[3], by[3], turn[3], spin[3], w, h;
};
struct Burst {
    std::vector<Plate> plates;
    float at[3] = {}, half[3] = {}, floor = 0;
    int age = 0;
};
std::vector<Burst> s_bursts;
u32 s_seed = 0x2545F491;

float any() {  // -1 to 1
    s_seed ^= s_seed << 13, s_seed ^= s_seed >> 17, s_seed ^= s_seed << 5;
    return float(s_seed >> 8) / 8388608.f - 1;
}
void across(const Plate& p, float (&u)[3], float (&v)[3]) {
    const float sx = std::sin(p.turn[0]), cx = std::cos(p.turn[0]), sy = std::sin(p.turn[1]), cy = std::cos(p.turn[1]),
                sz = std::sin(p.turn[2]), cz = std::cos(p.turn[2]);
    u[0] = cy * cz, u[1] = sz, u[2] = -sy * cz;
    v[0] = sy * sx - cy * sz * cx, v[1] = cz * cx, v[2] = cy * sx + sy * sz * cx;
}
}  // namespace

void burst(const float* at, const float* half, bool bomb) {
    if (s_bursts.size() >= size_t(kMost)) s_bursts.erase(s_bursts.begin());
    Burst b;
    std::copy(at, at + 3, b.at), std::copy(half, half + 3, b.half);
    b.floor = at[1] - half[1];
    b.plates.resize(bomb ? 32 : 64);
    for (Plate& p : b.plates) {
        for (int i = 0; i < 3; i++) {
            const float q = any();
            p.at[i] = at[i] + q * half[i];
            p.by[i] = q * 21 + any() * 9;  // (outwards from the middle)
            p.turn[i] = any() * 3.14f, p.spin[i] = any() * .19f;
        }
        p.by[1] = 17 + any() * 21;
        p.w = 42 + any() * 22, p.h = 42 + any() * 22;
    }
    s_bursts.push_back(std::move(b));
}
void burstsEnd() { s_bursts.clear(); }

// each frame; still while all else is
void burstsFrame(bool moves) {
    if (s_bursts.empty()) return;
    gfx::paintBegin(gfx::PaintOwner::VrBurst);
    for (Burst& b : s_bursts) {
        b.age += moves;
        const float t = float(b.age) / kLasts;
        if (b.age < 14) {  // the flash of it
            const float s = 1 - float(b.age) / 14, wide = std::max({b.half[0], b.half[1], b.half[2]}),
                        up[3] = {0, 1, 0};
            gfx::paintPoint(b.at, wide * (1.3f + 1.2f * (1 - s)), {.55f, 1.f, .82f, .50f * s});
            gfx::paintRing(b.at, wide * (1.f + 2.4f * (1 - s)), 26, {.62f, 1.f, .86f, .75f * s}, up);
        }
        for (size_t n = 0; n < b.plates.size(); n++) {
            Plate& p = b.plates[n];
            if (moves) {
                p.by[1] -= 2.1f;
                for (int i = 0; i < 3; i++) p.at[i] += p.by[i], p.turn[i] += p.spin[i];
                if (p.at[1] < b.floor + 14 && p.by[1] < 0 && p.at[1] > b.floor - 160) {
                    p.at[1] = b.floor + 14, p.by[1] *= -.34f, p.by[0] *= .62f, p.by[2] *= .62f;
                    for (float& s : p.spin) s *= .55f;
                }
            }
            float strong = 1 - .35f * t;
            if (const int left = kLasts - b.age;
                left < kFlickers) {  // (each by its own, softly: not the whole of it on and off)
                const float beat = .5f + .5f * std::sin(float(b.age) * .95f + float(n) * 2.4f);
                strong *= float(left) / kFlickers * (.35f + .65f * beat);
            }
            if (strong <= .01f) continue;
            float u[3], v[3], c[4][3];
            across(p, u, v);
            for (int i = 0; i < 3; i++) {
                c[0][i] = p.at[i] - u[i] * p.w - v[i] * p.h, c[1][i] = p.at[i] + u[i] * p.w - v[i] * p.h;
                c[2][i] = p.at[i] + u[i] * p.w + v[i] * p.h, c[3][i] = p.at[i] - u[i] * p.w + v[i] * p.h;
            }
            const float lit = .55f + .45f * std::fabs(u[0] * v[2] - u[2] * v[0]);  // (as it turns to the light above)
            const gfx::PaintColour body{.16f * lit, .50f * lit, .42f * lit, .62f * strong, .35f},
                edge{.66f, 1.f, .88f, .85f * strong};
            gfx::paintFlat(c[0], c[1], c[2], body, body, body), gfx::paintFlat(c[0], c[2], c[3], body, body, body);
            for (int k = 0; k < 4; k++) gfx::paintLine(c[k], c[(k + 1) & 3], 5, edge, edge);
        }
    }
    gfx::paintEnd(gfx::PaintOwner::VrBurst);
    std::erase_if(s_bursts, [](const Burst& b) { return b.age >= kLasts; });
}
}  // namespace rt::vr
