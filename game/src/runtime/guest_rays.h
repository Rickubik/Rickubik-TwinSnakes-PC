// The game's own rays through its map and its lists of actors, for what is drawn over the world (camera_cones.cpp,
// field_aids.cpp). They run on a copy of the game's registers, below its stack: nothing of the game's is changed.
#pragma once

#include "hle_game_internal.h"

#include <algorithm>
#include <array>
#include <bit>
#include <vector>

namespace rt {
extern volatile u32 g_irqLine;  // (events.cpp)

inline float guestFloat(u32 a) { return std::bit_cast<float>(rd32(a)); }
inline void guestFloat(u32 a, float v) { wr32(a, std::bit_cast<u32>(v)); }

struct GuestRays {
    static constexpr u32 kAll = 0xF, kWalls = 1;  // what is looked for; of kind()
    int asked = 0;
    u32 map = 0, kinds = kAll;  // the room's: a control's words at +0xA4 and +0xC0

    explicit GuestRays(const Ctx& c) : g_(c), saved_(std::to_array(c.r)) {
        saved_[1] = (c.r[1] - 0x800u) & ~0xFu;
        from_ = saved_[1] + 0x400, to_ = from_ + 0x10, surface_ = to_ + 0x10;
        g_.msr &= ~0x8000u;
    }
    ~GuestRays() {
        if (asked && g_irqLine) g_irqPending = 1;
    }
    GuestRays(const GuestRays&) = delete;
    GuestRays& operator=(const GuestRays&) = delete;

    static bool whole() { return fns().ray && fns().point; }
    static bool surfaces() { return whole() && fns().kind && fns().surface; }

    // something of the map with one of these marks between the two; also: marks of its other kind of things
    bool between(const float a[3], const float b[3], u32 marks) { return between(a, b, marks, marks); }
    bool between(const float a[3], const float b[3], u32 marks, u32 also) {
        for (u32 i = 0; i < 3; i++) guestFloat(from_ + 4 * i, a[i]), guestFloat(to_ + 4 * i, b[i]);
        guestFloat(from_ + 12, 1), guestFloat(to_ + 12, 1);
        asked++;
        return call(fns().ray, map, from_, to_, kinds, marks, also) != 0;
    }
    // something that stops who has this control: a player's or a guard's, as the game asks it for its own steps
    bool stops(u32 control, const float a[3], const float b[3]) {
        map = rd32(control + 0xA4), kinds = rd32(control + 0xC0);
        return between(a, b, rd32(control + 0x9C), rd32(control + 0xB4));
    }
    // of what the last one met: where, a wall (kWalls) or a floor, and which way it faces (not to any length)
    void met(float p[3]) {
        call(fns().point, to_);
        for (u32 i = 0; i < 3; i++) p[i] = guestFloat(to_ + 4 * i);
    }
    u32 kind() { return call(fns().kind); }
    void faces(float n[3]) {
        const bool wall = kind() == kWalls;
        for (u32 i = 0; i < 0x50; i += 4) wr32(surface_ + i, 0);
        call(fns().surface, surface_, 0);
        const auto at = [&](u32 o) { return guestFloat(surface_ + o); };
        if (wall) n[0] = at(0x14) - at(4), n[1] = 0, n[2] = at(0) - at(0x10);
        else n[0] = at(0xC), n[1] = at(0x2C), n[2] = at(0x1C);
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
    struct Fns {
        GuestFn ray = lookupFn(gameSym("SightRay")), point = lookupFn(gameSym("SightRayPoint")),
                kind = lookupFn(gameSym("SightRayKind")), surface = lookupFn(gameSym("SightRaySurface"));
    };
    static const Fns& fns() {
        static const Fns f;
        return f;
    }
    template <class... A>
    u32 call(GuestFn fn, A... args) {
        std::copy(saved_.begin(), saved_.end(), g_.r);
        u32 i = 3;
        ((g_.r[i++] = args), ...);
        g_.lr = 0;
        fn(g_);
        return g_.r[3];
    }
    Ctx g_;
    std::array<u32, 32> saved_;
    u32 from_ = 0, to_ = 0, surface_ = 0;
};

// the actors whose tick is this function; whole: the last of an actor's bytes that is read
inline std::vector<u32> actorsThatRun(u32 tick, u32 whole) {
    constexpr u32 kLevels = 12, kLevelSize = 0x44, kMost = 24;
    static const u32 lists = gameSym("ActorLists");
    std::vector<u32> out;
    if (!lists || !tick) return out;
    for (u32 l = 0; l < kLevels; ++l) {
        u32 n = 0;
        for (u32 a = rd32(lists + l * kLevelSize); isMem1(a) && n < 512; a = rd32(a), ++n)
            if (rd32(a + 4) == tick && isMem1(a + whole) && out.size() < kMost) out.push_back(a);
    }
    return out;
}
}  // namespace rt
