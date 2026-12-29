#include "vcdiff.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace rt::content {
namespace {

enum Kind : uint8_t { Noop, Add, Run, Copy };
struct Half {
    Kind kind = Noop;
    uint8_t size = 0, mode = 0;
};
using Table = std::array<std::array<Half, 2>, 256>;

// RFC 3284, 5.6: the default instruction code table
Table defaultTable() {
    Table t{};
    size_t i = 0;
    t[i++][0] = {Run, 0, 0};
    for (int size = 0; size <= 17; size++) t[i++][0] = {Add, uint8_t(size), 0};
    for (int mode = 0; mode < 9; mode++) {
        t[i++][0] = {Copy, 0, uint8_t(mode)};
        for (int size = 4; size <= 18; size++) t[i++][0] = {Copy, uint8_t(size), uint8_t(mode)};
    }
    for (int mode = 0; mode < 9; mode++)
        for (int add = 1; add <= 4; add++)
            for (int copy = 4; copy <= (mode < 6 ? 6 : 4); copy++)
                t[i++] = {Half{Add, uint8_t(add), 0}, Half{Copy, uint8_t(copy), uint8_t(mode)}};
    for (int mode = 0; mode < 9; mode++) t[i++] = {Half{Copy, 4, uint8_t(mode)}, Half{Add, 1, 0}};
    return t;
}

struct Section {
    const uint8_t *at = nullptr, *end = nullptr;

    bool byte(uint8_t& b) {
        if (at == end) return false;
        b = *at++;
        return true;
    }
    bool number(uint64_t& n) {
        n = 0;
        for (int i = 0; i < 10; i++) {
            uint8_t b = 0;
            if (!byte(b)) return false;
            n = n << 7 | (b & 0x7F);
            if (!(b & 0x80)) return true;
        }
        return false;
    }
};

// The patch file, read in order
struct PatchFile {
    FILE* file;
    uint64_t left;

    bool bytes(void* to, size_t size) {
        if (size > left || fread(to, 1, size, file) != size) return false;
        left -= size;
        return true;
    }
    bool byte(uint8_t& b) { return bytes(&b, 1); }
    bool number(uint64_t& n) {
        n = 0;
        for (int i = 0; i < 10; i++) {
            uint8_t b = 0;
            if (!byte(b)) return false;
            n = n << 7 | (b & 0x7F);
            if (!(b & 0x80)) return true;
        }
        return false;
    }
};

// The base in small blocks, the most recently read kept: a patch's copies come from all over a file of 500 MB
class Base {
public:
    Base(const ReadBase& read, uint64_t size) : m_read(read), m_size(size) {}

    bool copy(uint64_t from, uint8_t* to, size_t size) {
        if (from > m_size || size > m_size - from) return false;
        while (size) {
            const uint64_t index = from / kBlock;
            const size_t skip = size_t(from % kBlock), part = std::min(size, kBlock - skip);
            const uint8_t* block = find(index);
            if (!block) return false;
            memcpy(to, block + skip, part);
            to += part, from += part, size -= part;
        }
        return true;
    }

private:
    static constexpr size_t kBlock = size_t(64) << 10, kKept = 2048;  // (128 MB at most)

    const uint8_t* find(uint64_t index) {
        if (const auto it = m_where.find(index); it != m_where.end()) return m_slots[it->second].data();
        size_t slot = m_slots.size();
        if (slot < kKept) {
            m_slots.emplace_back(kBlock);
            m_owner.push_back(index);
        } else {  // (the oldest one read goes)
            slot = m_next;
            m_next = (m_next + 1) % kKept;
            m_where.erase(m_owner[slot]);
            m_owner[slot] = index;
        }
        const size_t bytes = size_t(std::min<uint64_t>(kBlock, m_size - index * kBlock));
        if (!m_read(index * kBlock, m_slots[slot].data(), bytes)) {
            m_where.erase(index);
            m_owner[slot] = ~uint64_t(0);
            return nullptr;
        }
        m_where[index] = slot;
        return m_slots[slot].data();
    }

    const ReadBase& m_read;
    uint64_t m_size;
    std::vector<std::vector<uint8_t>> m_slots;
    std::vector<uint64_t> m_owner;
    std::unordered_map<uint64_t, size_t> m_where;
    size_t m_next = 0;
};

// RFC 3284, 5.1 to 5.3: the addresses of recent copies
struct Addresses {
    uint64_t near[4] = {}, same[3 * 256] = {};
    int next = 0;

