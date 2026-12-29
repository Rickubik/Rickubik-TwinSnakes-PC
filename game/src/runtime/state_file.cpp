// A save state's file (state_file.h).
#include "state_file.h"

#include <xxhash.h>
#include <zstd.h>

#include <cstddef>
#include <cstring>
#include <filesystem>
#include <memory>

namespace rt::state {
namespace {

constexpr u64 kMostPayload = 1ull << 30;
u64 ownSum(const Header& h) { return XXH3_64bits(&h, offsetof(Header, own)); }
std::filesystem::path pathOf(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

}  // namespace

Written writeFile(const std::string& path, Header h, const std::vector<u8>& payload, u64& bytes, std::string& why) {
    memcpy(h.magic, "MGST", 4);
    h.version = kVersion;
    h.payloadSize = payload.size();
    h.payloadHash = XXH3_64bits(payload.data(), payload.size());
    std::vector<u8> z(ZSTD_compressBound(payload.size()));
    const size_t n = ZSTD_compress(z.data(), z.size(), payload.data(), payload.size(), 1);
    if (ZSTD_isError(n)) return why = ZSTD_getErrorName(n), Written::Failed;
    h.compressedSize = n;
    h.own = ownSum(h);
    const std::string tmp = path + ".tmp";
    std::error_code ec, none;
    const auto space = std::filesystem::space(pathOf(path).parent_path(), ec);
    if (!ec && space.available <= n + (8u << 20)) return why = "no room on the disk", Written::NoRoom;
    ec.clear();
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(tmp.c_str(), "wb"), fclose);
    bool ok = file && fwrite(&h, sizeof h, 1, file.get()) == 1 && fwrite(z.data(), 1, n, file.get()) == n;
    if (file) ok = fclose(file.release()) == 0 && ok;
    if (ok) std::filesystem::rename(pathOf(tmp), pathOf(path), ec);
    if (ok && !ec) return bytes = sizeof h + n, Written::Yes;
    // (what was in the slot is still there: only what was begun goes)
    if (std::filesystem::is_regular_file(pathOf(tmp), none)) std::filesystem::remove(pathOf(tmp), none);
    return why = ok ? ec.message() : "the file", Written::Failed;
}

bool readHeader(FILE* file, Header& h, const std::string& path) {
    if (fread(&h, sizeof h, 1, file) != 1 || memcmp(h.magic, "MGST", 4) != 0) return false;
    if (h.version != kVersion) return true;
    std::error_code ec;
    const u64 size = std::filesystem::file_size(pathOf(path), ec);
    return !ec && size >= sizeof h && size - sizeof h == h.compressedSize;
}

bool sealed(const Header& h) { return h.own == ownSum(h); }

bool readPayload(FILE* file, const Header& h, std::vector<u8>& out) {
    out.clear();
    if (h.payloadSize > kMostPayload || h.compressedSize > ZSTD_compressBound(size_t(h.payloadSize))) return false;
    std::vector<u8> z(size_t(h.compressedSize));
    if (fread(z.data(), 1, z.size(), file) != z.size()) return false;
    if (ZSTD_getFrameContentSize(z.data(), z.size()) != h.payloadSize) return false;
    out.resize(size_t(h.payloadSize));
    const size_t n = ZSTD_decompress(out.data(), out.size(), z.data(), z.size());
    if (!ZSTD_isError(n) && n == h.payloadSize && n && XXH3_64bits(out.data(), n) == h.payloadHash) return true;
    out.clear();
    return false;
}

}  // namespace rt::state
