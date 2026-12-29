// VR Missions: the pictures of their achievements, drawn here - no file, nothing taken from anywhere. Each has two: had, the
// thing in its mode's colour over the training room's grid, and not had yet, its outline alone in grey.
// A picture is 100 by 100: shapes added to one another or cut out, each known by how far a point is from its edge.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace rt::vraw {

class Pen {
public:
    Pen& disc(float x, float y, float r) { return put({kDisc, cuts, {x, y, r}}); }
    Pen& ring(float x, float y, float r, float half) { return put({kRing, cuts, {x, y, r, half}}); }
    Pen& box(float x, float y, float hw, float hh, float degrees = 0, float round = 1.2f) {
        return put({kBox, cuts, {x, y, hw, hh, degrees * 0.0174533f, round}});
    }
    Pen& line(float x0, float y0, float x1, float y1, float half) { return put({kLine, cuts, {x0, y0, x1, y1, half}}); }
    Pen& three(float x0, float y0, float x1, float y1, float x2, float y2) {
        return put({kThree, cuts, {x0, y0, x1, y1, x2, y2}});
    }
    Pen& cut(bool on = true) { return cuts = on, *this; }  // what follows is taken away
    Pen& at(float x, float y, float times) {
        return ox = x, oy = y, size = times, *this;
    }  // what follows is drawn there

    float off(float px, float py) const {  // from the edge: negative inside
        float d = 1e9f;
        for (const Shape& s : shapes) {
            const float e = of(s, (px - s.x) / s.size, (py - s.y) / s.size) * s.size;
            d = s.cuts ? std::max(d, -e) : std::min(d, e);
        }
        return d;
    }
    bool empty() const { return shapes.empty(); }

private:
    enum Kind { kDisc, kRing, kBox, kLine, kThree };
    struct Shape {
        Kind kind;
        bool cuts;
        float f[6] = {};
        float x = 0, y = 0, size = 1;
    };
    std::vector<Shape> shapes;
    bool cuts = false;
    float ox = 0, oy = 0, size = 1;
    Pen& put(Shape s) { return s.x = ox, s.y = oy, s.size = size, shapes.push_back(s), *this; }

    static float segment(float px, float py, float x0, float y0, float x1, float y1) {
        const float dx = x1 - x0, dy = y1 - y0, l = dx * dx + dy * dy;
        const float t = l > 0 ? std::clamp(((px - x0) * dx + (py - y0) * dy) / l, 0.f, 1.f) : 0.f;
        return std::hypot(px - x0 - t * dx, py - y0 - t * dy);
    }
    static float of(const Shape& s, float px, float py) {
        const float* f = s.f;
        switch (s.kind) {
        case kDisc: return std::hypot(px - f[0], py - f[1]) - f[2];
        case kRing: return std::abs(std::hypot(px - f[0], py - f[1]) - f[2]) - f[3];
        case kBox: {
            const float c = std::cos(f[4]), n = std::sin(f[4]), x = px - f[0], y = py - f[1];
            const float dx = std::abs(x * c + y * n) - f[2] + f[5], dy = std::abs(y * c - x * n) - f[3] + f[5];
            return std::hypot(std::max(dx, 0.f), std::max(dy, 0.f)) + std::min(std::max(dx, dy), 0.f) - f[5];
        }
        case kLine: return segment(px, py, f[0], f[1], f[2], f[3]) - f[4];
        case kThree: {
            const float d = std::min({segment(px, py, f[0], f[1], f[2], f[3]), segment(px, py, f[2], f[3], f[4], f[5]),
                                      segment(px, py, f[4], f[5], f[0], f[1])});
            const auto side = [&](int a, int b) {
                return (f[b] - f[a]) * (py - f[a + 1]) - (f[b + 1] - f[a + 1]) * (px - f[a]);
            };
            const float a = side(0, 2), b = side(2, 4), c = side(4, 0);
            return (a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0) ? -d : d;
        }
        }
        return 1e9f;
    }
};

