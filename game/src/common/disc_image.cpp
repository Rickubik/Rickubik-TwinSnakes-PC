// GameCube disc images: ISO/GCM, RVZ/WIA and GCZ. The RVZ/WIA layout follows Dolphin's format
// description (docs/WiaAndRvz.md); no Dolphin code. Only what a GameCube disc needs: no Wii
// partitions, zstd or no compression (what Dolphin writes by default).
// What a file says of itself is not believed: a size is held to what the file or a disc can have before memory is taken
// for it, so that a damaged one is refused and does not end the program (tests/damaged).
// GCZ (zlib blocks) from its header's layout (class Gcz).
// CISO (class Ciso) and an extracted disc's folder (class Folder).
#include "disc_image.h"

#include <zlib.h>
#include <zstd.h>

#if defined(__ANDROID__)
#include <sys/stat.h>
#include <unistd.h>
#endif


#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <list>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>

namespace disc {

namespace {

#if !defined(_WIN32)
int _fseeki64(FILE* f, int64_t off, int whence) { return fseeko(f, off_t(off), whence); }
int64_t _ftelli64(FILE* f) { return int64_t(ftello(f)); }
#endif

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint64_t be64(const uint8_t* p) { return uint64_t(be32(p)) << 32 | be32(p + 4); }

bool seekRead(FILE* f, uint64_t off, void* dst, size_t len) {
    if (_fseeki64(f, int64_t(off), SEEK_SET) != 0) return false;
    return fread(dst, 1, len, f) == len;
}
uint64_t fileSize(FILE* f) {
    _fseeki64(f, 0, SEEK_END);
    return uint64_t(_ftelli64(f));
}
// [off, off + len) lies in what has `size` bytes
bool inside(uint64_t off, uint64_t len, uint64_t size) { return off <= size && len <= size - off; }

constexpr uint64_t kMostDisc = 1ull << 32;  // (a disc's offsets are 32 bits; the pressed ones have 1.4 GB)
constexpr uint32_t kMemory = 24u << 20;  // the console's: a program or a file table has to fit in it
constexpr uint32_t kMostWhole = 256u << 20;  // a file read whole (the films and the voices, larger, never are)

class Iso final : public Image {
public:
    explicit Iso(FILE* f) : f_(f) { size_ = fileSize(f_); }
    ~Iso() override { fclose(f_); }
    bool read(uint64_t off, void* dst, uint32_t len) override {
        return inside(off, len, size_) && seekRead(f_, off, dst, len);
    }
    uint64_t size() const override { return size_; }
    const char* kind() const override { return "ISO"; }

private:
    FILE* f_;
    uint64_t size_ = 0;
};

// Lagged Fibonacci generator: the "junk" filling unused parts of GameCube discs.
class Lfg {
public:
    explicit Lfg(const uint8_t* seed) {
        for (int i = 0; i < 17; i++) b_[i] = be32(seed + 4 * i);
        for (int i = 17; i < K; i++) b_[i] = (b_[i - 17] << 23) ^ (b_[i - 16] >> 9) ^ b_[i - 1];
        for (int i = 0; i < 4; i++) forward();
    }
    void skip(size_t n) {
        pos_ += n;
        while (pos_ >= K * 4) {
            forward();
            pos_ -= K * 4;
        }
    }
    void get(uint8_t* out, size_t n) {
        while (n) {
            const size_t take = std::min(n, size_t(K * 4) - pos_);
            for (size_t i = 0; i < take; i++) {
                const size_t p = pos_ + i;
                out[i] = uint8_t(b_[p / 4] >> kShift[p % 4]);
            }
            out += take;
            pos_ += take;
            n -= take;
            if (pos_ == K * 4) {
                forward();
                pos_ = 0;
            }
        }
    }

private:
    static constexpr int K = 521, J = 32;
    static constexpr uint8_t kShift[4] = {24, 18, 8, 0};  // (18 it is, not 16)
    void forward() {
        for (int i = 0; i < J; i++) b_[i] ^= b_[i + K - J];
        for (int i = J; i < K; i++) b_[i] ^= b_[i - J];
    }
    uint32_t b_[K];
    size_t pos_ = 0;
};

constexpr uint64_t kSector = 0x8000;

class Rvz final : public Image {
public:
    ~Rvz() override {
        if (f_) fclose(f_);
    }

