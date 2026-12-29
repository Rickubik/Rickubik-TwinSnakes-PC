// VR Missions: what else the disc's rooms have to be seen and the game has nothing for, painted (gfx/world_paint.h) by the
// numbers its scripts give: the wisp that comes up from the ground ("smoke.c"), the rows of red lamps the infrared sensors
// stand on ("lamp.c"), and the glass that takes three rounds before it goes ("vrglass.c"). (The snow is the heliport's own,
// which the converter keeps.) The disc's ticks are thirtieths of a second.
#include "vr_core.h"

#include "../gfx/world_paint.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace rt::vr {
namespace {
constexpr u32 kSmoke = 0x170C, kGlass = 0x49D2, kLamp = 0x1AD3;
constexpr int kGlassHolds = 3, kLampRow = 48;  // rounds; lamps in a row, whatever its length
constexpr float kFar = 16000;

u32 s_seed = 0x6C8E9CF5;
float any() {  // 0 to 1
    s_seed ^= s_seed << 13, s_seed ^= s_seed >> 17, s_seed ^= s_seed << 5;
    return float(s_seed >> 8) / 16777216.f;
}
const Thing* thing(u32 kind) {
    for (const Thing& t : mission()->things)
        if (t.kind == kind) return &t;
    return nullptr;
}

// --- the steam of the puddle in the snow: a thin tongue of it, brightest low down, a man's waist high; it comes, stays a
// second and goes, again and again
void wisp(const float* at, bool moves) {
    constexpr int kWaits = 200, kComes = 256, kStays = 60, kPuffs = 26;
    static u32 t = 0;
    t += moves;
    const int n = int(t % u32(kWaits + 2 * kComes + kStays)) - kWaits;
    if (n <= 0) return;
    const float strong = n < kComes            ? float(n) / kComes
                         : n < kComes + kStays ? 1
                                               : 1 - float(n - kComes - kStays) / kComes;
    for (int k = 0; k < kPuffs; k++) {
        const float up = std::fmod(float(k) / kPuffs + float(t) / 118, 1.f),
                    lean =
                        std::sin(float(t) * .021f + up * 2.6f) * 150 * up + std::sin(float(k) * 2.4f) * 70 * (1 - up);
        const float wide = 95 + 80 * std::sin(3.14159f * std::min(1.f, up * 1.3f)),
                    p[3] = {at[0] + lean, at[1] + 30 + 960 * up, at[2] + std::cos(float(k) * 1.7f) * 60};
        const float a = strong * .30f * std::min(1.f, up * 9) * (1 - up) * (1 - .35f * up);
        gfx::paintPoint(p, wide, {.80f, .93f, .93f, a, .8f});
    }
}

// --- the rows of lamps: up both walls and along the floor where each sensor stands
void lampRow(const float* from, const float* to, const float* across, const float* out) {
    constexpr gfx::PaintColour kDark{.09f, .012f, .01f, .92f, .5f}, kLit{.50f, .13f, .10f, .95f, .6f};
    float step[3], a[3];
    for (int i = 0; i < 3; i++) step[i] = (to[i] - from[i]) / kLampRow, a[i] = from[i] + out[i] * 8;
    for (int k = 0; k < kLampRow; k++) {
        float c[6][3];
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 6; j++)
                c[j][i] = a[i] + step[i] * (float(k) + (j < 3 ? .10f : .90f)) + across[i] * float(j % 3 - 1) * 62;
        gfx::paintFlat(c[0], c[1], c[4], kDark, kLit, kLit), gfx::paintFlat(c[0], c[4], c[3], kDark, kLit, kDark);
        gfx::paintFlat(c[1], c[2], c[5], kLit, kDark, kDark), gfx::paintFlat(c[1], c[5], c[4], kLit, kDark, kLit);
    }
}
void lamps() {
    float p[3];
    if (!snakePos(p)) return;
    for (const Beam& b : mission()->beams) {
        if (std::fabs(b.at[2] - p[2]) > kFar) continue;
        const float up = float(b.up), z[3] = {0, 0, 1};
        const float l0[3] = {b.at[0], b.at[1], b.at[2]}, l1[3] = {b.at[0], b.at[1] + up, b.at[2]},
                    r0[3] = {b.x1, b.at[1], b.at[2]}, r1[3] = {b.x1, b.at[1] + up, b.at[2]};
        const float right[3] = {1, 0, 0}, left[3] = {-1, 0, 0}, above[3] = {0, 1, 0};
        lampRow(l0, l1, z, right), lampRow(r0, r1, z, left), lampRow(l0, r0, z, above);
    }
}

