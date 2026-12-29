// cl /std:c++20 /EHsc /I game/src/runtime/gfx tests/vertex-indices/vertex_indices_test.cpp
// The largest index each array is asked for, against the plain way of finding it: one attribute and one vertex at a time.
#include "vertex_indices.h"

#include <cstdio>
#include <random>
#include <vector>

using rt::gfx::VertexIndices;
static int bad = 0, done = 0;
static void check(bool ok, const char* what, unsigned a = 0, unsigned b = 0) {
    done++;
    if (!ok && bad++ < 20) printf("FAILS: %s (%u, %u)\n", what, a, b);
}

struct Plain {
    uint32_t array, offset, bytes;
};

// where everything is, written out from the hardware's own description
static uint32_t plain(uint32_t lo, uint32_t hi, uint32_t A, uint32_t B, uint32_t C, std::vector<Plain>& all) {
    static const uint32_t kNumber[8] = {1, 1, 2, 2, 4, 0, 0, 0}, kColour[8] = {2, 3, 4, 2, 3, 4, 0, 0};
    uint32_t at = 0;
    for (int i = 0; i < 9; i++) at += (lo >> i) & 1;
    const auto put = [&](uint32_t type, uint32_t array, uint32_t direct) {
        if (type == 1) at += direct;
        if (type == 2) all.push_back({array, at, 1}), at += 1;
        if (type == 3) all.push_back({array, at, 2}), at += 2;
    };
    put((lo >> 9) & 3, 0, kNumber[(A >> 1) & 7] * (2 + (A & 1)));
    const uint32_t normal = (lo >> 11) & 3;
    const bool nine = (A >> 9) & 1;
    put(normal, 1, kNumber[(A >> 10) & 7] * (nine ? 9 : 3));
    if (normal > 1 && nine && (A >> 31)) put(normal, 1, 0), put(normal, 1, 0);
    put((lo >> 13) & 3, 2, kColour[(A >> 14) & 7]);
    put((lo >> 15) & 3, 3, kColour[(A >> 18) & 7]);
    const uint32_t two[8] = {(A >> 21) & 1, B & 1,        (B >> 9) & 1,  (B >> 18) & 1,
                             (B >> 27) & 1, (C >> 5) & 1, (C >> 14) & 1, (C >> 23) & 1};
    const uint32_t format[8] = {(A >> 22) & 7, (B >> 1) & 7, (B >> 10) & 7, (B >> 19) & 7,
                                (B >> 28) & 7, (C >> 6) & 7, (C >> 15) & 7, (C >> 24) & 7};
    for (int t = 0; t < 8; t++) put((hi >> (2 * t)) & 3, 4 + t, kNumber[format[t]] * (1 + two[t]));
    return at;
}

int main() {
    std::mt19937 r(20261229);
    for (int round = 0; round < 20000; round++) {
        // the game's own vertices are 16-bit indices all through; the rest is what the hardware allows
        const bool games = round % 3 == 0;
        const uint32_t lo = games ? 0x7E00 | (r() & 1) : r() & 0x1FFFF,
                       hi = games ? 3 | (r() & 0xC) : r() & r() & 0xFFFF;
        const uint32_t A = r(), B = r(), C = r();
        std::vector<Plain> all;
        const uint32_t size = plain(lo, hi, A, B, C, all);
        const VertexIndices v = rt::gfx::vertexIndices(lo, hi, A, B, C);
        check(v.size == size, "the size of a vertex", v.size, size);
        check(v.count == all.size(), "how many indices it has", v.count, uint32_t(all.size()));
        if (v.count != all.size() || !size) continue;
        for (uint32_t i = 0; i < v.count; i++)
            check(v.index[i].array == all[i].array && v.index[i].offset == all[i].offset &&
                      v.index[i].bytes == all[i].bytes,
                  "where an index is", i, all[i].offset);

        const uint32_t count = round % 7 == 0 ? r() % 3 : r() % 60;
        std::vector<uint8_t> memory(size_t(count) * size + 64,
                                    0xFF);  // (what is after the draw would be the largest of all)
        const uint32_t top = 1u << (r() % 17);
        for (size_t i = 0; i + 64 < memory.size(); i++) memory[i] = uint8_t(r());
        for (uint32_t k = 0; k < count; k++)
            for (const Plain& x : all) {
                const uint32_t index = r() % top;
                uint8_t* at = &memory[size_t(k) * size + x.offset];
                if (x.bytes == 1) at[0] = uint8_t(index);
                else at[0] = uint8_t(index >> 8), at[1] = uint8_t(index);
            }
        const uint32_t wanted = round % 2 ? r() & ((1u << v.count) - 1) : (1u << v.count) - 1;
        uint32_t want[VertexIndices::kArrays] = {}, got[VertexIndices::kArrays];
        for (uint32_t i = 0; i < v.count; i++)
            for (uint32_t k = 0; ((wanted >> i) & 1) && k < count; k++) {
                const uint8_t* at = &memory[size_t(k) * size + all[i].offset];
                want[all[i].array] =
                    std::max<uint32_t>(want[all[i].array], all[i].bytes == 1 ? at[0] : at[0] << 8 | at[1]);
            }
        rt::gfx::largestIndices(memory.data(), count, v, wanted, got);
        for (uint32_t n = 0; n < VertexIndices::kArrays; n++)
            check(got[n] == want[n], "the largest index of an array", got[n], want[n]);
    }
    printf("%d checks, %d bad\n", done, bad);
    return bad != 0;
}