    bool init(FILE* f, std::string& error) {
        f_ = f;
        fileSize_ = fileSize(f_);
        uint8_t h[0x48];
        if (!seekRead(f_, 0, h, sizeof h)) return fail(error, "short file");
        rvz_ = memcmp(h, "RVZ\x01", 4) == 0;
        if (!rvz_ && memcmp(h, "WIA\x01", 4) != 0) return fail(error, "not an RVZ/WIA file");
        const uint32_t discSize = be32(h + 0x0C);
        isoSize_ = be64(h + 0x24);
        if (discSize < 16 + 0x80 + 16 + 20 + 33 || discSize > 0x10000 || isoSize_ > kMostDisc)
            return fail(error, "bad disc struct");
        std::vector<uint8_t> d(discSize);
        if (!seekRead(f_, 0x48, d.data(), discSize)) return fail(error, "bad disc struct");
        const uint32_t discType = be32(&d[0]);
        compr_ = be32(&d[4]);
        chunk_ = be32(&d[12]);
        memcpy(dhead_, &d[16], 0x80);
        size_t o = 16 + 0x80;
        const uint32_t nPart = be32(&d[o]);
        o += 16 + 20;
        const uint32_t nRaw = be32(&d[o]);
        const uint64_t rawOff = be64(&d[o + 4]);
        const uint32_t rawSize = be32(&d[o + 12]);
        const uint32_t nGroups = be32(&d[o + 16]);
        const uint64_t groupOff = be64(&d[o + 20]);
        const uint32_t groupSize = be32(&d[o + 28]);
        if (discType != 1 || nPart) return fail(error, "only GameCube discs are supported");
        if (compr_ != 0 && compr_ != 5) return fail(error, "unsupported compression (zstd or none only)");
        if (chunk_ < kSector || chunk_ > (64u << 20)) return fail(error, "bad chunk size");
        const size_t groupEntry = rvz_ ? 12 : 8;  // (RVZ: the packed size too)
        std::vector<uint8_t> raw, gt;
        if (nRaw > 4096 || nGroups > kMostDisc / kSector + nRaw || !table(rawOff, rawSize, size_t(nRaw) * 0x18, raw) ||
            !table(groupOff, groupSize, size_t(nGroups) * groupEntry, gt))
            return fail(error, "cannot read the tables");
        for (uint32_t i = 0; i < nRaw; i++) {
            const uint8_t* e = &raw[size_t(i) * 0x18];
            raw_.push_back({be64(e), be64(e + 8), be32(e + 16), be32(e + 20)});
        }
        for (uint32_t i = 0; i < nGroups; i++) {
            const uint8_t* e = &gt[size_t(i) * groupEntry];
            groups_.push_back({be32(e), be32(e + 4), rvz_ ? be32(e + 8) : 0});
        }
        return true;
    }

    bool read(uint64_t off, void* dstv, uint32_t len) override {
        if (!inside(off, len, isoSize_)) return false;
        auto* dst = static_cast<uint8_t*>(dstv);
        if (off < 0x80) {
            const uint32_t take = uint32_t(std::min<uint64_t>(len, 0x80 - off));
            memcpy(dst, dhead_ + off, take);
            off += take;
            dst += take;
            len -= take;
        }
        while (len) {
            const RawRange* r = nullptr;
            uint64_t base = 0, end = 0, next = off + len;
            for (const RawRange& x : raw_) {
                base = x.off - x.off % kSector;
                end = x.off + x.size;
                if (off >= base && off < end) {
                    r = &x;
                    break;
                }
                if (base > off) next = std::min(next, base);
            }
            if (!r) {  // outside every raw-data range: zeros, up to the next one
                const uint32_t gap = uint32_t(next - off);
                memset(dst, 0, gap);
                off += gap, dst += gap, len -= gap;
                continue;
            }
            const uint64_t local = (off - base) / chunk_;
            const uint64_t gStart = base + local * chunk_;
            const uint32_t gBytes = uint32_t(std::min<uint64_t>(chunk_, end - gStart));
            const std::vector<uint8_t>* blob = group(r->group + uint32_t(local), gStart, gBytes);
            if (!blob || blob->size() < gBytes) return false;  // (one group in two places of the disc: damaged)
            const uint32_t within = uint32_t(off - gStart);
            const uint32_t take = std::min(len, gBytes - within);
            memcpy(dst, blob->data() + within, take);
            off += take;
            dst += take;
            len -= take;
        }
        return true;
    }
    uint64_t size() const override { return isoSize_; }
    const char* kind() const override { return rvz_ ? "RVZ" : "WIA"; }

private:
    struct RawRange {
        uint64_t off, size;
        uint32_t group, count;
    };
    struct Group {
        uint32_t off4, size, packed;
    };

