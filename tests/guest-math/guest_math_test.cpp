// cl /std:c++20 /EHsc /I game/src/runtime tests/guest-math/guest_math_test.cpp
// The matrix sums done four numbers at a time, against the PowerPC's own steps one number at a time: the same bits.
#include "guest_math.h"

#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

namespace g = rt::gmath;
static int bad = 0, done = 0;
static std::mt19937 rnd(20261229);

static void put(uint8_t* p, uint32_t w) {
    p[0] = uint8_t(w >> 24), p[1] = uint8_t(w >> 16), p[2] = uint8_t(w >> 8), p[3] = uint8_t(w);
}
static uint32_t bits(const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
static float num(const uint8_t* p) {
    const uint32_t w = bits(p);
    float f;
    memcpy(&f, &w, 4);
    return f;
}
static uint32_t asBits(float f) {
    uint32_t w;
    memcpy(&w, &f, 4);
    return w;
}
// as the game's are (a turn, a place in the world, 0 and 1), or any plain number at all
static float any(int kind) {
    const float turn = float(int(rnd() % 2001) - 1000) / 1000.f;
    switch (kind == 0 ? rnd() % 6 : kind == 1 ? 6 : 7) {
    case 0: return 0.f;
    case 1: return -0.f;
    case 2: return 1.f;
    case 3:
    case 4: return turn;
    case 5: return turn * float(rnd() % 40000);
    case 6: return std::ldexp(turn == 0.f ? 1.f : turn, int(rnd() % 40) - 20);
    default: {
        const uint32_t w = (rnd() & 0x807FFFFFu) | ((1 + rnd() % 254) << 23);
        float f;
        memcpy(&f, &w, 4);
        return f;
    }
    }
}
static std::vector<uint8_t> numbers(size_t n, int kind) {
    std::vector<uint8_t> v(4 * n);
    for (size_t i = 0; i < n; i++) put(&v[4 * i], asBits(any(kind)));
    return v;
}
static float mul(float a, float b) { return float(double(a) * double(b)); }
static float mad(float a, float b, float c) { return float(std::fma(double(a), double(b), double(c))); }
// a sum past the greatest number has no one right sign of "not a number": the same kind is enough
static bool same(uint32_t a, uint32_t b) {
    const auto none = [](uint32_t w) { return (w & 0x7FFFFFFFu) > 0x7F800000u; };
    return a == b || (none(a) && none(b));
}
static void check(const char* what, bool took, const uint8_t* got, const std::vector<float>& want) {
    done++;
    bool ok = took;
    for (size_t i = 0; ok && i < want.size(); i++) ok = same(bits(got + 4 * i), asBits(want[i]));
    if (!ok && bad++ < 20) printf("FAILS: %s\n", what);
}
static float row(const uint8_t* v, const uint8_t* m, int col) {  // v x M's column
    float s = mul(num(v), num(m + 4 * col));
    for (int k = 1; k < 4; k++) s = mad(num(v + 4 * k), num(m + 16 * k + 4 * col), s);
    return s;
}

int main() {
    uint8_t out[64];
    for (int round = 0; round < 60000; round++) {
        const int kind = round % 3;
        const auto a = numbers(16, kind), b = numbers(16, kind), v = numbers(4, kind);
        std::vector<float> w;
        for (int c = 0; c < 4; c++) w.push_back(row(&v[0], &a[0], c));
        check("a row by a matrix", g::rowTimes44(&a[0], &v[0], out), out, w);

        w.clear();
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++) w.push_back(row(&a[16 * size_t(r)], &b[0], c));
        check("4x4 by 4x4", g::concat44(&a[0], &b[0], out), out, w);

        w.clear();
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++) {
                const uint8_t* l = &a[16 * size_t(r)];
                float s = mad(num(l + 8), num(&b[32 + 4 * size_t(c)]),
                              mad(num(l + 4), num(&b[16 + 4 * size_t(c)]), mul(num(l), num(&b[4 * size_t(c)]))));
                if (c >= 2) s = mad(c == 3 ? 1.f : 0.f, num(l + 12), s);
                w.push_back(s);
            }
        check("3x4 by 3x4", g::concat34(&a[0], &b[0], out), out, w);

        w.clear();
        for (int r = 0; r < 3; r++) {
            const uint8_t* m = &a[16 * size_t(r)];
            const float first = mad(num(m + 8), num(&v[8]), mul(num(m), num(&v[0]))),
                        second = mad(num(m + 12), 1.f, mul(num(m + 4), num(&v[4])));
            w.push_back(float(double(first) + double(second)));
        }
        check("a point moved", g::move34(&a[0], &v[0], out), out, w);

        w.clear();
        for (size_t i = 0; i < 3; i++) w.push_back(float(double(num(&a[4 * i])) + double(num(&b[4 * i]))));
        check("a sum", g::add3(&a[0], &b[0], out), out, w);

        w.clear();
        for (size_t i = 0; i < 16; i++) w.push_back(num(&a[4 * (i % 4 * 4 + i / 4)]));
        g::transpose44(&a[0], out);
        check("rows for columns", true, out, w);

        const uint32_t n = rnd() % 12;
        const auto p = numbers(4 * std::max(n, 1u), kind);
        const bool widen = rnd() & 1;
        const float margin = float(rnd() % 3000);
        std::vector<float> lo, hi;
        for (size_t k = 0; k < 3; k++) {
            float l = num(&p[4 * k]), h = l;
            for (size_t i = 0; i < n; i++) {
                const float x = num(&p[16 * i + 4 * k]);
                if (!(l < x)) l = x;
                if (!(h > x)) h = x;
            }
            lo.push_back(widen ? float(double(l) - double(margin)) : l),
                hi.push_back(widen ? float(double(h) + double(margin)) : h);
        }
        const bool took = g::boxOf(&p[0], n, widen, margin, out, out + 16);
        check("the least corner", took, out, lo), check("the greatest corner", took, out + 16, hi);

        // one that is no plain number, anywhere: left to the translated code
        static const uint32_t kOdd[] = {0x7F800000u, 0xFF800000u, 0x7FC00000u, 0x7F800001u, 1u, 0x807FFFFFu};
        auto odd = a;
        put(&odd[4 * (rnd() % 16)], kOdd[rnd() % 6]);
        done += 2;
        if (g::concat44(&odd[0], &b[0], out) || g::concat44(&b[0], &odd[0], out))
            bad++, printf("FAILS: an odd number taken\n");
        auto oddPoint = v;
        put(&oddPoint[4 * (rnd() % 3)], kOdd[rnd() % 6]);
        done += 2;
        if (g::move34(&a[0], &oddPoint[0], out) || g::add3(&oddPoint[0], &b[0], out))
            bad++, printf("FAILS: an odd point taken\n");
        if (bad > 40) break;
    }
    printf("%d checks, %d bad\n", done, bad);
    return bad != 0;
}
