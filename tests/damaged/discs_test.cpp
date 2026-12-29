// The disc reader (game/src/common/disc_image.cpp) with a small disc made here, in each format it reads: whole, it gives
// the disc's every byte; cut short, it never gives a wrong one; with bytes changed, it neither ends the program nor asks
// for more memory than a disc's own largest things.
#include <zlib.h>
#include <zstd.h>

#include <algorithm>
#include <cstring>

#include "../../game/src/common/disc_image.h"
#include "damaged.h"

namespace {

constexpr size_t kSize = 0xC0000, kSector = 0x8000, kJunkFrom = 0x3A000, kJunkTo = 0x40000;
constexpr size_t kMostTaken = size_t(260) << 20;  // (256 MB is the largest file read whole)

struct File {
    const char* path;
    size_t at, size;
};
constexpr File kFiles[] = {
    {"demo.dat", 0x10000, 0x29ABC}, {"shared/mgso.rel", 0x48000, 0x0F123}, {"shared/audio/bank.spt", 0x60000, 0x5FF00}};
constexpr size_t kDol = 0x3000, kDolSize = 0x700, kFst = 0x4000;

// The disc's padding, from the format's description: words[n] = words[n - 521] ^ words[n - 32], the 17 of the seed
// first, and of each word the bits from 24, 18, 8 and 0 on
Bytes junk(const Bytes& seed, size_t from, size_t n) {
    std::vector<uint32_t> w;
    for (size_t i = 0; i < 17; i++)
        w.push_back(uint32_t(seed[i * 4]) << 24 | uint32_t(seed[i * 4 + 1]) << 16 | uint32_t(seed[i * 4 + 2]) << 8 |
                    seed[i * 4 + 3]);
    while (w.size() < 521) w.push_back(w[w.size() - 17] << 23 ^ w[w.size() - 16] >> 9 ^ w[w.size() - 1]);
    const size_t first = 4 * 521 * 4 + from;
    while (w.size() * 4 < first + n) w.push_back(w[w.size() - 521] ^ w[w.size() - 32]);
    Bytes out;
    static constexpr int shift[4] = {24, 18, 8, 0};
    for (size_t i = first; i < first + n; i++) out.push_back(uint8_t(w[i / 4] >> shift[i % 4]));
    return out;
}
Bytes seed() {
    std::mt19937 rng(7);
    Bytes s;
    for (int i = 0; i < 68; i++) s.push_back(uint8_t(rng()));
    return s;
}

Bytes makeDisc() {
    Bytes d(kSize);
    std::mt19937 rng(1);
    memcpy(d.data(), "GGSEA4", 6);
    put(d, 0x1C, 0xC2339F3D, 4);
    put(d, 0x420, kDol, 4), put(d, 0x424, kFst, 4);
    for (size_t i = 0x440; i < 0x2600; i++) d[i] = uint8_t(i / 7);
    put(d, kDol, 0x100, 4), put(d, kDol + 0x90, 0x400, 4);  // (a section of text and one of data)
    put(d, kDol + 7 * 4, 0x500, 4), put(d, kDol + 0x90 + 7 * 4, 0x200, 4);
    for (size_t i = kDol + 0x100; i < kDol + kDolSize; i++) d[i] = uint8_t(rng());
    Bytes table, names;
    const auto entry = [&](bool folder, const char* name, size_t a, size_t b) {
        add(table, uint64_t(folder) << 24 | names.size(), 4), add(table, a, 4), add(table, b, 4);
        names.insert(names.end(), name, name + strlen(name) + 1);
    };
    entry(true, "", 0, 6);
    names.clear();
    entry(false, "demo.dat", kFiles[0].at, kFiles[0].size);
    entry(true, "shared", 0, 6);
    entry(false, "mgso.rel", kFiles[1].at, kFiles[1].size);
    entry(true, "audio", 2, 6);
    entry(false, "bank.spt", kFiles[2].at, kFiles[2].size);
    add(table, names);
    put(d, 0x428, table.size(), 4);
    std::copy(table.begin(), table.end(), d.begin() + kFst);
    for (const File& f : kFiles)
        for (size_t i = 0; i < f.size; i++) d[f.at + i] = f.at == 0x48000 ? uint8_t(rng()) : uint8_t(i / 100 * 31);
    return d;
}
void withJunk(Bytes& d) {
    const Bytes j = junk(seed(), kJunkFrom % kSector, kJunkTo - kJunkFrom);
    std::copy(j.begin(), j.end(), d.begin() + kJunkFrom);
}

Bytes zstd(const Bytes& b) {
    Bytes out(ZSTD_compressBound(b.size()));
    out.resize(ZSTD_compress(out.data(), out.size(), b.data(), b.size(), 3));
    return out;
}
// one group for each `chunk` of the disc: nothing, as it is, packed with zstd or as runs of data and padding, in turn
Bytes makeRvz(const Bytes& d, bool rvz, size_t chunk) {
    Bytes out(0x48 + 0xDC), groups;
    size_t n = 0;
    for (size_t at = 0; at < d.size(); at += chunk, n++) {
        Bytes data(d.begin() + std::ptrdiff_t(at), d.begin() + std::ptrdiff_t(std::min(at + chunk, d.size())));
        uint64_t packed = 0, mark = 0;
        if (std::all_of(data.begin(), data.end(), [](uint8_t b) { return !b; })) data.clear();
        else if (rvz && at <= kJunkFrom && kJunkFrom < at + chunk) {
            Bytes runs;
            add(runs, kJunkFrom - at, 4),
                runs.insert(runs.end(), data.begin(), data.begin() + std::ptrdiff_t(kJunkFrom - at));
            add(runs, 0x80000000u | (kJunkTo - kJunkFrom), 4), add(runs, seed());
            if (at + data.size() > kJunkTo) {
                add(runs, at + data.size() - kJunkTo, 4);
                runs.insert(runs.end(), data.begin() + std::ptrdiff_t(kJunkTo - at), data.end());
            }
            packed = runs.size(), data = runs;
        }
        if (rvz && !data.empty() && (packed ? chunk > 0x8000 : n % 3)) data = zstd(data), mark = 0x80000000u;
        while (out.size() % 4) out.push_back(0);
        add(groups, out.size() / 4, 4), add(groups, data.size() | mark, 4);
        if (rvz) add(groups, packed, 4);
        add(out, data);
    }
    Bytes raw;
    add(raw, 0x80, 8), add(raw, d.size() - 0x80, 8), add(raw, 0, 4), add(raw, n, 4);
    if (rvz) raw = zstd(raw), groups = zstd(groups);
    memcpy(out.data(), rvz ? "RVZ\x01" : "WIA\x01", 4);
    put(out, 0x0C, 0xDC, 4), put(out, 0x24, d.size(), 8);
    const size_t s = 0x48;
    put(out, s, 1, 4), put(out, s + 4, rvz ? 5 : 0, 4), put(out, s + 12, chunk, 4);
    std::copy(d.begin(), d.begin() + 0x80, out.begin() + std::ptrdiff_t(s) + 16);
    put(out, s + 0xB4, 1, 4), put(out, s + 0xB8, out.size(), 8), put(out, s + 0xC0, raw.size(), 4);
    add(out, raw);
    put(out, s + 0xC4, n, 4), put(out, s + 0xC8, out.size(), 8), put(out, s + 0xD0, groups.size(), 4);
    add(out, groups);
    put(out, 0x2C, out.size(), 8);
    return out;
}

Bytes makeGcz(const Bytes& d) {
    constexpr size_t block = 0x4000;
    Bytes data, table, sums;
    for (size_t at = 0, n = 0; at < d.size(); at += block, n++) {
        Bytes one(d.begin() + std::ptrdiff_t(at), d.begin() + std::ptrdiff_t(at + block));
        if (n % 4) {
            uLongf size = compressBound(block);
            Bytes z(size);
            compress(z.data(), &size, one.data(), block);
            z.resize(size), one = z;
        }
        add(table, data.size() | (n % 4 ? 0 : 1ull << 63), 8, false);
        add(sums, adler32(1, one.data(), uInt(one.size())), 4, false);
        add(data, one);
    }
    Bytes out;
    add(out, 0xB10BC001u, 4, false), add(out, 0, 4), add(out, data.size(), 8, false), add(out, d.size(), 8, false);
    add(out, block, 4, false), add(out, d.size() / block, 4, false);
    add(out, table), add(out, sums), add(out, data);
    return out;
}

Bytes makeCiso(const Bytes& d) {
    constexpr size_t block = 0x8000;
    Bytes out(0x8000);
    memcpy(out.data(), "CISO", 4), put(out, 4, block, 4, false);
    for (size_t at = 0, n = 0; at < d.size(); at += block, n++) {
        const Bytes one(d.begin() + std::ptrdiff_t(at), d.begin() + std::ptrdiff_t(at + block));
        if (std::all_of(one.begin(), one.end(), [](uint8_t b) { return !b; }) && at + block < d.size()) continue;
        out[8 + n] = 1;
        add(out, one);
    }
    return out;
}

Bytes part(const Bytes& d, size_t at, size_t n) {
    return {d.begin() + std::ptrdiff_t(at), d.begin() + std::ptrdiff_t(at + n)};
}
void makeFolder(const Bytes& d, const fs::path& to) {
    fs::create_directories(to / "sys"), fs::create_directories(to / "files/shared/audio");
    write(to / "sys/boot.bin", part(d, 0, 0x440)), write(to / "sys/bi2.bin", part(d, 0x440, 0x2000));
    write(to / "sys/apploader.img", part(d, 0x2440, 0x1C0)), write(to / "sys/main.dol", part(d, kDol, kDolSize));
    write(to / "sys/fst.bin", part(d, kFst, size_t(d[0x42A]) << 8 | d[0x42B]));
    for (const File& f : kFiles) write(to / "files" / f.path, part(d, f.at, f.size));
}

std::string text(const fs::path& p) {
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}

void whole(const fs::path& p, const Bytes& d, const std::string& kind) {
    std::string error, got;
    const auto image = disc::open(text(p), error);
    check(image != nullptr, kind + " opens: " + error);
    if (!image) return;
    check(image->kind() == kind && image->size() == d.size(), kind + " says what it is and its size");
    Bytes all(d.size());
    check(image->read(0, all.data(), uint32_t(all.size())), kind + " reads whole");
    const auto wrong = std::mismatch(all.begin(), all.end(), d.begin());
    char at[32];
    snprintf(at, sizeof at, " %zX", size_t(wrong.first - all.begin()));
    check(wrong.first == all.end(), kind + " gives the disc, but for the byte at" + at);
    std::mt19937 rng(3);
    int bad = 0;
    for (int i = 0; i < 2000; i++) {
        const size_t from = rng() % d.size(), n = rng() % 9000;
        Bytes b(n, 0xEE);
        const bool ok = image->read(from, b.data(), uint32_t(n)), inside = from + n <= d.size();
        bad += ok != inside || (ok && !std::equal(b.begin(), b.end(), d.begin() + std::ptrdiff_t(from)));
    }
    check(!bad, kind + ": pieces of it, and none past its end");
    uint8_t byte = 0;
    check(!image->read(UINT64_MAX - 1, &byte, 1) && !image->read(UINT64_MAX, &byte, 1), kind + ": nor far past it");
    check(disc::readDol(*image, got, error) && got.size() == kDolSize && !memcmp(got.data(), &d[kDol], kDolSize),
          kind + ": the program");
    for (const File& f : kFiles)
        check(
            disc::readFile(*image, f.path, got, error) && got.size() == f.size && !memcmp(got.data(), &d[f.at], f.size),
            kind + ": " + f.path);
    check(!disc::readFile(*image, "shared/none", got, error) && !error.empty(), kind + ": a file that is not there");
}

// everything the program does with a disc; false: a byte it gave is not the disc's (d: null when any may differ)
bool use(const fs::path& p, const Bytes* d) {
    std::string error, got;
    const auto image = disc::open(text(p), error);
    if (!image) return !error.empty();
    disc::readDol(*image, got, error);
    for (const File& f : kFiles) disc::readFile(*image, f.path, got, error);
    Bytes b(0x10000);
    bool right = true;
    for (size_t at = 0; at < kSize; at += b.size())
        if (image->read(at, b.data(), uint32_t(b.size())) && d) right &= !memcmp(b.data(), &(*d)[at], b.size());
    if (image->size() > b.size()) image->read(image->size() - b.size(), b.data(), uint32_t(b.size()));
    return right;
}

// Files whose sizes do not agree, which a change at random seldom makes
void contradictions(const fs::path& p, const Bytes& d) {
    std::string error;
    Bytes b(0x8000);
    // two areas of the disc that share a group, the first with less of it than the second needs
    Bytes wia = makeRvz(d, false, 0x8000), areas;
    for (const uint64_t v : {uint64_t(0x80), uint64_t(0x9000 - 0x80), uint64_t(2), uint64_t(0x10000),
                             uint64_t(kSize - 0x10000), uint64_t(1) << 32 | 22})
        add(areas, v, 8);
    put(wia, 0x48 + 0xB4, 2, 4), put(wia, 0x48 + 0xB8, wia.size(), 8), put(wia, 0x48 + 0xC0, areas.size(), 4);
    add(wia, areas);
    write(p, wia);
    auto image = disc::open(text(p), error);
    check(image && image->read(0x8000, b.data(), 0x1000), "two areas with a group in common: the first is read");
    check(image && !image->read(0x10000, b.data(), 0x8000), "and the second, for which it is too short, is refused");
    check(image && image->read(0x8800, b.data(), 0x2000) &&
              std::all_of(b.begin() + 0x800, b.begin() + 0x2000, [](uint8_t x) { return !x; }),
          "between them the disc has nothing");
    // a group of 2 GB
    Bytes heavy = makeRvz(d, false, 0x8000);
    put(heavy, heavy.size() - (kSize / 0x8000) * 8 + 2 * 8 + 4, 0x7FFFFFFF, 4);
    write(p, heavy);
    image = disc::open(text(p), error), g_most = 0;
    check(image && !image->read(0x10000, b.data(), 0x8000) && g_most <= size_t(1) << 20,
          "a group of 2 GB is refused, and asks for " + std::to_string(g_most >> 20) + " MB");
    // a run of padding, and one of data, of 2 GB
    const Bytes rvz = makeRvz(d, true, 0x8000), start = seed();
    const size_t at = size_t(std::search(rvz.begin(), rvz.end(), start.begin(), start.end()) - rvz.begin()) - 4;
    for (const uint32_t run : {0xFFFFFFFFu, 0x7FFFFFFFu}) {
        Bytes damaged = rvz;
        put(damaged, at, run, 4);
        write(p, damaged);
        image = disc::open(text(p), error), g_most = 0;
        check(image && image->read(kJunkFrom, b.data(), 0x1000) && g_most <= size_t(1) << 20,
              "a run of 2 GB asks for " + std::to_string(g_most >> 20) + " MB");
    }
}

}  // namespace