    static bool fail(std::string& error, const char* msg) {
        error = msg;
        return false;
    }

    bool table(uint64_t off, uint32_t size, size_t outSize, std::vector<uint8_t>& out) {
        if (!inside(off, size, fileSize_)) return false;
        std::vector<uint8_t> data(size);
        if (!seekRead(f_, off, data.data(), size)) return false;
        if (compr_ == 5) {
            out.resize(outSize);
            const size_t n = ZSTD_decompress(out.data(), outSize, data.data(), size);
            return !ZSTD_isError(n) && n >= outSize;
        }
        out.assign(data.begin(), data.begin() + std::min(outSize, data.size()));
        return out.size() == outSize;
    }

    // Decoded bytes of group gi, covering disc offsets [discOff, discOff + bytes).
    const std::vector<uint8_t>* group(uint32_t gi, uint64_t discOff, uint32_t bytes) {
        if (auto it = cache_.find(gi); it != cache_.end()) return &it->second;
        if (gi >= groups_.size()) return nullptr;
        const Group& g = groups_[gi];
        const bool compressed = rvz_ ? (g.size & 0x80000000u) != 0 : compr_ != 0;
        const uint32_t size = g.size & 0x7FFFFFFFu;
        std::vector<uint8_t> out;
        if (size == 0) {
            out.assign(bytes, 0);
        } else {
            // (packed: at most each byte of the group with a head of its own, and a seed)
            if (!inside(uint64_t(g.off4) << 2, size, fileSize_) || g.packed > uint64_t(chunk_) * 2 + 0x10000)
                return nullptr;
            std::vector<uint8_t> data(size);
            if (!seekRead(f_, uint64_t(g.off4) << 2, data.data(), size)) return nullptr;
            if (compressed) {
                std::vector<uint8_t> dec(std::max<size_t>(g.packed, bytes) + 64);
                const size_t n = ZSTD_decompress(dec.data(), dec.size(), data.data(), data.size());
                if (ZSTD_isError(n)) return nullptr;
                dec.resize(n);
                data.swap(dec);
            }
            if (rvz_ && g.packed) unpack(data, discOff, bytes, out);
            else out.assign(data.begin(), data.begin() + std::min<size_t>(bytes, data.size()));
            out.resize(bytes, 0);
        }
        if (order_.size() >= 48) {  // keep a few MiB of decoded groups
            cache_.erase(order_.front());
            order_.pop_front();
        }
        order_.push_back(gi);
        return &(cache_[gi] = std::move(out));
    }

    // RVZ packing: runs of stored bytes and of junk regenerated from a 68-byte LFG seed.
    static void unpack(const std::vector<uint8_t>& data, uint64_t discOff, uint32_t want, std::vector<uint8_t>& out) {
        out.clear();
        size_t p = 0;
        while (out.size() < want && p + 4 <= data.size()) {
            uint32_t n = be32(&data[p]);
            const bool junk = n & 0x80000000u;
            n = uint32_t(std::min<size_t>(n & 0x7FFFFFFFu, want - out.size()));
            p += 4;
            if (junk) {
                if (p + 68 > data.size()) break;
                Lfg lfg(&data[p]);
                p += 68;
                lfg.skip(size_t((discOff + out.size()) % kSector));
                const size_t at = out.size();
                out.resize(at + n);
                lfg.get(out.data() + at, n);
            } else {
                n = uint32_t(std::min<size_t>(n, data.size() - p));
                out.insert(out.end(), data.begin() + p, data.begin() + p + n);
                p += n;
            }
        }
        out.resize(want, 0);
    }

