// cl /std:c++20 /EHsc /I game/src/runtime tests/camera-native/camera_native_test.cpp
#include "camera_native.h"
#include "stair_flights.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

using rt::CameraNative;
using W = CameraNative;

static int bad = 0, done = 0;
static void want(uint32_t is, uint32_t should, const char* what) {
    done++;
    if (is != should) bad++, printf("FAILS: %s (%u, wanted %u)\n", what, is, should);
}

// an ordinary place: a level floor, a ceiling far up, the area's own camera
static W::In here() {
    W::In i;
    i.play = true, i.status = 0, i.level = 6, i.touches = 3, i.floor = 0x000037C3, i.room = 4000.f;
    return i;
}

static void hanging() {  // by his hands from an edge: over it the game's, hanging the player's, whichever way it ends
    for (const uint32_t none : {0x2000u, 0x40000000u, 0x40002000u}) {
        W n;
        auto i = here();
        i.status = none;
        want(n.update(i), W::kTaken, "going over the edge");
        want(n.hangs(), 0, "no hold of it yet");
        i.hangs = true;
        for (int k = 0; k < 500; k++) want(n.update(i), 0, "hanging, for as long as his hands hold out");
        want(n.hangs(), 1, "hangs");
        i.level = 1;
        want(n.update(i), W::kScene, "a camera that notices him");
        i.level = 6, i.hangs = false;
        want(n.update(i), 0, "let go of it: down to the floor with him");
        i.status = 0;
        want(n.update(i), 0, "on his feet");
        want(n.hangs(), 0, "and not hanging");
        i.status = none;
        want(n.update(i), W::kTaken, "the next action of the game's is the game's");
        i.hangs = true, n.update(i), n.forget(), i.hangs = false;
        want(n.update(i), W::kTaken, "a state loaded: what was before it is nothing");
    }
}

// off a ledge, into the water, out of it: the player's camera all along; a door after it, and a fall, are the game's
static void passing() {
    W n;
    auto i = here();
    i.y = 1026.f;
    want(n.update(i), 0, "at the ledge");
    i.status = 0x06002000, i.passes = true, i.y = 24.f, i.ground = -1000.f;
    for (int k = 0; k < 50; k++) want(n.update(i), 0, "stepping off it");
    want(n.passes(), 1, "says so");
    i.passes = false;
    for (int k = 0; k < 6; k++) want(n.update(i), 0, "down, not yet the player's");
    i.status = 0;
    want(n.update(i), 0, "walking on");
    want(n.passes(), 0, "over");
    i.status = 0x46002000;
    want(n.update(i), W::kTaken, "a lift after it is the game's");
    i.passes = true;
    want(n.update(i), 0, "into the water");
    i.passes = false;
    for (uint32_t k = 1; k < W::kLetsGo; k++) want(n.update(i), 0, "let go of in a moment");
    want(n.update(i), W::kTaken, "it did not: something else has him");
    i.status = 0, n.update(i), i.status = 0x2000, i.passes = true, i.y = i.ground + 9000.f;
    want(n.update(i), W::kTaken, "a fall, the floor far below");
    i.touches = 0;
    want(n.update(i), 0, "no floor known yet: as he steps off");
    i.touches = 1, i.y = i.ground + 1026.f, i.level = 1;
    want(n.update(i), W::kScene, "a camera of the game's notices him in it");
    i.level = 6, n.update(i), n.forget(), i.passes = false;
    want(n.update(i), W::kTaken, "a state loaded: what was before it is nothing");
}

