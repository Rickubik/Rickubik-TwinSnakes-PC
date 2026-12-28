// Light painted into the game's world (world_paint.h). Everything is turned here into triangles in the picture's own space,
// with the view, the projection and the place on the screen the world was just drawn with, and drawn once the world of a
// picture is complete: before its first flat draw (the HUD), or at its copy. As the heliport's snow (gx_night_sky.cpp).
#include "world_paint.h"

#include "gx_bridge_internal.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace aurora::gx::fifo {
void scene_scale(float& x, float& y) noexcept;  // command_processor.cpp
}
namespace rt::gfx {
namespace {
struct Vertex {
    float at[4];      // the world's until it is sent, then the picture's
    float uv[2], kind, hard;
    float colour[4];  // (already times its strength; the last: how much it covers)
};
static_assert(sizeof(Vertex) == 48);
enum Kind { kFlat, kPoint, kStar, kBand, kHexagon, kBackdrop };

struct Behind {
    Backdrop what = Backdrop::None, to = Backdrop::None;
    float mix = 0, strength = 0;
    bool covers = false;
    u64 at = ~0ull;
} s_behind;

struct Sheet {
    std::vector<Vertex> now, next;
    u64 at = ~0ull;
};
std::array<Sheet, size_t(PaintOwner::Count)> s_sheets;
Sheet* s_open = nullptr;

struct Show {  // a point: its corners are put around it when the view is known
    float at[3], radius, turn;
    Vertex v;
};
struct Band {
    float a[3], b[3], width;
    Vertex va, vb;
};
struct Flare {
    float at[3], drift[2], strong;
};
struct Extra {
    std::vector<Flare> flares, nextFlares;
    std::vector<Show> points, nextPoints;
    std::vector<Band> bands, nextBands;
};
std::array<Extra, size_t(PaintOwner::Count)> s_extra;
Extra* s_openExtra = nullptr;

Vertex vertex(const float at[3], const PaintColour& c, float u, float v, Kind kind, float hard = 0) {
    return {{at[0], at[1], at[2], 1}, {u, v}, float(kind), hard, {c.r * c.a, c.g * c.a, c.b * c.a, c.a * (1 - c.light)}};
}
}  // namespace

static float s_eye[3], s_ahead[3];
static bool s_viewed = false;
bool paintView(float eye[3], float ahead[3]) {
    std::copy(s_eye, s_eye + 3, eye), std::copy(s_ahead, s_ahead + 3, ahead);
    return s_viewed;
}
void paintBegin(PaintOwner who) {
    s_open = &s_sheets[size_t(who)], s_openExtra = &s_extra[size_t(who)];
    s_open->next.clear(), s_openExtra->nextPoints.clear(), s_openExtra->nextBands.clear(), s_openExtra->nextFlares.clear();
}
void paintEnd(PaintOwner who) {
    if (s_open != &s_sheets[size_t(who)]) return;
    s_open->now.swap(s_open->next), s_openExtra->points.swap(s_openExtra->nextPoints), s_openExtra->bands.swap(s_openExtra->nextBands), s_openExtra->flares.swap(s_openExtra->nextFlares);
    s_open->at = gx_impl::s_frames;
    s_open = nullptr, s_openExtra = nullptr;
}
void paintPoint(const float at[3], float radius, const PaintColour& c, float hard) {
    if (s_openExtra) s_openExtra->nextPoints.push_back({{at[0], at[1], at[2]}, radius, 0, vertex(at, c, 0, 0, kPoint, hard)});
}
void paintFlare(const float at[3], const float drift[2], float strong) {
    if (s_openExtra) s_openExtra->nextFlares.push_back({{at[0], at[1], at[2]}, {drift[0], drift[1]}, strong});
}
void paintStar(const float at[3], float radius, const PaintColour& c, float turn) {
    if (s_openExtra) s_openExtra->nextPoints.push_back({{at[0], at[1], at[2]}, radius, turn, vertex(at, c, 0, 0, kStar)});
}
void paintLine(const float a[3], const float b[3], float width, const PaintColour& ca, const PaintColour& cb) {
    if (s_openExtra) s_openExtra->nextBands.push_back({{a[0], a[1], a[2]}, {b[0], b[1], b[2]}, width, vertex(a, ca, 0, 0, kBand), vertex(b, cb, 0, 0, kBand)});
}
void paintLine(const float a[3], const float b[3], float width, const PaintColour& c, float ends) {
    PaintColour e = c;
    e.a *= ends;
    if (ends >= 1) return paintLine(a, b, width, c, c);
    float m[3];
    for (int i = 0; i < 3; i++) m[i] = (a[i] + b[i]) / 2;
    paintLine(a, m, width, e, c), paintLine(m, b, width, c, e);
}
void paintRing(const float at[3], float radius, float width, const PaintColour& c, const float up[3]) {
    // two directions across `up`
    const float n = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    if (n < 1e-6f || radius <= 0) return;
    const float w[3] = {up[0] / n, up[1] / n, up[2] / n}, t[3] = {std::fabs(w[1]) < .9f ? 0.f : 1.f, std::fabs(w[1]) < .9f ? 1.f : 0.f, 0.f};
    float x[3] = {t[1] * w[2] - t[2] * w[1], t[2] * w[0] - t[0] * w[2], t[0] * w[1] - t[1] * w[0]};
    const float m = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    for (float& f : x) f /= m;
    const float y[3] = {w[1] * x[2] - w[2] * x[1], w[2] * x[0] - w[0] * x[2], w[0] * x[1] - w[1] * x[0]};
    constexpr int kSides = 64;
    float last[3];
    for (int i = 0; i <= kSides; i++) {
        const float a = float(i) * 6.2831853f / kSides, s = std::sin(a) * radius, k = std::cos(a) * radius;
        const float p[3] = {at[0] + x[0] * k + y[0] * s, at[1] + x[1] * k + y[1] * s, at[2] + x[2] * k + y[2] * s};
        if (i) paintLine(last, p, width, c, c);
        std::copy(p, p + 3, last);
    }
}
void paintBackdrop(Backdrop what, Backdrop to, float mix, float strength, bool covers) { s_behind = {what, to, mix, strength, covers, gx_impl::s_frames}; }
void paintFlat(const float a[3], const float b[3], const float c[3], const PaintColour& ca, const PaintColour& cb, const PaintColour& cc) {
    if (!s_open) return;
    s_open->next.push_back(vertex(a, ca, 0, 0, kFlat)), s_open->next.push_back(vertex(b, cb, 0, 0, kFlat)), s_open->next.push_back(vertex(c, cc, 0, 0, kFlat));
}

namespace gx_impl {
namespace {
struct Payload {
    aurora::gfx::Range verts;
    u32 count, reversedZ;
    float vp[6], scale[2];
    u32 whole;  // the whole picture, not the world's part of it
};
aurora::gfx::DrawTypeId s_type = aurora::gfx::InvalidDrawType;
u32 s_world = 0, s_worldBefore[4] = {}, s_pass = 0;
u32 s_flats = 0, s_flatsBefore[4] = {};  // runs of flat draws (the HUD's kind) in the picture, and in the one before
bool s_flat = false;
bool s_done = false;
float s_proj[6] = {}, s_vp[6] = {};

const std::string kShader = std::string(R"(
struct VIn { @location(0) pos: vec4<f32>, @location(1) uv: vec4<f32>, @location(2) colour: vec4<f32> };
struct VOut { @builtin(position) pos: vec4<f32>, @location(0) uv: vec4<f32>, @location(1) colour: vec4<f32> };
struct U { k: vec4<f32> };
@group(0) @binding(0) var<uniform> u: U;

@vertex
fn vs_main(i: VIn) -> VOut {
    var o: VOut;
    o.pos = vec4<f32>(i.pos.xy * u.k.xy, i.pos.zw);
    o.uv = i.uv;
    o.colour = i.colour;
    return o;
}

// --- the backdrops -------------------------------------------------------------------------------------------------
fn hash(p: vec2<f32>) -> f32 {
    var q = fract(p.xyx * 0.1031);
    q = q + dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
fn noise(p: vec2<f32>) -> f32 {
    let c = floor(p);
    let f = fract(p);
    let s = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(c), hash(c + vec2<f32>(1.0, 0.0)), s.x), mix(hash(c + vec2<f32>(0.0, 1.0)), hash(c + vec2<f32>(1.0, 1.0)), s.x), s.y);
}
fn seg(p: vec2<f32>, a: vec2<f32>, b: vec2<f32>) -> f32 {
    let d = b - a;
    return length(p - a - d * clamp(dot(p - a, d) / dot(d, d), 0.0, 1.0));
}
// a line `w` wide `d` from here, `e` soft
fn ink(d: f32, w: f32, e: f32) -> f32 { return 1.0 - smoothstep(w, w + e, d); }

// a made-up letter in its cell (0..1): four to six strokes of eleven
fn letter(f: vec2<f32>, code: f32, w: f32, e: f32) -> f32 {
    let q = vec2<f32>(f.x, f.y);
    var d = 9.0;
    let k = vec2<f32>(code, code * 1.7 + 3.0);
    if (hash(k + 0.13) > 0.42) { d = min(d, seg(q, vec2<f32>(0.20, 0.20), vec2<f32>(0.80, 0.20))); }
    if (hash(k + 1.37) > 0.45) { d = min(d, seg(q, vec2<f32>(0.20, 0.48), vec2<f32>(0.80, 0.48))); }
    if (hash(k + 2.71) > 0.62) { d = min(d, seg(q, vec2<f32>(0.20, 0.80), vec2<f32>(0.80, 0.80))); }
    if (hash(k + 3.31) > 0.62) { d = min(d, seg(q, vec2<f32>(0.22, 0.20), vec2<f32>(0.22, 0.80))); }
    if (hash(k + 4.93) > 0.55) { d = min(d, seg(q, vec2<f32>(0.78, 0.20), vec2<f32>(0.78, 0.55))); }
    if (hash(k + 5.77) > 0.52) { d = min(d, seg(q, vec2<f32>(0.50, 0.12), vec2<f32>(0.50, 0.84))); }
    if (hash(k + 6.11) > 0.50) { d = min(d, seg(q, vec2<f32>(0.72, 0.48), vec2<f32>(0.28, 0.86))); }
    if (hash(k + 7.53) > 0.70) { d = min(d, seg(q, vec2<f32>(0.40, 0.55), vec2<f32>(0.80, 0.86))); }
    return ink(d, w, e);
}
fn rain(p: vec2<f32>, t: f32, size: f32, seed: f32, px: f32) -> vec3<f32> {
    let g = p / size;
    let col = floor(g.x);
    let row = floor(g.y);
    let a = hash(vec2<f32>(col, seed));
    let b = hash(vec2<f32>(col, seed + 7.0));
    let len = 9.0 + 16.0 * b;
    let period = len + 6.0 + 22.0 * hash(vec2<f32>(col, seed + 3.0));
    let head = t * (3.0 + 7.0 * a) + period * hash(vec2<f32>(col, seed + 11.0));
    let behind = fract((head - row) / period) * period;
    let body = clamp(1.0 - behind / len, 0.0, 1.0);
    if (body <= 0.0) { return vec3<f32>(0.0); }
    let c = vec2<f32>(col, row);
    let turn = floor(t * (0.4 + 3.0 * hash(c + seed)) + 9.0 * hash(c + 5.0));
    let f = fract(g);
    let e = px / size;
    let on = letter(f, turn + 31.0 * hash(c + seed + 0.5), 0.035, 0.020 + e) + 0.30 * letter(f, turn + 31.0 * hash(c + seed + 0.5), 0.05, 0.16);
    let lit = select(0.0, 1.0, behind < 1.0);
    let hue = mix(vec3<f32>(0.04, 0.62, 0.24), vec3<f32>(0.72, 1.0, 0.82), lit);
    return hue * on * (0.16 + 0.84 * body * body) * mix(0.75, 1.5, lit);
}
fn blueWay(p: vec2<f32>, t: f32, px: f32) -> vec3<f32> {
    let y = p.y + 0.06;
    let near = max(abs(y), 0.004);
    let z = 0.42 / near;
    let x = p.x * z;
    let e = px * z * 1.4;
    let fade = exp(-z * 0.16) * smoothstep(0.004, 0.05, near);
    let gx = abs(fract(x * 1.1 + 0.5) - 0.5) / 1.1;
    let gz = abs(fract(z * 0.62 + t * 0.42) - 0.5) / 0.62;
    let depthSoft = px * z * z * 3.2;
    var a = ink(gx, 0.006, 0.010 + e) + ink(gz, 0.008, 0.012 + depthSoft) * 0.8;
    // lights that run along the lines
    let lane = floor(x * 1.1 + 0.5);
    let run = fract(z * 0.055 + t * (0.05 + 0.09 * hash(vec2<f32>(lane, sign(y) + 2.0))) + hash(vec2<f32>(lane, 4.0 + sign(y))));
    let pulse = ink(gx, 0.012, 0.05 + e) * smoothstep(0.86, 1.0, run) * 2.2;
    var c = vec3<f32>(0.05, 0.30, 0.86) * a * fade + vec3<f32>(0.30, 0.80, 1.0) * pulse * fade;
    c = c + vec3<f32>(0.03, 0.16, 0.42) * exp(-abs(y) * 7.0) * 0.8 + vec3<f32>(0.004, 0.016, 0.05);
    // dust of data in between
    for (var k = 0; k < 2; k = k + 1) {
        let s = 0.16 + 0.10 * f32(k);
        let q = (p + vec2<f32>(t * (0.010 + 0.012 * f32(k)), t * 0.006)) / s;
        let id = floor(q);
        let at = vec2<f32>(0.2 + 0.6 * hash(id + 3.0), 0.2 + 0.6 * hash(id + 8.0));
        let d = length(fract(q) - at) * s;
        c = c + vec3<f32>(0.25, 0.62, 1.0) * (ink(d, 0.0012, px * 1.5) + 0.25 * ink(d, 0.0, 0.014)) * step(0.55, hash(id + 1.0)) * (0.35 + 0.65 * sin(t * 1.3 + 40.0 * hash(id)) * sin(t * 1.3 + 40.0 * hash(id)));
    }
    return c;
}
)") + std::string(R"(
fn hexagons(p: vec2<f32>, t: f32, px: f32) -> vec3<f32> {
    let size = 0.135;
    let q = p / size;
    let r = vec2<f32>(1.7320508, 1.0);
    let h = r * 0.5;
    let a = (q / r - floor(q / r)) * r - h;
    let b = ((q - h) / r - floor((q - h) / r)) * r - h;
    var g = b;
    if (dot(a, a) < dot(b, b)) { g = a; }
    let id = round((q - g) * 4.0);
    let s = abs(g);
    let edge = 0.5 - max(s.x * 0.8660254 + s.y * 0.5, s.y);
    let e = px / size;
    let n = noise(id * 0.09 + vec2<f32>(t * 0.13, -t * 0.09));
    let one = hash(id);
    let beat = smoothstep(0.93, 1.0, sin(t * (0.35 + 0.5 * one) + one * 60.0) * 0.5 + 0.5);
    let line = ink(edge, 0.010, 0.014 + e);
    let inner = ink(abs(edge - 0.09), 0.004, 0.010 + e) * beat;
    let tide = smoothstep(0.42, 0.86, n);
    var c = vec3<f32>(0.03, 0.42, 0.46) * line * (0.16 + 0.95 * tide);
    c = c + vec3<f32>(0.10, 0.85, 0.80) * inner * 0.75 + vec3<f32>(0.05, 0.36, 0.40) * beat * (0.10 + 0.55 * edge) * 0.8;
    let turn = fract(t * 0.045);
    let wave = abs(length(p - vec2<f32>(0.35, -0.2)) - turn * 3.4);
    c = c + vec3<f32>(0.30, 1.0, 0.92) * line * exp(-wave * wave * 90.0) * (1.0 - turn) * 0.9;
    return c + vec3<f32>(0.002, 0.012, 0.014);
}
fn radarMap(p: vec2<f32>, t: f32, px: f32) -> vec3<f32> {
    let m = p * 1.5 + vec2<f32>(t * 0.012, t * 0.007);
    let n = noise(m) * 0.6 + noise(m * 2.1 + 9.0) * 0.28 + noise(m * 4.3 - 5.0) * 0.12;
    let lv = n * 11.0;
    let slope = 11.0 * 2.6;
    let d = abs(fract(lv) - 0.5) / slope;
    let big = step(0.5, fract(floor(lv + 0.5) * 0.25 + 0.01) * 4.0);
    let line = 1.0 - smoothstep(0.0, 0.0018 + px * 1.4, 0.5 / slope - d);
    let c0 = vec2<f32>(0.42, 0.10);
    let v = p - c0;
    let r = length(v);
    let ang = atan2(v.y, v.x);
    let sweep = fract((ang + t * 0.75) / 6.2831853);
    let trail = pow(1.0 - sweep, 5.0);
    let rings = ink(abs(fract(r * 3.2 + 0.5) - 0.5) / 3.2, 0.0006, px * 1.5) * exp(-r * 0.9);
    let cross = (ink(abs(v.x), 0.0005, px * 1.5) + ink(abs(v.y), 0.0005, px * 1.5)) * 0.35 * exp(-r * 0.7);
    var c = vec3<f32>(0.05, 0.52, 0.26) * line * (0.22 + 0.12 * big + 1.1 * trail * exp(-r * 0.55));
    c = c + vec3<f32>(0.06, 0.60, 0.34) * (rings * 0.55 + cross) + vec3<f32>(0.02, 0.26, 0.13) * trail * exp(-r * 0.8) * 0.75;
    let cell = floor(p * 3.1 + 40.0);
    let at = (cell - 40.0 + 0.2 + 0.6 * vec2<f32>(hash(cell), hash(cell + 7.0))) / 3.1;
    let w = at - c0;
    let since = fract((atan2(w.y, w.x) + t * 0.75) / 6.2831853);
    let blip = length(p - at);
    c = c + vec3<f32>(0.75, 1.0, 0.80) * (ink(blip, 0.0035, px * 2.0) + 0.35 * ink(blip, 0.0, 0.030)) * step(0.80, hash(cell + 2.0)) * pow(1.0 - since, 7.0);
    return c + vec3<f32>(0.001, 0.010, 0.005);
}
)") + std::string(R"(
fn strands(p: vec2<f32>, t: f32, px: f32, tall: f32, waves: f32, lean: f32, seed: f32) -> vec3<f32> {
    let q = vec2<f32>(p.x + lean * p.y, p.y);
    let turn = q.x * waves + t * 0.55 + seed;
    let a = sin(turn);
    let b = sin(turn + 2.35);
    let za = cos(turn);
    let zb = cos(turn + 2.35);
    let bend = 1.0 / sqrt(1.0 + (tall * waves * za) * (tall * waves * za));
    let bendB = 1.0 / sqrt(1.0 + (tall * waves * zb) * (tall * waves * zb));
    let da = abs(q.y - tall * a) * bend;
    let db = abs(q.y - tall * b) * bendB;
    let wa = 0.0030 + 0.0030 * (za * 0.5 + 0.5);
    let wb = 0.0030 + 0.0030 * (zb * 0.5 + 0.5);
    let step1 = 0.18 / waves * 3.0;
    let k = floor(q.x / step1 + 0.5);
    let kx = k * step1;
    let kt = kx * waves + t * 0.55 + seed;
    let ya = tall * sin(kt);
    let yb = tall * sin(kt + 2.35);
    let rung = ink(abs(q.x - kx), 0.0010, px * 1.6) * step(min(ya, yb), q.y) * step(q.y, max(ya, yb));
    let half = step((ya + yb) * 0.5, q.y);
    let ends = ink(length(q - vec2<f32>(kx, ya)), 0.0060, px * 2.0) * (0.35 + 0.65 * (cos(kt) * 0.5 + 0.5)) + ink(length(q - vec2<f32>(kx, yb)), 0.0060, px * 2.0) * (0.35 + 0.65 * (cos(kt + 2.35) * 0.5 + 0.5));
    var c = vec3<f32>(0.10, 0.80, 0.72) * (ink(da, wa, px * 1.5) * (0.28 + 0.72 * (za * 0.5 + 0.5)) + 0.22 * exp(-da * 34.0));
    c = c + vec3<f32>(0.30, 0.52, 1.0) * (ink(db, wb, px * 1.5) * (0.28 + 0.72 * (zb * 0.5 + 0.5)) + 0.22 * exp(-db * 34.0));
    c = c + mix(vec3<f32>(0.10, 0.60, 0.60), vec3<f32>(0.24, 0.42, 0.86), half) * rung * 0.55 + vec3<f32>(0.70, 1.0, 0.96) * ends * 0.8;
    return c;
}
fn helix(p: vec2<f32>, t: f32, px: f32) -> vec3<f32> {
    var c = strands(p - vec2<f32>(0.0, 0.12), t, px, 0.30, 2.6, 0.32, 0.0);
    c = c + strands((p + vec2<f32>(0.3, 0.55)) * 0.62, t * 0.6, px, 0.24, 3.4, -0.45, 2.0) * 0.26;
    c = c + strands((p + vec2<f32>(-0.6, -0.62)) * 0.55, t * 0.5, px, 0.24, 3.0, -0.30, 5.0) * 0.20;
    return c + vec3<f32>(0.001, 0.008, 0.013);
}
// boards of tracks, as the disc's own picture
fn boards(p: vec2<f32>, t: f32, size: f32, seed: f32, px: f32) -> vec3<f32> {
    let q = p / size + vec2<f32>(t * 0.16, 0.0);
    let id = floor(q);
    let f = fract(q) - 0.5;
    let e = px / size;
    let a = hash(id + seed);
    let b = hash(id + seed + 19.0);
    var d = 9.0;
    if (a < 0.30) { d = abs(f.y); }
    else if (a < 0.44) { d = abs(f.x); }
    else if (a < 0.62) { d = min(seg(f, vec2<f32>(-0.5, 0.0), vec2<f32>(0.0, 0.0)), seg(f, vec2<f32>(0.0, 0.0), vec2<f32>(0.0, select(-0.5, 0.5, b > 0.5)))); }
    else if (a < 0.74) { d = min(seg(f, vec2<f32>(0.5, 0.0), vec2<f32>(0.0, 0.0)), seg(f, vec2<f32>(0.0, 0.0), vec2<f32>(0.0, select(-0.5, 0.5, b > 0.5)))); }
    else if (a < 0.82) { d = abs(max(abs(f.x), abs(f.y)) - 0.36); }
    else if (a < 0.90) { d = min(abs(length(f) - 0.14), seg(f, vec2<f32>(-0.5, 0.0), vec2<f32>(-0.14, 0.0))); }
    var c = vec3<f32>(0.80, 0.34, 0.12) * ink(d, 0.012, 0.018 + e) + vec3<f32>(0.60, 0.22, 0.06) * ink(d, 0.0, 0.16) * 0.24;
    if (a >= 0.90) {  // lines of a program
        let row = floor((f.y + 0.5) * 8.0);
        let len = 0.15 + 0.75 * hash(vec2<f32>(row, a * 91.0) + id);
        let word = step(0.24, hash(vec2<f32>(floor((f.x + 0.5) * 22.0), row) + id * 3.0));
        c = vec3<f32>(0.72, 0.30, 0.11) * step(f.x + 0.5, len) * word * ink(abs(fract((f.y + 0.5) * 8.0) - 0.5), 0.17, 0.10) * 0.62;
    }
    // what runs along them
    let lane = floor(p.y / size);
    let at = fract(t * (0.10 + 0.10 * hash(vec2<f32>(lane, seed + 2.0))) + hash(vec2<f32>(lane, seed)));
    let off = (p.x * 0.28 + 0.5 - (at * 1.6 - 0.3)) * 9.0;
    let run = exp(-off * off);
    return c * (0.34 + 0.20 * b + 1.35 * run);
}
fn backdrop(what: i32, p: vec2<f32>, t: f32, px: f32) -> vec3<f32> {
    if (what == 1) { return boards(p, t, 0.20, 0.0, px) + boards(p + 3.3, t * 1.7, 0.42, 40.0, px) * 0.42 + vec3<f32>(0.020, 0.008, 0.003); }
    if (what == 2) { return rain(p, t, 0.046, 1.0, px) * 0.85 + rain(p + vec2<f32>(0.013, 0.02), t * 0.7, 0.026, 60.0, px) * 0.34 + vec3<f32>(0.0, 0.012, 0.005); }
    if (what == 3) { return blueWay(p, t, px); }
    if (what == 4) { return hexagons(p, t, px); }
    if (what == 5) { return radarMap(p, t, px); }
    if (what == 6) { return helix(p, t, px); }
    return vec3<f32>(0.0);
}

@fragment
fn fs_main(i: VOut) -> @location(0) vec4<f32> {
    var s = 1.0;
    let kind = i32(i.uv.z + 0.5);
    if (kind == 5) {  // colour: what, the time, how tall a pixel is, how strong; uv.w how much it covers
        let edge = 1.0 - 0.30 * smoothstep(0.75, 1.9, length(i.uv.xy * vec2<f32>(0.75, 1.0)));
        return vec4<f32>(backdrop(i32(i.colour.x + 0.5), i.uv.xy, i.colour.y, i.colour.z) * i.colour.w * edge * i.uv.w, i.uv.w);
    }
    if (kind == 1) {
        let r = length(i.uv.xy);
        let soft = max(0.0, 1.0 - r * r);
        s = mix(soft * soft, 1.0 - smoothstep(0.82, 1.0, r), i.uv.w);
    } else if (kind == 2) {
        let p = abs(i.uv.xy);
        let r = length(p);
        let fall = max(0.0, 1.0 - r);
        let rays = 0.010 / (p.x + 0.010) + 0.010 / (p.y + 0.010);
        s = fall * fall * (rays + 0.9 * exp(-r * r * 38.0) + 0.22 * exp(-r * r * 6.0));
    } else if (kind == 3) {
        let v = abs(i.uv.y);
        let soft = max(0.0, 1.0 - v);
        s = 0.42 * soft * soft + 0.75 * (1.0 - smoothstep(0.10, 0.24, v));
    } else if (kind == 4) {
        let p = abs(i.uv.xy);
        let r = max(p.x * 0.8660254 + p.y * 0.5, p.y);
        s = (1.0 - smoothstep(0.96, 1.0, r)) * (0.42 + 0.58 * r * r);
    }
    return i.colour * s;
}
)");

void draw(const aurora::gfx::DrawContext& ctx, const wgpu::RenderPassEncoder& pass, const void* payload, size_t size, void*) {
    if (size != sizeof(Payload)) return;
    Payload p;
    memcpy(&p, payload, sizeof p);
    const auto& layout = ctx.layout;
    if (!layout.colorAttachmentCount || !p.count || !p.verts.size) return;
    struct Pipe {
        wgpu::RenderPipeline pipeline;
        wgpu::Buffer uniform;
        wgpu::BindGroup bg;
    };
    static std::unordered_map<u64, Pipe> pipes;
    Pipe& pp = pipes[layout.key];
    if (!pp.pipeline) {
        wgpu::ShaderSourceWGSL wgsl{};
        wgsl.code = kShader.c_str();
        const wgpu::ShaderModuleDescriptor md{.nextInChain = &wgsl, .label = "world paint"};
        const wgpu::ShaderModule module = ctx.device.CreateShaderModule(&md);
        const wgpu::BindGroupLayoutEntry entry{
            .binding = 0, .visibility = wgpu::ShaderStage::Vertex, .buffer = {.type = wgpu::BufferBindingType::Uniform, .minBindingSize = 16}};
        const wgpu::BindGroupLayoutDescriptor bd{.label = "world paint", .entryCount = 1, .entries = &entry};
        const wgpu::BindGroupLayout bgl = ctx.device.CreateBindGroupLayout(&bd);
        const wgpu::PipelineLayoutDescriptor pld{.label = "world paint", .bindGroupLayoutCount = 1, .bindGroupLayouts = &bgl};
        const wgpu::PipelineLayout pl = ctx.device.CreatePipelineLayout(&pld);
        const wgpu::BlendState blend{.color = {.operation = wgpu::BlendOperation::Add, .srcFactor = wgpu::BlendFactor::One, .dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha},
                                     .alpha = {.operation = wgpu::BlendOperation::Add, .srcFactor = wgpu::BlendFactor::Zero, .dstFactor = wgpu::BlendFactor::One}};
        std::array<wgpu::ColorTargetState, aurora::gfx::MaxColorAttachments> targets{};
        for (u32 i = 0; i < layout.colorAttachmentCount; i++) {
            const bool scene = i == aurora::gfx::SceneColorAttachmentIndex;
            targets[i] = {.format = layout.colorAttachments[i].format,
                          .blend = scene ? &blend : nullptr,
                          .writeMask = scene ? wgpu::ColorWriteMask::All : wgpu::ColorWriteMask::None};
        }
        const wgpu::FragmentState fs{.module = module, .entryPoint = "fs_main", .targetCount = layout.colorAttachmentCount, .targets = targets.data()};
        const wgpu::DepthStencilState ds{.format = layout.depthStencilFormat,
                                         .depthWriteEnabled = false,
                                         .depthCompare = p.reversedZ ? wgpu::CompareFunction::GreaterEqual : wgpu::CompareFunction::LessEqual};
        const wgpu::VertexAttribute attrs[3] = {{.format = wgpu::VertexFormat::Float32x4, .offset = 0, .shaderLocation = 0},
                                                {.format = wgpu::VertexFormat::Float32x4, .offset = 16, .shaderLocation = 1},
                                                {.format = wgpu::VertexFormat::Float32x4, .offset = 32, .shaderLocation = 2}};
        const wgpu::VertexBufferLayout vbl{.stepMode = wgpu::VertexStepMode::Vertex, .arrayStride = sizeof(Vertex), .attributeCount = 3, .attributes = attrs};
        const wgpu::RenderPipelineDescriptor rd{
            .label = "world paint",
            .layout = pl,
            .vertex = {.module = module, .entryPoint = "vs_main", .bufferCount = 1, .buffers = &vbl},
            .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
            .depthStencil = layout.depthStencilFormat != wgpu::TextureFormat::Undefined ? &ds : nullptr,
            .multisample = {.count = layout.sampleCount},
            .fragment = &fs,
        };
        pp.pipeline = ctx.device.CreateRenderPipeline(&rd);
        const wgpu::BufferDescriptor ubd{.label = "world paint", .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst, .size = 16};
        pp.uniform = ctx.device.CreateBuffer(&ubd);
        const wgpu::BindGroupEntry bge{.binding = 0, .buffer = pp.uniform, .size = 16};
        const wgpu::BindGroupDescriptor bgd{.label = "world paint", .layout = bgl, .entryCount = 1, .entries = &bge};
        pp.bg = ctx.device.CreateBindGroup(&bgd);
    }
    const float tw = float(layout.colorAttachments[0].width), th = float(layout.colorAttachments[0].height);
    if (tw <= 0.f || th <= 0.f || (!p.whole && (p.vp[4] <= 0.f || p.vp[5] <= 0.f))) return;
    const float kx = p.whole ? 0.f : tw / p.vp[4], ky = p.whole ? 0.f : th / p.vp[5];  // (as the snow's)
    const float u[4] = {p.scale[0], p.scale[1], 0.f, 0.f};
    ctx.queue.WriteBuffer(pp.uniform, 0, u, sizeof u);
    const float hx = std::fabs(p.vp[2]), hy = std::fabs(p.vp[3]);
    const float left = std::clamp((p.vp[0] - hx) * kx, 0.f, tw), top = std::clamp((p.vp[1] - hy) * ky, 0.f, th);
    const float vw = p.whole ? tw : std::min(2.f * hx * kx, tw - left), vh = p.whole ? th : std::min(2.f * hy * ky, th - top);
    if (vw < 1.f || vh < 1.f) return;
    pass.SetPipeline(pp.pipeline);
    pass.SetBindGroup(0, pp.bg);
    pass.SetVertexBuffer(0, ctx.vertexBuffer, p.verts.offset, p.verts.size);
    pass.SetViewport(left, top, vw, vh, 0.f, 1.f);
    pass.SetScissorRect(0, 0, u32(tw), u32(th));
    pass.Draw(p.count);
}

bool fresh(size_t i) { return s_sheets[i].at != ~0ull && s_frames - s_sheets[i].at <= 6; }
bool behind() { return s_behind.at != ~0ull && s_frames - s_behind.at <= 6 && s_behind.strength > 0 && (s_behind.what != Backdrop::None || s_behind.mix > 0); }
bool anything() {
    if (behind() && !s_behind.covers) return true;
    for (size_t i = 0; i < s_sheets.size(); i++)
        if (fresh(i) && (!s_sheets[i].now.empty() || !s_extra[i].points.empty() || !s_extra[i].bands.empty() || !s_extra[i].flares.empty())) return true;
    return false;
}

// its two triangles; `z` where in depth, `sx`, `sy` what the shader multiplies by
void backdropInto(std::vector<Vertex>& out, float z, float sx, float sy, float left, float up, float wide) {
    const float t = float(double(SDL_GetTicks() % 3600000) / 1000), px = 2.f / float(std::max(240u, aurora::gfx::get_render_target_size().y));
    for (int k = 0; k < 2; k++) {
        const Backdrop what = k ? s_behind.to : s_behind.what;
        const float a = k ? s_behind.mix : 1;
        if (a <= 0 || (k && s_behind.to == s_behind.what)) continue;
        constexpr float kCorners[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
        for (const auto& c : kCorners) out.push_back({{c[0] / sx, c[1] / sy, z, 1}, {c[0] * wide + left, -c[1] + up}, float(kBackdrop), a, {float(int(what)), t, px, s_behind.strength}});
    }
}
// over all of the game's picture, at its end
void pushCover() {
    if (aurora::gfx::is_offscreen()) return;
    static std::vector<Vertex> out;
    out.clear();
    const auto target = aurora::gfx::get_render_target_size();
    if (!target.x || !target.y) return;
    backdropInto(out, aurora::gfx::uses_reversed_z() ? 1.f : 0.f, 1, 1, 0, 0, float(target.x) / float(target.y));
    if (out.empty()) return;
    Payload p{};
    fifo::drain();
    p.verts = aurora::gfx::push_verts(reinterpret_cast<const uint8_t*>(out.data()), out.size() * sizeof(Vertex), 4);
    if (!p.verts.size) return;
    p.count = u32(out.size()), p.reversedZ = aurora::gfx::uses_reversed_z(), p.whole = 1, p.scale[0] = p.scale[1] = 1;
    if (s_type == aurora::gfx::InvalidDrawType) s_type = aurora::gfx::register_draw_type({.label = "world paint", .draw = draw});
    aurora::gfx::push_custom_draw(s_type, &p, sizeof p);
}

void push() {
    s_done = true;
    if (aurora::gfx::is_offscreen()) return;
    // the world's own pass only (512 wide, not the smaller pictures drawn before it)
    if (std::fabs(s_vp[2]) != 256.f || std::fabs(s_vp[3]) < 112.f || std::fabs(s_vp[3]) > 224.f) return;
    static const u32 camAt = gameSym("CameraRecord");
    const u8* cam = physPtr(camAt & 0x03FFFFFF, 0x3B4);
    if (!cam || be32(cam + 0x398) != 512 || be32(cam + 0x39C) != 448) return;
    float v[16];
    for (int i = 0; i < 16; i++) {
        v[i] = asFloat(be32(cam + 0x40 + 4 * i));
        if (!std::isfinite(v[i])) return;
    }
    const bool reversed = aurora::gfx::uses_reversed_z();
    // the view's right and up, and where it looks from, in the world
    const float right[3] = {v[0], v[4], v[8]}, upward[3] = {v[1], v[5], v[9]};
    float eye[3];
    for (int i = 0; i < 3; i++) eye[i] = -(v[4 * i] * v[12] + v[4 * i + 1] * v[13] + v[4 * i + 2] * v[14]);
    for (int i = 0; i < 3; i++) s_eye[i] = eye[i], s_ahead[i] = -v[4 * i + 2];
    s_viewed = true;
    static std::vector<Vertex> out;
    out.clear();
    fifo::drain();  // (its worker first: a draw of the game's must not be joined to these vertices)
    float scale[2];
    aurora::gx::fifo::scene_scale(scale[0], scale[1]);  // (as the world's own draws were, for the window's shape)
    if (behind() && !s_behind.covers && scale[0] > 0 && scale[1] > 0) {  // where nothing stands: behind everything, and it turns with the view
        const float ahead[3] = {-v[2], -v[6], -v[10]}, k = std::fabs(s_proj[2]) * scale[1];
        const float yaw = std::atan2(ahead[0], ahead[2]), pitch = std::asin(std::clamp(ahead[1], -1.f, 1.f));
        backdropInto(out, reversed ? 0.f : 1.f, scale[0], scale[1], -yaw * k, -.55f * std::tanh(.6f * pitch * k), std::fabs(s_proj[2] / s_proj[0]) * scale[1] / scale[0]);
    }
    const auto put = [&](Vertex q) {
        const float x = q.at[0], y = q.at[1], z = q.at[2];
        const float xv = v[0] * x + v[4] * y + v[8] * z + v[12], yv = v[1] * x + v[5] * y + v[9] * z + v[13], zv = v[2] * x + v[6] * y + v[10] * z + v[14];
        const float w = -zv, zg = s_proj[4] * zv + s_proj[5];
        q.at[0] = s_proj[0] * xv + s_proj[1] * zv, q.at[1] = s_proj[2] * yv + s_proj[3] * zv, q.at[2] = reversed ? -zg : zg + w, q.at[3] = w;
        out.push_back(q);
    };
    const auto quad = [&](const Vertex (&q)[4]) {
        for (const int i : {0, 1, 2, 0, 2, 3}) put(q[i]);
    };
    for (size_t s = 0; s < s_sheets.size(); s++) {
        if (!fresh(s)) continue;
        for (const Vertex& q : s_sheets[s].now) put(q);
        for (const Band& b : s_extra[s].bands) {
            float d[3], t[3], n[3];
            for (int i = 0; i < 3; i++) d[i] = b.b[i] - b.a[i], t[i] = eye[i] - (b.a[i] + b.b[i]) / 2;
            n[0] = d[1] * t[2] - d[2] * t[1], n[1] = d[2] * t[0] - d[0] * t[2], n[2] = d[0] * t[1] - d[1] * t[0];
            const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (l < 1e-3f) continue;
            Vertex q[4] = {b.va, b.va, b.vb, b.vb};
            for (int k = 0; k < 4; k++) {
                const float side = k == 0 || k == 3 ? -1.f : 1.f;
                q[k].uv[1] = side;
                for (int i = 0; i < 3; i++) q[k].at[i] += n[i] / l * side * b.width;
            }
            quad(q);
        }
        for (const Show& p : s_extra[s].points) {
            Vertex q[4] = {p.v, p.v, p.v, p.v};
            constexpr float kCorners[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
            const float cs = std::cos(p.turn), sn = std::sin(p.turn);
            for (int k = 0; k < 4; k++) {
                const float x = kCorners[k][0], y = kCorners[k][1], rx = (x * cs - y * sn) * p.radius, ry = (x * sn + y * cs) * p.radius;
                q[k].uv[0] = x, q[k].uv[1] = y;
                for (int i = 0; i < 3; i++) q[k].at[i] += right[i] * rx + upward[i] * ry;
            }
            quad(q);
        }
        for (const Flare& f : s_extra[s].flares) {
            // the eight hexagons of the disc's lens: how large (of 320), and where on the way from the light through the middle
            constexpr float kGlass[8][2] = {{8, 8}, {34, 11}, {6, 20}, {25, 33}, {12, 37}, {70, 50}, {11, -7}, {50, -9}};
            const float x = f.at[0], y = f.at[1], z = f.at[2];
            const float xv = v[0] * x + v[4] * y + v[8] * z + v[12], yv = v[1] * x + v[5] * y + v[9] * z + v[13], w = -(v[2] * x + v[6] * y + v[10] * z + v[14]);
            if (w < 200) continue;
            const float px = (s_proj[0] * xv - s_proj[1] * w) / w, py = (s_proj[2] * yv - s_proj[3] * w) / w;
            if (std::fabs(px) > 1.6f || std::fabs(py) > 1.3f) continue;
            for (int k = 0; k < 8; k++) {
                const float way = kGlass[k][1] / 25, cx = px + (f.drift[0] - px) * way, cy = py + (f.drift[1] - py) * way;
                const float ry = kGlass[k][0] / 224, rx = ry * std::fabs(s_proj[0] / s_proj[2]), a = (k & 1 ? .11f : .15f) * f.strong;
                Vertex q[4];
                constexpr float kCorners[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
                for (int i = 0; i < 4; i++)
                    q[i] = {{cx + kCorners[i][0] * rx, cy + kCorners[i][1] * ry, reversed ? 1.f : 0.f, 1}, {kCorners[i][0], kCorners[i][1]}, float(kHexagon), 0, {a, a * .93f, a * .82f, 0}};
                for (const int i : {0, 1, 2, 0, 2, 3}) out.push_back(q[i]);
            }
        }
    }
    if (out.empty()) return;
    Payload p{};
    p.verts = aurora::gfx::push_verts(reinterpret_cast<const uint8_t*>(out.data()), out.size() * sizeof(Vertex), 4);
    if (!p.verts.size) return;
    p.count = u32(out.size()), p.reversedZ = reversed;
    memcpy(p.vp, s_vp, sizeof p.vp);
    p.scale[0] = scale[0], p.scale[1] = scale[1];
    if (s_type == aurora::gfx::InvalidDrawType) s_type = aurora::gfx::register_draw_type({.label = "world paint", .draw = draw});
    static u32 said = 0;
    if (aurora::gfx::push_custom_draw(s_type, &p, sizeof p) && said++ < 2) logf("gfx", "world paint: %zu triangles after %u of the world's draws", out.size() / 3, s_world);
}
}  // namespace

void paintBeforeDraw() {
    if (!projectionKnown()) return;
    if (s_xfProj[6] == 0) {
        s_world++, s_flat = false;
        for (int i = 0; i < 6; i++) s_proj[i] = asFloat(s_xfProj[i]);
        s_proj[1] -= s_projShiftX, s_proj[3] -= s_projShiftY;  // (as sendProjection sent it)
        memcpy(s_vp, s_vpSent, sizeof s_vp);
        return;
    }
    if (!s_flat) s_flat = true, s_flats++;
    if (s_done || !anything()) return;
    // The HUD is the last of the picture's flat runs. Which one that is: by how much of the world has been drawn, or, when a
    // good part of it is gone since the picture before (a shot's kick, a blast that ends), by its number among them - it
    // was put in at the very end then, over the HUD and a scope's black, for one picture
    const u32 before = s_worldBefore[s_pass & 3], last = s_flatsBefore[s_pass & 3];
    if (s_world >= 4 && (s_world + std::max(4u, before / 50) >= before || (last && s_flats == last && s_world >= before / 3))) push();
}
void paintAtCopy() {
    if (!s_done && s_world >= 4 && anything()) push();
    if (behind() && s_behind.covers) pushCover();
    s_worldBefore[s_pass & 3] = s_world, s_flatsBefore[s_pass & 3] = s_flat ? s_flats : 0;
    s_pass++;
    s_world = 0, s_flats = 0, s_flat = false;
    s_done = false;
}
}  // namespace gx_impl
}  // namespace rt::gfx