int main(int argc, char** argv) {
    const fs::path work = argc > 1 ? argv[1] : "damaged-discs";
    const int rounds = argc > 2 ? atoi(argv[2]) : 4000;
    fs::remove_all(work), fs::create_directories(work);
    const Bytes plain = makeDisc();
    Bytes d = plain;
    withJunk(d);

    struct Format {
        const char* kind;
        Bytes file;
        size_t head;  // what says how the rest is read
    };
    const Format formats[] = {{"ISO", d, 0x4100},
                              {"RVZ", makeRvz(d, true, 0x8000), 0x124},
                              {"RVZ", makeRvz(d, true, 0x20000), 0x124},
                              {"WIA", makeRvz(d, false, 0x20000), 0x124},
                              {"GCZ", makeGcz(d), 0x260},
                              {"CISO", makeCiso(d), 0x40}};
    size_t most = 0;
    int n = 0;
    for (const Format& f : formats) {
        const fs::path p = work / (std::to_string(n++) + "." + f.kind);
        write(p, f.file);
        whole(p, d, f.kind);
        everyCut(p, f.file, 0x130, 200, [&](size_t size) {
            g_most = 0;
            check(use(p, &d), std::string(f.kind) + " cut at " + std::to_string(size) + ": nothing wrong given");
            most = std::max<size_t>(most, g_most);
        });
        everyDamage(p, f.file, f.head, rounds, [&] {
            g_most = 0;
            use(p, nullptr);
            check(g_most <= kMostTaken,
                  std::string(f.kind) + " damaged: asks for " + std::to_string(g_most >> 20) + " MB");
            most = std::max<size_t>(most, g_most);
        });
    }

    contradictions(work / "contradiction", d);

    const fs::path folder = work / "folder";
    makeFolder(plain, folder);
    Bytes end = plain;  // (a folder ends where its last file does)
    end.resize(kFiles[2].at + kFiles[2].size);
    whole(folder, end, "folder");
    for (const char* name : {"sys/boot.bin", "sys/fst.bin", "files/demo.dat"}) {
        const Bytes good = read(folder / name);
        everyCut(folder / name, good, 0x60, 40, [&](size_t) {
            std::string error, got;
            const auto image = disc::open(text(folder), error);
            check(!image || !disc::readFile(*image, "demo.dat", got, error) ||
                      !memcmp(got.data(), &plain[0x10000], got.size()),
                  std::string(name) + " cut: nothing wrong given");
        });
        everyDamage(folder / name, good, 0x440, rounds / 4, [&] {
            g_most = 0;
            use(folder, nullptr);
            check(g_most <= kMostTaken,
                  std::string(name) + " damaged: asks for " + std::to_string(g_most >> 20) + " MB");
        });
    }
    fs::remove(folder / "files/shared/mgso.rel");
    std::string error;
    check(!disc::open(text(folder), error) && error.find("missing") != std::string::npos,
          "a folder without one of its files");
    printf("the most memory asked for at once: %zu KB\n", most >> 10);
    fs::remove_all(work);
    return result();
}
