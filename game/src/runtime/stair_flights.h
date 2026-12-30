// Whether another flight of stairs starts from the landing he stands on, and whether the one he is on is only a few steps
// (camera_native.h): read out of the area's own map of floors, where every flight has the stair mark and some landings have not. Nothing of the game's is run or written; what is
// not in memory just now is no flight (pure: tests/camera-native).
//
// The map: [list] -> [+0] -> its rooms' count (low 16 bits), +0x3C the rooms, 92 bytes each: +0x50 cells (u16), +0x54 the
// cells, 52 bytes each: +0 their origin (s32 x, z, y), +0x16 the floors Snake stands on (u16), +0x24 those, 32 bytes each:
// +0 the least corner (s16 x, y, z from the origin), +6 how many corners there are in all, +8 the greatest corner, +0xE the
// corners to a floor, +0x10 the corners (s16 x, y, z and one more), +0x14 the attributes.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rt {

struct Spot {
    float x = 0.f, y = 0.f, z = 0.f;  // y: of the floor
};

struct Flight {
    float lo[3] = {}, hi[3] = {};  // x, y, z
};

// Every flight of those rooms, one after the other: a face with the mark that climbs (a landing with it is a floor of its
// own). peek(address, to, bytes): false when it is not in memory. rooms: the mask of them (bit 30 the first)
template <class Peek, class Each>
void eachFlight(const Peek& peek, uint32_t list, uint32_t rooms, Spot at, float reach, const Each& each) {
    constexpr uint32_t kMark = 0x8000u;
    const auto u16be = [](const uint8_t* p) { return uint32_t(p[0]) << 8 | p[1]; };
    const auto u32be = [](const uint8_t* p) {
        return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
    };
    const auto s16f = [&](const uint8_t* p) { return float(int16_t(u16be(p))); };
    const auto word = [&](uint32_t a) {
        uint8_t b[4];
        return peek(a, b, 4u) ? u32be(b) : 0u;
    };
    const auto off = [](float v, float lo, float hi) { return v < lo ? lo - v : v > hi ? v - hi : 0.f; };
    const uint32_t top = word(list), group = top ? word(top) : 0u;
    if (!group) return;
    const uint32_t count = std::min(word(group) & 0xFFFFu, 31u), first = word(group + 0x3Cu);
    for (uint32_t r = 0; first && r < count; r++) {
        if (!(rooms & (0x40000000u >> r))) continue;
        uint8_t room[92];
        if (!peek(first + 92u * r, room, sizeof room)) continue;
        const uint32_t cells = std::min(u16be(room + 0x50), 512u), cell0 = u32be(room + 0x54);
        for (uint32_t k = 0; cell0 && k < cells; k++) {
            uint8_t cell[52];
            if (!peek(cell0 + 52u * k, cell, sizeof cell)) continue;
            const float ox = float(int32_t(u32be(cell))), oz = float(int32_t(u32be(cell + 4))),
                        oy = float(int32_t(u32be(cell + 8)));
            const uint32_t floors = std::min(u16be(cell + 0x16), 256u), floor0 = u32be(cell + 0x24);
            for (uint32_t i = 0; floor0 && i < floors; i++) {
                uint8_t f[32];
                if (!peek(floor0 + 32u * i, f, sizeof f) || !(u32be(f + 0x14) & kMark)) continue;
                if (off(at.x, ox + s16f(f), ox + s16f(f + 8)) > reach ||
                    off(at.z, oz + s16f(f + 4), oz + s16f(f + 12)) > reach)
                    continue;
                const uint32_t corners = std::min(u16be(f + 6), 160u), at1 = u32be(f + 0x10);
                const uint32_t face = u16be(f + 14) >= 3 && u16be(f + 14) <= 8 ? u16be(f + 14) : 4u;
                for (uint32_t c = 0; at1 && c + face <= corners; c += face) {
                    Flight fl{{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}};
                    bool all = true;
                    for (uint32_t n = 0; n < face; n++) {
                        uint8_t v[8];
                        if (!(all = peek(at1 + 8u * (c + n), v, sizeof v))) break;
                        const float p[3] = {ox + s16f(v), oy + s16f(v + 2), oz + s16f(v + 4)};
                        for (int a = 0; a < 3; a++)
                            fl.lo[a] = std::min(fl.lo[a], p[a]), fl.hi[a] = std::max(fl.hi[a], p[a]);
                    }
                    if (all && fl.hi[1] - fl.lo[1] >= 200.f) each(fl);
                }
            }
        }
    }
}

