// VR Missions: what this version changes in the content's own files (rooms, cameras, sounds), as the difference from the
// published ones: <program>/vr/changes.bin, made by tools/vr_changes.py. The files on the disk stay as they are, and one
// that is not the published one (newer content, or a player's own) is read as it is. A file may also be a new one.
#include <SDL3/SDL_filesystem.h>
#include <zlib.h>
#include <zstd.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "vr_core.h"
#include "../bytes.h"

namespace rt::vr {
namespace {

constexpr size_t kHead = 16, kEntry = 64,
                 kName = 40;  // (an entry: its name, was, is, bytes, how many now, where, how many here)

u32 sumOf(const std::vector<u8>& d) { return u32(crc32(0, d.data(), uInt(d.size()))); }

const std::vector<u8>& changes() {
    static const std::vector<u8> d = [] {
        const char* base = SDL_GetBasePath();
        const std::string b = base ? base : "";
        std::ifstream in(std::filesystem::path(std::u8string(b.begin(), b.end())) / "vr" / "changes.bin",
                         std::ios::binary);
        std::vector<u8> r((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const bool ok = r.size() >= kHead && !memcmp(r.data(), "MGSTTVRC", 8) && le32(&r[8]) == 1 &&
                        kHead + kEntry * u64(le32(&r[12])) <= r.size();
        if (!ok) r.clear();
        logf("vr",
             ok ? "%u of the content's files changed by this version"
                : "no vr/changes.bin: the content's files as published",
             ok ? le32(&r[12]) : 0);
        return r;
    }();
    return d;
}

}  // namespace

// `path`: a file of the content, by its folder and its name ("su01/07815FCB.bin" at the end); `data`: as read, changed here
void contentChanged(const std::string& path, std::vector<u8>& data) {
    const std::vector<u8>& c = changes();
    size_t cut = path.rfind('/');
    if (c.empty() || cut == std::string::npos || !cut) return;
    cut = path.rfind('/', cut - 1);
    const std::string name = path.substr(cut == std::string::npos ? 0 : cut + 1);
    for (u32 i = 0, n = le32(&c[12]); i < n && name.size() < kName; i++) {
        const u8* e = &c[kHead + kEntry * i];
        if (memcmp(e, name.c_str(), name.size() + 1) != 0) continue;
        const u32 was = le32(e + kName), is = le32(e + kName + 4), bytes = le32(e + kName + 8),
                  now = le32(e + kName + 12), at = le32(e + kName + 16), here = le32(e + kName + 20);
        if (u64(at) + here > c.size() || data.size() != bytes || sumOf(data) != was) return;
        std::vector<u8> to(now);
        ZSTD_DCtx* x = ZSTD_createDCtx();
        ZSTD_DCtx_refPrefix(x, data.data(), data.size());
        const size_t got = ZSTD_decompressDCtx(x, to.data(), to.size(), &c[at], here);
        ZSTD_freeDCtx(x);
        if (got == now && sumOf(to) == is) data = std::move(to);
        else logf("vr", "%s: its change could not be made", name.c_str());
        return;
    }
}

std::vector<u8> contentAdded(const std::string& name) {
    const std::vector<u8>& c = changes();
    std::vector<u8> to;
    for (u32 i = 0, n = c.empty() ? 0 : le32(&c[12]); i < n && name.size() < kName; i++) {
        const u8* e = &c[kHead + kEntry * i];
        if (le32(e + kName + 8) || memcmp(e, name.c_str(), name.size() + 1) != 0) continue;
        const u32 is = le32(e + kName + 4), now = le32(e + kName + 12), at = le32(e + kName + 16),
                  here = le32(e + kName + 20);
        if (u64(at) + here > c.size()) break;
        to.resize(now);
        if (ZSTD_decompress(to.data(), to.size(), &c[at], here) != now || sumOf(to) != is) to.clear();
        break;
    }
    return to;
}

}  // namespace rt::vr
