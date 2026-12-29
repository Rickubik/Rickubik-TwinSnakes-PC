// What the program reads besides the discs - memory cards and saves, the content packs and what they are packed with, the
// port's own tables, stage.dat's packs - whole, cut short and with bytes changed: read right, or refused; never the end
// of the program, nor more memory than the file has a use for.
#include <zstd.h>

#include <algorithm>
#include <cstring>

#include "bytes.h"
#include "card_image.h"
#include "content/json.h"
#include "content/pack_streams.h"
#include "content/vcdiff.h"
#include "damaged.h"
#include "pack_table.h"
#include "stage_pack.h"

uint32_t rt::crcOf(const uint8_t* p, size_t n, uint32_t before) {
    uint32_t c = ~before;
    for (; n; n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0);
    }
    return ~c;
}

namespace {

using namespace rt;
fs::path g_work;
int g_rounds = 3000;

Bytes noise(size_t n, uint32_t s) {
    std::mt19937 rng(s);
    Bytes b(n);
    for (uint8_t& x : b) x = uint8_t(rng());
    return b;
}

// ---- memory cards

Bytes save(const char* name, uint32_t time, int blocks) {
    Bytes g(card::kEntrySize), data = noise(size_t(blocks) * card::kBlockSize, time);
    memcpy(g.data(), "GGSEA4\xFF", 7);
    memcpy(g.data() + 8, name, strlen(name));
    put(g, 0x28, time, 4), put(g, 0x38, uint64_t(blocks), 2), put(g, 0x3C, 0xFFFFFFFF, 4);
    add(g, data);
    return g;
}
std::vector<Bytes> files(const Bytes& c) {
    std::vector<Bytes> v;
    std::string error;
    card::listFiles(c, v, error);
    return v;
}
// (where a file starts is the card's own business: the entry's place of its first block)
bool sameSave(Bytes a, Bytes b) {
    put(a, 0x36, 0, 2), put(b, 0x36, 0, 2);
    return a == b;
}
// the sums of a card's directory and block tables, right again after a change
void sums(Bytes& c) {
    for (int block = 1; block < 5; block++) {
        const size_t at = size_t(block) * card::kBlockSize, from = block < 3 ? at : at + 4, n = 0x1FFC;
        uint16_t sum = 0, inverse = 0;
        for (size_t i = 0; i < n; i += 2) {
            const uint16_t w = uint16_t(c[from + i] << 8 | c[from + i + 1]);
            sum = uint16_t(sum + w), inverse = uint16_t(inverse + uint16_t(~w));
        }
        const size_t to = block < 3 ? at + 0x1FFC : at;
        put(c, to, sum == 0xFFFF ? 0 : sum, 2), put(c, to + 2, inverse == 0xFFFF ? 0 : inverse, 2);
    }
}

void cards() {
    const std::vector<Bytes> saves = {save("gN0000000000000000000000001", 100, 5),
                                      save("gN0000000000000000000000002", 200, 1),
                                      save("gX0000000000000000000000003", 300, 9)};
    Bytes c(512 * 1024);
    std::string error;
    card::format(c, 123456789);
    for (const Bytes& s : saves) check(card::putFile(c, s, error), "card: a save goes in");
    std::vector<Bytes> got = files(c);
    check(got.size() == 3 && sameSave(got[0], saves[0]) && sameSave(got[1], saves[1]) && sameSave(got[2], saves[2]),
          "card: and comes out the same");
    // read, written to a new card and read again: the same card
    Bytes again(c.size());
    card::format(again, 123456789);
    for (const Bytes& s : got) check(card::putFile(again, s, error), "card: written again");
    check(again == c, "card: saves read and written again make the same card");
    write(g_work / "card.raw", c);
    check(read(g_work / "card.raw") == c, "card: and the same file");

    const auto known = [&](const Bytes& s) {
        return sameSave(s, saves[0]) || sameSave(s, saves[1]) || sameSave(s, saves[2]);
    };
    everyCut(c, 0x100, 200, [&](const Bytes& b) {
        const auto left = files(b);
        check(std::all_of(left.begin(), left.end(), known), "card cut: what it still gives is a whole save");
    });
    const auto use = [&](Bytes b, const char* what) {
        g_most = 0;
        const auto left = files(b);
        Bytes to = b, out, chosen = left.empty() ? saves[0] : left.back();
        std::string name;
        int n = 0;
        const Bytes more = save("gN0000000000000000000000004", 400, 3);
        if (card::putFile(to, more, error)) {
            const auto now = files(to);
            check(std::any_of(now.begin(), now.end(), [&](const Bytes& s) { return sameSave(s, more); }),
                  std::string(what) + ": a save put on it is there");
        }
        card::findExactFile(b, "GGSEA4", "gN0000000000000000000000001", out, error);
        card::duplicateConfirmedFile(b, chosen, out, name, error);
        card::buildDevView(c, b, "GGSEA4", out, n, error);
        to = b, card::removeConfirmedFile(to, chosen, error);
        check(g_most <= 2 * c.size(), std::string(what) + ": asks for " + std::to_string(g_most >> 10) + " KB");
    };
    const size_t tables = 5 * card::kBlockSize;
    everyDamage(c, tables, g_rounds / 4, [&](const Bytes& b) { use(b, "card damaged"); });
    // the same with the sums made right, where the entries and the chains are: what a sum does not stop
    for (int part = 1; part < 5; part++)
        everyDamage(Bytes(c.begin() + part * card::kBlockSize, c.begin() + (part + 1) * card::kBlockSize),
                    part < 3 ? 0xC0 : 0x60, g_rounds / 8, [&](const Bytes& p) {
                        Bytes b = c;
                        std::copy(p.begin(), p.end(), b.begin() + part * card::kBlockSize);
                        sums(b);
                        use(b, "card damaged, its sums right");
                    });
    Bytes large = c;
    large.resize(size_t(64) << 20);
    check(files(large).empty() && !card::putFile(large, saves[0], error), "a file larger than any card is none");
    everyCut(saves[0], 0x50, 40,
             [&](const Bytes& b) { check(!card::validGci(b, error), "a save file cut is refused"); });
    everyDamage(saves[1], card::kEntrySize, g_rounds / 4, [&](const Bytes& b) {
        Bytes to = c;
        if (card::putFile(to, b, error))
            check(files(to).size() >= 3, "a damaged save file leaves the others on the card");
        else check(to == c, "one refused leaves the card as it was");
    });
}

// ---- content packs: RKPK in parts, as they are, or packed with zstd or xz

struct Packed {
    std::string path;
    Bytes data;
};
Bytes makePack(const std::vector<Packed>& files) {
    Bytes b;
    const auto line = [&](const std::string& s) { b.insert(b.end(), s.begin(), s.end()), b.push_back('\n'); };
    line("RKPK1");
    for (const Packed& f : files)
        line("{\"p\": \"" + f.path + "\", \"n\": " + std::to_string(f.data.size()) + "}"), add(b, f.data);
    return b;
}
Bytes zstd(const Bytes& b) {
    Bytes out(ZSTD_compressBound(b.size()));
    out.resize(ZSTD_compress(out.data(), out.size(), b.data(), b.size(), 3));
    return out;
}
// every file of a pack, read in pieces as the installer does; the last may be cut
std::vector<Packed> unpack(const fs::path& p, const std::string& codec, bool& whole) {
    content::PackReader reader(content::openParts({p}, codec, g_work));
    std::vector<Packed> out;
    std::string path;
    uint64_t size = 0;
    size_t all = 0;
    whole = false;
    if (!reader.begin()) return out;
    while (reader.next(path, size)) {
        out.push_back({path, {}});
        for (Bytes piece(0x4000); size && all < size_t(16) << 20; all += piece.size()) {
            piece.resize(size_t(std::min<uint64_t>(size, 0x4000)));
            if (!reader.data(piece.data(), piece.size())) return out;
            add(out.back().data, piece), size -= piece.size();
        }
        if (size) return out;
    }
    whole = !reader.damaged();
    return out;
}

void packs() {
    const std::vector<Packed> in = {{"mods/a/stage.dat", noise(50000, 1)},
                                    {"patch/\\u00e9 \\ud83d\\ude00.xd3", noise(700, 2)},
                                    {"empty", {}},
                                    {"texts/list.txt", Bytes(30000, 'x')}};
    const Bytes plain = makePack(in);
    const fs::path p = g_work / "pack";
    for (const std::string codec : {"none", "zstd"}) {
        const Bytes file = codec == "none" ? plain : zstd(plain);
        write(p, file);
        bool whole = false;
        const auto out = unpack(p, codec, whole);
        check(whole && out.size() == 4 && out[0].path == in[0].path &&
                  out[1].path == "patch/\xC3\xA9 \xF0\x9F\x98\x80.xd3" && out[3].path == in[3].path,
              "pack, " + codec + ": the names");
        for (size_t i = 0; i < out.size() && i < 4; i++)
            check(out[i].data == in[i].data, "pack, " + codec + ": " + in[i].path);
        everyCut(p, file, 0x100, 60, [&](size_t n) {
            const auto cut = unpack(p, codec, whole);
            bool right = cut.size() <= 4;
            for (size_t i = 0; right && i < cut.size(); i++)
                right = cut[i].data.size() <= in[i].data.size() &&
                        std::equal(cut[i].data.begin(), cut[i].data.end(), in[i].data.begin());
            check(right && (!whole || cut.size() < 4 || !cut[3].data.empty()),
                  "pack, " + codec + ", cut at " + std::to_string(n) + ": nothing wrong given");
        });
        everyDamage(p, file, 0x60, g_rounds / 4, [&] {
            for (const Packed& f : unpack(p, codec, whole))
                check(content::safeRelative(f.path),
                      "pack, " + codec + ", damaged: " + f.path + " stays in its folder");
        });
    }
    // in three parts, one after the other
    std::vector<fs::path> parts;
    for (size_t i = 0; i < 3; i++) {
        parts.push_back(g_work / ("part" + std::to_string(i)));
        write(parts.back(), Bytes(plain.begin() + std::ptrdiff_t(plain.size() * i / 3),
                                  plain.begin() + std::ptrdiff_t(plain.size() * (i + 1) / 3)));
    }
    Bytes all(plain.size());
    const auto stream = content::openParts(parts, "none", g_work);
    check(stream->readAll(all.data(), all.size()) && all == plain, "a pack in three parts");
    uint8_t byte = 0;
    check(!stream->read(&byte, 1), "and nothing after them");
    for (const char* bad : {"", "/etc/x", "../x", "a/../../x", "a\\..\\x", "C:x", "a//b/", "./x"})
        check(!content::safeRelative(bad), std::string("refused as a place: ") + bad);
    for (const char* good : {"x", "mods/a b/c.dat", "a..b/c"})
        check(content::safeRelative(good), std::string("taken as a place: ") + good);
}

void xz(const fs::path& samples) {
    int found = 0;
    for (const auto& entry : fs::directory_iterator(samples)) {
        if (entry.path().extension() != ".xz") continue;
        found++;
        const std::string name = "xz, " + entry.path().stem().string();
        const Bytes file = read(entry.path()), want = read(fs::path(entry.path()).replace_extension(".bin"));
        const fs::path p = g_work / "x.xz";
        // a dictionary of 1 GiB is allowed (some packs have it) and takes its memory: not in every round
        const auto most = [&](size_t limit, const std::string& what) {
            Bytes out;
            g_most = 0;
            const auto stream = content::openParts({p}, "xz", g_work);
            Bytes piece(50000);
            for (size_t n;
                 out.size() < want.size() + (size_t(8) << 20) && (n = stream->read(piece.data(), piece.size()));)
                out.insert(out.end(), piece.begin(), piece.begin() + std::ptrdiff_t(n));
            check(g_most <= limit, what + ": asks for " + std::to_string(g_most >> 20) + " MB");
            return out;
        };
        write(p, file);
        check(most(size_t(128) << 20, name) == want, name + ": as it was packed");
        everyCut(p, file, 0x20, 30, [&](size_t) {
            const Bytes out = most(size_t(128) << 20, name + ", cut");
            check(out.size() <= want.size() && std::equal(out.begin(), out.end(), want.begin()),
                  name + ", cut: nothing wrong given");
        });
        if (want.size() < 100000)
            everyDamage(p, file, file.size(), g_rounds / 30,
                        [&] { most((size_t(1) << 30) + (size_t(40) << 20), name + ", damaged"); });
    }
    check(found >= 7, "the samples of .xz are there");
}

void lists() {
    const std::string text =
        "{\"packs\": [{\"name\": \"a\\\"b\", \"codec\": \"xz\", \"unpacked\": 5000000000, \"parts\": [{\"file\": \"\\u00e9\\ud83d\\ude00\\n\", \"bytes\": 12}]}], "
        "\"yes\": true, \"no\": false, \"nothing\": null, \"less\": -3, \"huge\": 1e300, \"empty\": {}, \"none\": []}";
    content::Json j;
    check(content::Json::parse(text, j), "a list is read");
    const content::Json& pack = j["packs"].list.at(0);
    check(pack["name"].text == "a\"b" && pack["unpacked"].size() == 5000000000u &&
              pack["parts"].list.at(0)["bytes"].size() == 12,
          "its names and numbers");
    check(pack["parts"].list.at(0)["file"].text == "\xC3\xA9\xF0\x9F\x98\x80\n", "its letters past ASCII");
    check(j["yes"].number == 1 && j["no"].kind == content::Json::Bool && j["nothing"].kind == content::Json::Null &&
              j["none"].kind == content::Json::List,
          "its other values");
    check(j["less"].size() == 0 && j["huge"].size() == 0 && j["not there"].size() == 0, "a size that is none is 0");
    const Bytes b(text.begin(), text.end());
    everyCut(b, text.size(), 0, [&](const Bytes& c) {
        check(!content::Json::parse({c.begin(), c.end()}, j),
              "a list cut at " + std::to_string(c.size()) + " is refused");
    });
    everyDamage(b, b.size(), g_rounds, [&](const Bytes& c) {
        if (content::Json::parse({c.begin(), c.end()}, j)) j["packs"][("unpacked")].size(), j["huge"].size();
        check(true, "");
    });
    check(!content::Json::parse(std::string(100000, '['), j) && !content::Json::parse(text + "x", j),
          "a hundred thousand lists in one another, and words after the end");
}

// ---- patches (VCDIFF): made here, each instruction code of the format's table (RFC 3284, 5.6) in turn

struct PatchMaker {
    const Bytes& base;
    explicit PatchMaker(const Bytes& b) : base(b) {}
    std::mt19937 rng{5};
    Bytes patch{0xD6, 0xC3, 0xC4, 0, 0}, out;

