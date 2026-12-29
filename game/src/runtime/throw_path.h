// How a thrown grenade goes (the game's GrenadeUpdate, the same numbers in the four editions): from the hand with a speed by
// how long the button was held; each frame it moves, then falls 9 more; what it meets turns it, a third of the speed left along
// it and half of it up; the fourth time it meets the floor it rolls out. What it meets is asked of the game (field_aids.cpp).
// Pure: tests/throw-path
#pragma once

#include <cmath>

namespace rt {

struct ThrowPath {
    static constexpr float kFall = 9, kAlong = 3, kUp = .5f, kBody = 40;  // a frame; its half width
    static constexpr int kFuse = 300, kRolls = 4;  // frames; the time on the floor it rolls out from
    struct V {
        float x = 0, y = 0, z = 0;
        V operator+(V b) const { return {x + b.x, y + b.y, z + b.z}; }
        V operator-(V b) const { return {x - b.x, y - b.y, z - b.z}; }
        V operator*(float k) const { return {x * k, y * k, z * k}; }
        float dot(V b) const { return x * b.x + y * b.y + z * b.z; }
        float length() const { return std::sqrt(dot(*this)); }
    };
    struct Met {
        bool any = false, wall = false;
        V at, faces;
    };

    // as it leaves the hand: how hard 0 to 2, low as he crouches, back over his shoulder, and the luck of the frame it leaves
    // in - six of them, -12% to +3%, one after the other
    static V speed(int hard, bool low, bool back, int luck) {
        const float n = float(2 * hard), by = 1 + .03f * float(luck - 4);
        V v = low ? V{0, 48 * (.05f * n + .4f), 70 * (.8f * n + 2)} : V{0, 48 * (.13f * n + 1), 70 * (n + 1)};
        if (back) v.z = -v.z;
        return v * by;
    }
    // that speed as he faces: turned about the up axis (0 to 4096) and, in the first person view, tilted
    static V turned(V v, float yaw, float pitch) {
        const float k = 6.2831853f / 4096, sy = std::sin(yaw * k), cy = std::cos(yaw * k), sp = std::sin(pitch * k),
                    cp = std::cos(pitch * k);
        const V t{v.x, v.y * cp - v.z * sp, v.y * sp + v.z * cp};
        return {t.x * cy + t.z * sy, t.y, t.z * cy - t.x * sy};
    }

    V at, by;
    int frames = 0, floors = 0, meets = 0;
    bool rests = false;

    ThrowPath(V from, V speed) : at(from), by(speed) {}
    // a frame of it; ask(from, to) -> Met. False: it has come to rest, or its time is up
    template <class Ask>
    bool step(Ask&& ask) {
        if (rests || frames >= kFuse) return false;
        frames++;
        if (turns_) {
            const float n = faces_.length();
            V v = went_;
            if (n > 1e-6f) v = v - faces_ * (2 * v.dot(faces_) / (n * n));
            by = {v.x / kAlong, v.y * kUp, v.z / kAlong};
            turns_ = false;
        }
        went_ = by;
        at.y = std::ceil(at.y);  // (as the game keeps it)
        const Met m = ask(at, at + by);
        if (m.any) {
            const V way = m.at - at;
            const float far = way.length();
            if (far > 1e-4f) by = way * ((far - kBody) / far);  // (nearer than its body: back)
            meets++;
        }
        at = at + by;
        if (m.any) {
            turns_ = true, faces_ = m.faces;
            if (!m.wall && m.at.y < at.y && ++floors >= kRolls) rests = true;
        }
        by.y -= kFall;
        return true;
    }

private:
    V went_, faces_;
    bool turns_ = false;
};

}  // namespace rt
