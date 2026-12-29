// How he comes into a mission and leaves it, as on the PlayStation: its actors snake_e1.c, sn_in_ef.c, lens_fl2.c, snwarp.c
// and fadeio.c, with their numbers (a tick there is two frames here). 32 sparks wind in to him from half a room away, three
// swarms of 32 streaks of light run in after them, a lens catches it, the picture whitens and flashes, and he opens out of a
// thread of light. Leaving, he closes into one. Its texture was a point of light, orange with a pale middle: painted here
// (gfx/world_paint.h), so it is as fine as the window.
#include "vr_core.h"

#include "../gfx/world_paint.h"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace rt::vr {
namespace {
constexpr float kFar = 5000, kTurn = 0.0015339808f, kMiddle = 0;  // (his place is his middle)
constexpr int kSparks = 32, kSwarms = 3;
// the script's: the light at 30, he at 70 (fifteen ticks to open), the second sound at 80, play at 86; the light lasts 45
constexpr int kLight = 2 * 12, kLasts = 2 * 45, kOpens = kLight + 2 * 40, kOpensFor = 2 * 15, kLands = kLight + 2 * 50,
              kPlay = kLight + 2 * 56;
constexpr int kCloses = 20, kAllGone = kCloses + kOpensFor + 34;
// how wide and how tall he is, a tick each, as he closes
constexpr float kWide[16] = {1,      .25f,   .0625f, .0156f, .004f, .001f, .0005f, .0005f,
                             .0005f, .0005f, .0005f, .0005f, 0,     0,     0,      0};
constexpr float kTall[16] = {1, 1.953f, 2.93f, 3.906f, 1.953f, 1, .5f, .125f, .031f, .008f, .004f, .0005f, 0, 0, 0, 0};
constexpr gfx::PaintColour kOrange{1.f, .36f, .10f, 1}, kPale{1.f, .86f, .62f, 1}, kThread{.80f, .93f, 1.f, 1};

enum class Show { None, In, Out };
struct Spark {
    float pitch, yaw, far, spin;
    int wait;
};
struct Streak {
    float pitch, yaw, out, in;
    int wait;
};
Show s_show = Show::None;
int s_t = 0;
float s_at[3] = {};
Spark s_spark[kSparks];
Streak s_streak[kSwarms][kSparks];
float s_drift[2] = {}, s_driftBy[2] = {};
u32 s_seed = 0x2F6E2B1;
std::mutex s_lookMutex;
float s_white = 0;

float any(float to) {  // 0 to `to`
    s_seed ^= s_seed << 13, s_seed ^= s_seed >> 17, s_seed ^= s_seed << 5;
    return float(s_seed >> 8) / 16777216.f * to;
}
float either(float to) { return any(2 * to) - to; }

void spark(Spark& s, int wait) { s = {any(1024) * kTurn, any(4096) * kTurn, kFar + 100, 0, wait}; }
void streak(Streak& s, float from, int wait) {
    const float out = from / 2 + any(from / 2);
    s = {any(1024) * kTurn, any(4096) * kTurn, out, out * 7 / 8, wait};
}
void placeOf(float pitch, float yaw, float far, float out[3]) {
    out[0] = s_at[0] + std::sin(yaw) * std::cos(pitch) * far, out[1] = s_at[1] + kMiddle + std::sin(pitch) * far,
    out[2] = s_at[2] + std::cos(yaw) * std::cos(pitch) * far;
}
gfx::PaintColour times(gfx::PaintColour c, float a) {
    c.a *= a;
    return c;
}

// the sparks and the streaks of one frame: in to him, or (as he leaves) out from him
void lightFrame(int t, bool out) {
    const float half = std::sqrt(7.f / 8), quick = std::sqrt(3.f / 4);
    const bool on = t < kLasts;
    for (Spark& s : s_spark) {
        if (s.wait > 0) {
            if (!--s.wait) s.spin = either(64) * kTurn / 2;
            continue;
        }
        if (s.far <= 0) continue;
        s.pitch += s.spin, s.yaw += s.spin, s.far = s.far * half - 2.6f;
        if (s.far <= 0 && on) spark(s, 1);
        if (s.far <= 0) continue;
        float at[3];
        const float far = out ? kFar + 100 - s.far : s.far, bright = std::min(1.f, (out ? s.far : s.far) / kFar);
        placeOf(s.pitch, s.yaw, far, at);
        gfx::paintPoint(at, 150, times(kOrange, .9f * bright)), gfx::paintPoint(at, 52, times(kPale, bright));
    }
    for (int k = 0; k < kSwarms; k++) {
        if (t < (k == 0 ? 0 : k == 1 ? 2 * 15 : 2 * 23)) continue;
        for (Streak& s : s_streak[k]) {
            if (s.wait > 0) {
                s.wait--;
                continue;
            }
            if (s.out <= 0) continue;
            s.out = std::max(0.f, s.out * half - 5), s.in = std::max(0.f, s.in * quick - 5);
            float a[3], b[3];
            placeOf(s.pitch, s.yaw, out ? kFar - s.in : s.in, a),
                placeOf(s.pitch, s.yaw, out ? kFar - s.out : s.out, b);
            gfx::paintLine(a, b, 16, times(kOrange, 0), times(kPale, .8f * std::min(1.f, s.out / kFar)));
            if (s.out <= 0 && on) streak(s, kFar / float(k + 1), 1);
        }
    }
}

// him as a thread of light: how far closed, 0 (himself) to 15
void thread(float closed) {
    const int i = std::clamp(int(closed), 0, 14);
    const float f = closed - float(i), tall = kTall[i] + (kTall[i + 1] - kTall[i]) * f,
                wide = kWide[i] + (kWide[i + 1] - kWide[i]) * f;
    if (closed < .15f || tall < .002f) return;
    const float up = 1000 * tall, across = 30 + 330 * wide, strong = std::min(1.f, closed) * std::min(1.f, tall * 2);
    const float a[3] = {s_at[0], s_at[1] - std::min(up, 980.f), s_at[2]}, b[3] = {s_at[0], s_at[1] + up, s_at[2]};
    gfx::paintLine(a, b, across, times(kThread, .85f * strong), .1f);
    gfx::paintLine(a, b, 12 + 40 * wide, times({1, 1, 1, 1}, strong), .2f);
    gfx::paintStar(s_at, 900 * std::min(1.f, tall), times(kThread, .8f * strong));
}

void white(float a) {
    std::lock_guard lk(s_lookMutex);
    s_white = std::clamp(a, 0.f, 1.f);
}

void begin(Show what) {
    s_show = what, s_t = 0;
    snakePos(s_at);
    if (lab())
        logf("vr", "lab: he %s at %.0f %.0f %.0f", what == Show::In ? "comes" : "goes", s_at[0], s_at[1], s_at[2]);
    for (Spark& s : s_spark) spark(s, 1 + int(any(what == Show::In ? 64 : 10)));
    for (int k = 0; k < kSwarms; k++)
        for (Streak& s : s_streak[k]) streak(s, kFar / float(k + 1), 1 + int(any(32)));
    for (int i = 0; i < 2; i++) s_drift[i] = either(.35f), s_driftBy[i] = either(.004f);
}
}  // namespace

