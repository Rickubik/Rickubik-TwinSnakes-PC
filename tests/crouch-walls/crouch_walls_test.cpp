// cl /std:c++20 /EHsc /I game/src/runtime tests/crouch-walls/crouch_walls_test.cpp
// Snake walking crouched among walls that begin over his middle, as posture.cpp has him: the stick points, he turns to
// where he may go and is carried the way he faces.
#include "crouch_walls.h"

#include <cstdio>
#include <random>
#include <vector>

using rt::CrouchWalls;

static int bad = 0, done = 0;
static void want(bool ok, const char* what) {
    done++;
    if (!ok && bad++ < 20) printf("FAILS: %s\n", what);
}

struct Wall {
    float ax, az, bx, bz;
};
using Walls = std::vector<Wall>;
static Walls box(float x0, float z0, float x1, float z1) {
    return {{x0, z0, x1, z0}, {x1, z0, x1, z1}, {x1, z1, x0, z1}, {x0, z1, x0, z0}};
}
static void join(Walls& w, const Walls& o) { w.insert(w.end(), o.begin(), o.end()); }
// the container at the start of the docks, with its four posts, from the game's map
static Walls container() {
    Walls w = box(-7150, -4000, -5125, -2000);
    for (const auto& [x, z] : {std::pair{-7150.f, -4000.f}, {-5354.f, -4000.f}, {-7150.f, -2229.f}, {-5354.f, -2229.f}})
        join(w, box(x, z, x + 229, z + 229));
    return w;
}

static float distance(const Walls& all, float x, float z) {
    float least = 1e9f;
    for (const Wall& w : all) {
        const float dx = w.bx - w.ax, dz = w.bz - w.az;
        const float t = std::clamp(((x - w.ax) * dx + (z - w.az) * dz) / (dx * dx + dz * dz), 0.f, 1.f);
        least = std::min(least, std::hypot(w.ax + t * dx - x, w.az + t * dz - z));
    }
    return least;
}
// the game's ray: the first wall between the two
static bool ray(const Walls& all, float x, float z, float dx, float dz, float& at, Wall& met) {
    at = 2;
    for (const Wall& w : all) {
        const float ex = w.bx - w.ax, ez = w.bz - w.az, d = dx * ez - dz * ex;
        if (std::abs(d) < 1e-6f) continue;
        const float t = ((w.ax - x) * ez - (w.az - z) * ex) / d, s = ((w.ax - x) * dz - (w.az - z) * dx) / d;
        if (t >= 0 && t <= 1 && s >= 0 && s <= 1 && t < at) at = t, met = w;
    }
    return at <= 1;
}
static CrouchWalls look(const Walls& all, float x, float z) {
    CrouchWalls c;
    for (int k = 0; k < CrouchWalls::kWays; k++) {
        const float a = float(k) * 6.2831853f / CrouchWalls::kWays, dx = std::sin(a) * CrouchWalls::kLook,
                    dz = std::cos(a) * CrouchWalls::kLook;
        float t = 0;
        Wall w{};
        if (ray(all, x, z, dx, dz, t, w)) c.met(dx * t, dz * t, w.bz - w.az, w.ax - w.bx);
    }
    return c;
}

struct Snake {
    float x, z;
    int faces;
    float speed = 26;  // a frame, at the most
    // a frame with the stick that way: whether he moved
    bool step(const Walls& all, int way) {
        const CrouchWalls c = look(all, x, z);
        const int to = c.past(way);
        if (to < 0) return false;
        const int off = ((to - faces + 0x800) & 0xFFF) - 0x800;
        faces = (faces + std::clamp(off, -CrouchWalls::kTurn, CrouchWalls::kTurn)) & 0xFFF;
        if (!c.open(faces)) return false;  // (he turns where he is)
        const float a = float(faces) * 6.2831853f / 4096;
        x += std::sin(a) * speed, z += std::cos(a) * speed;
        return true;
    }
};
static int towards(float dx, float dz) { return int(std::atan2(dx, dz) * 4096 / 6.2831853f) & 0xFFF; }