// --- the glass
struct Pane {
    float at[3] = {}, half[3] = {};
    int left = 0, cool = 0;
    std::vector<std::array<float, 5>> cracks;  // on it: from, to (-1 to 1), how strong
};
Pane s_pane[kMaxGlass];
int s_panes = 0;

// where on it he is aiming, or else somewhere about its middle
void crack(Pane& p) {
    float u = .5f * any() - .25f, v = .5f * any() - .25f, eye[3], ahead[3];
    if (gfx::paintView(eye, ahead) && std::fabs(ahead[2]) > .01f) {
        const float t = (p.at[2] - eye[2]) / ahead[2], x = (eye[0] + ahead[0] * t - p.at[0]) / p.half[0],
                    y = (eye[1] + ahead[1] * t - p.at[1]) / p.half[1];
        if (t > 0 && std::fabs(x) < .97f && std::fabs(y) < .97f) u = x, v = y;
    }
    constexpr int kRays = 19, kSteps = 5;
    const float wide = p.half[1] / p.half[0];
    float was[kRays][2], last[2] = {};
    for (int s = 0; s <= kSteps; s++)
        for (int r = 0; r < kRays; r++) {
            const float turn = (float(r) + .55f * any()) * 6.2832f / kRays,
                        far = s ? .035f * std::pow(2.35f, float(s)) * (.75f + .5f * any()) : .012f;
            const float q[2] = {std::clamp(u + std::cos(turn) * far * wide, -1.f, 1.f),
                                std::clamp(v + std::sin(turn) * far, -1.f, 1.f)};
            const bool ends = s && (std::fabs(was[r][0]) >= 1 || std::fabs(was[r][1]) >= 1);
            if (s && !ends && (s < 3 || any() < .8f))
                p.cracks.push_back({was[r][0], was[r][1], q[0], q[1], 1.f - .13f * float(s)});
            if (r && s && s < 5 && any() < .62f)
                p.cracks.push_back({last[0], last[1], q[0], q[1], .62f - .08f * float(s)});
            last[0] = q[0], last[1] = q[1];
            if (!ends) was[r][0] = q[0], was[r][1] = q[1];
        }
}
void glassPaint(const Pane& p) {
    const auto on = [&](float u, float v, float (&to)[3]) {
        to[0] = p.at[0] + u * p.half[0], to[1] = p.at[1] + v * p.half[1], to[2] = p.at[2] + p.half[2];
    };
    const auto band = [&](float u0, float v0, float u1, float v1, float lean, const gfx::PaintColour& low,
                          const gfx::PaintColour& high) {
        float c[4][3];
        on(u0, v0, c[0]), on(u1, v0, c[1]), on(std::min(1.f, u1 + lean), v1, c[2]),
            on(std::min(1.f, u0 + lean), v1, c[3]);
        gfx::paintFlat(c[0], c[1], c[2], low, low, high), gfx::paintFlat(c[0], c[2], c[3], low, high, high);
    };
    const float worn = float(kGlassHolds - p.left) / kGlassHolds;  // (whiter with each)
    const gfx::PaintColour body{.13f + .08f * worn, .20f + .09f * worn, .20f + .09f * worn, .40f + .12f * worn, .45f},
        foot{.30f, .42f, .42f, .46f, .55f};
    band(-1, -.72f, 1, 1, 0, body, body), band(-1, -1, 1, -.72f, 0, foot, body);
    const gfx::PaintColour shine{.55f, .75f, .75f, .11f};
    band(-.80f, -1, -.42f, 1, .55f, shine, shine), band(-.30f, -1, -.20f, 1, .55f, shine, shine);
    constexpr float kRim[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (int k = 0; k < 4; k++) {
        float a[3], b[3];
        on(kRim[k][0], kRim[k][1], a), on(kRim[(k + 1) & 3][0], kRim[(k + 1) & 3][1], b);
        gfx::paintLine(a, b, 12, {.60f, .85f, .84f, .75f});
    }
    for (const auto& c : p.cracks) {
        float a[3], b[3];
        on(c[0], c[1], a), on(c[2], c[3], b);
        gfx::paintLine(a, b, 7, {.80f, .95f, .94f, .85f * c[4]});
    }
}
void glassHit(Guest& g, Pane& p, bool goes) {
    if (!p.left || p.cool) return;
    p.cool = 6, p.left = goes ? 0 : p.left - 1;
    const int i = int(&p - s_pane);
    logf("vr", "glass %d: %d left", i, p.left);
    if (p.left) {
        crack(p);
        g.call(A.seAt, {78, g.floats({p.at[0], p.at[1], p.at[2], 1}), 1});
        return;
    }
    p.cracks.clear();
    burst(p.at, p.half, false), burst(p.at, p.half, false);
    sound(kRoomSounds, kTargetDown, nullptr, .6f);
    g.call(A.seAt, {78, g.floats({p.at[0], p.at[1], p.at[2], 1}), 1});
    glassFree(g, i);
}
}  // namespace

