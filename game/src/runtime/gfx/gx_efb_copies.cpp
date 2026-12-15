// The GX bridge: EFB copies.
// ---------------------------------------------------------------------------------------
// EFB copies
// ---------------------------------------------------------------------------------------
// Inverse of GXSetTexCopyDst's encoding: format bits 3-6, intensity (bits 15-16 = 3), and a
// depth copy when the PE pixel format is Z24.
#include "gx_bridge_internal.h"

namespace rt::gfx {
namespace gx_impl {

u32 copyFormat(u32 cp) {
    const u32 f = ((cp >> 4) & 7) | (((cp >> 3) & 1) << 3);
    const bool intensity = ((cp >> 15) & 3) == 3;
    const bool depth = (s_bp[0x43] & 7) == 3;
    if (depth) {
        switch (f) {
        case 0: return 0x30;  // GX_CTF_Z4
        case 1:
        case 8: return 0x11;  // GX_TF_Z8
        case 6: return 0x16;  // GX_TF_Z24X8
        case 9: return 0x39;  // GX_CTF_Z8M
        case 10: return 0x3A;  // GX_CTF_Z8L
        case 11:
        case 3: return 0x13;  // GX_TF_Z16
        case 12: return 0x3C;  // GX_CTF_Z16L
        default: return 0x16;
        }
    }
    if (intensity) {
        switch (f) {
        case 0: return 0;  // GX_TF_I4
        case 1: return 1;  // GX_TF_I8
        case 2: return 2;  // GX_TF_IA4
        case 3: return 3;  // GX_TF_IA8
        case 6: return 0x26;  // GX_CTF_YUVA8
        default: return 1;
        }
    }
    switch (f) {
    case 0: return 0x20;  // GX_CTF_R4
    case 1:
    case 8: return 0x28;  // GX_CTF_R8
    case 2: return 0x22;  // GX_CTF_RA4
    case 3: return 0x23;  // GX_CTF_RA8
    case 4: return 4;  // GX_TF_RGB565
    case 5: return 5;  // GX_TF_RGB5A3
    case 6: return 6;  // GX_TF_RGBA8
    case 7: return 0x27;  // GX_CTF_A8
    case 9: return 0x29;  // GX_CTF_G8
    case 10: return 0x2A;  // GX_CTF_B8
    case 11: return 0x2B;  // GX_CTF_RG8
    case 12: return 0x2C;  // GX_CTF_GB8
    default: return 6;
    }
}

// bytes an EFB copy of w x h texels takes in memory, by its texture format (copyFormat)
u32 copyBytes(u32 fmt, u32 w, u32 h) {
    const u32 bits = texelBits(fmt);
    const u32 bw = bits <= 8 ? 8 : 4, bh = bits == 4 ? 8 : 4, bytes = bits == 32 ? 64 : 32;
    return ((w + bw - 1) / bw) * ((h + bh - 1) / bh) * bytes;
}

void prepareCopy(u32 cp) {
    const u32 tl = s_bp[0x49], wh = s_bp[0x4A];
    const u32 left = tl & 0x3FF, top = (tl >> 10) & 0x3FF;
    const u32 w = (wh & 0x3FF) + 1, h = ((wh >> 10) & 0x3FF) + 1;
    if (cp & (1u << 14)) {  // to the XFB
        s_dispDests.insert((s_bp[0x4B] & 0xFFFFFF) << 5);  // (see CopyDest)
        aur(GX_AURORA_LOAD_DISP_COPY_SRC);
        fifo::write_u32(left);
        fifo::write_u32(top);
        fifo::write_u32(w);
        fifo::write_u32(h);
        return;
    }
    const bool half = (cp >> 9) & 1;
    const u32 dw = half ? (w + 1) / 2 : w, dh = half ? (h + 1) / 2 : h;
    const u32 dest = (s_bp[0x4B] & 0xFFFFFF) << 5;
    u8* host = physPtr(dest, 32);
    if (s_copyLog) {  // texture copies: each kind (destination, size, format) its first 3 times, then every 1,000th
        static std::unordered_map<u64, u32> seen;
        const u64 key = (u64(dest) << 32) ^ (u64(w) << 20) ^ (u64(h) << 8) ^ copyFormat(cp) ^ (half ? 1u << 31 : 0);
        const u32 n = ++seen[key];
        if (n <= 3 || n % 1000 == 0)
            logf("gfx",
                 "texture copy src %u,%u %ux%u%s -> %08X format %u%s (%u draws in the frame; copy %u of its kind)",
                 left, top, w, h, half ? " half" : "", dest, copyFormat(cp), (cp & (1u << 11)) ? ", clear" : "",
                 s_frameDraws, n);
    }
    {
        CopyDest& d = s_copyDests[dest];
        const u32 fmt = copyFormat(cp);
        d.w = dw;
        d.h = dh;
        d.bits = texelBits(fmt);
        d.bytes = std::max(d.bytes, copyBytes(fmt, dw, dh));
        const u8* mem = physPtr(dest, d.bytes);
        if (!mem) mem = physPtr(dest, d.bytes = copyBytes(fmt, dw, dh));
        d.hash = mem ? XXH3_64bits(mem, d.bytes) : 0;
        d.checked = s_frames;
    }
    aur(GX_AURORA_LOAD_COPY_SRC);
    fifo::write_u32(left);
    fifo::write_u32(top);
    fifo::write_u32(w);
    fifo::write_u32(h);
    aur(GX_AURORA_LOAD_COPY_DST);
    fifo::write_u32(dw);
    fifo::write_u32(dh);
    fifo::write_u32(copyFormat(cp));
    fifo::write_u8(half ? 1 : 0);
    aur(GX_AURORA_LOAD_COPY_DEST);
    fifo::write_u64(reinterpret_cast<u64>(host));
}

}  // namespace gx_impl
}  // namespace rt::gfx