int main() {
    const Walls docks = container();
    const auto inside = [](float x, float z) { return x > -7150 && x < -5125 && z > -4000 && z < -2000; };
    std::mt19937 dice(7);
    const auto any = [&](int n) { return int(dice() % unsigned(n)); };

    // --- nothing near: the stick's way, whatever it is
    for (int way = 0; way < 4096; way += 64) want(look(docks, 0, 0).past(way) == way, "nothing near: the stick's way");

    // --- squarely into each side, at it at an angle, and to and fro along it: out he stays
    for (const auto& [x, z, way] : {std::tuple{-6137.f, -1300.f, 2048},
                                    {-4500.f, -3000.f, 3072},
                                    {-7800.f, -3000.f, 1024},
                                    {-6137.f, -4700.f, 0}}) {
        Snake s{x, z, way};
        for (int i = 0; i < 200; i++) s.step(docks, way);
        want(!inside(s.x, s.z) && distance(docks, s.x, s.z) > 380, "squarely: he stops short of it");
        want(!s.step(docks, way), "squarely: he does not go along it");
        want(distance(docks, s.x, s.z) < 480, "squarely: he comes up to it");
        want(s.step(docks, (way + 2048) & 0xFFF) || s.step(docks, (way + 2048) & 0xFFF) ||
                 !look(docks, s.x, s.z).any() || look(docks, s.x, s.z).open((way + 2048) & 0xFFF),
             "squarely: back is open");
        for (const int angle : {500, -500, 300, -300}) {
            Snake a{x, z, way};
            float gone = 0;
            for (int i = 0; i < 60; i++) {
                const float bx = a.x, bz = a.z;
                a.step(docks, way + angle);
                gone += std::hypot(a.x - bx, a.z - bz);
                want(!inside(a.x, a.z) && distance(docks, a.x, a.z) > 380, "at an angle: he stays out");
            }
            want(gone > 1100, "at an angle: he goes along it");
        }
        for (int every = 2; every < 30; every++) {
            Snake a{x, z, way};
            for (int i = 0; i < 40; i++) a.step(docks, way);
            for (int i = 0; i < 400; i++)
                a.step(docks, way + (i / every % 4 == 0 ? 1024 : i / every % 4 == 2 ? -1024 : 0));
            want(!inside(a.x, a.z) && distance(docks, a.x, a.z) > 380, "to and fro along it: he stays out");
        }
    }

    // --- along a wall with no end, the stick held a little into it, by however little: as far from it at the end as at first
    const Walls endless = box(-300000, -4000, 300000, -2000);
    for (int way = 1024; way <= 3072; way += 4) {
        Snake s{0, -1400, way};
        for (int i = 0; i < 3000; i++) s.step(endless, way);
        want(s.z > -2000 && distance(endless, s.x, s.z) > 400, "along a long wall: he comes no nearer");
    }

    // --- each time he sets off he is thrown 20 to one side, and his body goes from side to side as he goes: to and fro along
    // the wall, stopping each time, he is no nearer it in the end
    for (const float side : {20.f, -20.f})
        for (const int leg : {3, 8, 20}) {
            Snake s{0, -1500, 1024};
            for (int i = 0; i < 60; i++) s.step(endless, 2048);
            float was = std::min(look(endless, s.x, s.z).nearest(), CrouchWalls::kKeep), least = 1e9f;
            for (int i = 0; i < 6000; i++) {
                const int way = i / leg % 4 == 0 ? 1024 : i / leg % 4 == 2 ? 3072 : 2048;
                const bool sets = i % (2 * leg) == 0;
                s.step(endless, way);
                s.z += (sets ? side : 0) + 4 * std::sin(float(i) * .4f);
                const CrouchWalls c = look(endless, s.x, s.z);
                if (float x, z; c.back(was, x, z)) s.x += x, s.z += z;
                was = std::min(look(endless, s.x, s.z).nearest(), CrouchWalls::kKeep);
                least = std::min(least, distance(endless, s.x, s.z));
            }
            want(least > 395 && s.z > -2000 + 395, "setting off again and again: he comes no nearer");
            want(distance(endless, s.x, s.z) < 900, "setting off again and again: he is not thrown off either");
        }
    {
        float x = 0, z = 0;
        const CrouchWalls c = look(endless, 0, -2000 + 300);
        want(!c.back(300, x, z) && !c.back(200, x, z), "no nearer than he was: nothing to take back");
        want(!c.back(400, x, z), "put there by something else: he is left there");
        want(c.back(320, x, z) && std::abs(x) < 1 && z > 19 && z < 21,
             "a step too near: put back straight away from it");
        want(!look(endless, 0, -1000).back(424, x, z), "nothing near: nothing to take back");
    }

    // --- anyhow, for long, among the container, a shelf's corner and a narrow way: never in anything, never held
    Walls more = docks;
    join(more, box(-4300, -5200, -3500, -2600));  // (825 from the container: less than he takes up)
    join(more, box(-6900, 200, -6300, 260));
    for (int run = 0; run < 120; run++) {
        Snake s{-6137, -1300, any(4096), 18.f + float(any(12))};
        int way = any(4096), held = 0;
        for (int i = 0; i < 1500; i++) {
            if (!any(12)) way = any(4) ? towards(-6137 - s.x, -3000 - s.z) + any(1200) - 600 : any(4096);
            const float before = distance(more, s.x, s.z);
            held = s.step(more, way) ? 0 : held + 1;
            const float now = distance(more, s.x, s.z);
            // (a corner can stand between two of the ways he looks, and is met a little late)
            want(!inside(s.x, s.z) && (now > 320 || now > before - 2), "anyhow: he never goes into anything");
            if (std::hypot(s.x + 6137, s.z + 3000) > 6000) s.x = -6137, s.z = -1300;
        }
        // from wherever that left him the stick takes him off, one way or another
        float most = 0;
        for (int w = 0; w < 4096; w += 512) {
            Snake o = s;
            for (int i = 0; i < 200; i++) o.step(more, w);
            most = std::max(most, std::hypot(o.x - s.x, o.z - s.z));
        }
        want(most > 2000, "anyhow: he can always go");
    }

    // --- nearer than he could come by himself (up from lying beside it): held by nothing, and no nearer
    for (const float off : {12.f, 30.f, 120.f, 250.f, 400.f}) {
        const CrouchWalls c = look(docks, -6137, -2000 + off);
        want(!c.open(2048) && c.past(2048) < 0, "too near: not into it");
        want(c.open(0) && c.open(400) && c.open(-400), "too near: away from it");
        want(c.open(1024) && c.open(3072), "too near: along it");
        Snake s{-6137, -2000 + off, 2048};
        for (int i = 0; i < 80; i++) s.step(docks, 0);
        want(distance(docks, s.x, s.z) > 900, "too near: he walks off");
    }

    // --- what the game itself holds him off (474) is none of this
    want(!look({{-1000, -474, 1000, -474}}, 0, 0).any(), "the game's own wall: not seen");

    printf("%d checks, %d failures\n", done, bad);
    return bad != 0;
}