    FILE* f_ = nullptr;
    bool rvz_ = false;
    uint32_t compr_ = 0, chunk_ = 0;
    uint64_t isoSize_ = 0, fileSize_ = 0;
    uint8_t dhead_[0x80] = {};
    std::vector<RawRange> raw_;
    std::vector<Group> groups_;
    std::unordered_map<uint32_t, std::vector<uint8_t>> cache_;
    std::list<uint32_t> order_;
};

uint32_t le32(const uint8_t* p) { return uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]; }
uint64_t le64(const uint8_t* p) { return uint64_t(le32(p + 4)) << 32 | le32(p); }

// GCZ, Dolphin's older compressed format: a 32-byte little-endian header (magic 0xB10BC001, the
// sub-type, the compressed and the plain size, the block size, the block count), a table of block
// offsets (bit 63: stored as it is) and one of checksums, then the blocks, each a zlib stream of
// one block.
class Gcz final : public Image {
public:
    ~Gcz() override {
        if (f_) fclose(f_);
    }

    bool init(FILE* f, std::string& error) {
        f_ = f;
        uint8_t h[32];
        if (!seekRead(f_, 0, h, sizeof h) || le32(h) != 0xB10BC001u) return fail(error, "not a GCZ file");
        packedSize_ = le64(h + 8);
        size_ = le64(h + 16);
        block_ = le32(h + 24);
        const uint32_t n = le32(h + 28);
        if (block_ == 0 || block_ > (16u << 20) || n == 0 || uint64_t(n) * block_ < size_ || size_ > kMostDisc ||
            !inside(sizeof h, uint64_t(n) * 12, fileSize(f_)))
            return fail(error, "damaged GCZ header");
        std::vector<uint8_t> t(size_t(n) * 8);
        if (!seekRead(f_, sizeof h, t.data(), t.size())) return fail(error, "cannot read the GCZ block table");
        ptr_.resize(n);
        for (uint32_t i = 0; i < n; i++) ptr_[i] = le64(&t[size_t(i) * 8]);
        dataOff_ = sizeof h + uint64_t(n) * 12;
        return true;
    }

    bool read(uint64_t off, void* dst, uint32_t len) override {
        if (!inside(off, len, size_)) return false;
        auto* out = static_cast<uint8_t*>(dst);
        while (len) {
            const uint32_t at = uint32_t(off % block_), take = std::min<uint32_t>(len, block_ - at);
            const std::vector<uint8_t>* b = block(off / block_);
            if (!b || at + take > b->size()) return false;
            memcpy(out, b->data() + at, take);
            out += take, off += take, len -= take;
        }
        return true;
    }
    uint64_t size() const override { return size_; }
    const char* kind() const override { return "GCZ"; }

private:
    static constexpr uint64_t kStored = 1ull << 63;

    static bool fail(std::string& error, const char* msg) {
        error = msg;
        return false;
    }

    const std::vector<uint8_t>* block(uint64_t bi) {
        if (auto it = cache_.find(bi); it != cache_.end()) return &it->second;
        if (bi >= ptr_.size()) return nullptr;
        const uint64_t from = ptr_[bi] & ~kStored;
        const uint64_t to = bi + 1 < ptr_.size() ? ptr_[bi + 1] & ~kStored : packedSize_;
        const uint32_t want = uint32_t(std::min<uint64_t>(block_, size_ - bi * block_));
        if (to < from || to - from > uint64_t(block_) + 0x10000) return nullptr;
        std::vector<uint8_t> data(size_t(to - from)), out;
        if (!seekRead(f_, dataOff_ + from, data.data(), data.size())) return nullptr;
        if (ptr_[bi] & kStored) {
            if (data.size() < want) return nullptr;
            data.resize(want);
            out.swap(data);
        } else {
            out.resize(block_);
            uLongf got = block_;
            const int r = uncompress(out.data(), &got, data.data(), uLong(data.size()));
            if ((r != Z_OK && r != Z_BUF_ERROR) || got < want) return nullptr;
            out.resize(want);
        }
        if (order_.size() * block_ >= (8u << 20)) {  // keep about 8 MiB of decoded blocks
            cache_.erase(order_.front());
            order_.pop_front();
        }
        order_.push_back(bi);
        return &(cache_[bi] = std::move(out));
    }