void inTheOpen() {
    W n;
    auto i = here();
    want(n.update(i), 0, "walking about");
    for (const uint32_t s : {0x10u, 0x20u, 0x40u, 0x20000040u, 0x200u, 0x400u, 0x800u, 0x6000000u, 0x6000001u, 1u})
        i.status = s,
        want(n.update(i), 0, "crouched, lying in the open, at a wall, hit, down, fighting, aiming, his own eyes");
    i.status = 0, i.touches = 1, i.room = -1e6f;
    want(n.update(i), 0, "under the sky");
    i.touches = 0, i.floor = 0x0003BFD1;
    want(n.update(i), 0, "no floor under him: its attributes are the last one's");
    i = here(), i.level = 7;
    want(n.update(i), 0, "no camera of the area's own");
    for (const int l : {2, 3, 4, 5, -1}) i.level = l, want(n.update(i), 0, "his eyes, a weapon's, a boss's camera");
}

// a duct: in, stopped, round, out
void duct() {
    W n;
    auto i = here();
    i.status = 0x20;
    want(n.update(i), 0, "lying before it");
    i.status = 0x22;
    for (int k = 0; k < 500; k++) want(n.update(i), W::kPassage, "in the duct, for as long as it takes");
    i.status = 0x822;
    want(n.update(i), W::kPassage, "fighting in it");
    i.status = 0x20, i.room = 650.f;
    want(n.update(i), W::kPassage, "the view let go with the ceiling still on his back");
    i.room = 4000.f;
    want(n.update(i), 0, "out");
}

// stairs: a step to and fro at the edge, landings, the end
void stairs() {
    W n;
    auto i = here();
    i.floor = 0x20008001, i.x = 100.f;
    want(n.update(i), W::kStairs, "the first step");
    i.floor = 0x000037C3, i.x = -100.f;
    want(n.update(i), W::kStairs, "back on the floor, a foot away");
    i.floor = 0x2003BFD1, i.x = 100.f;
    want(n.update(i), W::kStairs, "on it again");
    i.y = 8000.f, i.floor = 0x0000B7C3;
    want(n.update(i), W::kStairs, "a landing (marked too)");
    want(n.offStairs(i), 0, "on it: nothing to look up");
    i.floor = 0x000037C3, i.x = 1150.f;
    want(n.offStairs(i), 1, "off it: does another flight go on from here?");
    i.landing = true;
    want(n.update(i), W::kStairs, "a landing a metre deep without the mark");
    i.floor = 0x3000B7C1, i.landing = false;
    want(n.update(i), W::kStairs, "the next flight");
    i.floor = 0x000037C3, i.x = 1600.f;
    want(n.update(i), W::kStairs, "the floor above");
    i.x = 1700.f;
    want(n.update(i), 0, "half a metre away from it, and no other flight");
    want(n.offStairs(i), 0, "over");
    i.floor = 0x3000B7C1, n.update(i), i.floor = 0x000037C3, i.landing = true, i.x += 1800.f;
    want(n.update(i), 0, "off a landing by its door");
    i.landing = false;
    i.x = 1200.f;
    want(n.update(i), 0, "beside the stairs, not on them");
    for (const uint32_t f : {0x000037C0u, 0x100037C1u, 0x00003FC1u, 0x00003FC3u})
        i.floor = f, want(n.update(i), 0, "slopes and ramps");
}

// a few steps: no staircase, and one that was is over at its own distance
void fewSteps() {
    W n;
    auto i = here();
    want(n.onSteps(i), 0, "a level floor: nothing to look up");
    i.floor = 0x60009581;
    want(n.onSteps(i), 1, "a marked floor: of a few steps?");
    i.steps = true;
    for (int k = 0; k < 200; k++) i.x += 10.f, want(n.update(i), 0, "down the dock's four steps");
    i.steps = false, i.floor = 0x3000B7C1;
    want(n.update(i), W::kStairs, "a staircase");
    i.steps = true, i.floor = 0x60009581, i.x += 400.f;
    want(n.update(i), W::kStairs, "steps right beside it");
    i.x += 200.f;
    want(n.update(i), 0, "off it");
    i.room = 900.f;
    want(n.update(i), W::kPassage, "too low to stand up in");
    i.play = false;
    want(n.onSteps(i), 0, "out of play");
}

