// Numbers as files and memory keep them - the console's big-endian, the PlayStation's and the port's own little-endian -
// and the checksum the port's tables use.
#pragma once
#include <cstddef>
#include <cstdint>

namespace rt {

inline uint32_t be16(const uint8_t* p) { return uint32_t(p[0]) << 8 | p[1]; }
inline uint32_t be32(const uint8_t* p) { return be16(p) << 16 | be16(p + 2); }
inline uint32_t le16(const uint8_t* p) { return uint32_t(p[1]) << 8 | p[0]; }
inline uint32_t le32(const uint8_t* p) { return le16(p + 2) << 16 | le16(p); }
inline uint64_t le64(const uint8_t* p) { return uint64_t(le32(p + 4)) << 32 | le32(p); }

// CRC-32 (zlib's); `before`: the checksum of what comes before p
uint32_t crcOf(const uint8_t* p, size_t n, uint32_t before = 0);

}  // namespace rt
