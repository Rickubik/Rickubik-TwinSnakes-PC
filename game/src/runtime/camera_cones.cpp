// MODS > Security cameras' view: what each security camera sees, in soft red on the floor.
//
// Nothing here is a guess and nothing of it is written: a camera's actor (WatchCameraUpdate; the same one for those that
// shoot) keeps its eye at +0x35C, and all the game asks is there. The eye: +0 where it is (a pointer), +8 and +0xA the way it
// looks (up and down, round; 4096 a turn), +0x10 and +0x12 how far to either side of that, +0x18 how far, +0x40 the rooms it is
// in (0: any), +0x44 what it sees (bit 0: Snake). Seen is what is within both openings and the distance, with nothing between by the map (SightRay, all
// of it, the marks 0x10000) - and what it looks for of Snake is his middle, not his feet: lower when he crouches or lies.
// So the floor is red where Snake, as he stands or lies just now, would be seen.
//
// How: round each camera the ways are looked along once, a few each tick (its place never changes): for each of them the
// floor's height at steps outwards (a ray down) and whether he would be seen there. They are looked along again bit by bit,
// for the doors, and all of them soon after he crouches. Each tick what the eye takes in of them is painted.
//
// (diagnosis) MGSTT_CONES_LOG=1: the cameras found, their numbers and what the rays cost.
#include "camera_cones.h"

#include "gfx/world_paint.h"
#include "hle_game_internal.h"
#include "vr/vr.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <vector>

