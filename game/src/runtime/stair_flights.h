// Whether another flight of stairs starts from the landing he stands on (camera_native.h): read out of the area's own map of
// floors, where every flight has the stair mark and some landings have not. Nothing of the game's is run or written; what is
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

// peek(address, to, bytes): false when it is not in memory. rooms: the mask of the rooms he is in (bit 30 the first).
template <class Peek>
bool otherFlightNear(const Peek& peek, uint32_t list, uint32_t rooms, Spot at, Spot left, float reach) {
    constexpr uint32_t kMark = 0x8000u;
    constexpr float kLevel = 300.f, kSame = 300.f;  // a flight's foot or top on his floor; the one he came off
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
    if (!group) return false;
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
                const uint32_t each = u16be(f + 14) >= 3 && u16be(f + 14) <= 8 ? u16be(f + 14) : 4u;
                for (uint32_t c = 0; at1 && c + each <= corners; c += each) {
                    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
                    bool all = true;
                    for (uint32_t n = 0; n < each; n++) {
                        uint8_t v[8];
                        if (!(all = peek(at1 + 8u * (c + n), v, sizeof v))) break;
                        const float p[3] = {ox + s16f(v), oy + s16f(v + 2), oz + s16f(v + 4)};
                        for (int a = 0; a < 3; a++) lo[a] = std::min(lo[a], p[a]), hi[a] = std::max(hi[a], p[a]);
                    }
                    if (!all || hi[1] - lo[1] < 200.f) continue;  // (a landing with the mark is a floor of its own)
                    if (std::abs(lo[1] - at.y) > kLevel && std::abs(hi[1] - at.y) > kLevel) continue;
                    if (std::hypot(off(at.x, lo[0], hi[0]), off(at.z, lo[2], hi[2])) > reach) continue;
                    if (std::hypot(off(left.x, lo[0], hi[0]), off(left.z, lo[2], hi[2])) < kSame &&
                        left.y > lo[1] - kSame && left.y < hi[1] + kSame)
                        continue;
                    return true;
                }
            }
        }
    }
    return false;
}

}  // namespace rt