void airStart(Guest& g) {
    s_panes = 0;
    for (const Thing& t : mission()->things) {
        if (t.kind != kGlass || s_panes >= kMaxGlass) continue;
        Pane& p = s_pane[s_panes];
        p = {};
        for (size_t i = 0; i < 3; i++)
            p.at[i] = float(t.opt('p', i)),
            p.half[i] = std::max(75.f, float(t.opt('s', i)));  // (never thinner than 150)
        p.left = kGlassHolds;
        glassBorn(g, s_panes++, p.at, p.half);
    }
}
void airEnd(Guest& g) {
    for (int i = 0; i < s_panes; i++)
        if (s_pane[i].left) glassFree(g, i);
    s_panes = 0;
}
// (called from the game's own look for who touches whom: what it does to it, next frame)
static int s_struck[kMaxGlass] = {};
void glassTouched(int i, bool blast) {
    if (i >= 0 && i < s_panes) s_struck[i] = blast ? 2 : std::max(s_struck[i], 1);
}
void glassBlast(const float* at, float reach) {
    for (int i = 0; i < s_panes; i++) {
        float far = 0;
        for (int k = 0; k < 3; k++) far = std::max(far, std::fabs(at[k] - s_pane[i].at[k]) - s_pane[i].half[k]);
        if (far < reach) glassTouched(i, true);
    }
}

void airFrame(Guest& g, bool moves) {
    if (!mission()) return;
    const Thing *smokes = thing(kSmoke), *lit = thing(kLamp);
    if (!smokes && !lit && !s_panes) return;
    for (int i = 0; i < s_panes && moves; i++) {
        if (s_pane[i].cool) s_pane[i].cool--;
        if (const int how = std::exchange(s_struck[i], 0)) glassHit(g, s_pane[i], how == 2);
    }
    gfx::paintBegin(gfx::PaintOwner::VrAir);
    if (lit) lamps();
    for (int i = 0; i < s_panes; i++)
        if (s_pane[i].left) glassPaint(s_pane[i]);
    if (smokes) {
        const float* s = mission()->prog.shift;
        const float at[3] = {500 + s[0], s[1], 3500 + s[2]};
        wisp(at, moves);
    }
    gfx::paintEnd(gfx::PaintOwner::VrAir);
}
}  // namespace rt::vr
