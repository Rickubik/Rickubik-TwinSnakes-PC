// cl /std:c++20 /EHsc /I game/src/runtime tests/throw-path/throw_path_test.cpp
#include "throw_path.h"

#include <algorithm>
#include <cstdio>

using P = rt::ThrowPath;
using V = P::V;

static int bad = 0, done = 0;
static void want(bool ok, const char* what, float is = 0, float at = 0) {
    done++;
    if (!ok) bad++, printf("FAILS: %s (%g, %g)\n", what, double(is), double(at));
}
static bool near(float a, float b, float by = .01f) { return std::fabs(a - b) <= by; }

// a room: a floor at 0 and, at z = wall, a wall across the way
struct Room {
    float wall = 1e9f;
    P::Met operator()(V a, V b) const {
        P::Met m;
        float t = 2;
        if (a.y > 0 && b.y <= 0) t = a.y / (a.y - b.y), m = {true, false, a + (b - a) * t, {0, 1, 0}};
        if ((a.z < wall) != (b.z < wall))
            if (const float w = (wall - a.z) / (b.z - a.z); w < t)
                m = {true, true, a + (b - a) * w, {0, 0, -1000}};  // (a wall's way is given to no length)
        return m;
    }
};

int main() {
    // as they leave the hand
    want(near(P::speed(0, false, false, 4).y, 48) && near(P::speed(0, false, false, 4).z, 70), "let go at once");
    want(near(P::speed(2, false, false, 4).y, 72.96f) && near(P::speed(2, false, false, 4).z, 350), "held to the end");
    want(near(P::speed(0, true, false, 4).y, 19.2f) && near(P::speed(0, true, false, 4).z, 140), "crouched");
    want(near(P::speed(2, true, false, 4).y, 28.8f) && near(P::speed(2, true, false, 4).z, 364), "crouched, held");
    want(near(P::speed(1, false, true, 4).z, -210), "back over the shoulder");
    want(near(P::speed(0, false, false, 0).z, 61.6f) && near(P::speed(0, false, false, 5).z, 72.1f),
         "the luck of the frame");
    for (int yaw = 0; yaw < 4096; yaw += 64) {
        const V v = P::turned({0, 48, 70}, float(yaw), 0);
        want(near(v.y, 48) && near(std::hypot(v.x, v.z), 70), "turned keeps how fast", float(yaw));
    }
    want(near(P::turned({0, 0, 70}, 1024, 0).x, 70) && near(P::turned({0, 0, 70}, 2048, 0).z, -70), "the way he faces");
    want(near(P::turned({0, 0, 70}, 0, 1024).y, -70) && near(P::turned({0, 0, 70}, 0, -512).y, 49.497f),
         "looking down, looking up");

    // in the open: a parabola; and its time is up
    {
        P way({0, 100000, 0}, {0, 48, 70});
        int n = 0;
        while (way.step(Room{})) {
            n++;
            const float y = 100000 + 48.f * float(n) - 9.f * float(n) * float(n - 1) / 2;
            if (way.meets) break;
            want(near(way.at.z, 70.f * float(n), .5f) && way.at.y >= y - .01f && way.at.y <= y + float(n) + .01f,
                 "a parabola", way.at.y, y);
        }
        P none({0, 1e7f, 0}, {0, 48, 70});
        for (n = 0; none.step(Room{}); n++) {}
        want(n == P::kFuse && !none.rests, "its time is up", float(n));
    }
    // a floor
    for (int hard = 0; hard < 3; hard++)
        for (const bool low : {false, true})
            for (int luck = 0; luck < 6; luck++) {
                P way({0, low ? 350.f : 900.f, 0}, P::speed(hard, low, false, luck));
                int floors = 0;
                float before = 0, z = 0, meetsAt = 0;
                while (way.frames < P::kFuse) {
                    const V was = way.by, at = way.at;
                    if (!way.step(Room{})) break;
                    want(way.at.y > 0, "never through the floor", way.at.y, float(way.frames));
                    want(way.at.z >= at.z - P::kBody, "and never back", way.at.z, at.z);
                    if (way.floors != floors) {
                        floors = way.floors;
                        if (floors == 1) meetsAt = way.at.z, before = was.z;
                    } else if (floors == 1 && !z) {
                        z = way.by.z;
                        want(near(z, before / 3, 14), "a third of it left along the floor", z, before);
                    }
                }
                want(way.rests && floors == P::kRolls, "it comes to rest", float(floors), float(way.frames));
                want(way.at.z > meetsAt && way.at.z - meetsAt < meetsAt, "past where it first came down, not far",
                     way.at.z, meetsAt);
            }
    // harder is farther, and a wall sends it back
    {
        float far = 0;
        for (int hard = 0; hard < 3; hard++) {
            P way({0, 900, 0}, P::speed(hard, false, false, 2));
            while (way.step(Room{})) {}
            want(way.at.z > far + 300, "harder, farther", way.at.z, far);
            far = way.at.z;
        }
        P way({0, 900, 0}, P::speed(2, false, false, 2));
        while (way.step(Room{2000})) want(way.at.z < 2000, "not through a wall", way.at.z);
        want(way.at.z < 1000 && way.at.z > -1500 && way.rests, "back from it", way.at.z);
        P soft({0, 900, 0}, P::speed(0, false, false, 2));  // one that never gets there
        P same = soft;
        while (soft.step(Room{100000})) same.step(Room{});
        want(near(soft.at.z, same.at.z), "a wall far off changes nothing");
    }
    printf("%d checks, %d bad\n", done, bad);
    return bad != 0;
}