// how far a place is from it on the level (0: over or under it)
inline float beside(const Flight& f, Spot s) {
    const auto off = [](float v, float lo, float hi) { return v < lo ? lo - v : v > hi ? v - hi : 0.f; };
    return std::hypot(off(s.x, f.lo[0], f.hi[0]), off(s.z, f.lo[2], f.hi[2]));
}
constexpr float kLevel = 300.f;  // a flight's foot or top is on that floor

// The staircase he is on, or just off, as one: the maps have a flight twice, the slope he walks on and the steps' own a
// step further, and what is a little off the one is still beside the other
template <class Peek>
bool flightAt(const Peek& peek, uint32_t list, uint32_t rooms, Spot at, Flight& whole) {
    constexpr float kSame = 300.f, kFar = 3000.f, kOver = 100.f;
    Flight all[24];
    int n = 0;
    eachFlight(peek, list, rooms, at, kFar, [&](const Flight& f) {
        if (n < 24 && f.lo[1] - at.y < kFar && at.y - f.hi[1] < kFar)
            all[n++] = f;  // (a tower has them storey over storey)
    });
    bool any = false, in[24] = {};
    for (bool more = true; more;) {
        more = false;
        for (int i = 0; i < n; i++) {
            const Flight& f = all[i];
            if (in[i]) continue;
            bool his = beside(f, at) < kSame && at.y > f.lo[1] - kSame && at.y < f.hi[1] + kSame;
            for (int k = 0; k < n && any && !his; k++) {
                if (!in[k]) continue;
                his = true;  // (the same place twice: both ways on the level, and at the same heights)
                for (int a = 0; a < 3; a++)
                    his = his && std::min(f.hi[a], all[k].hi[a]) - std::max(f.lo[a], all[k].lo[a]) > kOver;
            }
            if (!his) continue;
            if (!any) whole = f;
            for (int a = 0; a < 3; a++)
                whole.lo[a] = std::min(whole.lo[a], f.lo[a]), whole.hi[a] = std::max(whole.hi[a], f.hi[a]);
            any = in[i] = more = true;
        }
    }
    return any;
}

// left: where he last was on a staircase
template <class Peek>
bool otherFlightNear(const Peek& peek, uint32_t list, uint32_t rooms, Spot at, Spot left, float reach) {
    Flight his;
    const bool known = flightAt(peek, list, rooms, left, his);
    bool other = false;
    eachFlight(peek, list, rooms, at, reach, [&](const Flight& f) {
        if (std::abs(f.lo[1] - at.y) > kLevel && std::abs(f.hi[1] - at.y) > kLevel) return;
        if (beside(f, at) > reach) return;
        bool same = known;  // (within the one he came off)
        for (int a = 0; a < 3; a++) same = same && f.lo[a] > his.lo[a] - 1.f && f.hi[a] < his.hi[a] + 1.f;
        other = other || !same;
    });
    return other;
}

// Whether the staircase he is on is only a few steps: lower than he is, and no other flight goes on from its foot or its
// top. Eleven of the game's areas have such steps, of 1 to 1.5 m (the dock, the heliport...); its staircases climb 1.75 m
// and more, or 1.5 m with another at the landing
template <class Peek>
bool fewSteps(const Peek& peek, uint32_t list, uint32_t rooms, Spot at, float reach) {
    constexpr float kFew = 1600.f;
    Flight his;
    if (!flightAt(peek, list, rooms, at, his) || his.hi[1] - his.lo[1] > kFew) return false;
    bool alone = true;
    eachFlight(peek, list, rooms, at, reach + 3000.f, [&](const Flight& f) {
        bool same = true;
        float apart[3];
        for (int a = 0; a < 3; a++) {
            same = same && f.lo[a] > his.lo[a] - 1.f && f.hi[a] < his.hi[a] + 1.f;
            apart[a] = std::max({f.lo[a] - his.hi[a], his.lo[a] - f.hi[a], 0.f});
        }
        if (same || std::hypot(apart[0], apart[2]) > reach) return;
        for (const float mine : {his.lo[1], his.hi[1]})
            alone = alone && std::abs(f.lo[1] - mine) > kLevel && std::abs(f.hi[1] - mine) > kLevel;
    });
    return alone;
}

}  // namespace rt
