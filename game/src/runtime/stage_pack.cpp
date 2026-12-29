// stage.dat's packs (stage_pack.h).
#include "stage_pack.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>

namespace rt::stagepack {

using u8 = uint8_t;
using u32 = uint32_t;

u32 get(const u8* p) { return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3]; }
void put(u8* p, u32 v) { p[0] = u8(v >> 24), p[1] = u8(v >> 16), p[2] = u8(v >> 8), p[3] = u8(v); }
size_t sectors(size_t bytes) { return (bytes + kSector - 1) / kSector; }

bool readTable(const Reader& read, uint64_t size, Table& t) {
    u8 head[16];
    if (size < kSector || !read(0, head, sizeof head)) return false;
    const u32 count = u32(head[8]) << 8 | head[9];
    if (!count || count > 1024 || 16 + uint64_t(count) * 12 > size) return false;
    std::vector<u8> d(size_t(count) * 12);
    if (!read(16, d.data(), d.size())) return false;
    for (u32 i = 0; i < count; i++) {
        const u8* p = &d[size_t(i) * 12];
        Table::Row r{std::string(reinterpret_cast<const char*>(p), strnlen(reinterpret_cast<const char*>(p), 8)),
                     16 + i * 12 + 8, get(p + 8) & 0xFFFFFF, get(p + 8) & 0xFF000000};
        if (uint64_t(r.sector) * kSector >= size) return false;
        t.rows.push_back(std::move(r));
    }
    return true;
}

bool readPack(const Reader& read, uint64_t size, u32 sector, Contents& c) {
    uint64_t at = uint64_t(sector) * kSector;
    u8 n[4];
    if (at + 4 > size || !read(at, n, 4)) return false;
    const u32 count = get(n);
    if (count < 4 || count > 4096 || at + 4 + uint64_t(count) * 8 > size) return false;
    std::vector<u8> d(size_t(count) * 8);
    if (!read(at + 4, d.data(), d.size())) return false;
    at += sectors(4 + d.size()) * kSector;
    for (u32 i = 0; i < count;) {
        const u32 id = get(&d[size_t(i) * 8]), v = get(&d[size_t(i) * 8 + 4]);
        if (id >> 24 != kBlock || !(id & 0xFFFFFF)) {
            c.tail.emplace_back(id, v);  // (after the last block: the end mark)
            i++;
            continue;
        }
        if (!c.tail.empty()) return false;
        Block b;
        b.kind = id, b.size = v;
        u32 stored = v;
        i++;
        if (i < count && get(&d[size_t(i) * 8]) >> 24 == kPacked) {
            b.packed = true;
            stored = get(&d[size_t(i) * 8]) & 0xFFFFFF;
            i++;
        }
        for (; i < count && get(&d[size_t(i) * 8]) >> 24 != kBlock; i++)
            b.entries.emplace_back(get(&d[size_t(i) * 8]), get(&d[size_t(i) * 8 + 4]));
        if (i == count || get(&d[size_t(i) * 8]) != kBlock << 24) return false;
        i++;
        if (b.size > 0x2000000 || at + stored > size) return false;
        b.raw.resize(stored);
        if (!read(at, b.raw.data(), stored)) return false;
        at += sectors(stored) * kSector;
        c.blocks.push_back(std::move(b));
    }
    return !c.blocks.empty();
}

// the block's files, each up to where the next one starts
bool open(Block& b) {
    if (!b.files.empty()) return true;
    std::vector<u8> data;
    if (b.packed) {
        data.resize(b.size);
        uLongf got = b.size;
        if (uncompress(data.data(), &got, b.raw.data(), uLong(b.raw.size())) != Z_OK || got != b.size) return false;
    } else data = b.raw;
    for (size_t i = 0; i < b.entries.size(); i++) {
        const u32 from = b.entries[i].second, to = i + 1 < b.entries.size() ? b.entries[i + 1].second : b.size;
        if (from > to || to > data.size()) return false;
        b.files.push_back({b.entries[i].first, {data.begin() + from, data.begin() + to}});
    }
    return true;
}

File* find(Contents& c, u32 id, Block** in) {
    for (Block& b : c.blocks) {
        const bool here = std::any_of(b.entries.begin(), b.entries.end(), [&](const auto& e) { return e.first == id; });
        if (!here || !open(b)) continue;
        for (File& f : b.files)
            if (f.id == id) {
                if (in) *in = &b;
                return &f;
            }
    }
    return nullptr;
}

bool write(const Contents& c, std::vector<u8>& out, int level) {
    std::vector<std::pair<u32, u32>> entries;
    std::vector<u8> body;
    for (const Block& b : c.blocks) {
        u32 size = b.size;
        std::vector<std::pair<u32, u32>> files = b.entries;
        std::vector<u8> packed;
        const std::vector<u8>* stored = &b.raw;
        if (b.changed) {
            std::vector<u8> data;
            files.clear();
            for (const File& f : b.files) {
                files.emplace_back(f.id, u32(data.size()));
                data.insert(data.end(), f.data.begin(), f.data.end());
                data.resize((data.size() + 31) & ~size_t(31));
            }
            size = u32(data.size());
            uLongf n = compressBound(uLong(data.size()));
            packed.resize(n);
            if (compress2(packed.data(), &n, data.data(), uLong(data.size()), level) != Z_OK || n > 0xFFFFFF)
                return false;
            packed.resize(n);
            stored = &packed;
        }
        entries.emplace_back(b.kind, size);
        if (b.packed || b.changed) entries.emplace_back(kPacked << 24 | u32(stored->size()), u32(body.size()));
        entries.insert(entries.end(), files.begin(), files.end());
        entries.emplace_back(kBlock << 24, size);
        body.insert(body.end(), stored->begin(), stored->end());
        body.resize(sectors(body.size()) * kSector);
    }
    entries.insert(entries.end(), c.tail.begin(), c.tail.end());
    out.assign(sectors(4 + entries.size() * 8) * kSector, 0);
    put(out.data(), u32(entries.size()));
    for (size_t i = 0; i < entries.size(); i++) {
        put(&out[4 + i * 8], entries[i].first);
        put(&out[8 + i * 8], entries[i].second);
    }
    out.insert(out.end(), body.begin(), body.end());
    return true;
}

}  // namespace rt::stagepack