    FILE* f_ = nullptr;
    uint64_t packedSize_ = 0, size_ = 0, dataOff_ = 0;
    uint32_t block_ = 0;
    std::vector<uint64_t> ptr_;
    std::unordered_map<uint64_t, std::vector<uint8_t>> cache_;
    std::list<uint64_t> order_;
};

// CISO (compact ISO): "CISO", the block size (little-endian), then a map
// of 0x8000 - 8 bytes (1: the block is in the file); the blocks that are follow from 0x8000 in order,
// the rest read as zeros.
class Ciso final : public Image {
public:
    ~Ciso() override {
        if (f_) fclose(f_);
    }
    bool init(FILE* f, std::string& error) {
        f_ = f;
        uint8_t h[kHeader];
        if (!seekRead(f_, 0, h, sizeof h) || memcmp(h, "CISO", 4) != 0) return fail(error, "not a CISO file");
        block_ = uint32_t(h[4]) | uint32_t(h[5]) << 8 | uint32_t(h[6]) << 16 | uint32_t(h[7]) << 24;
        if (block_ < 0x800 || block_ > (64u << 20) || (block_ & (block_ - 1)))
            return fail(error, "damaged CISO header");
        uint64_t at = kHeader;
        int64_t last = -1;
        where_.assign(kHeader - 8, UINT64_MAX);
        for (size_t i = 0; i < where_.size(); i++)
            if (h[8 + i]) {
                where_[i] = at;
                at += block_;
                last = int64_t(i);
            }
        // (a GameCube disc's size at most: the map's last block may run past it)
        size_ = std::min<uint64_t>(uint64_t(last + 1) * block_, 1459978240ull);
        return true;
    }
    bool read(uint64_t off, void* dst, uint32_t len) override {
        if (!inside(off, len, size_)) return false;
        auto* out = static_cast<uint8_t*>(dst);
        while (len) {
            const uint64_t b = off / block_, in = off % block_;
            const uint32_t take = uint32_t(std::min<uint64_t>(len, block_ - in));
            if (b >= where_.size() || where_[b] == UINT64_MAX) memset(out, 0, take);
            else if (!seekRead(f_, where_[b] + in, out, take)) return false;
            out += take, off += take, len -= take;
        }
        return true;
    }
    uint64_t size() const override { return size_; }
    const char* kind() const override { return "CISO"; }

private:
    static constexpr size_t kHeader = 0x8000;
    static bool fail(std::string& error, const char* what) {
        error = what;
        return false;
    }
    FILE* f_ = nullptr;
    uint32_t block_ = 0;
    uint64_t size_ = 0;
    std::vector<uint64_t> where_;
};

// An extracted disc - a folder - read as the disc it came from: Dolphin's
// layout (sys/boot.bin, bi2.bin, apploader.img, main.dol, fst.bin; files/...) or GCRebuilder's
// (&&systemdata/ISO.hdr, AppLoader.ldr, Start.dol, Game.toc; the files beside it). The header gives
// where the DOL and the file table go; the file table gives each file's place; the rest reads as zeros.
FILE* openPath(const std::filesystem::path& p) {
#if defined(_WIN32)
    return _wfopen(p.c_str(), L"rb");
#else
    return fopen(p.c_str(), "rb");
#endif
}

class Folder final : public Image {
public:
    ~Folder() override {
        for (auto& o : open_)
            if (o.f) fclose(o.f);
    }
    bool init(const std::filesystem::path& root, std::string& error) {
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::path hdr, bi2, app, dol, fst, files;
        if (fs::is_regular_file(root / "sys" / "boot.bin", ec)) {
            const fs::path s = root / "sys";
            hdr = s / "boot.bin", bi2 = s / "bi2.bin", app = s / "apploader.img", dol = s / "main.dol",
            fst = s / "fst.bin";
            files = root / "files";
        } else if (fs::is_regular_file(root / "&&systemdata" / "ISO.hdr", ec)) {
            const fs::path s = root / "&&systemdata";
            hdr = s / "ISO.hdr", app = s / "AppLoader.ldr", dol = s / "Start.dol", fst = s / "Game.toc";
            files = root;
        } else {
            error = "not an extracted GameCube disc (no sys/boot.bin nor &&systemdata/ISO.hdr)";
            return false;
        }
        std::vector<uint8_t> h;
        if (!readAll(hdr, h) || h.size() < 0x440 || be32(h.data() + 0x1C) != 0xC2339F3D) {
            error = "the extracted disc's header is missing or not a GameCube one";
            return false;
        }
        const uint64_t dolOff = be32(h.data() + 0x420), fstOff = be32(h.data() + 0x424);
        add(0, std::min<uint64_t>(h.size(), 0x2440), hdr, 0);  // (ISO.hdr: the header and bi2 together)
        if (!bi2.empty()) add(0x440, fileLen(bi2), bi2, 0);
        add(0x2440, fileLen(app), app, 0);
        add(dolOff, fileLen(dol), dol, 0);
        std::vector<uint8_t> t;
        if (!readAll(fst, t) || t.size() < 12) {
            error = "the extracted disc's file table is missing";
            return false;
        }
        add(fstOff, t.size(), fst, 0);
        // the file table: entry 0 the root (its count: the entries), names after the entries
        const uint32_t count = be32(t.data() + 8);
        if (uint64_t(count) * 12 > t.size()) {
            error = "the extracted disc's file table is damaged";
            return false;
        }
        const char* names = reinterpret_cast<const char*>(t.data()) + size_t(count) * 12;
        const size_t namesLen = t.size() - size_t(count) * 12;
        std::vector<std::pair<uint32_t, fs::path>> dirs{{count, files}};  // (a directory's end, its folder)
        size_t missing = 0;
        for (uint32_t i = 1; i < count; i++) {
            while (dirs.size() > 1 && i >= dirs.back().first) dirs.pop_back();
            const uint8_t* e = t.data() + size_t(i) * 12;
            const uint32_t nameOff = be32(e) & 0xFFFFFF;
            if (nameOff >= namesLen) continue;
            const std::string name(names + nameOff, strnlen(names + nameOff, namesLen - nameOff));
            fs::path p = dirs.back().second;
            try {
                p /= fs::path(std::u8string(name.begin(), name.end()));
            } catch (const std::system_error&) {  // (Windows, of a name that is not UTF-8)
                missing++;
                continue;
            }
            if (e[0]) dirs.push_back({be32(e + 8), p});
            else if (be32(e + 8)) {
                if (!fs::is_regular_file(p, ec)) missing++;
                add(be32(e + 4), be32(e + 8), p, 0);
            }
        }
        if (missing) {
            error = std::to_string(missing) + " files of the extracted disc are missing";
            return false;
        }
        std::sort(parts_.begin(), parts_.end(), [](const Part& a, const Part& b) { return a.off < b.off; });
        for (const Part& p : parts_) size_ = std::max(size_, p.off + p.len);
        return true;
    }
    bool read(uint64_t off, void* dst, uint32_t len) override {
        if (!inside(off, len, size_)) return false;
        auto* out = static_cast<uint8_t*>(dst);
        memset(out, 0, len);
        // the parts that overlap [off, off + len): from the last one starting at or before off
        auto it =
            std::upper_bound(parts_.begin(), parts_.end(), off, [](uint64_t o, const Part& p) { return o < p.off; });
        if (it != parts_.begin()) --it;
        for (; it != parts_.end() && it->off < off + len; ++it) {
            const uint64_t a = std::max(off, it->off), b = std::min(off + len, it->off + it->len);
            if (a >= b) continue;
            FILE* f = handle(it->file);
            if (!f || !seekRead(f, it->in + (a - it->off), out + (a - off), size_t(b - a))) return false;
        }
        return true;
    }
    uint64_t size() const override { return size_; }
    const char* kind() const override { return "folder"; }

private:
    struct Part {
        uint64_t off, len;
        size_t file;
        uint64_t in;
    };
    struct Open {
        size_t file = SIZE_MAX;
        FILE* f = nullptr;
        uint64_t used = 0;
    };
    static uint64_t fileLen(const std::filesystem::path& p) {
        std::error_code ec;
        const auto n = std::filesystem::file_size(p, ec);
        return ec ? 0 : uint64_t(n);
    }
    static bool readAll(const std::filesystem::path& p, std::vector<uint8_t>& out) {
        FILE* f = openPath(p);
        if (!f) return false;
        out.resize(size_t(fileSize(f)));
        const bool ok = out.empty() || seekRead(f, 0, out.data(), out.size());
        fclose(f);
        return ok;
    }
    void add(uint64_t off, uint64_t len, const std::filesystem::path& p, uint64_t in) {
        if (!len) return;
        paths_.push_back(p);
        parts_.push_back({off, len, paths_.size() - 1, in});
    }
    FILE* handle(size_t file) {  // (a few files kept open, the least used closed)
        Open* victim = &open_[0];
        for (Open& o : open_) {
            if (o.file == file) {
                o.used = ++clock_;
                return o.f;
            }
            if (o.used < victim->used) victim = &o;
        }
        if (victim->f) fclose(victim->f);
        victim->f = openPath(paths_[file]);
        victim->file = victim->f ? file : SIZE_MAX;
        victim->used = ++clock_;
        return victim->f;
    }
    std::vector<std::filesystem::path> paths_;
    std::vector<Part> parts_;
    Open open_[16];
    uint64_t size_ = 0, clock_ = 0;
};

}  // namespace