    static void number(Bytes& to, uint64_t n) {
        Bytes b{uint8_t(n & 0x7F)};
        while (n >>= 7) b.insert(b.begin(), uint8_t(n | 0x80));
        add(to, b);
    }
    void window(bool withBase, int codes) {
        const size_t from = withBase ? 1000 : 0, given = withBase ? 30000 : 0;
        Bytes data, code, addresses, made;
        uint64_t near[4] = {}, same[768] = {};
        int next = 0;
        const auto length = [&](unsigned fixed) {
            if (fixed) return size_t(fixed);
            const size_t n = 1 + rng() % 200;
            number(code, n);
            return n;
        };
        const auto give = [&](unsigned fixed) {
            const Bytes b = noise(length(fixed), uint32_t(rng()));
            add(data, b), add(made, b);
        };
        const auto copy = [&](unsigned fixed, int mode) {
            const size_t n = length(fixed), here = given + made.size();
            uint64_t at = 0;
            if (mode < 2) at = rng() % here, number(addresses, mode ? here - at : at);
            else if (mode < 6)
                at = near[mode - 2] + rng() % (here - near[mode - 2]), number(addresses, at - near[mode - 2]);
            else {
                const uint8_t b = uint8_t(rng());
                at = same[(mode - 6) * 256 + b], addresses.push_back(b);
            }
            near[next] = at, next = (next + 1) % 4, same[at % 768] = at;
            for (size_t i = 0; i < n; i++) made.push_back(at + i < given ? base[from + at + i] : made[at + i - given]);
        };
        give(0), code.insert(code.begin(), 1);  // (something to copy from, also without a base)
        for (int i = 0; i < codes; i++) {
            const unsigned c = unsigned(i) % 256;
            code.push_back(uint8_t(c));
            if (c == 0) {
                const size_t n = length(0);
                data.push_back(uint8_t(rng())), made.insert(made.end(), n, data.back());
            } else if (c < 19) give(c - 1);
            else if (c < 163) copy((c - 19) % 16 ? (c - 19) % 16 + 3 : 0, int(c - 19) / 16);
            else if (c < 235) give((c - 163) % 12 / 3 + 1), copy((c - 163) % 3 + 4, int(c - 163) / 12);
            else if (c < 247) give((c - 235) % 4 + 1), copy(4, int(c - 235) / 4 + 6);
            else copy(4, int(c - 247)), give(1);
        }
        Bytes body;
        number(body, made.size()), body.push_back(0), number(body, data.size()), number(body, code.size()),
            number(body, addresses.size());
        add(body, data), add(body, code), add(body, addresses);
        patch.push_back(withBase ? 1 : 0);
        if (withBase) number(patch, given), number(patch, from);
        number(patch, body.size()), add(patch, body), add(out, made);
    }
};

void patches() {
    const Bytes base = noise(200000, 9);
    PatchMaker m(base);
    m.window(true, 256), m.window(false, 256), m.window(true, 700);
    const fs::path p = g_work / "a.xd3";
    const auto apply = [&](Bytes& out) {
        std::string why;
        FILE* f = fopen(p.string().c_str(), "rb");
        out.clear();
        const bool ok = content::applyPatch(
            [&](uint64_t at, void* to, size_t n) {
                return at <= base.size() && n <= base.size() - at && (memcpy(to, base.data() + at, n), true);
            },
            base.size(), f, fs::file_size(p),
            [&](const uint8_t* d, size_t n) { return out.insert(out.end(), d, d + n), out.size() < size_t(1) << 28; },
            why);
        fclose(f);
        check(ok || !why.empty(), "a patch refused says why");
        return ok;
    };
    Bytes out;
    write(p, m.patch);
    check(apply(out) && out == m.out, "a patch with every instruction gives what it was made to");
    everyCut(p, m.patch, 0x40, 100, [&](size_t n) {
        const bool ok = apply(out);  // (cut between two windows, the file's own size and sum tell)
        check(out.size() <= m.out.size() && std::equal(out.begin(), out.end(), m.out.begin()) && (!ok || out != m.out),
              "a patch cut at " + std::to_string(n) + ": nothing wrong given");
    });
    everyDamage(p, m.patch, 0x20, g_rounds, [&] {
        g_most = 0, apply(out);
        check(g_most <= size_t(300) << 20, "a damaged patch asks for " + std::to_string(g_most >> 20) + " MB");
    });
}

// ---- the port's tables and stage.dat's packs

void tables() {
    Bytes t = {'M', 'G', 'S', 'T', 'T', 'E', 'S', 'T'}, got;
    add(t, 1, 4, false);
    add(t, 3, 4, false), add(t, Bytes(12, 7));
    add(t, crcOf(t.data(), t.size()), 4, false);
    const fs::path p = g_work / "t.idx";
    const auto state = [&] { return readTable(p, "MGSTTEST", 20, 4, got); };
    check(state() == TableState::Missing, "a table that is not there");
    write(p, t);
    check(state() == TableState::Good && got == t, "a table is read");
    everyCut(p, t, t.size(), 0, [&](size_t) { check(state() != TableState::Good, "a table cut is refused"); });
    int taken = 0, changed = 0;
    everyDamage(p, t, t.size(), g_rounds / 4, [&] { taken += state() == TableState::Good, changed += read(p) != t; });
    check(changed && taken + changed == g_rounds / 4, "a table with any byte changed is refused");
    TableReader r(t.data(), t.size());
    check(r.s(8) == "MGSTTEST" && r.w() == 1 && r.count(4) == 3 && r.b() == 7 && r.h() == 0x707 && !r.bad,
          "its values, in order");
    check(r.d() == 0x0707070707070707 && r.count(4) == 0 && r.bad && r.w() == 0 && r.s(100).empty() && !r.take(1000),
          "past its end: nothing, and it says so");
}

void stages() {
    stagepack::Contents c;
    for (uint32_t i = 0; i < 3; i++) {
        stagepack::Block b;
        b.kind = 0x7F000001 + i, b.changed = i != 1;
        for (uint32_t k = 0; k < 5; k++) b.files.push_back({k << 24 | (i * 100 + k), noise(500 * k + 32, i * 9 + k)});
        if (!b.changed) {  // (one block as it is)
            for (auto& f : b.files) b.entries.emplace_back(f.id, uint32_t(b.raw.size())), add(b.raw, f.data);
            b.size = uint32_t(b.raw.size());
        }
        c.blocks.push_back(b);
    }
    c.tail = {{0, 0}};
    Bytes pack, file(3 * stagepack::kSector);
    check(stagepack::write(c, pack), "a stage's pack is written");
    file[9] = 2;
    memcpy(&file[16], "area01a", 7), put(file, 24, 3, 4), memcpy(&file[28], "title", 5), put(file, 36, 0x01000003, 4);
    add(file, pack);
    const auto use = [&](const Bytes& b, bool right) {
        const stagepack::Reader from = [&](uint64_t at, void* to, size_t n) {
            return at <= b.size() && n <= b.size() - at && (memcpy(to, b.data() + at, n), true);
        };
        stagepack::Table t;
        g_most = 0;
        int good = 0;
        if (stagepack::readTable(from, b.size(), t))
            for (const auto& row : t.rows) {
                stagepack::Contents now;
                if (!stagepack::readPack(from, b.size(), row.sector, now)) continue;
                for (uint32_t i = 0; i < 3; i++)
                    for (uint32_t k = 0; k < 5; k++)
                        if (const auto* f = stagepack::find(now, k << 24 | (i * 100 + k))) {
                            const Bytes& want = c.blocks[i].files[k].data;
                            const bool same =
                                f->data.size() >= want.size() && std::equal(want.begin(), want.end(), f->data.begin());
                            good += same;
                            if (right) check(same, "stage.dat: file " + std::to_string(i * 100 + k));
                        }
                Bytes again;
                stagepack::write(now, again);
            }
        check(g_most <= size_t(33) << 20, "stage.dat asks for " + std::to_string(g_most >> 20) + " MB");
        return good;
    };
    check(use(file, true) == 30, "stage.dat: every file of both stages");
    everyCut(file, 0x60, 60, [&](const Bytes& b) { use(b, true); });
    for (const uint32_t size :
         {0xF0000000u, 0x02000001u}) {  // the first block, unpacked, of more than the game has room for
        Bytes b = file;
        put(b, 3 * stagepack::kSector + 8, size, 4);
        check(use(b, false) == 0, "a block of " + std::to_string(size >> 20) + " MB is refused");
    }
    everyDamage(Bytes(file.begin(), file.begin() + 0x1900), 0x40, g_rounds / 2, [&](const Bytes& b) {
        Bytes all = file;
        std::copy(b.begin(), b.end(), all.begin());
        use(all, false);
    });
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return printf("files_test <folder> <samples> [rounds]\n"), 2;
    g_work = argv[1];
    if (argc > 3) g_rounds = atoi(argv[3]);
    fs::remove_all(g_work), fs::create_directories(g_work);
    cards(), packs(), xz(argv[2]), lists(), patches(), tables(), stages();
    fs::remove_all(g_work);
    return result();
}
