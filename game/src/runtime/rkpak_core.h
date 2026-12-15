// The .rkp package format: the game's data (texture packs, texture mods, disc mods, the 3D
// case) in a few sealed files instead of thousands of loose ones. Shared by the game (vfs, mods.cpp) and the packer
// (tools/rkpack). Header-only, no dependencies.
//
// File: a 64-byte header, then the entries' bytes (each one ciphered on its own), then the index (ciphered).
//   header: "RKPK" | u32 version (1) | u32 entries | u32 flags (0) | u64 index offset | u64 index size |
//           16 bytes salt | u32 index check (FNV-1a of the plain index) | 12 bytes zero
//   index (plain): per entry u64 offset | u64 size | u16 path length | path (UTF-8, '/', relative to the folder
//           the .rkp file is in: Data/textures.rkp holds "textures/HD/...")
// Cipher: ChaCha20 (RFC 8439), seekable by its 64-byte block counter. The pack key comes from the master key and the
// pack's salt; entry i uses the nonce salt[0..4] | u64 i, the index the nonce salt[0..4] | ~0.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace rkpak {

constexpr uint32_t kVersion = 1;
constexpr size_t kHeaderSize = 64;
constexpr uint64_t kIndexNonce = ~0ull;

inline uint32_t rotl(uint32_t v, int c) { return (v << c) | (v >> (32 - c)); }
inline uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
inline uint64_t le64(const uint8_t* p) { return uint64_t(le32(p)) | uint64_t(le32(p + 4)) << 32; }
inline void put32(uint8_t* p, uint32_t v) {
    p[0] = uint8_t(v), p[1] = uint8_t(v >> 8), p[2] = uint8_t(v >> 16), p[3] = uint8_t(v >> 24);
}
inline void put64(uint8_t* p, uint64_t v) { put32(p, uint32_t(v)), put32(p + 4, uint32_t(v >> 32)); }

#define RKPAK_QR(a, b, c, d)                                                                                          \
    a += b, d ^= a, d = rotl(d, 16), c += d, b ^= c, b = rotl(b, 12), a += b, d ^= a, d = rotl(d, 8), c += d, b ^= c, \
                    b = rotl(b, 7)

// one 64-byte keystream block
inline void block(const uint32_t key[8], const uint32_t nonce[3], uint32_t counter, uint8_t out[64]) {
    uint32_t s[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574, key[0],  key[1],   key[2],   key[3],
                      key[4],     key[5],     key[6],     key[7],     counter, nonce[0], nonce[1], nonce[2]};
    uint32_t x[16];
    memcpy(x, s, sizeof x);
    for (int i = 0; i < 10; i++) {
        RKPAK_QR(x[0], x[4], x[8], x[12]), RKPAK_QR(x[1], x[5], x[9], x[13]), RKPAK_QR(x[2], x[6], x[10], x[14]),
            RKPAK_QR(x[3], x[7], x[11], x[15]);
        RKPAK_QR(x[0], x[5], x[10], x[15]), RKPAK_QR(x[1], x[6], x[11], x[12]), RKPAK_QR(x[2], x[7], x[8], x[13]),
            RKPAK_QR(x[3], x[4], x[9], x[14]);
    }
    for (int i = 0; i < 16; i++) put32(out + 4 * i, x[i] + s[i]);
}
#undef RKPAK_QR

struct Key {
    uint32_t w[8];
};

// the pack key: the master key's keystream for the salt's last 12 bytes, first 32 bytes
inline Key packKey(const uint8_t master[32], const uint8_t salt[16]) {
    Key m{}, k{};
    for (int i = 0; i < 8; i++) m.w[i] = le32(master + 4 * i);
    const uint32_t n[3] = {le32(salt + 4), le32(salt + 8), le32(salt + 12)};
    uint8_t b[64];
    block(m.w, n, 0x524B504Bu, b);
    for (int i = 0; i < 8; i++) k.w[i] = le32(b + 4 * i);
    memset(b, 0, sizeof b);
    return k;
}

// XOR `n` bytes at byte position `pos` of stream `id` (entry index, or kIndexNonce) into `data`
inline void crypt(const Key& k, const uint8_t salt[16], uint64_t id, uint64_t pos, uint8_t* data, size_t n) {
    const uint32_t nonce[3] = {le32(salt), uint32_t(id), uint32_t(id >> 32)};
    uint8_t ks[64];
    uint64_t blk = pos / 64;
    size_t skip = size_t(pos % 64);
    while (n) {
        block(k.w, nonce, uint32_t(blk), ks);
        const size_t take = (64 - skip) < n ? (64 - skip) : n;
        for (size_t i = 0; i < take; i++) data[i] ^= ks[skip + i];
        data += take, n -= take, skip = 0, blk++;
    }
}

inline uint32_t fnv1a(const uint8_t* p, size_t n, uint32_t h = 0x811C9DC5u) {
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x01000193u;
    return h;
}

}  // namespace rkpak
