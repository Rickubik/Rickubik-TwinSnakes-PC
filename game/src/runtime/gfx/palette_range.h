// The lowest and the highest entry of its palette a texture uses: part of its name in a texture pack, as Dolphin and Aurora
// have it. A plain pass over the bytes, sixty-four at a time, that stops once all of the palette is in use: std::min over a
// list of three was a call into the library for each byte, 7 ms a picture where such textures are on the screen
// (tex_dump.cpp; pure: tests/palette-range)
#pragma once

#include <algorithm>
#include <cstdint>

namespace rt::gfx {

struct PaletteRange {
    uint32_t lo = 0xFFFF, hi = 0;  // (nothing read: lo over hi)
};

// fmt: 8 two entries a byte, 9 one, 10 one in two bytes (14 bits)
inline PaletteRange paletteRange(uint32_t fmt, const uint8_t* data, uint32_t bytes) {
    PaletteRange r;
    constexpr uint32_t kBlock = 64;
    for (uint32_t at = 0; at < bytes; at += kBlock) {
        const uint32_t end = std::min(at + kBlock, bytes);
        if (fmt == 10) {
            for (uint32_t i = at; i + 1 < end; i += 2) {
                const uint32_t v = (uint32_t(data[i]) << 8 | data[i + 1]) & 0x3FFF;
                r.lo = v < r.lo ? v : r.lo, r.hi = v > r.hi ? v : r.hi;
            }
            continue;
        }
        const uint8_t most = fmt == 8 ? 15 : 255;
        uint8_t lo = 255, hi = 0;
        if (fmt == 8)
            for (uint32_t i = at; i < end; i++) {
                const uint8_t a = data[i] & 15, b = data[i] >> 4, low = a < b ? a : b, high = a < b ? b : a;
                lo = low < lo ? low : lo, hi = high > hi ? high : hi;
            }
        else
            for (uint32_t i = at; i < end; i++) {
                const uint8_t v = data[i];
                lo = v < lo ? v : lo, hi = v > hi ? v : hi;
            }
        r.lo = lo < r.lo ? lo : r.lo, r.hi = hi > r.hi ? hi : r.hi;
        if (r.lo == 0 && r.hi == most) return r;  // (it uses all of it)
    }
    return r;
}

}  // namespace rt::gfx
