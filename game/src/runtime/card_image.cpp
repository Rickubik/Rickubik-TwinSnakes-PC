#include "card_image.h"
#include "bytes.h"

#include <algorithm>
#include <cstring>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#if defined(_WIN32)
#include <windows.h>
#endif

#include "os.h"

namespace rt::card {
namespace {

constexpr uint32_t kSystemBlocks = 5;
constexpr uint32_t kMaxFiles = 127;
constexpr size_t kMostCard = size_t(16) << 20;  // (a table block has room for 4091 blocks: a larger one is no card)
constexpr uint32_t kDirCheckCode = 0x1FFA, kDirSum = 0x1FFC;  // in a directory block
constexpr uint32_t kFatSum = 0, kFatCheckCode = 4, kFatFree = 6, kFatLast = 8;  // byte offsets in a table block

void put16(uint8_t* p, uint32_t v) {
    p[0] = uint8_t(v >> 8);
    p[1] = uint8_t(v);
}

// __CARDCheckSum: sum and inverted sum of big-endian halfwords; 0xFFFF is stored as 0
void checksum(const uint8_t* p, uint32_t len, uint16_t& sum, uint16_t& inv) {
    sum = inv = 0;
    for (uint32_t i = 0; i + 1 < len; i += 2) {
        const uint16_t w = be16(p + i);
        sum = uint16_t(sum + w);
        inv = uint16_t(inv + uint16_t(~w));
    }
    if (sum == 0xFFFF) sum = 0;
    if (inv == 0xFFFF) inv = 0;
}
bool checksumOk(const uint8_t* p, uint32_t len, const uint8_t* stored) {
    uint16_t s, i;
    checksum(p, len, s, i);
    return be16(stored) == s && be16(stored + 2) == i;
}
void setChecksum(uint8_t* p, uint32_t len, uint8_t* stored) {
    uint16_t s, i;
    checksum(p, len, s, i);
    put16(stored, s);
    put16(stored + 2, i);
}

bool dirValid(const uint8_t* d) { return checksumOk(d, kDirSum, d + kDirSum); }
bool fatValid(const uint8_t* f) { return checksumOk(f + 4, kBlockSize - 4, f + kFatSum); }

// the current copy (1 or 2 for the directory, 3 or 4 for the table), 0 if neither is valid
uint32_t current(const std::vector<uint8_t>& img, uint32_t first, bool (*valid)(const uint8_t*), uint32_t counterOff) {
    const uint8_t* a = img.data() + first * kBlockSize;
    const uint8_t* b = a + kBlockSize;
    const bool va = valid(a), vb = valid(b);
    if (va && vb) return int16_t(be16(b + counterOff) - be16(a + counterOff)) > 0 ? first + 1 : first;
    if (va) return first;
    if (vb) return first + 1;
    return 0;
}

uint32_t blockCount(const std::vector<uint8_t>& img) { return uint32_t(img.size() / kBlockSize); }

bool sameFile(const uint8_t* a, const uint8_t* b) {
    return memcmp(a, b, 6) == 0 && memcmp(a + 8, b + 8, 32) == 0;  // game code, company, file name
}

}  // namespace

bool isFormatted(const std::vector<uint8_t>& img) {
    if (img.size() < kSystemBlocks * kBlockSize || img.size() > kMostCard) return false;
    const uint8_t* h = img.data();
    return be16(h + 0x20) == 0 && checksumOk(h, 0x1FC, h + 0x1FC);
}

void format(std::vector<uint8_t>& img, uint64_t time) {
    std::fill(img.begin(), img.end(), uint8_t(0xFF));
    uint8_t* h = img.data();
    // CARDFormat: serial = the console's flash ID scrambled with a generator seeded by the
    // format time (the runtime recovers the flash ID from it, hw.cpp cardSyncSram), SRAM's
    // counter bias and language, the format time, device 0, size in Mbit, encoding (0 ANSI).
    int64_t rnd = int64_t(time);
    for (int i = 0; i < 12; i++) {
        rnd = int64_t(uint64_t(rnd) * 1103515245u + 12345u) >> 16;
        h[i] = uint8_t(rnd);  // flash ID 0
        rnd = (int64_t(uint64_t(rnd) * 1103515245u + 12345u) >> 16) & 0x7FFF;
    }
    for (int i = 0; i < 8; i++) h[12 + i] = uint8_t(time >> (56 - 8 * i));
    memset(h + 20, 0, 12);  // counter bias, language, video mode
    put16(h + 0x20, 0);
    put16(h + 0x22, uint32_t(img.size() * 8 / (1024 * 1024)));
    put16(h + 0x24, 0);
    setChecksum(h, 0x1FC, h + 0x1FC);
    for (uint32_t i = 0; i < 2; i++) {
        uint8_t* d = h + (1 + i) * kBlockSize;
        memset(d, 0xFF, kBlockSize);
        put16(d + kDirCheckCode, i);
        setChecksum(d, kDirSum, d + kDirSum);
        uint8_t* f = h + (3 + i) * kBlockSize;
        memset(f, 0, kBlockSize);
        put16(f + kFatCheckCode, i);
        put16(f + kFatFree, blockCount(img) - kSystemBlocks);
        put16(f + kFatLast, kSystemBlocks - 1);
        setChecksum(f + 4, kBlockSize - 4, f + kFatSum);
    }
}

FileInfo info(const uint8_t* e) {
    FileInfo fi;
    fi.gameCode.assign(reinterpret_cast<const char*>(e), 4);
    fi.company.assign(reinterpret_cast<const char*>(e + 4), 2);
    const char* name = reinterpret_cast<const char*>(e + 8);
    fi.fileName.assign(name, strnlen(name, 32));
    fi.modTime = be32(e + 0x28);
    fi.blocks = be16(e + 0x38);
    return fi;
}

bool validGci(const std::vector<uint8_t>& gci, std::string& err) {
    if (gci.size() < kEntrySize + kBlockSize) {
        err = "not a GCI file (too small)";
        return false;
    }
    const uint16_t blocks = be16(gci.data() + 0x38);
    if (blocks == 0 || gci.size() < kEntrySize + size_t(blocks) * kBlockSize) {
        err = "not a GCI file (its size does not match its block count)";
        return false;
    }
    if (be32(gci.data()) == 0xFFFFFFFFu) {
        err = "not a GCI file (empty directory entry)";
        return false;
    }
    return true;
}

bool listFiles(const std::vector<uint8_t>& img, std::vector<std::vector<uint8_t>>& gcis, std::string& err) {
    if (!isFormatted(img)) {
        err = "the card is not formatted";
        return false;
    }
    const uint32_t dirBlk = current(img, 1, dirValid, kDirCheckCode);
    const uint32_t fatBlk = current(img, 3, fatValid, kFatCheckCode);
    if (!dirBlk || !fatBlk) {
        err = "the card's directory is damaged";
        return false;
    }
    const uint8_t* dir = img.data() + dirBlk * kBlockSize;
    const uint8_t* fat = img.data() + fatBlk * kBlockSize;
    const uint32_t nBlocks = blockCount(img);
    for (uint32_t i = 0; i < kMaxFiles; i++) {
        const uint8_t* e = dir + i * kEntrySize;
        if (be32(e) == 0xFFFFFFFFu) continue;
        const uint16_t len = be16(e + 0x38);
        uint16_t blk = be16(e + 0x36);
        if (!len || len > nBlocks - kSystemBlocks) continue;  // (longer than the card: its chain goes round)
        std::vector<uint8_t> gci(e, e + kEntrySize);
        gci.reserve(kEntrySize + size_t(len) * kBlockSize);
        bool ok = true;
        for (uint16_t n = 0; ok && n < len; n++) {
            if (blk < kSystemBlocks || blk >= nBlocks) {
                ok = false;
                break;
            }
            const uint8_t* src = img.data() + size_t(blk) * kBlockSize;
            gci.insert(gci.end(), src, src + kBlockSize);
            blk = be16(fat + size_t(blk) * 2);
        }
        if (ok) gcis.push_back(std::move(gci));
    }
    return true;
}

bool putFile(std::vector<uint8_t>& img, const std::vector<uint8_t>& gci, std::string& err) {
    return putFile(img, gci, err, false);
}

bool putFile(std::vector<uint8_t>& img, const std::vector<uint8_t>& gci, std::string& err, bool appendOnly) {
    if (!validGci(gci, err)) return false;
    if (!isFormatted(img)) {
        err = "the card is not formatted";
        return false;
    }
    const uint32_t dirBlk = current(img, 1, dirValid, kDirCheckCode);
    const uint32_t fatBlk = current(img, 3, fatValid, kFatCheckCode);
    if (!dirBlk || !fatBlk) {
        err = "the card's directory is damaged";
        return false;
    }
    std::vector<uint8_t> dir(img.begin() + dirBlk * kBlockSize, img.begin() + (dirBlk + 1) * kBlockSize);
    std::vector<uint8_t> fat(img.begin() + fatBlk * kBlockSize, img.begin() + (fatBlk + 1) * kBlockSize);
    const uint32_t nBlocks = blockCount(img);
    auto fatAt = [&](uint32_t b) { return be16(&fat[b * 2]); };
    auto setFat = [&](uint32_t b, uint32_t v) { put16(&fat[b * 2], v); };
    uint32_t freeBlocks = be16(&fat[kFatFree]);

    // drop the file it replaces
    int slot = -1;
    uint32_t afterLast = 0;
    for (uint32_t i = 0; i < kMaxFiles; i++) {
        uint8_t* e = &dir[i * kEntrySize];
        if (be32(e) == 0xFFFFFFFFu) continue;
        afterLast = i + 1;
        if (!sameFile(e, gci.data())) continue;
        if (appendOnly) {
            err = "a personal file has that name";
            return false;
        }
        uint32_t blk = be16(e + 0x36);
        for (uint32_t n = be16(e + 0x38); n > 0 && blk >= kSystemBlocks && blk < nBlocks; n--) {
            const uint32_t next = fatAt(blk);
            setFat(blk, 0);
            freeBlocks++;
            blk = next;
        }
        memset(e, 0xFF, kEntrySize);
        if (slot < 0) slot = int(i);
    }
    if (slot < 0)
        for (uint32_t i = appendOnly ? afterLast : 0; i < kMaxFiles && slot < 0; i++)
            if (be32(&dir[i * kEntrySize]) == 0xFFFFFFFFu) slot = int(i);
    if (slot < 0) {
        err = "the memory card has no free directory entry";
        return false;
    }
    const uint32_t len = be16(gci.data() + 0x38);
    if (len > freeBlocks) {
        err = "not enough free blocks on the memory card (" + std::to_string(len) + " needed, " +
              std::to_string(freeBlocks) + " free)";
        return false;
    }

    // allocate like __CARDAllocBlock: from the block after the last one allocated, wrapping
    std::vector<uint32_t> chain;
    uint32_t b = be16(&fat[kFatLast]);
    for (uint32_t tries = 0; chain.size() < len && tries < nBlocks; tries++) {
        if (++b < kSystemBlocks || b >= nBlocks) b = kSystemBlocks;
        if (fatAt(b) == 0) chain.push_back(b);
    }
    if (chain.size() < len) {
        err = "the memory card's allocation table is inconsistent";
        return false;
    }
    for (size_t i = 0; i < chain.size(); i++) {
        setFat(chain[i], i + 1 < chain.size() ? chain[i + 1] : 0xFFFF);
        memcpy(&img[size_t(chain[i]) * kBlockSize], &gci[kEntrySize + i * kBlockSize], kBlockSize);
    }
    put16(&fat[kFatFree], freeBlocks - len);
    put16(&fat[kFatLast], chain.back());

    uint8_t* e = &dir[size_t(slot) * kEntrySize];
    memcpy(e, gci.data(), kEntrySize);
    put16(e + 0x36, chain.front());

    // both copies get the new contents with a newer update counter
    put16(&dir[kDirCheckCode], be16(&dir[kDirCheckCode]) + 1u);
    setChecksum(dir.data(), kDirSum, &dir[kDirSum]);
    put16(&fat[kFatCheckCode], be16(&fat[kFatCheckCode]) + 1u);
    setChecksum(fat.data() + 4, kBlockSize - 4, &fat[kFatSum]);
    for (uint32_t i = 0; i < 2; i++) {
        std::copy(dir.begin(), dir.end(), img.begin() + (1 + i) * kBlockSize);
        std::copy(fat.begin(), fat.end(), img.begin() + (3 + i) * kBlockSize);
    }
    return true;
}

bool buildDevView(const std::vector<uint8_t>& personal, const std::vector<uint8_t>& fixture, const std::string& gameId,
                  std::vector<uint8_t>& out, int& count, std::string& err) {
    count = 0;
    if (!isFormatted(personal) || gameId.size() != 6 || personal.size() % kBlockSize) {
        err = "invalid personal card geometry or identity";
        return false;
    }
    std::vector<std::vector<uint8_t>> files;
    if (!listFiles(fixture, files, err)) return false;
    std::vector<uint8_t> view(personal.size());
    format(view, 0);
    // Preserve mounted flash identity/size/encoding; directory and allocation tables are new.
    std::copy_n(personal.begin(), kBlockSize, view.begin());
    int inserted = 0;
    for (const auto& gci : files) {
        const auto fi = info(gci.data());
        if (fi.gameCode + fi.company != gameId) continue;
        if (!putFile(view, gci, err, true)) return false;
        ++inserted;
    }
    if (!inserted) {
        err = "no DEV files for this region";
        return false;
    }
    out.swap(view);
    count = inserted;
    return true;
}

bool removeConfirmedFile(std::vector<uint8_t>& img, const std::vector<uint8_t>& expected, std::string& err) {
    if (!validGci(expected, err) || !isFormatted(img)) return false;
    const uint32_t dirBlk = current(img, 1, dirValid, kDirCheckCode);
    const uint32_t fatBlk = current(img, 3, fatValid, kFatCheckCode);
    if (!dirBlk || !fatBlk) {
        err = "invalid directory or allocation table";
        return false;
    }
    const uint32_t nBlocks = blockCount(img);
    const uint8_t* dir = img.data() + dirBlk * kBlockSize;
    const uint8_t* fat = img.data() + fatBlk * kBlockSize;
    std::vector<int> owner(nBlocks, -1);
    std::vector<uint32_t> targetBlocks;
    int target = -1;
    uint32_t actualFree = 0;
    for (uint32_t b = kSystemBlocks; b < nBlocks; ++b)
        if (be16(fat + b * 2) == 0) ++actualFree;
    if (actualFree != be16(fat + kFatFree)) {
        err = "inconsistent free block count";
        return false;
    }
    for (uint32_t i = 0; i < kMaxFiles; ++i) {
        const uint8_t* e = dir + i * kEntrySize;
        if (be32(e) == 0xFFFFFFFFu) continue;
        uint32_t b = be16(e + 0x36), len = be16(e + 0x38);
        const bool chosen = sameFile(e, expected.data());
        if (!len || (chosen && (target != -1 || expected.size() != kEntrySize + size_t(len) * kBlockSize ||
                                memcmp(e, expected.data(), kEntrySize) != 0))) {
            err = "stale or ambiguous selected file";
            return false;
        }
        if (chosen) target = int(i);
        for (uint32_t j = 0; j < len; ++j) {
            if (b < kSystemBlocks || b >= nBlocks || owner[b] != -1) {
                err = "invalid or shared file chain";
                return false;
            }
            owner[b] = int(i);
            if (chosen) {
                if (memcmp(img.data() + size_t(b) * kBlockSize, expected.data() + kEntrySize + size_t(j) * kBlockSize,
                           kBlockSize)) {
                    err = "selected save changed since confirmation";
                    return false;
                }
                targetBlocks.push_back(b);
            }
            b = be16(fat + b * 2);
        }
        if (b != 0xFFFFu) {
            err = "invalid chain termination";
            return false;
        }
    }
    if (target < 0) {
        err = "selected save not found";
        return false;
    }
    std::vector<uint8_t> next = img;
    std::vector<uint8_t> nd(dir, dir + kBlockSize), nf(fat, fat + kBlockSize);
    std::fill_n(nd.data() + size_t(target) * kEntrySize, kEntrySize, uint8_t(0xFF));
    for (auto b : targetBlocks) put16(nf.data() + b * 2, 0);
    put16(nf.data() + kFatFree, actualFree + uint32_t(targetBlocks.size()));
    put16(nd.data() + kDirCheckCode, be16(nd.data() + kDirCheckCode) + 1u);
    put16(nf.data() + kFatCheckCode, be16(nf.data() + kFatCheckCode) + 1u);
    setChecksum(nd.data(), kDirSum, nd.data() + kDirSum);
    setChecksum(nf.data() + 4, kBlockSize - 4, nf.data() + kFatSum);
    for (uint32_t i = 0; i < 2; ++i) {
        std::copy(nd.begin(), nd.end(), next.begin() + (1 + i) * kBlockSize);
        std::copy(nf.begin(), nf.end(), next.begin() + (3 + i) * kBlockSize);
    }
    img.swap(next);
    return true;
}

bool findExactFile(const std::vector<uint8_t>& img, const std::string& gameId, const std::string& name,
                   std::vector<uint8_t>& result, std::string& err) {
    if (gameId.size() != 6 || name.empty() || name.size() > 32) {
        err = "invalid native save identity";
        return false;
    }
    std::vector<std::vector<uint8_t>> files;
    if (!listFiles(img, files, err)) return false;
    const std::vector<uint8_t>* match = nullptr;
    for (const auto& file : files) {
        const auto fi = info(file.data());
        if (fi.gameCode + fi.company != gameId || fi.fileName != name) continue;
        if (match) {
            err = "ambiguous native save identity";
            return false;
        }
        match = &file;
    }
    if (!match) {
        err = "native save identity not on card";
        return false;
    }
    result = *match;
    return true;
}

// Duplicate the exact GCI, preserving the game's save payload and the original file.
// The observed normal/special native filename has a 25-digit field after gN/gX;
// only its last seven digits are changed to avoid name collisions. Other formats
// are deliberately refused until the native reader is verified.
bool duplicateConfirmedFile(const std::vector<uint8_t>& before, const std::vector<uint8_t>& selected,
                            std::vector<uint8_t>& after, std::string& name, std::string& err) {
    if (!validGci(selected, err)) return false;
    const auto fi = info(selected.data());
    const auto& old = fi.fileName;
    if (old.size() < 27 || old.size() > 32 || old[0] != 'g' || (old[1] != 'N' && old[1] != 'X')) {
        err = "unknown native filename schema";
        return false;
    }
    for (size_t i = 2; i < 27; ++i)
        if (old[i] < '0' || old[i] > '9') {
            err = "unknown native numeric field";
            return false;
        }
    std::vector<std::vector<uint8_t>> files;
    if (!listFiles(before, files, err)) return false;
    std::vector<uint8_t> exact;
    if (!findExactFile(before, fi.gameCode + fi.company, old, exact, err) || exact != selected) {
        err = "stale duplicate selection";
        return false;
    }
    unsigned suffix = 0;
    for (size_t i = 20; i < 27; ++i) suffix = suffix * 10 + unsigned(old[i] - '0');
    std::string nextName;
    for (unsigned delta = 1; delta <= 128; ++delta) {
        auto candidate = old;
        unsigned n = (suffix + delta) % 10000000u;
        for (int i = 26; i >= 20; --i) {
            candidate[i] = char('0' + n % 10);
            n /= 10;
        }
        bool used = false;
        for (const auto& f : files) {
            const auto other = info(f.data());
            if (other.gameCode == fi.gameCode && other.company == fi.company && other.fileName == candidate) {
                used = true;
                break;
            }
        }
        if (!used) {
            nextName = std::move(candidate);
            break;
        }
    }
    if (nextName.empty()) {
        err = "no unique native duplicate identity";
        return false;
    }
    auto duplicate = selected;
    std::memcpy(duplicate.data() + 8, nextName.data(), nextName.size());
    auto next = before;
    if (!putFile(next, duplicate, err, true)) return false;
    // The native scanner enumerates occupied directory slots in order.
    // Move the newly allocated directory entry only; never relocate file data,
    // change an original entry's bytes, or change FAT chains.
    const uint32_t db = current(next, 1, dirValid, kDirCheckCode);
    if (!db) {
        err = "duplicate directory unavailable";
        return false;
    }
    std::vector<uint8_t> dir(next.begin() + db * kBlockSize, next.begin() + (db + 1) * kBlockSize);
    std::vector<uint32_t> occupied;
    size_t srcIndex = kMaxFiles, duplicateIndex = kMaxFiles;
    for (uint32_t i = 0; i < kMaxFiles; ++i) {
        const auto* e = dir.data() + i * kEntrySize;
        if (be32(e) == 0xFFFFFFFFu) continue;
        if (sameFile(e, selected.data())) srcIndex = occupied.size();
        if (sameFile(e, duplicate.data())) duplicateIndex = occupied.size();
        occupied.push_back(i);
    }
    if (srcIndex >= files.size() || duplicateIndex != files.size() || occupied.size() != files.size() + 1) {
        err = "duplicate directory identity/order";
        return false;
    }
    uint8_t entry[kEntrySize];
    memcpy(entry, dir.data() + occupied[duplicateIndex] * kEntrySize, kEntrySize);
    for (size_t i = duplicateIndex; i > srcIndex + 1; --i)
        memcpy(dir.data() + occupied[i] * kEntrySize, dir.data() + occupied[i - 1] * kEntrySize, kEntrySize);
    memcpy(dir.data() + occupied[srcIndex + 1] * kEntrySize, entry, kEntrySize);
    put16(dir.data() + kDirCheckCode, be16(dir.data() + kDirCheckCode) + 1u);
    setChecksum(dir.data(), kDirSum, dir.data() + kDirSum);
    for (uint32_t i = 0; i < 2; ++i) std::copy(dir.begin(), dir.end(), next.begin() + (1 + i) * kBlockSize);
    std::vector<std::vector<uint8_t>> verify;
    if (!listFiles(next, verify, err) || verify.size() != files.size() + 1) {
        err = "duplicate verification: file count";
        return false;
    }
    for (size_t i = 0; i < files.size(); ++i)
        if (verify[i + (i > srcIndex ? 1 : 0)] != files[i]) {
            err = "duplicate verification: original file changed";
            return false;
        }
    const auto& inserted = verify[srcIndex + 1];
    if (info(inserted.data()).fileName != nextName || inserted.size() != duplicate.size() ||
        !std::equal(inserted.begin() + 64, inserted.end(), selected.begin() + 64)) {
        err = "duplicate verification: payload or identity";
        return false;
    }
    after.swap(next);
    name = nextName;
    return true;
}

namespace {
namespace fs = std::filesystem;
bool equalDisk(const fs::path& path, const std::vector<uint8_t>& expected) {
    std::error_code ec;
    if (fs::is_symlink(path, ec) || ec || !fs::is_regular_file(path, ec) || ec ||
        fs::file_size(path, ec) != expected.size() || ec)
        return false;
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> bytes(expected.size());
    return f.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) && bytes == expected;
}
bool durableCardWrite(const fs::path& path, const std::vector<uint8_t>& bytes) {
    FILE* f = os::openFile(path, "wb");
    if (!f) return false;
    bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size() && fflush(f) == 0;
    if (ok) ok = os::syncFile(f);
    return fclose(f) == 0 && ok;
}
}  // namespace
static bool persistCardChange(const std::string& path, const std::vector<uint8_t>& before, std::vector<uint8_t>& next,
                              std::vector<uint8_t>& after, std::string& backupPath, std::string& err,
                              const char* prefix) {
    if (path.empty() || before.size() < 5 * kBlockSize || before.size() > kMostCard) {
        err = "invalid card path/size";
        return false;
    }
    const fs::path card(std::u8string(path.begin(), path.end()));
    if (!equalDisk(card, before)) {
        err = "disk card differs from confirmed snapshot";
        return false;
    }
    std::error_code ec;
    const fs::path base = card.parent_path() / "backup";
    fs::create_directories(base, ec);
    if (ec || fs::is_symlink(base, ec) || ec) {
        err = "backup directory unavailable";
        return false;
    }
    const auto stamp =
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count();
    fs::path transaction;
    for (unsigned i = 0; i < 100; ++i) {
        const fs::path candidate = base / (std::string(prefix) + "-" + std::to_string(stamp) + "-" + std::to_string(i));
        ec.clear();
        if (fs::create_directory(candidate, ec)) {
            transaction = candidate;
            break;
        }
        if (ec) break;
    }
    if (transaction.empty()) {
        err = "could not reserve unique transaction directory";
        return false;
    }
    const auto backup = transaction / card.filename();
    const auto pending = transaction / "pending.raw";
    if (!durableCardWrite(backup, before) || !equalDisk(backup, before)) {
        err = "backup verification failed";
        return false;
    }
    const auto utf8 = backup.u8string();
    backupPath.assign(reinterpret_cast<const char*>(utf8.data()), utf8.size());
    if (!durableCardWrite(pending, next) || !equalDisk(pending, next)) {
        err = "replacement verification failed; original retained";
        return false;
    }
    if (!equalDisk(card, before)) {
        err = "card changed during confirmation; original retained";
        return false;
    }
#if defined(_WIN32)
    const bool replaced =
        MoveFileExW(pending.c_str(), card.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    const bool replaced = os::replaceFile(pending, card);
#endif
    if (!replaced) {
        err = "atomic card replacement failed; original retained";
        return false;
    }
    after.swap(next);
    return true;
}

bool persistConfirmedDeletion(const std::string& path, const std::vector<uint8_t>& before,
                              const std::vector<uint8_t>& selected, std::vector<uint8_t>& after,
                              std::string& backupPath, std::string& err) {
    auto next = before;
    if (!removeConfirmedFile(next, selected, err)) return false;
    return persistCardChange(path, before, next, after, backupPath, err, "delete");
}
bool persistConfirmedDuplicate(const std::string& path, const std::vector<uint8_t>& before,
                               const std::vector<uint8_t>& selected, std::vector<uint8_t>& after,
                               std::string& backupPath, std::string& newName, std::string& err) {
    std::vector<uint8_t> next;
    std::string name;
    if (!duplicateConfirmedFile(before, selected, next, name, err)) return false;
    if (!persistCardChange(path, before, next, after, backupPath, err, "duplicate")) return false;
    newName = name;
    return true;
}
}  // namespace rt::card