float showWhite() {
    std::lock_guard lk(s_lookMutex);
    return s_white;
}
void showEnd() {
    if (s_show != Show::None) white(0);
    s_show = Show::None;
}

// He is not there yet: until his entrance, from the moment the room stands
void showAway() { bodySeen(false); }

// His entrance, a frame of it; true once he is there and the mission is to begin
bool showIn(bool hurry) {
    if (s_show != Show::In) begin(Show::In);
    const int t = s_t++;
    if (hurry && t > 8 && t < kOpens - 1) s_t = kOpens - 1;
    snakePos(s_at);
    const int lit = t - kLight;
    const bool swarm = lit >= 0 && lit < kLasts + 44;
    gfx::paintBegin(gfx::PaintOwner::VrShow);
    if (lit == 0) sound(kRoomSounds, 190, s_at);
    if (swarm) {
        lightFrame(lit, false);
        for (int i = 0; i < 2; i++) s_drift[i] += s_driftBy[i];
        const float strong = std::min({1.f, float(lit) / 20, float(kLasts + 10 - lit) / 24});
        if (strong > 0)
            gfx::paintFlare(s_at, s_drift, strong),
                gfx::paintStar(s_at, 700 + 500 * std::min(1.f, float(lit) / kLasts), times(kPale, .5f * strong), .2f);
    }
    if (t >= kOpens) {
        const float closed = 15.f * (1 - float(t - kOpens) / kOpensFor);
        bodySeen(closed < 1.6f);
        if (closed > 0) thread(closed);
    } else bodySeen(false);
    if (t == kLands) sound(kRoomSounds, 188, s_at);
    gfx::paintEnd(gfx::PaintOwner::VrShow);
    // a quarter of the way to white while the light lasts, then a flash that goes in fifteen ticks
    white(lit < 0             ? 0
          : lit < kLasts      ? .22f * float(lit) / kLasts
          : lit < kLasts + 30 ? .55f * (1 - float(lit - kLasts) / 30)
                              : 0);
    if (t < kPlay) return false;
    bodySeen(true);
    showEnd();
    return true;
}

// And his way out, once the mission is won: true once he is gone
bool showOut() {
    if (s_show != Show::Out) begin(Show::Out);
    const int t = s_t++;
    if (t > kAllGone) return true;
    if (t < kCloses) {
        snakePos(s_at);
        return false;
    }
    if (t == kCloses) sound(kRoomSounds, 189, s_at);
    const float closed = 15.f * float(t - kCloses) / kOpensFor;
    bodySeen(closed < 1.6f);
    gfx::paintBegin(gfx::PaintOwner::VrShow);
    if (closed < 15) thread(closed);
    lightFrame(kLasts, true);
    gfx::paintEnd(gfx::PaintOwner::VrShow);
    return t >= kAllGone;
}
}  // namespace rt::vr
