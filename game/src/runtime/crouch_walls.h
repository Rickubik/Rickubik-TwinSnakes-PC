// The walls that stop Snake on his feet, for when he walks crouched (posture.cpp): the game, which never walks him so, looks
// for them at the height of his middle, and what begins above it - the container on four posts at the start of the docks, a
// shelf, a duct - it would let him into, where he can neither stand up nor walk out.
//
// They are looked for all round him, at the heights he has standing, and what is kept is where each was met and the way it
// faces. From that alone it is known how near he would be a step further on any way: a way that takes him nearer than kKeep
// is shut, one that does not take him nearer than he is stays open however near that is. So he is never held by a wall he
// is already too near to (he may come up from lying beside one), and goes along it as along any other.
//
// The step itself is not straight: his body goes from side to side with it, and each time he sets off he is some 20 to one
// side of where he stood. What of that takes him nearer than he may be is taken back (back). Pure: tests/crouch-walls.
#pragma once

#include <algorithm>
#include <cmath>

namespace rt {

class CrouchWalls {
public:
    static constexpr int kWays = 24, kHeights = 3;
    // The game itself holds him 474 off what it sees: looked for that far and no further, its own walls are never met, and
    // he comes to those of here a little nearer than to them (his shoulders are, crouched)
    static constexpr float kLook = 473, kKeep = 424, kStep = 40;
    static constexpr int kTurn = 110;  // how far he turns in a frame
    // what counts as no nearer: the sums' own error and no more, or along a long wall he is let into it little by little
    static constexpr float kSame = .02f;

    void forget() { n_ = 0; }
    // one met, from his middle; which way it faces, to any length and to either side
    void met(float x, float z, float nx, float nz) {
        const float far = std::hypot(x, z), l = std::hypot(nx, nz);
        if (n_ >= kWays * kHeights || far < 1 || l < 1e-6f) return;
        const float to = (x * nx + z * nz) / l;  // how far off its plane he is
        if (std::abs(to) < 1) return;
        const float s = to < 0 ? -1.f : 1.f;
        met_[n_++] = {far, std::abs(to), s * nx / l, s * nz / l};
    }
    bool any() const { return n_ > 0; }
    // how near the nearest is; and after a step that way (the game's angles, 4096 a turn)
    float nearest() const { return after(0, 0); }
    float after(int way) const {
        const float a = float(way) * (6.2831853f / 4096);
        return after(std::sin(a) * kStep, std::cos(a) * kStep);
    }
    bool open(int way) const {
        const float then = after(way);
        return then >= kKeep || then > nearest() - kSame;
    }
    // the way he goes for the one the stick points: that one, or the nearest to it that is open (along the wall); -1 none,
    // or he is asked squarely into it
    int past(int way) const {
        way &= 0xFFF;
        if (open(way)) return way;
        for (int by = 64; by <= 896; by += 64)
            for (const int side : {by, -by})
                if (open(way + side)) return (way + side) & 0xFFF;
        return -1;
    }

    // since he was `was` from the nearest, a step has brought him nearer than kKeep: how far he is to be put back, straight
    // away from it. More than a step is none of his walking: false
    bool back(float was, float& x, float& z) const {
        const Met* m = nullptr;
        for (int i = 0; i < n_; i++)
            if (!m || met_[i].far < m->far) m = &met_[i];
        if (!m) return false;
        const float by = std::min(was, kKeep) - m->far;
        if (by <= kSame || by > kStep) return false;
        const float off = by * m->off / m->far;  // (along the ray, off its plane)
        x = -m->nx * off, z = -m->nz * off;
        return true;
    }

private:
    struct Met {
        float far, off, nx, nz;  // along the ray, off its plane, and from him to it
    };
    // each wall taken as going on past where it was met: along the same ray it is then as much nearer as its plane is
    // (less than nothing: past it)
    float after(float x, float z) const {
        float least = 1e9f;
        for (int i = 0; i < n_; i++) {
            const Met& m = met_[i];
            least = std::min(least, m.far * (m.off - x * m.nx - z * m.nz) / m.off);
        }
        return least;
    }
    Met met_[kWays * kHeights] = {};
    int n_ = 0;
};

}  // namespace rt