// --- the things -----------------------------------------------------------------------------------
namespace art {

inline void cube(Pen& p) {  // the training room, seen from outside: a box of lines
    for (const auto& [x0, y0, x1, y1] : {std::array<float, 4>{26, 34, 58, 34},
                                         {58, 34, 58, 66},
                                         {58, 66, 26, 66},
                                         {26, 66, 26, 34},
                                         {42, 20, 74, 20},
                                         {74, 20, 74, 52},
                                         {26, 34, 42, 20},
                                         {58, 34, 74, 20},
                                         {58, 66, 74, 52}})
        p.line(x0, y0, x1, y1, 2.1f);
    p.disc(42, 50, 5.5f);
}
inline void goal(Pen& p) {  // the mark every mission ends on: a point turned down, and its lid
    p.three(28, 30, 72, 30, 50, 74).three(28, 26, 72, 26, 50, 14);
}
inline void pistol(Pen& p) {
    p.box(52, 40, 27, 6.5f)
        .box(17, 40, 9, 4)
        .box(66, 58, 6.5f, 15, -12)
        .ring(53, 51, 6, 1.6f)
        .line(78, 34, 82, 31, 1.8f);
    p.cut().box(62, 36.5f, 9, 1).box(66, 60, 1, 8, -12).cut(false);
}
inline void rifle(Pen& p) {  // FA-MAS
    p.box(55, 45, 29, 6.5f)
        .line(12, 45, 28, 45, 2)
        .line(34, 31, 72, 31, 2.2f)
        .line(36, 32, 32, 40, 2)
        .line(71, 32, 74, 40, 2);
    p.box(43, 58, 4, 9, 8).box(66, 60, 5, 12, 6).box(83, 48, 5, 9).ring(51, 53, 5, 1.4f).line(16, 45, 16, 40, 1.4f);
    p.cut().box(60, 44, 11, 1.1f).cut(false);
}
inline void grenade(Pen& p) {
    p.disc(49, 60, 21)
        .box(49, 36, 7.5f, 6)
        .line(55, 31, 72, 44, 2.4f)
        .line(72, 44, 73, 58, 2.4f)
        .ring(36, 27, 6.5f, 1.6f);
    p.cut().box(49, 60, 22, 1).box(49, 60, 1, 22).box(49, 50, 19, .9f).box(49, 70, 19, .9f).cut(false);
}
inline void claymore(Pen& p) {
    p.box(50, 42, 29, 16, 0, 5)
        .line(34, 58, 27, 76, 2)
        .line(38, 58, 43, 76, 2)
        .line(66, 58, 73, 76, 2)
        .line(62, 58, 57, 76, 2)
        .box(50, 23, 6, 3.4f);
    p.cut().box(50, 36, 21, 1.4f).box(50, 43, 15, 1.4f).box(50, 50, 21, 1.4f).cut(false);
}
inline void charge(Pen& p) {  // C4
    p.box(47, 53, 28, 17, 0, 2.5f).line(62, 36, 70, 24, 1.7f).line(70, 24, 84, 27, 1.7f).line(84, 27, 82, 44, 1.7f);
    p.cut()
        .box(39, 51, 14, 8)
        .box(66, 53, 1, 16)
        .cut(false)
        .box(39, 51, 11, 5)
        .cut()
        .box(36, 51, 1, 3.4f)
        .box(42, 51, 1, 3.4f)
        .cut(false)
        .disc(82, 47, 4);
}
inline void nikita(Pen& p) {
    p.box(56, 43, 26, 9)
        .three(10, 43, 26, 34, 26, 52)
        .box(27, 43, 5, 6)
        .box(50, 60, 4.5f, 10, 6)
        .box(67, 58, 8, 7)
        .box(60, 30, 9, 3.4f)
        .line(60, 33, 60, 36, 2);
    p.cut().box(56, 43, 19, 1.2f).cut(false);
}
inline void stinger(Pen& p) {
    p.box(50, 40, 39, 5.5f, -14)
        .box(15, 48.5f, 4.5f, 8.5f, -14)
        .box(85, 31.5f, 4, 7.5f, -14)
        .box(40, 57, 4, 9, -4)
        .box(55, 53, 5, 7, -14)
        .box(33, 30, 9, 6, -14);
    p.cut().box(33, 30, 5.5f, 2.6f, -14).cut(false);
}
inline void sniper(Pen& p) {  // PSG1
    p.line(6, 47, 40, 47, 1.9f)
        .box(56, 47, 18, 5.5f)
        .box(47, 34, 15, 3.6f)
        .box(32, 34, 3, 5.2f)
        .box(62, 34, 3, 4.6f)
        .box(84, 50, 10, 7.5f)
        .box(63, 60, 4, 9, -10)
        .box(49, 58, 4.5f, 7);
    p.line(22, 49, 15, 68, 1.5f).line(22, 49, 29, 68, 1.5f).cut().box(80, 55, 7, 1.6f).cut(false);
}
inline void eyes(Pen& p) {  // a soldier from above and what he sees
    p.three(50, 26, 18, 76, 82, 76).cut().three(50, 40, 31, 70, 69, 70).cut(false).disc(50, 24, 9);
}
inline void steps(Pen& p, float x) {
    p.box(x, 60, 3.4f, 6, 8, 3)
        .box(x + 1, 69.5f, 2.6f, 2.4f, 8, 2)
        .box(x + 13, 44, 3.4f, 6, 8, 3)
        .box(x + 14, 53.5f, 2.6f, 2.4f, 8, 2);
}
inline void clapper(Pen& p) {  // a take is over
    p.box(50, 58, 29, 18, 0, 2).box(50, 32, 29, 5.5f, -9).cut();
    for (int i = 0; i < 4; i++) p.box(29 + 15.f * float(i), 35.4f - 2.4f * float(i), 2.4f, 8, 24);
    p.box(50, 54, 20, 1.3f).box(50, 63, 20, 1.3f).cut(false);
}
inline void puzzle(Pen& p) {
    p.box(48, 54, 21, 21, 0, 2).disc(48, 30, 8).disc(72, 54, 8).cut().disc(27, 54, 7.6f).disc(48, 75, 7.6f).cut(false);
}
inline void glass(Pen& p) { p.ring(43, 41, 20, 4.4f).line(58, 57, 76, 76, 5.4f).line(33, 36, 40, 30, 1.8f); }
inline void dice(Pen& p) {  // any of them may come
    p.box(50, 48, 27, 27, 9, 6).cut();
    for (const auto& [x, y] : {std::array<float, 2>{-13, -13}, {13, -13}, {0, 0}, {-13, 13}, {13, 13}})
        p.disc(50 + x * .9877f - y * .1564f, 48 + x * .1564f + y * .9877f, 4.8f);
    p.cut(false);
}
inline void sword(Pen& p) {
    p.line(24, 78, 34, 68, 3.6f).box(38, 63, 9, 2.6f, 45).three(37, 58, 43, 64, 82, 18).line(20, 82, 22, 80, 4);
}
inline void twelve(Pen& p) {
    for (int i = 0; i < 12; i++)
        p.disc(50 + 31 * std::sin(float(i) * .5235988f), 48 - 31 * std::cos(float(i) * .5235988f), 5.4f);
    p.disc(50, 48, 11);
}
inline void watch(Pen& p, float x = 50, float y = 52, float s = 1) {
    p.at(x - 50 * s, y - 50 * s, s)
        .ring(50, 50, 25, 4.2f)
        .box(50, 19, 4, 4)
        .box(50, 14, 8, 2.6f)
        .line(70, 28, 74, 24, 3.2f)
        .line(50, 50, 50, 34, 2.4f)
        .line(50, 50, 60, 56, 2.4f)
        .at(0, 0, 1);
}
inline void target(Pen& p) {
    p.ring(50, 50, 27, 3.6f)
        .ring(50, 50, 14, 3.2f)
        .disc(50, 50, 4.6f)
        .line(50, 14, 50, 24, 2)
        .line(50, 76, 50, 86, 2)
        .line(14, 50, 24, 50, 2)
        .line(76, 50, 86, 50, 2);
}
inline void trooper(Pen& p) {
    p.disc(50, 32, 14).box(50, 68, 24, 16, 0, 12).cut().box(50, 32, 11, 3.2f, 0, 3).box(50, 85, 30, 6).cut(false);
}
inline void stairs(Pen& p) {
    for (int i = 0; i < 10; i++) p.box(18 + 7.1f * float(i), 74 - 2.5f * float(i), 2.7f, 6 + 2.5f * float(i), 0, .6f);
}
inline void fox(Pen& p) {  // his helmet: shut, one light across it
    p.box(50, 40, 22, 25, 0, 19)
        .box(50, 60, 15, 17, 0, 9)
        .box(28, 46, 3.2f, 10, 0, 2)
        .box(72, 46, 3.2f, 10, 0, 2)
        .cut();
    p.box(50, 42, 17, 4.2f, 0, 3.6f)
        .line(33, 55, 42, 60, 1.3f)
        .line(67, 55, 58, 60, 1.3f)
        .line(42, 60, 42, 76, 1.3f)
        .line(58, 60, 58, 76, 1.3f)
        .line(50, 14, 50, 32, 1)
        .cut(false)
        .disc(57, 42, 2.6f);
}
inline void cylinder(Pen& p) {  // Ocelot's six
    p.disc(50, 48, 31).cut();
    for (int i = 0; i < 6; i++)
        p.disc(50 + 18 * std::sin(float(i) * 1.0471976f), 48 - 18 * std::cos(float(i) * 1.0471976f), 6.6f);
    for (int i = 0; i < 6; i++)
        p.disc(50 + 35 * std::sin((float(i) + .5f) * 1.0471976f), 48 - 35 * std::cos((float(i) + .5f) * 1.0471976f),
               7.4f);
    p.disc(50, 48, 3.4f).cut(false).disc(50, 30, 3.6f);
}
inline void mask(Pen& p) {  // Mantis's
    p.box(50, 42, 23, 26, 0, 19)
        .line(28, 34, 15, 27, 2.6f)
        .line(72, 34, 85, 27, 2.6f)
        .line(29, 54, 17, 62, 2.6f)
        .line(71, 54, 83, 62, 2.6f)
        .cut()
        .disc(38.5f, 41, 9.4f)
        .disc(61.5f, 41, 9.4f)
        .disc(50, 67, 14.4f)
        .cut(false);
    p.disc(50, 67, 12.4f)
        .ring(38.5f, 41, 6, 1.5f)
        .ring(61.5f, 41, 6, 1.5f)
        .cut()
        .ring(50, 67, 7.4f, 1)
        .disc(50, 67, 2.4f)
        .cut(false);
}
inline void band(Pen& p) {  // Snake's
    p.disc(48, 46, 24)
        .cut()
        .box(48, 33, 40, 1.2f)
        .box(48, 45, 40, 1.2f)
        .cut(false)
        .line(68, 38, 86, 28, 3)
        .line(68, 40, 88, 42, 3);
}

}  // namespace art

