// clang++ -std=c++20 -O2 -I game/src/runtime tests/palette-range/palette_range_test.cpp
#include "gfx/palette_range.h"

#include <cstdio>
#include <random>
#include <vector>

using rt::gfx::PaletteRange;
using rt::gfx::paletteRange;

static int bad = 0, done = 0;
static void want(bool ok, const char* what, unsigned is = 0) {
    done++;
    if (!ok) bad++, printf("FAILS: %s (%u)\n", what, is);
}

// the same, one entry at a time
static PaletteRange slow(unsigned fmt, const std::vector<uint8_t>& d) {
    PaletteRange r;
    const auto one = [&](uint32_t v) { r.lo = v < r.lo ? v : r.lo, r.hi = v > r.hi ? v : r.hi; };
    for (size_t i = 0; i < d.size(); i++) {
        if (fmt == 8) one(d[i] & 15), one(d[i] >> 4);
        else if (fmt == 9) one(d[i]);
        else if (i % 2 == 0 && i + 1 < d.size()) one((uint32_t(d[i]) << 8 | d[i + 1]) & 0x3FFF);
    }
    return r;
}

int main() {
    std::mt19937 rng(2116);
    for (const unsigned fmt : {8u, 9u, 10u}) {
        want(paletteRange(fmt, nullptr, 0).lo > paletteRange(fmt, nullptr, 0).hi, "nothing in it", fmt);
        for (int n = 0; n < 3000; n++) {
            std::vector<uint8_t> d((1 + rng() % 40) * 32);
            // (a narrow range at first, so that it does not use the whole palette; a value of the ends put anywhere)
            const unsigned from = rng() % 200, wide = 1 + rng() % (256 - from);
            for (auto& b : d) b = n % 3 ? uint8_t(from + rng() % wide) : uint8_t(from);
            if (n % 5 == 0) d[rng() % d.size()] = uint8_t(rng());
            if (n % 7 == 0) d.back() = uint8_t(n % 2 ? 0 : 255);
            const PaletteRange a = paletteRange(fmt, d.data(), uint32_t(d.size())), b = slow(fmt, d);
            want(a.lo == b.lo && a.hi == b.hi, "as one entry at a time", fmt);
        }
    }
    // the whole palette in its first sixty-four bytes: what comes after does not matter
    std::vector<uint8_t> all(128, 0x55);
    all[3] = 0x0F;
    want(paletteRange(8, all.data(), 128).lo == 0 && paletteRange(8, all.data(), 128).hi == 15, "all sixteen");
    all[3] = 0, all[70] = 255;
    want(paletteRange(9, all.data(), 128).lo == 0 && paletteRange(9, all.data(), 128).hi == 255, "all of the 256");
    printf("%d checks, %d failed\n", done, bad);
    return bad != 0;
}