// scenes and the game's hand on him, one in the other
void scenes() {
    W n;
    auto i = here();
    i.level = 1, i.status = 0x46000000;
    want(n.update(i), W::kScene | W::kTaken, "a control panel");
    i.level = 0, i.status = 0;
    want(n.update(i), W::kScene, "a camera notices him");
    i = here(), i.status = 0x2000;
    want(n.update(i), W::kTaken, "walked into the next area");
    i.floor = 0x0003BFD1;
    want(n.update(i), W::kTaken | W::kStairs, "down its stairs");
    i.status = 0;
    want(n.update(i), W::kStairs, "his again, still on them");
    i.status = 0x22;
    want(n.update(i), W::kStairs | W::kPassage, "both");
    i.status = 0, i.sight = true;
    want(n.update(i), W::kStairs | W::kSight, "a sight at his eye, on the stairs");
    i.floor = 0x000037C3, i.x += 9000.f;
    want(n.update(i), W::kSight, "and off them");
    i.sight = false;
    want(n.update(i), 0, "the sight put away");
    want(W::atSight(0x801), true, "through the rifle's sight");
    want(W::atSight(0x6000001), false, "his own eyes");
    want(W::atSight(0x6000801), false, "his own eyes, the weapon raised");
    want(W::atSight(1), false, "nothing raised");
    i.floor = 0x0003BFD1, i.status = 0x22;
    n.update(i);
    i.play = false;
    want(n.update(i), 0, "out of play");
    i = here();
    want(n.update(i), 0, "the next area: nothing of the last one");
    i.floor = 0x0003BFD1, n.update(i), n.forget(), i.floor = 0x000037C3;
    want(n.update(i), 0, "a state loaded: nothing of the place before it");
}

