// The checksum of bytes.h.
#include "bytes.h"

#include <array>

namespace rt {

uint32_t crcOf(const uint8_t* p, size_t n, uint32_t before) {
    static const auto table = [] {
        std::array<std::array<uint32_t, 256>, 4> t{};
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = i;
            for (int bit = 0; bit < 8; bit++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            t[0][i] = v;
        }
        for (uint32_t i = 0; i < 256; i++)
            for (size_t k = 1; k < 4; k++) t[k][i] = (t[k - 1][i] >> 8) ^ t[0][t[k - 1][i] & 0xFF];
        return t;
    }();
    uint32_t c = ~before;
    for (; n >= 4; p += 4, n -= 4) {  // (four bytes at a time: codec.dat has 12 MB)
        c ^= le32(p);
        c = table[3][c & 0xFF] ^ table[2][(c >> 8) & 0xFF] ^ table[1][(c >> 16) & 0xFF] ^ table[0][c >> 24];
    }
    for (; n; p++, n--) c = table[0][(c ^ *p) & 0xFF] ^ (c >> 8);
    return ~c;
}

}  // namespace rt
