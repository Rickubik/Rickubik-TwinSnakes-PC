// The GX bridge: vertex arrays.
// ---------------------------------------------------------------------------------------
// vertex arrays
// ---------------------------------------------------------------------------------------
#include "gx_bridge_internal.h"

#include "vertex_indices.h"

namespace rt::gfx {
namespace gx_impl {

u64 s_arraySends = 0, s_arrayBytes = 0;  // statistics (stats)

void sendArray(u32 n, u32 need) {
    Array& a = s_arrays[n];
    if (!a.base) return;
    if (a.sentSize && need <= a.sentSize) return;
    u32 size = a.sentSize ? a.sentSize : 256;
    while (size < need) size *= 2;
    const u32 maxSize = kMem1Mapped - (a.base & 0x01FFFFFF);
    if (size > maxSize) size = maxSize;
    if (size == a.sentSize) return;  // (up to the end of memory already)
    u8* host = physPtr(a.base, size);
    if (!host) return;
    aur(u16(GX_AURORA_LOAD_ARRAYBASE | n));
    fifo::write_u64(reinterpret_cast<u64>(host));
    fifo::write_u32(size);
    fifo::write_u8(0);  // big-endian data
    a.sentSize = size;
    s_arraySends++;
    s_arrayBytes += size;
}

u32 compSize(u32 fmt) { return componentBytes(fmt); }

// Where the indices are in the vertices of each format: worked out at the first draw after its registers changed.
static VertexIndices s_indices[8];
void vertexFormatChanged(u32 formats) {
    for (u32 f = 0; f < 8; f++)
        if ((formats >> f) & 1) s_indices[f].known = false;
}

// Before a draw: grow each indexed array to cover the largest index used.
void prepareArrays(const u8* p) {
    const u32 fmt = p[0] & 7;
    VertexIndices& v = s_indices[fmt];
    if (!v.known) v = vertexIndices(s_vcdLo, s_vcdHi, s_vatA[fmt], s_vatB[fmt], s_vatC[fmt]);
    // an array that already went up big enough for any index is not looked at
    u32 wanted = 0;
    for (u32 i = 0; i < v.count; i++) {
        const Array& a = s_arrays[v.index[i].array];
        const u32 stride = a.stride ? a.stride : 16;
        if (!a.sentSize || a.sentSize < (v.index[i].bytes == 1 ? 256u : 65536u) * stride + 16) wanted |= 1u << i;
    }
    if (!wanted) return;
    u32 largest[VertexIndices::kArrays];
    largestIndices(p + 3, be16(p + 1), v, wanted, largest);
    u32 last = ~0u;
    for (u32 i = 0; i < v.count; i++) {
        const u32 n = v.index[i].array;
        if (!((wanted >> i) & 1) || n == last) continue;  // (a normal's three indices are of one array)
        last = n;
        const u32 stride = s_arrays[n].stride ? s_arrays[n].stride : 16;
        sendArray(n, (largest[n] + 1) * stride + 16);
    }
}

}  // namespace gx_impl
}  // namespace rt::gfx