// the map of an area: a cell with a flight from z 0 to 2000 (up 2000), a landing, the next one from 3000, and a third far off
void areaMap() {
    std::vector<uint8_t> mem(0x4000, 0);
    const uint32_t base = 0x80001000u;
    const auto put32 = [&](uint32_t a, uint32_t v) {
        for (int k = 0; k < 4; k++) mem[a - base + k] = uint8_t(v >> (24 - 8 * k));
    };
    const auto put16 = [&](uint32_t a, int v) { mem[a - base] = uint8_t(v >> 8), mem[a - base + 1] = uint8_t(v); };
    const uint32_t list = base, top = base + 0x10, group = base + 0x20, room = base + 0x100, cell = base + 0x200,
                   floor = base + 0x300, corner = base + 0x800;
    put32(list, top), put32(top, group), put32(group, 0x00010001u), put32(group + 0x3C, room);
    put16(room + 0x50, 1), put32(room + 0x54, cell);
    put32(cell, 10000u), put32(cell + 4, uint32_t(-20000)), put32(cell + 8, 5000u);
    put16(cell + 0x16, 4), put32(cell + 0x24, floor);
    int made = 0;
    const auto flight = [&](int x0, int x1, int y0, int y1, int z0, int z1, uint32_t attributes) {
        const uint32_t f = floor + 32u * made, v = corner + 64u * made;
        put16(f, x0), put16(f + 2, y0), put16(f + 4, z0), put16(f + 6, 4), put16(f + 8, x1), put16(f + 10, y1),
            put16(f + 12, z1), put16(f + 14, 4);
        put32(f + 0x10, v), put32(f + 0x14, attributes);
        const int c[4][3] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y1, z1}, {x0, y1, z1}};
        for (int k = 0; k < 4; k++)
            put16(v + 8u * k, c[k][0]), put16(v + 8u * k + 2, c[k][1]), put16(v + 8u * k + 4, c[k][2]);
        made++;
    };
    flight(0, 1500, 0, 2000, 0, 2000, 0x30008001u), flight(0, 1500, 0, 2000, 250, 2250, 0x3003BFD1u);
    flight(0, 1500, 2000, 4000, 3000, 5000, 0x30008001u), flight(0, 1500, 2000, 2000, 2000, 3000, 0x000037C3u);
    const auto peek = [&](uint32_t a, void* to, uint32_t n) {
        if (a < base || a + n > base + mem.size()) return false;
        return memcpy(to, mem.data() + (a - base), n), true;
    };
    const auto near = [&](float x, float y, float z, rt::Spot left, uint32_t rooms = 0x40000000u) {
        return uint32_t(
            rt::otherFlightNear(peek, list, rooms, {10000.f + x, 5000.f + y, -20000.f + z}, left, W::kReach));
    };
    const rt::Spot first{10700.f, 6990.f, -18010.f}, second{10700.f, 7010.f, -16990.f}, end{10700.f, 8990.f, -15010.f},
        foot{10700.f, 5010.f, -19990.f};
    want(near(700, 2000, 2300, first), 1, "the landing, up the first flight: another goes on");
    want(near(700, 2000, 2700, second), 1, "the landing, down the second: the first goes on");
    want(near(700, 4000, 5400, end), 0, "the top: none");
    want(near(700, 0, -300, foot), 0, "the foot: none");
    want(near(700, 2000, 2300, first, 0x20000000u), 0, "a map of other rooms than his");
    want(near(3500, 2000, 2500, first), 0, "far along the floor above");
    want(near(700, 0, 2800, first), 0, "under the second flight: it starts from another floor");
    // the flights twice, a step further on: what is off the one and still beside the other is of the same staircase
    want(near(700, 0, -900, {10700.f, 5010.f, -20270.f}), 0,
         "the foot, last on it a little before the first of the two");
    want(near(700, 4000, 5700, {10700.f, 8990.f, -14760.f}), 0, "the top, a little past it");
    want(near(700, 2000, 2650, {10700.f, 7000.f, -17600.f}), 1, "between the two of them, on neither");
    const auto few = [&](float x, float y, float z, uint32_t rooms = ~0u) {
        return uint32_t(rt::fewSteps(peek, list, rooms, {10000.f + x, 5000.f + y, -20000.f + z}, W::kReach));
    };
    want(few(700, 1000, 1000), 0, "a staircase of two metres");
    flight(6000, 7000, 0, 1000, 0, 1000, 0x60009581u), flight(6250, 7250, 0, 1000, 0, 1000, 0x6003BFD1u);
    put16(cell + 0x16, 6);
    want(few(6500, 500, 500), 1, "the dock's: a metre, alone");
    want(few(7240, 990, 500), 1, "its last step");
    want(few(6500, 500, 500, 0x20000000u), 0, "not in the rooms asked for");
    want(few(9000, 0, 500), 0, "on none");
    flight(6000, 7250, 1000, 2000, 2000, 3000, 0x60009581u), put16(cell + 0x16, 7);
    want(few(6500, 500, 500), 0, "another goes on from its top, across a landing");
    flight(6000, 7250, 3000, 4000, 0, 1000, 0x60009581u), put16(cell + 0x16, 8);
    put32(floor + 32u * 6 + 0x14, 0x000037C3u);
    want(few(6500, 500, 500), 1, "one on another storey is not of it");
    want(near(6500, 0, -800, {16500.f, 5000.f, -19990.f}), 0, "its foot: nothing goes on");
    flight(20000, 21500, 0, 2000, 0, 2000, 0x60009581u), put16(cell + 0x16, 9);
    want(few(20700, 1000, 1000), 0, "a staircase of two metres, alone");
    put32(list, 0u);
    want(near(700, 2000, 2300, first), 0, "no map");
    want(few(6500, 500, 500), 0, "no map, no steps");
    put32(list, 0x90000000u);
    want(near(700, 2000, 2300, first), 0, "a map that is not in memory");
}

int main() {
    hanging();
    passing();
    inTheOpen();
    duct();
    stairs();
    fewSteps();
    scenes();
    areaMap();
    printf("%d of %d\n", done - bad, done);
    return bad != 0;
}
