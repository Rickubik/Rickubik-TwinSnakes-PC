#include "dub_cuts.h"

#include <algorithm>

#include "bytes.h"

namespace rt {
namespace {
constexpr u32 kSector = 2048;
struct Cut {
    u32 sector, sectors, check;  // the scene's first sector, its length, the checksum of its start
};
constexpr Cut kCuts[] = {
    {0x00DADu, 1860u, 0x451DB400u},  // the sound: 109 s of 113
    {0x01E77u, 2417u, 0x00ECCBA4u},  // 120 of 123
    {0x02EFBu, 531u, 0x244FAC43u},   // 28 of 36
    {0x0310Eu, 1974u, 0x1529CACDu},  // 91 of 103
    {0x03C4Du, 626u, 0xB28F7B7Du},   // 33 of 35
    {0x05E2Au, 2346u, 0xB2D7BD72u},  // 133 of 136
    {0x06B9Bu, 2168u, 0xCB1ACD3Fu},  // 116 of 124
    {0x07413u, 1758u, 0x246F567Cu},  // 94 of 96
    {0x0D8EFu, 8265u, 0x4603850Cu},  // 175 of 370: the DARPA chief
    {0x2C80Fu, 1227u, 0x45562363u},  // 72 of 74
};
}  // namespace

Parts dubCutScenes(u64 size, const std::function<bool(u64 at, u8* to, u32 n)>& read) {
    Parts parts;
    std::vector<u8> start(0x10000);
    for (const Cut& c : kCuts) {
        const u64 at = u64(c.sector) * kSector, end = at + u64(c.sectors) * kSector;
        if (end <= size && read(at, start.data(), u32(start.size())) && crcOf(start.data(), start.size()) == c.check)
            parts.emplace_back(at, end);
    }
    return parts;
}

bool eachPiece(const Parts& parts, u64 at, u32 n, const std::function<bool(bool in, u64 at, u32 n)>& piece) {
    bool ok = true;
    const u64 last = at + n;
    const auto upTo = [&](u64 to, bool in) {
        const u64 end = std::min(to, last);
        if (at >= end) return;
        ok &= piece(in, at, u32(end - at));
        at = end;
    };
    for (const auto& [from, to] : parts) upTo(from, false), upTo(to, true);
    upTo(last, false);
    return ok;
}

}  // namespace rt
