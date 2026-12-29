// Where the indices are in the vertices of a draw, and the largest one each array is asked for (gx_vertex.cpp).
//
// The hardware reads an indexed attribute straight from the game's memory; Aurora is given the array, so it has to know how
// far the draw reads into it. The largest index says so, and finding it is most of what the bridge does for a draw: a stage
// has some 6,000 of them a picture, with a position, a normal, a colour and a coordinate for every vertex. All of them are
// read in one go through the vertices, eight 16-bit numbers at a time.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace rt::gfx {

struct VertexIndices {
    static constexpr uint32_t kArrays = 12;  // position, normal, two colours, eight coordinates (CP arrays 0-11)
    static constexpr uint32_t kMost = 14;  // indices a vertex can have: a normal may have three
    struct Index {
        uint8_t array, offset, bytes;  // which array it is of, where it is in the vertex, 1 or 2 bytes
        uint8_t window, lane;  // (2 bytes) which 16 bytes of the vertex it is read with, and where in them
    };
    Index index[kMost];
    uint8_t window[kMost];  // where each run of 16 bytes starts
    uint32_t count = 0, windows = 0;
    uint32_t size = 0;  // of a vertex
    bool known = false;
};

inline uint32_t componentBytes(uint32_t format) { return format <= 1 ? 1 : format <= 3 ? 2 : format == 4 ? 4 : 0; }
inline uint32_t colourBytes(uint32_t format) {
    constexpr uint8_t kBytes[8] = {2, 3, 4, 2, 3, 4, 0, 0};
    return kBytes[format & 7];
}

// The vertices the CP registers describe: VCD lo and hi, and the draw's own VAT A, B and C.
inline VertexIndices vertexIndices(uint32_t lo, uint32_t hi, uint32_t A, uint32_t B, uint32_t C) {
    VertexIndices v;
    uint32_t at = uint32_t(__builtin_popcount(lo & 0x1FF));  // (matrix indices, a byte each)
    const auto attribute = [&](uint32_t type, uint32_t array, uint32_t direct, uint32_t indices) {
        if (type == 1) at += direct;
        else if (type >= 2)
            for (uint32_t i = 0; i < indices; i++) {
                const uint32_t bytes = type == 2 ? 1 : 2;
                VertexIndices::Index& x = v.index[v.count++];
                x = {uint8_t(array), uint8_t(at), uint8_t(bytes), 0, 0};
                if (bytes == 2) {
                    const uint32_t from = v.windows ? at - v.window[v.windows - 1] : 0;
                    if (!v.windows || from > 14 || (from & 1)) v.window[v.windows++] = uint8_t(at);
                    x.window = uint8_t(v.windows - 1);
                    x.lane = uint8_t((at - v.window[x.window]) / 2);
                }
                at += bytes;
            }
    };
    attribute((lo >> 9) & 3, 0, componentBytes((A >> 1) & 7) * ((A & 1) ? 3 : 2), 1);
    const bool tangents = (A >> 9) & 1;
    attribute((lo >> 11) & 3, 1, componentBytes((A >> 10) & 7) * (tangents ? 9 : 3), tangents && (A >> 31) ? 3 : 1);
    attribute((lo >> 13) & 3, 2, colourBytes((A >> 14) & 7), 1);
    attribute((lo >> 15) & 3, 3, colourBytes((A >> 18) & 7), 1);
    // each coordinate: how many there are (bit 0) and their format (bits 1-3)
    const uint32_t coordinate[8] = {A >> 21, B, B >> 9, B >> 18, B >> 27, C >> 5, C >> 14, C >> 23};
    for (uint32_t t = 0; t < 8; t++)
        attribute((hi >> (2 * t)) & 3, 4 + t, componentBytes((coordinate[t] >> 1) & 7) * ((coordinate[t] & 1) ? 2 : 1),
                  1);
    v.size = at;
    v.known = true;
    return v;
}

// The largest index of the wanted ones (a bit each, as in v.index) in `count` vertices, by array. Reads nothing past them.
inline void largestIndices(const uint8_t* vertices, uint32_t count, const VertexIndices& v, uint32_t wanted,
                           uint32_t (&largest)[VertexIndices::kArrays]) {
    typedef uint16_t Eight __attribute__((vector_size(16)));
    const auto most = [](Eight& so, const uint8_t* at) {
        Eight now;
        memcpy(&now, at, sizeof now);
        now = Eight(now << 8) | Eight(now >> 8);  // (big-endian)
        so = now > so ? now : so;
    };
    std::fill(largest, largest + VertexIndices::kArrays, 0u);
    uint32_t windows = 0;
    for (uint32_t i = 0; i < v.count; i++) {
        if (!((wanted >> i) & 1)) continue;
        const VertexIndices::Index& x = v.index[i];
        if (x.bytes == 2) {
            windows |= 1u << x.window;
            continue;
        }
        const uint8_t* q = vertices + x.offset;
        uint32_t so = largest[x.array];
        for (uint32_t k = 0; k < count; k++, q += v.size) so = std::max<uint32_t>(so, *q);
        largest[x.array] = so;
    }
    const size_t bytes = size_t(count) * v.size;
    for (uint32_t w = 0; w < v.windows; w++) {
        if (!((windows >> w) & 1)) continue;
        Eight so = {};
        const size_t from = v.window[w];
        // the vertices with 16 bytes from there on still in the draw, then the last ones, with nothing after them
        const uint32_t whole =
            bytes >= from + 16 ? uint32_t(std::min<size_t>(count, (bytes - from - 16) / v.size + 1)) : 0;
        const uint8_t* q = vertices + from;
        for (uint32_t k = 0; k < whole; k++, q += v.size) most(so, q);
        for (uint32_t k = whole; k < count; k++, q += v.size) {
            uint8_t last[16] = {};
            memcpy(last, q, std::min<size_t>(16, size_t(vertices + bytes - q)));
            most(so, last);
        }
        for (uint32_t i = 0; i < v.count; i++) {
            const VertexIndices::Index& x = v.index[i];
            if (((wanted >> i) & 1) && x.bytes == 2 && x.window == w)
                largest[x.array] = std::max<uint32_t>(largest[x.array], so[x.lane]);
        }
    }
}

}  // namespace rt::gfx
