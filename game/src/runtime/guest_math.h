// The game's matrix sums done four numbers at a time (native_math.cpp), with the very results of the translated code.
//
// The PowerPC's paired singles are worked out as the translation does (emit.cpp): in double, each step rounded to single. The
// guest's numbers are big-endian; what takes them apart here wants plain ones - no NaN, infinity or denormal, whose bits the
// translation carries by a path of its own (ctx.h s2d) - and says so when it finds another: the caller then leaves the whole
// of it to the translated code. Pure: tests/guest-math.
#pragma once
#include <cstdint>
#include <cstring>

namespace rt::gmath {

typedef uint8_t Bytes __attribute__((vector_size(16)));
typedef uint32_t Words __attribute__((vector_size(16)));
typedef float Singles __attribute__((vector_size(16)));
typedef double Doubles __attribute__((vector_size(32)));

// (without AVX a Doubles goes between functions in another way than with it, and clang says so: here none is ever called)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wpsabi"
#define MGSTT_GMATH [[gnu::always_inline]] inline
MGSTT_GMATH Words turned(Words w) {
    const Bytes b = Bytes(w);
    return Words(__builtin_shufflevector(b, b, 3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12));
}
MGSTT_GMATH Words load(const uint8_t* p) {
    Words w;
    memcpy(&w, p, sizeof w);
    return turned(w);
}
// three numbers, and `last`'s bits as the fourth
MGSTT_GMATH Words load3(const uint8_t* p, uint32_t last = 0) {
    uint8_t b[16] = {};
    memcpy(b, p, 12);
    Words w = load(b);
    w[3] = last;
    return w;
}
MGSTT_GMATH void store(uint8_t* p, Singles v, uint32_t bytes = 16) {
    const Words w = turned(Words(v));
    memcpy(p, &w, bytes);
}
// The ones that are not plain numbers, gathered over all that is read: odd() at the end.
struct Odd {
    Words any = {};
    MGSTT_GMATH Words operator()(Words w) {
        const Words t =
            (w << 1) - 0x01000000u;  // a normal: below 0xFE000000; a zero: 0xFF000000; the others from there on
        any |= Words(t >= 0xFE000000u) & Words(t != 0xFF000000u);
        return w;
    }
    MGSTT_GMATH bool odd() const {
        uint64_t half[2];
        memcpy(half, &any, sizeof half);
        return (half[0] | half[1]) != 0;
    }
};
MGSTT_GMATH Doubles wide(Words w) { return __builtin_convertvector(Singles(w), Doubles); }
MGSTT_GMATH Doubles single(Doubles v) { return __builtin_convertvector(__builtin_convertvector(v, Singles), Doubles); }
MGSTT_GMATH Doubles times(Doubles a, double k) { return single(a * Doubles{k, k, k, k}); }
// a * k + b, rounded once as the fused operation is, then to single
MGSTT_GMATH Doubles plus(Doubles a, double k, Doubles b) {
    Doubles r;
    for (int i = 0; i < 4; i++) r[i] = __builtin_fma(a[i], k, b[i]);
    return single(r);
}

// out = v x M: four rows of four, `v` a row of four
MGSTT_GMATH Doubles rowTimes(Doubles v, const Doubles (&m)[4]) {
    return plus(m[3], v[3], plus(m[2], v[2], plus(m[1], v[1], times(m[0], v[0]))));
}

inline bool rowTimes44(const uint8_t* m, const uint8_t* v, uint8_t* out) {
    Odd is;
    Doubles rows[4];
    for (int i = 0; i < 4; i++) rows[i] = wide(is(load(m + 16 * i)));
    const Doubles row = wide(is(load(v)));
    if (is.odd()) return false;
    store(out, __builtin_convertvector(rowTimes(row, rows), Singles));
    return true;
}

// out = a x b, both four by four
inline bool concat44(const uint8_t* a, const uint8_t* b, uint8_t* out) {
    Odd is;
    Doubles rows[4], left[4];
    for (int i = 0; i < 4; i++) rows[i] = wide(is(load(b + 16 * i))), left[i] = wide(is(load(a + 16 * i)));
    if (is.odd()) return false;
    for (int i = 0; i < 4; i++) store(out + 16 * i, __builtin_convertvector(rowTimes(left[i], rows), Singles));
    return true;
}

// out = a x b, both three rows of four (the fourth is 0 0 0 1)
inline bool concat34(const uint8_t* a, const uint8_t* b, uint8_t* out) {
    Odd is;
    Doubles rows[3], left[3];
    for (int i = 0; i < 3; i++) rows[i] = wide(is(load(b + 16 * i))), left[i] = wide(is(load(a + 16 * i)));
    if (is.odd()) return false;
    constexpr Doubles kLast{0., 0., 0., 1.};
    for (int i = 0; i < 3; i++) {
        const Doubles r = plus(rows[2], left[i][2], plus(rows[1], left[i][1], times(rows[0], left[i][0])));
        const Doubles moved =
            plus(kLast, left[i][3], r);  // (the first two are left as they are: not even a -0 changes)
        store(out + 16 * i, __builtin_convertvector(Doubles{r[0], r[1], moved[2], moved[3]}, Singles));
    }
    return true;
}

// out = m x (v, 1), m three rows of four
inline bool move34(const uint8_t* m, const uint8_t* v, uint8_t* out) {
    Odd is;
    const Words a = is(load(m)), b = is(load(m + 16)), c = is(load(m + 32)), point = is(load3(v));
    if (is.odd()) return false;
    const Words ab = __builtin_shufflevector(a, b, 0, 4, 1, 5), cc = __builtin_shufflevector(c, c, 0, 0, 1, 1);
    const Words AB = __builtin_shufflevector(a, b, 2, 6, 3, 7), CC = __builtin_shufflevector(c, c, 2, 2, 3, 3);
    const Doubles x = wide(__builtin_shufflevector(ab, cc, 0, 1, 4, 4)),
                  y = wide(__builtin_shufflevector(ab, cc, 2, 3, 6, 6)),
                  z = wide(__builtin_shufflevector(AB, CC, 0, 1, 4, 4)),
                  w = wide(__builtin_shufflevector(AB, CC, 2, 3, 6, 6));
    const Doubles by = wide(point);
    const Doubles first = plus(z, by[2], times(x, by[0])), second = plus(w, 1., times(y, by[1]));
    store(out, __builtin_convertvector(first + second, Singles), 12);
    return true;
}

inline bool add3(const uint8_t* a, const uint8_t* b, uint8_t* out) {
    Odd is;
    const Words x = is(load3(a)), y = is(load3(b));
    if (is.odd()) return false;
    store(out, __builtin_convertvector(wide(x) + wide(y), Singles), 12);
    return true;
}

// four by four, rows for columns: the bits as they are
inline void transpose44(const uint8_t* m, uint8_t* out) {
    Words r[4];
    memcpy(r, m, sizeof r);
    const Words a = __builtin_shufflevector(r[0], r[1], 0, 4, 1, 5),
                b = __builtin_shufflevector(r[2], r[3], 0, 4, 1, 5);
    const Words c = __builtin_shufflevector(r[0], r[1], 2, 6, 3, 7),
                d = __builtin_shufflevector(r[2], r[3], 2, 6, 3, 7);
    const Words t[4] = {__builtin_shufflevector(a, b, 0, 1, 4, 5), __builtin_shufflevector(a, b, 2, 3, 6, 7),
                        __builtin_shufflevector(c, d, 0, 1, 4, 5), __builtin_shufflevector(c, d, 2, 3, 6, 7)};
    memcpy(out, t, sizeof t);
}

// The least and the greatest of `count` points, sixteen bytes each (x, y, z), and of the first in any case; both moved out by
// `margin`. An equal one (0 and -0) takes the later point's, as the game's comparison does.
inline bool boxOf(const uint8_t* points, uint32_t count, bool widen, float margin, uint8_t* least, uint8_t* greatest) {
    Odd is;
    Singles lo = Singles(is(load3(points))), hi = lo;
    for (uint32_t i = 0; i < count; i++) {
        const Singles p = Singles(is(load3(points + 16 * size_t(i))));
        lo = lo < p ? lo : p;
        hi = hi > p ? hi : p;
    }
    if (is.odd()) return false;
    if (widen) {
        const double m = margin;
        lo = __builtin_convertvector(__builtin_convertvector(lo, Doubles) - Doubles{m, m, m, m}, Singles);
        hi = __builtin_convertvector(__builtin_convertvector(hi, Doubles) + Doubles{m, m, m, m}, Singles);
    }
    store(least, lo, 12);
    store(greatest, hi, 12);
    return true;
}
#undef MGSTT_GMATH

}  // namespace rt::gmath
#pragma clang diagnostic pop
