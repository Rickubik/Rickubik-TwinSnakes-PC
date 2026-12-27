// stage.dat's packs: every stage's files, and Snake's outfits (characters.cpp, vr/vr_stage.cpp make their own from the
// player's disc).
//
// stage.dat: a 16-byte header, then 12 bytes for each stage (its name, 8 bytes, and the sector it starts at). A stage's
// pack starts with how many entries follow and the entries themselves, 8 bytes each (what it is, where): 7F00000N opens
// a block (N: the memory it goes to) with its size unpacked, 7Exxxxxx gives the size it has packed (zlib), then its
// files (the high byte is the kind, the rest the hash of the name) with their place in the unpacked block, and 7F000000
// closes it. The entries take whole sectors, and so does each block, one after the other.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace rt::stagepack {

constexpr uint32_t kSector = 2048;
constexpr uint32_t kPacked = 0x7E, kBlock = 0x7F;

using Reader = std::function<bool(uint64_t, void*, size_t)>;  // (offset in stage.dat, to, length)

struct File {
    uint32_t id = 0;  // kind << 24 | name
    std::vector<uint8_t> data;
};
struct Block {
    uint32_t kind = 0;  // 7F00000N
    bool packed = false, changed = false;
    std::vector<uint8_t> raw;  // as on the disc
    uint32_t size = 0;         // unpacked
    std::vector<std::pair<uint32_t, uint32_t>> entries;
    std::vector<File> files;  // once opened
};
struct Contents {
    std::vector<Block> blocks;
    std::vector<std::pair<uint32_t, uint32_t>> tail;
};
struct Table {
    struct Row {
        std::string stage;
        uint32_t at, sector;  // at: where the table has its sector (the low 24 bits; the high byte: flags)
        uint32_t flags;
    };
    std::vector<Row> rows;
    const Row* find(const std::string& stage) const {
        for (const Row& r : rows)
            if (r.stage == stage) return &r;
        return nullptr;
    }
};

uint32_t get(const uint8_t* p);  // big endian
void put(uint8_t* p, uint32_t v);
size_t sectors(size_t bytes);
bool readTable(const Reader& read, uint64_t size, Table& t);
bool readPack(const Reader& read, uint64_t size, uint32_t sector, Contents& c);
bool open(Block& b);  // the block's files, each up to where the next one starts
File* find(Contents& c, uint32_t id, Block** in = nullptr);
bool write(const Contents& c, std::vector<uint8_t>& out, int level = 6);

}  // namespace rt::stagepack