    bool decode(int mode, uint64_t here, Section& from, uint64_t& address) {
        uint64_t n = 0;
        uint8_t b = 0;
        if (mode < 6) {
            if (!from.number(n)) return false;
            address = mode == 0 ? n : mode == 1 ? here - n : near[mode - 2] + n;
        } else {
            if (!from.byte(b)) return false;
            address = same[(mode - 6) * 256 + b];
        }
        if (address >= here) return false;
        near[next] = address;
        next = (next + 1) % 4;
        same[address % (3 * 256)] = address;
        return true;
    }
};

constexpr uint64_t kMostWindow = uint64_t(1) << 28;

bool applyWindow(PatchFile& patch, Base& base, std::vector<uint8_t>& raw, std::vector<uint8_t>& target) {
    static const Table table = defaultTable();
    uint8_t indicator = 0, compressed = 0;
    uint64_t sourceSize = 0, sourceAt = 0, all = 0, targetSize = 0, dataSize = 0, codeSize = 0, addressSize = 0;
    if (!patch.byte(indicator) || indicator & ~5)
        return false;  // (a copy from the output so far: never written by xdelta3)
    if (indicator & 1 && (!patch.number(sourceSize) || !patch.number(sourceAt))) return false;
    if (!patch.number(all) || !patch.number(targetSize) || !patch.byte(compressed) || compressed ||
        !patch.number(dataSize) || !patch.number(codeSize) || !patch.number(addressSize))
        return false;
    uint8_t checksum[4];  // (Adler-32; the whole file's SHA-256 is checked)
    if (indicator & 4 && !patch.bytes(checksum, sizeof checksum)) return false;
    if (targetSize > kMostWindow || dataSize > kMostWindow || codeSize > kMostWindow || addressSize > kMostWindow ||
        dataSize + codeSize + addressSize > patch.left)
        return false;
    raw.resize(size_t(dataSize + codeSize + addressSize));
    target.resize(size_t(targetSize));
    if (!patch.bytes(raw.data(), raw.size())) return false;
    Section data{raw.data(), raw.data() + dataSize}, codes{data.end, data.end + codeSize},
        addresses{codes.end, codes.end + addressSize};
    Addresses recent;
    size_t at = 0;
    while (codes.at != codes.end) {
        uint8_t code = 0;
        codes.byte(code);
        for (const Half& half : table[code]) {
            if (half.kind == Noop) continue;
            uint64_t size = half.size;
            if (!size && !codes.number(size)) return false;
            if (size > target.size() - at) return false;
            uint8_t* to = target.data() + at;
            if (half.kind == Add) {
                if (size > size_t(data.end - data.at)) return false;
                memcpy(to, data.at, size_t(size));
                data.at += size;
            } else if (half.kind == Run) {
                uint8_t b = 0;
                if (!data.byte(b)) return false;
                memset(to, b, size_t(size));
            } else {
                uint64_t from = 0;
                if (!recent.decode(half.mode, sourceSize + at, addresses, from)) return false;
                size_t left = size_t(size);
                if (from < sourceSize) {
                    const size_t part = size_t(std::min<uint64_t>(left, sourceSize - from));
                    if (!base.copy(sourceAt + from, to, part)) return false;
                    from += part, to += part, left -= part;
                }
                // (a copy may run into what it is writing itself)
                for (; left; left--, from++) *to++ = target[size_t(from - sourceSize)];
            }
            at += size_t(size);
        }
    }
    return at == target.size();
}

}  // namespace

bool applyPatch(const ReadBase& read, uint64_t baseSize, FILE* file, uint64_t patchSize, const WriteOut& out,
                std::string& why) {
    PatchFile patch{file, patchSize};
    uint8_t head[5] = {};
    uint64_t size = 0;
    static constexpr uint8_t magic[4] = {0xD6, 0xC3, 0xC4, 0};
    bool good = patch.bytes(head, sizeof head) && !memcmp(head, magic, sizeof magic) && !(head[4] & 3);
    if (good && head[4] & 4) {  // (a note from the program that wrote it)
        std::vector<char> note;
        good = patch.number(size) && size < 65536;
        note.resize(good ? size_t(size) : 0);
        good = good && patch.bytes(note.data(), note.size());
    }
    if (!good) {
        why = "not a patch this program reads";
        return false;
    }
    Base base(read, baseSize);
    std::vector<uint8_t> raw, target;
    while (patch.left) {
        if (!applyWindow(patch, base, raw, target)) {
            why = "the patch or the disc's file is damaged";
            return false;
        }
        if (!out(target.data(), target.size())) {
            why = "cannot write the file";
            return false;
        }
    }
    return true;
}

}  // namespace rt::content