struct Tint {
    float r, g, b;
};

// number: small, below on the right (0 none); clock: a watch above it, for what is done against time; two: chevrons on the
// left, for the weapons' second course
inline std::vector<std::uint8_t> picture(int n, const Pen& thing, const Tint& tint, int number, bool clock, bool two,
                                         bool had) {
    std::vector<std::uint8_t> px(size_t(n) * size_t(n) * 4);
    Pen time;
    if (clock)
        time.ring(83, 17, 8.6f, 1.9f)
            .line(83, 17, 83, 11.5f, 1.3f)
            .line(83, 17, 87, 19.5f, 1.3f)
            .box(83, 5.4f, 3.2f, 1.3f);
    Pen course;
    if (two)
        course.line(8, 17, 14, 11, 1.7f)
            .line(14, 11, 20, 17, 1.7f)
            .line(8, 24, 14, 18, 1.7f)
            .line(14, 18, 20, 24, 1.7f);
    Pen digits;
    float left = 96;
    if (number > 0) {
        static constexpr std::uint8_t kLit[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
        for (int v = number; v; v /= 10) {
            const float w = v % 10 == 1 ? 0.f : 7.f, h = 7, x = left - w - 2.2f, y = 77.5f;  // its upper left
            const std::uint8_t lit = kLit[v % 10];
            const float at[7][4] = {{x, y, x + w, y},
                                    {x + w, y, x + w, y + h},
                                    {x + w, y + h, x + w, y + 2 * h},
                                    {x, y + 2 * h, x + w, y + 2 * h},
                                    {x, y + h, x, y + 2 * h},
                                    {x, y, x, y + h},
                                    {x, y + h, x + w, y + h}};
            for (int i = 0; i < 7; i++)
                if (lit & (1 << i)) digits.line(at[i][0], at[i][1], at[i][2], at[i][3], 1.35f);
            left = x - 1.4f;
        }
        left -= 1.6f;
    }
    const float unit = 100.f / float(n);  // one pixel
    const auto mix = [](float a, float b, float t) { return a + (b - a) * t; };
    const auto cover = [&](float d) { return std::clamp(.5f - d / unit, 0.f, 1.f); };
    const auto stripe = [&](float at, float every, float half) {  // a line of the grid
        const float f = std::abs(at / every - std::round(at / every)) * every;
        return std::clamp(1.f - (f - half) / std::max(half, .001f), 0.f, 1.f);
    };
    for (int iy = 0; iy < n; iy++)
        for (int ix = 0; ix < n; ix++) {
            const float x = (float(ix) + .5f) * unit, y = (float(iy) + .5f) * unit;
            float c[3];
            const auto lay = [&](float r, float g, float b, float a) {
                c[0] = mix(c[0], r, a), c[1] = mix(c[1], g, a), c[2] = mix(c[2], b, a);
            };
            // the room: dark, its floor a grid that runs away from the eye
            const float down = y / 100;
            if (had) c[0] = mix(8, 20, down), c[1] = mix(14, 34, down), c[2] = mix(14, 26, down);
            else c[0] = mix(11, 20, down), c[1] = mix(13, 23, down), c[2] = mix(15, 26, down);
            if (y > 56) {
                const float deep = y - 52, thin = unit * 1.1f / deep;
                const float g = std::max(stripe((x - 50) / deep, .42f, thin * .8f),
                                         stripe(26.f / deep, .32f, thin * 26.f / deep * .5f)) *
                                std::min(1.f, (y - 56) / 22);
                if (had) lay(96, 170, 80, .42f * g);
                else lay(110, 124, 130, .3f * g);
            }
            // the thing
            const float d = thing.off(x, y);
            if (had) {
                lay(tint.r, tint.g, tint.b, .42f * std::exp(-std::max(d, 0.f) / 5));
                lay(4, 8, 8, cover(d - 1.5f) * .85f);  // a dark edge
                const float lit = std::clamp(1.15f - y / 85, 0.f, .72f);
                lay(mix(tint.r, 255, lit), mix(tint.g, 255, lit), mix(tint.b, 255, lit), cover(d));
            } else {
                lay(44, 51, 55, cover(d) * .75f);
                lay(168, 180, 186, cover(std::abs(d) - .95f));
            }
            // its marks
            if (clock) {
                lay(6, 10, 11, cover(std::hypot(x - 83, y - 16) - 13) * .82f);
                const float e = cover(time.off(x, y));
                if (had) lay(236, 244, 240, e);
                else lay(172, 184, 190, e);
            }
            if (two && x < 26 && y < 30) {
                const float e = cover(course.off(x, y));
                lay(6, 10, 11, cover(course.off(x, y) - 1.8f) * .82f);
                if (had) lay(236, 244, 240, e);
                else lay(172, 184, 190, e);
            }
            if (number > 0 && y > 72 && x > left - 2) {
                const float bx = std::max(left - x, 0.f), by = std::max(74.f - y, 0.f);
                lay(6, 10, 11, cover(std::hypot(bx, by) - .4f) * .86f);
                const float e = cover(digits.off(x, y));
                if (had) lay(255, 226, 150, e);
                else lay(184, 196, 202, e);
            }
            // the rim
            const float rim = std::min({x, y, 100 - x, 100 - y});
            if (had)
                lay(mix(tint.r, 255, .25f), mix(tint.g, 255, .25f), mix(tint.b, 255, .25f), cover(rim - 3.2f)),
                    lay(4, 8, 8, cover(std::abs(rim - 4.1f) - .7f) * .7f);
            else lay(98, 110, 116, cover(rim - 2.2f));
            std::uint8_t* q = &px[(size_t(iy) * size_t(n) + size_t(ix)) * 4];
            for (int i = 0; i < 3; i++) q[i] = std::uint8_t(std::clamp(c[i], 0.f, 255.f) + .5f);
            q[3] = 255;
        }
    return px;
}

}  // namespace rt::vraw