namespace rt {
extern volatile u32 g_irqLine;  // (events.cpp)
namespace {
constexpr u32 kLevels = 12, kLevelSize = 0x44;  // (the actor lists, as guards.cpp)
constexpr u32 kOver = 0x324 /* bit 0: it is gone */, kEye = 0x35C, kState = 0x7D9;
constexpr u32 kPlace = 0, kPitch = 8, kYaw = 0xA, kPitchHalf = 0x10, kYawHalf = 0x12, kRange = 0x18, kMap = 0x40,
              kSees = 0x44 /* bit 0: him */;
constexpr s8 kBroken = 1, kChaff = 3;
constexpr u32 kSightMarks = 0x10000;
constexpr int kWays = 512, kCells = 20, kEachTick = 4;
constexpr float kNear = 120, kJump = 150, kTurn = 6.2831853f;

float rdf(u32 a) { return std::bit_cast<float>(rd32(a)); }
void wrf(u32 a, float v) { wr32(a, std::bit_cast<u32>(v)); }
float part(float a, float b, float v) {
    const float t = std::clamp((v - a) / (b - a), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

struct Way {
    int tall = -1;  // for which height of his it was looked along; -1 not yet
    float floor[kCells + 1];
    float lo[kCells], hi[kCells];  // of each step, the part where he is seen (none: lo >= hi)
};
struct Camera {
    u32 actor = 0;
    float at[3] = {}, reach = 0;
    float shown = 0, lit = 0;
    u32 vi = 0, round = 0;
    std::vector<Way> ways{};
};
std::vector<Camera> s_cameras;

// The game's own rays, on a copy of its registers
struct Rays {
    Ctx g;
    u32 from, to, map = 0;
    int asked = 0;
    GuestFn ray, point;
    Rays(const Ctx& c, GuestFn ray, GuestFn point) : g(c), ray(ray), point(point) {
        g.r[1] = (c.r[1] - 0x800u) & ~0xFu;
        from = g.r[1] + 0x400, to = from + 0x10;
        g.msr &= ~0x8000u;
        r = std::vector<u32>(g.r, g.r + 32);
    }
    ~Rays() {
        if (asked && g_irqLine) g_irqPending = 1;
    }
    bool between(const float a[3], const float b[3], u32 marks) {
        for (u32 i = 0; i < 3; i++) wrf(from + 4 * i, a[i]), wrf(to + 4 * i, b[i]);
        wrf(from + 12, 1), wrf(to + 12, 1);
        std::copy(r.begin(), r.end(), g.r);
        g.r[3] = map, g.r[4] = from, g.r[5] = to, g.r[6] = 0xF, g.r[7] = marks, g.r[8] = marks, g.lr = 0;
        ray(g), asked++;
        return g.r[3] != 0;
    }
    void met(float p[3]) {
        std::copy(r.begin(), r.end(), g.r);
        g.r[3] = to, g.lr = 0;
        point(g);
        for (u32 i = 0; i < 3; i++) p[i] = rdf(to + 4 * i);
    }
    // the first floor under (x, from y, z); false: none
    bool floorUnder(float x, float y, float z, float& floor) {
        const float a[3] = {x, y, z}, b[3] = {x, y - 9000, z};
        if (!between(a, b, 0)) return false;
        float p[3];
        met(p);
        floor = p[1];
        return true;
    }

private:
    std::vector<u32> r;
};

float stepAt(const Camera& k, int i) { return kNear + (k.reach - kNear) * float(i) / kCells; }

void lookAlong(Rays& q, const Camera& k, int way, int tall) {
    Way& w = const_cast<Way&>(k.ways[size_t(way)]);
    const float a = float(way) * kTurn / kWays, s = std::sin(a), t = std::cos(a);
    bool seen[kCells + 1];
    float wall[kCells + 1];
    const auto look = [&](float d, float& floor, float& met) {
        const float x = k.at[0] + s * d, z = k.at[2] + t * d;
        met = d;
        if (!q.floorUnder(x, k.at[1] - 10, z, floor)) return false;
        const float him[3] = {x, floor + float(tall), z};
        if (him[1] > k.at[1] + 1500) return false;
        if (!q.between(k.at, him, kSightMarks)) return true;
        float p[3];
        q.met(p);
        met = std::hypot(p[0] - k.at[0], p[2] - k.at[2]);
        return false;
    };
    for (int i = 0; i <= kCells; i++) {
        w.floor[i] = i ? w.floor[i - 1] : k.at[1] - 3000;
        float f = 0;
        seen[i] = look(stepAt(k, i), f, wall[i]);
        if (seen[i]) w.floor[i] = f;
    }
    for (int i = 0; i < kCells; i++) {
        const float a0 = stepAt(k, i), a1 = stepAt(k, i + 1);
        float& lo = w.lo[i];
        float& hi = w.hi[i];
        lo = a0, hi = a1;
        if (seen[i] && seen[i + 1]) continue;
        if (!seen[i] && !seen[i + 1]) {
            hi = lo;
            continue;
        }
        // where it ends (at the wall, if the ray met one there) or begins
        float in = seen[i] ? a0 : a1, out = seen[i] ? a1 : a0;
        for (int n = 0; n < 4; n++) {
            const float m = (in + out) / 2;
            float f, d;
            (look(m, f, d) ? in : out) = m;
        }
        (seen[i] ? hi : lo) = in;
        if (seen[i]) w.floor[i + 1] = w.floor[i];
        else w.floor[i] = w.floor[i + 1];
    }
    w.tall = tall;
}

struct View {
    float pitch, yaw, pitchHalf, yawHalf, range;  // (4096 a turn)
};
float between(float a, float b) { return std::remainder(a - b, 4096.f); }

// how strongly the floor is painted there: 1 well inside, 0 from the very edge of what it sees
float inside(const View& v, float way, float d, float down) {
    const float round = std::fabs(between(way, v.yaw)) / v.yawHalf,
                up = std::fabs(between(std::atan2(down, d) * 4096 / kTurn, v.pitch)) / v.pitchHalf,
                far = std::sqrt(d * d + down * down) / v.range;
    if (round >= 1 || up >= 1 || far >= 1) return 0;
    return (1 - part(.4f, 1, round)) * (1 - part(.6f, 1, up)) * (1 - part(.55f, 1, far)) * (1 - .35f * far);
}

void paint(const Camera& k, const View& v, float tall) {
    const int half = int(v.yawHalf * kWays / 4096) + 1, mid = int(std::lround(v.yaw * kWays / 4096));
    struct Corner {
        float at[3], a;
    };
    const auto corner = [&](int way, float d, float floor) {
        const float a = float(way) * kTurn / kWays;
        return Corner{{k.at[0] + std::sin(a) * d, floor + 14 + d * .002f, k.at[2] + std::cos(a) * d},
                      inside(v, float(way) * 4096 / kWays, d, k.at[1] - floor - tall)};
    };
    const auto colour = [&](float a) {
        return gfx::PaintColour{1, .13f - .05f * k.lit, .09f - .04f * k.lit, a * k.shown * (.20f + .17f * k.lit), .5f};
    };
    const auto tri = [&](const Corner& a, const Corner& b, const Corner& c) {
        if (a.a + b.a + c.a > .003f) gfx::paintFlat(a.at, b.at, c.at, colour(a.a), colour(b.a), colour(c.a));
    };
    for (int n = mid - half; n < mid + half; n++) {
        const Way &p = k.ways[size_t(n & (kWays - 1))], &q = k.ways[size_t((n + 1) & (kWays - 1))];
        if (p.tall < 0 || q.tall < 0) continue;
        for (int i = 0; i < kCells; i++) {
            const bool hp = p.lo[i] < p.hi[i], hq = q.lo[i] < q.hi[i];
            if (!hp && !hq) continue;
            // (one of the two sees nothing here: from where it last did, so that a wall seen aslant is a straight edge)
            const auto last = [&](const Way& w, float& d) {
                if (i && w.lo[i - 1] < w.hi[i - 1] && w.hi[i - 1] > stepAt(k, i - 1)) return d = w.hi[i - 1], true;
                if (i + 1 < kCells && w.lo[i + 1] < w.hi[i + 1]) return d = w.lo[i + 1], true;
                return false;
            };
            float p0 = p.lo[i], p1 = p.hi[i], q0 = q.lo[i], q1 = q.hi[i];
            if (!hp && !last(p, p0)) continue;
            if (!hq && !last(q, q0)) continue;
            if (!hp) p1 = p0;
            if (!hq) q1 = q0;
            const auto height = [&](const Way& w, float d) {
                const float a0 = stepAt(k, i), a1 = stepAt(k, i + 1), t = std::clamp((d - a0) / (a1 - a0), 0.f, 1.f);
                return std::fabs(w.floor[i + 1] - w.floor[i]) > kJump ? w.floor[t < .5f ? i : i + 1]
                                                                      : w.floor[i] + (w.floor[i + 1] - w.floor[i]) * t;
            };
            float fp0 = height(p, p0), fp1 = height(p, p1), fq0 = height(q, q0), fq1 = height(q, q1);
            if (std::fabs(fp0 - fp1) > kJump || std::fabs(fq0 - fq1) > kJump || std::fabs(fp0 - fq0) > kJump ||
                std::fabs(fp1 - fq1) > kJump) {
                // the edge of something: flat, on the lower of the two
                const float low = std::min({fp0, fp1, fq0, fq1});
                fp0 = fp1 = fq0 = fq1 = low;
            }
            const Corner a = corner(n, p0, fp0), b = corner(n, p1, fp1), c = corner(n + 1, q1, fq1),
                         d = corner(n + 1, q0, fq0);
            if (hp) tri(a, b, c);
            if (hq) tri(a, c, d);
        }
    }
}

std::vector<u32> cameraActors() {
    std::vector<u32> out;
    static const u32 lists = gameSym("ActorLists"), tick = gameSym("WatchCameraUpdate");
    if (!lists || !tick) return out;
    for (u32 l = 0; l < kLevels; ++l) {
        u32 n = 0;
        for (u32 a = rd32(lists + l * kLevelSize); isMem1(a) && n < 512; a = rd32(a), ++n)
            if (rd32(a + 4) == tick && isMem1(a + kState) && out.size() < 24) out.push_back(a);
    }
    return out;
}
}  // namespace

void cameraConesTick(Ctx& c, u32 me) {
    static const GuestFn ray = lookupFn(gameSym("SightRay")), point = lookupFn(gameSym("SightRayPoint"));
    static const u32 slot = gameSym("PlayerSlot");
    static const bool log = envFlag("MGSTT_CONES_LOG");
    if (!settings::get().cameraCones || !(s_inPlay || vr::inPlay()) || !ray || !point || !slot) {
        s_cameras.clear();
        return;
    }
    const u32 control = rd32(slot - 4), vi = viRetraceCount();
    if (!isMem1(control)) return;
    const std::vector<u32> actors = cameraActors();
    std::erase_if(s_cameras,
                  [&](const Camera& k) { return std::find(actors.begin(), actors.end(), k.actor) == actors.end(); });
    if (actors.empty()) return;

    const u64 t0 = SDL_GetTicksNS();
    Rays q(c, ray, point);
    const float him[3] = {rdf(control), rdf(control + 4), rdf(control + 8)};
    // how high of the floor what they look for is: by steps, as he stands, crouches or lies
    static int tall = 1000;
    q.map = rd32(control + 0xA4);
    if (float under; q.map && q.floorUnder(him[0], him[1], him[2], under)) {
        const float h = std::clamp(him[1] - under, 100.f, 1100.f);
        if (std::fabs(h - float(tall)) > 90) tall = int(std::lround(h / 50)) * 50;
    }
    static float shownTall = 1000;  // (the edges glide from one to the other)
    shownTall += (float(tall) - shownTall) * .16f;

    gfx::paintBegin(gfx::PaintOwner::Cones);
    for (const u32 actor : actors) {
        const u32 e = actor + kEye, place = rd32(e + kPlace), map = rd32(e + kMap);
        const s8 state = s8(rd8(actor + kState));
        const View v{float(rd16s(e + kPitch)), float(rd16s(e + kYaw)), float(rd16s(e + kPitchHalf)),
                     float(rd16s(e + kYawHalf)), rdf(e + kRange)};
        auto it = std::find_if(s_cameras.begin(), s_cameras.end(), [&](const Camera& k) { return k.actor == actor; });
        const bool works = !(rd32(actor + kOver) & 1) && state != kBroken && state != kChaff;
        if (!isMem1(place) || !(v.range > 300 && v.range < 60000) || v.yawHalf < 8 || v.pitchHalf < 8 ||
            v.yawHalf > 2048)
            continue;
        const float at[3] = {rdf(place), rdf(place + 4), rdf(place + 8)};
        if (!at[0] && !at[1] && !at[2]) continue;  // (it has just been made)
        if (it == s_cameras.end()) {
            s_cameras.push_back({.actor = actor}), it = s_cameras.end() - 1;
            if (log)
                logf("cones",
                     "camera %08X at %.0f %.0f %.0f state %d pitch %.0f +-%.0f yaw %.0f +-%.0f range %.0f map %08X",
                     actor, at[0], at[1], at[2], state, v.pitch, v.pitchHalf, v.yaw, v.yawHalf, v.range, map);
        }
        Camera& k = *it;
        const float reach = std::ceil(v.range / 500) * 500;
        if (k.ways.empty() ||
            std::fabs(k.at[0] - at[0]) + std::fabs(k.at[1] - at[1]) + std::fabs(k.at[2] - at[2]) > 40 ||
            reach > k.reach || reach < k.reach - 1500) {
            k.ways.assign(kWays, Way{}), std::copy(at, at + 3, k.at), k.reach = reach, k.shown = 0;
        }
        // from afar nothing of it is on the picture
        const float away = std::hypot(at[0] - him[0], at[2] - him[2]);
        const bool on = works && away < v.range + 14000;
        k.shown = std::clamp(k.shown + (on ? .05f : -.08f), 0.f, 1.f);
        if (k.shown <= 0) continue;

        q.map = map;
        const int half = int(v.yawHalf * kWays / 4096) + 2, mid = int(std::lround(v.yaw * kWays / 4096));
        int left = kEachTick;
        for (int n = 0; n <= 2 * half && left; n++) {  // (from its middle outwards)
            const int way = (mid + (n & 1 ? (n + 1) / 2 : -n / 2)) & (kWays - 1);
            if (k.ways[size_t(way)].tall != tall) lookAlong(q, k, way, tall), left--;
        }
        if (left == kEachTick && !(vi & 15))
            lookAlong(q, k, (mid - half + int(k.round++ % u32(2 * half + 1))) & (kWays - 1), tall);  // (doors)

        const float dx = him[0] - at[0], dz = him[2] - at[2], down = at[1] - him[1], d = std::hypot(dx, dz);
        const bool sees = works && rd32(e + kSees) != ~0u && (rd32(e + kSees) & 1);
        const bool in =
            works && inside(v, std::atan2(dx, dz) * 4096 / kTurn, d, down) > 0 && !q.between(at, him, kSightMarks);
        k.lit = std::clamp(k.lit + (in || sees ? .12f : -.05f), 0.f, 1.f);
        paint(k, v, shownTall);
        if (log && vi - k.vi >= 30) {
            k.vi = vi;
            // (and a place on the floor amid what it sees, for the lab to put him there)
            const Way& w = k.ways[size_t(mid & (kWays - 1))];
            float best = 0, look[3] = {};
            for (int i = 0; i <= kCells && w.tall >= 0; i++) {
                const float r = stepAt(k, i), a = inside(v, v.yaw, r, k.at[1] - w.floor[i] - float(tall));
                if (i < kCells && w.lo[i] < w.hi[i] && a > best)
                    best = a, look[0] = at[0] + std::sin(v.yaw * kTurn / 4096) * r, look[1] = w.floor[i],
                    look[2] = at[2] + std::cos(v.yaw * kTurn / 4096) * r;
            }
            logf(
                "cones",
                "camera %08X at %.0f %.0f %.0f state %d yaw %.0f pitch %.0f range %.0f sees %d in %d lit %.2f shown %.2f tall %d away %.0f look %.0f %.0f %.0f (%.2f)",
                actor, at[0], at[1], at[2], state, v.yaw, v.pitch, v.range, int(sees), int(in), k.lit, k.shown, tall,
                away, look[0], look[1], look[2], best);
        }
    }
    gfx::paintEnd(gfx::PaintOwner::Cones);
    if (log) {
        static u64 worst = 0, sum = 0;
        static int n = 0, rays = 0;
        const u64 t = SDL_GetTicksNS() - t0;
        worst = std::max(worst, t), sum += t, rays += q.asked;
        if (++n == 120)
            logf("cones", "%zu cameras: %.3f ms a tick, %.3f at most, %d rays", actors.size(), double(sum) / 120e6,
                 double(worst) / 1e6, rays / 120),
                worst = sum = 0, n = rays = 0;
    }
    (void)me;
}
}  // namespace rt