namespace {

#if defined(__ANDROID__)
// "fd:<n>": a document picked in the system's own browser, which has no path. Each reader keeps a place of its own in it
struct Document {
    int fd;
    off64_t at = 0;
};

FILE* openDocument(int fd) {
    return funopen64(
        new Document{fd},
        [](void* from, char* to, int size) {
            auto& d = *static_cast<Document*>(from);
            const ssize_t got = pread64(d.fd, to, size_t(size), d.at);
            if (got > 0) d.at += got;
            return int(got);
        },
        nullptr,
        [](void* from, fpos64_t to, int whence) -> fpos64_t {
            auto& d = *static_cast<Document*>(from);
            struct stat64 info{};
            if (whence == SEEK_CUR) to += d.at;
            else if (whence == SEEK_END) to += fstat64(d.fd, &info) == 0 ? info.st_size : 0;
            return d.at = to;
        },
        [](void* from) {
            delete static_cast<Document*>(from);
            return 0;
        });
}
#endif

FILE* openImage(const std::string& path) {
#if defined(__ANDROID__)
    if (!path.compare(0, 3, "fd:")) return openDocument(atoi(path.c_str() + 3));
#endif
    return fopen(path.c_str(), "rb");
}

}  // namespace

std::unique_ptr<Image> open(const std::string& path, std::string& error) {
    {  // an extracted disc: its folder, or its sys/boot.bin or &&systemdata/ISO.hdr
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::path p(std::u8string(path.begin(), path.end()));
        const std::u8string leaf = p.filename().u8string();
        if (fs::is_regular_file(p, ec) && (leaf == u8"boot.bin" || leaf == u8"ISO.hdr"))
            p = p.parent_path().parent_path();
        if (fs::is_directory(p, ec)) {
            auto d = std::make_unique<Folder>();
            if (!d->init(p, error)) return nullptr;
            return d;
        }
    }
    FILE* f = openImage(path);
    if (!f) {
        error = "cannot open " + path;
        return nullptr;
    }
    char magic[4] = {};
    seekRead(f, 0, magic, 4);
    if (memcmp(magic, "RVZ\x01", 4) == 0 || memcmp(magic, "WIA\x01", 4) == 0) {
        auto r = std::make_unique<Rvz>();
        if (!r->init(f, error)) return nullptr;  // (the Rvz owns and closes f)
        return r;
    }
    if (memcmp(magic, "\x01\xC0\x0B\xB1", 4) == 0) {  // (GCZ: 0xB10BC001, little-endian)
        auto g = std::make_unique<Gcz>();
        if (!g->init(f, error)) return nullptr;  // (the Gcz owns and closes f)
        return g;
    }
    if (memcmp(magic, "CISO", 4) == 0) {
        auto c = std::make_unique<Ciso>();
        if (!c->init(f, error)) return nullptr;  // (the Ciso owns and closes f)
        return c;
    }
    return std::make_unique<Iso>(f);
}

bool readDol(Image& img, std::string& out, std::string& error) {
    uint8_t hdr[0x440];
    if (!img.read(0, hdr, sizeof hdr)) {
        error = "cannot read the disc header";
        return false;
    }
    if (be32(hdr + 0x1C) != 0xC2339F3D) {
        error = "not a GameCube disc (no disc magic)";
        return false;
    }
    const uint32_t dolOff = be32(hdr + 0x420);
    uint8_t dh[0x100];
    if (!img.read(dolOff, dh, sizeof dh)) {
        error = "cannot read the DOL header";
        return false;
    }
    uint64_t size = 0x100;
    for (int i = 0; i < 18; i++) {
        const uint32_t o = be32(dh + 4 * i), s = be32(dh + 0x90 + 4 * i);
        if (s) size = std::max(size, uint64_t(o) + s);
    }
    if (size > kMemory || !inside(dolOff, size, img.size())) {
        error = "the DOL header is damaged";
        return false;
    }
    out.resize(size_t(size));
    if (!img.read(dolOff, out.data(), uint32_t(size))) {
        error = "cannot read the DOL";
        return false;
    }
    return true;
}

bool findFile(Image& img, const std::string& path, uint64_t& offset, uint64_t& size, std::string& error) {
    uint8_t hdr[0x440];
    if (!img.read(0, hdr, sizeof hdr) || be32(hdr + 0x1C) != 0xC2339F3D) {
        error = "not a GameCube disc (no disc magic)";
        return false;
    }
    const uint32_t fstOff = be32(hdr + 0x424), fstSize = be32(hdr + 0x428);
    const bool fits = fstSize >= 12 && fstSize <= kMemory && inside(fstOff, fstSize, img.size());
    std::string fst(fits ? fstSize : 0, '\0');
    if (!fits || !img.read(fstOff, fst.data(), fstSize)) {
        error = "cannot read the file table";
        return false;
    }
    const auto* f = reinterpret_cast<const uint8_t*>(fst.data());
    const uint32_t n = be32(f + 8);
    if (uint64_t(n) * 12 > fstSize) {
        error = "the file table is damaged";
        return false;
    }
    const char* names = fst.data() + n * 12;
    const size_t namesSize = fstSize - n * 12;
    // Walk the table keeping each directory's path and the index where it ends.
    std::vector<std::pair<std::string, uint32_t>> dirs{{"", n}};
    for (uint32_t i = 1; i < n; i++) {
        while (dirs.size() > 1 && i >= dirs.back().second) dirs.pop_back();
        const uint8_t* e = f + i * 12;
        const uint32_t nameOff = be32(e) & 0xFFFFFF;
        if (nameOff >= namesSize) continue;
        const std::string name(names + nameOff, strnlen(names + nameOff, namesSize - nameOff));
        const std::string full = dirs.back().first + name;
        if (e[0]) {
            dirs.push_back({full + "/", be32(e + 8)});
        } else if (full == path) {
            offset = be32(e + 4);
            size = be32(e + 8);
            return true;
        }
    }
    error = path + " is not on the disc";
    return false;
}

bool readFile(Image& img, const std::string& path, std::string& out, std::string& error) {
    uint64_t offset = 0, size = 0;
    if (!findFile(img, path, offset, size, error)) return false;
    if (size > kMostWhole || !inside(offset, size, img.size())) {
        error = path + ": the file table is damaged";
        return false;
    }
    out.resize(size_t(size));
    if (!img.read(offset, out.data(), uint32_t(size))) {
        error = "cannot read " + path;
        return false;
    }
    return true;
}

}  // namespace disc
