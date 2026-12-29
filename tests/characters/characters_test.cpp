// The playable characters' packs (characters.cpp), checked without the game.
//   characters_test                 a small stage.dat made here
//   characters_test <disc.iso>...   the same checks with the stage.dat of those discs too
#include <zlib.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "characters.h"

using namespace rt;
using Bytes = std::vector<uint8_t>;

static int s_failed = 0, s_checks = 0;
#define CHECK(c) (++s_checks, (c) ? void() : (++s_failed, printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c), void()))

static uint32_t get(const uint8_t* p) { return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void put(uint8_t* p, uint32_t v) { p[0] = v >> 24, p[1] = v >> 16, p[2] = v >> 8, p[3] = v; }
static float getFloat(const uint8_t* p) {
    const uint32_t v = get(p);
    float f;
    memcpy(&f, &v, 4);
    return f;
}
static void putFloat(uint8_t* p, float f) {
    uint32_t v;
    memcpy(&v, &f, 4);
    put(p, v);
}

// --- reading a pack back, on its own (not the code under test) ------------------------------
struct File {
    uint32_t id;
    Bytes data;
};
struct Read {
    bool ok = false;
    size_t size = 0;  // the sectors it takes
    std::vector<uint32_t> kinds;
    std::vector<File> files;
    const File* find(uint32_t id) const {
        for (const File& f : files)
            if (f.id == id) return &f;
        return nullptr;
    }
    size_t count(uint32_t id) const {
        return size_t(std::count_if(files.begin(), files.end(), [&](const File& f) { return f.id == id; }));
    }
};
static Read unpack(const uint8_t* p, size_t size) {
    Read r;
    const auto up = [](size_t n) { return (n + 2047) / 2048 * 2048; };
    const uint32_t n = get(p);
    if (4 + size_t(n) * 8 > size) return r;
    size_t at = up(4 + size_t(n) * 8);
    const size_t head = at;
    const auto id = [&](uint32_t i) { return get(p + 4 + i * 8); };
    const auto v = [&](uint32_t i) { return get(p + 8 + i * 8); };
    for (uint32_t i = 0; i < n; i++) {
        if (id(i) == 0) {
            r.ok = i + 1 == n;
            break;
        }
        if (id(i) >> 24 != 0x7F || id(i) == 0x7F000000) return r;
        r.kinds.push_back(id(i));
        const uint32_t whole = v(i++);
        Bytes data(whole);
        size_t stored = whole;
        if (id(i) >> 24 == 0x7E) {
            stored = id(i) & 0xFFFFFF;
            if (v(i) != at - head) return r;  // where the block is, from the first
            uLongf got = whole;
            if (at + stored > size || uncompress(data.data(), &got, p + at, uLong(stored)) != Z_OK || got != whole)
                return r;
            i++;
        } else memcpy(data.data(), p + at, whole);
        at += up(stored);
        for (; id(i) >> 24 != 0x7F; i++) {
            const uint32_t to = id(i + 1) >> 24 == 0x7F ? whole : v(i + 1);
            if (v(i) > to || to > whole || v(i) % 32) return r;
            r.files.push_back({id(i), Bytes(data.begin() + v(i), data.begin() + to)});
        }
        if (id(i) != 0x7F000000 || v(i) != whole) return r;
    }
    r.size = at;
    return r;
}

static int lowest(const Bytes& m) {
    const uint8_t* p = &m[get(&m[0x5C]) + get(&m[0x50])];
    int low = 32767;
    for (uint32_t n = get(&m[0x40]) & 0xFFFF; n; n--, p += 6) low = std::min(low, int(int16_t(p[2] << 8 | p[3])));
    return low;
}
// where the soles end up from the hips: what the game draws, bone by bone (no rotation)
static float standing(const Bytes& m) {
    float y[21];
    for (int i = 0; i < 21; i++) {
        const uint8_t* b = &m[0x60 + i * 0x40];
        const int parent = int(get(b + 4));
        y[i] = (parent < 0 ? 0.f : y[parent]) + getFloat(b + 0xC);
    }
    // a vertex of bone i goes to y[i] + (its place - the bone's place); the lowest ones are the feet's (16 and 20)
    const uint8_t* toes = &m[0x60 + 16 * 0x40];
    return y[16] + float(lowest(m)) - getFloat(toes + 0x18);
}

// the drawing parts say each joint twice, from its parent and from the ground: how far the two are apart at the hips
static float loose(const Bytes& m) {
    const uint8_t* parts = &m[size_t(get(&m[0x5C])) + 0x1C];
    float most = 0;
    for (uint32_t i = 1, n = get(&m[8]); i < n; i++) {
        const uint8_t* p = parts + i * 0x48;
        if (p[0x32] || p[0x33]) continue;
        most = std::max(most, std::abs(getFloat(p + 0x1C) - (getFloat(p + 0x28) - getFloat(parts + 0x28))));
    }
    return most;
}

struct Names {
    uint32_t model, shadow;
};
static const std::map<std::string, Names> kSnake = {{"r_sna", {0xF7A622, 0x55AB65}},
                                                    {"area01a", {0xA5346D, 0x3D2B83}},
                                                    {"sna_nod", {0x69B995, 0}},
                                                    {"area26a", {0x1B5B80, 0x7B4FAC}}};

static void checkStage(const characters::Reader& read, uint64_t size, const char* what) {
    Bytes table(2048);
    CHECK(read(0, table.data(), table.size()));
    const uint32_t stages = uint32_t(table[8]) << 8 | table[9];
    std::map<std::string, uint32_t> rows;  // the name -> where its sector is in the table
    for (uint32_t i = 0; i < stages && 16 + i * 12 + 12 <= table.size(); i++) {
        const char* n = reinterpret_cast<const char*>(&table[16 + i * 12]);
        rows[std::string(n, strnlen(n, 8))] = 16 + i * 12 + 8;
    }
    const auto disc = [&](const std::string& stage) {
        const uint64_t at = uint64_t(get(&table[rows.at(stage)])) * 2048;
        Bytes b(size_t(std::min<uint64_t>(size - at, 12u << 20)));
        return read(at, b.data(), b.size()) ? unpack(b.data(), b.size()) : Read{};
    };
    std::vector<characters::Pack> packs;
    std::string error;
    CHECK(characters::build(read, size, characters::kSnake, packs, error) && packs.empty());
    std::map<std::string, Read> original;
    for (const auto& [stage, names] : kSnake) original[stage] = disc(stage);
    int changed = 0;
    for (int who = 1; who < characters::kCount; who++) {
        error.clear();
        const bool ok = characters::build(read, size, who, packs, error);
        CHECK(ok);
        if (!ok) printf("  %s, %s: %s\n", what, characters::name(who), error.c_str());
        for (const characters::Pack& p : packs) {
            CHECK(rows.count(p.stage) && rows[p.stage] == p.tableAt);
            if (p.bytes.empty()) {  // starts where another does
                CHECK(!p.sameAs.empty() && p.sameAs != p.stage);
                const bool made = std::any_of(packs.begin(), packs.end(),
                                              [&](const auto& q) { return q.stage == p.sameAs && !q.bytes.empty(); });
                CHECK(made || p.sector == get(&table[rows.at(p.sameAs)]));
                continue;
            }
            CHECK(p.bytes.size() % 2048 == 0);
            const Read now = unpack(p.bytes.data(), p.bytes.size());
            const Read& was = original[p.stage];
            CHECK(was.ok && now.ok && now.size == p.bytes.size() && now.kinds == was.kinds);
            if (!now.ok || !was.ok) continue;
            const Names n = kSnake.at(p.stage);
            // everything else is the disc's, in the same order
            size_t i = 0, others = 0;
            bool same = true;
            for (const File& f : was.files) {
                if (f.id == 0x0A862BDD || f.id == 0x0A6F2A44) continue;  // (the eyelids)
                while (i < now.files.size() && now.files[i].id == 0x13C4A7A1) i++;
                if (i == now.files.size() || now.files[i].id != f.id) {
                    same = false;
                    break;
                }
                if (f.id != (0x0A000000 | n.model) && !(n.shadow && f.id == (0x0A000000 | n.shadow))) {
                    const Bytes& d = now.files[i].data;  // (the last of a block may have gained padding)
                    same = same && d.size() >= f.data.size() && d.size() - f.data.size() < 32 &&
                           std::equal(f.data.begin(), f.data.end(), d.begin());
                    others++;
                }
                i++;
            }
            CHECK(same && i == now.files.size() && others);
            CHECK(now.count(0x13C4A7A1) == 1 && now.count(0x0A862BDD) == 0);
            const File *body = now.find(0x0A000000 | n.model), *his = was.find(0x0A000000 | n.model);
            CHECK(body && his && body->data != his->data);
            if (!body || !his) continue;
            CHECK(get(&body->data[0x10]) == n.model && get(&body->data[0xC]) == 0xC4A7A1);
            CHECK(std::abs(standing(body->data) - standing(his->data)) < 1.5f);
            CHECK(loose(body->data) < .01f);
            // the textures come before the models
            const auto place = [&](uint32_t id) {
                return std::find_if(now.files.begin(), now.files.end(), [&](const File& f) { return f.id == id; }) -
                       now.files.begin();
            };
            CHECK(place(0x13C4A7A1) < place(0x0A000000 | n.model));
            changed++;
        }
    }
    printf("%s: %u stages, %d packs made\n", what, stages, changed);
}

// --- a small stage.dat ----------------------------------------------------------------------
static Bytes model(uint32_t name, uint32_t textures, int leg, uint32_t parts = 23) {
    static const int kParent[21] = {-1, 0, 1, 2, 3, 4, 5, 2, 7, 8, 9, 2, 11, 0, 13, 14, 15, 0, 17, 18, 19};
    const uint32_t table = 0x60 + 21 * 0x40, vertices = 0x1C + parts * 0x48;
    Bytes m((table + vertices + 21 * 6 + 31) / 32 * 32);
    put(&m[4], 21), put(&m[8], parts), put(&m[0xC], textures), put(&m[0x10], name), put(&m[0x14], 3);
    put(&m[0x40], 0x10000 | 21), put(&m[0x50], vertices), put(&m[0x5C], table);
    float at[21];
    for (int i = 0; i < 21; i++) {
        const float step = i == 0 ? 0.f : i >= 13 ? -float(leg) : 100.f;
        at[i] = i ? at[kParent[i]] + step : 0.f;
        uint8_t* b = &m[0x60 + i * 0x40];
        put(b + 4, uint32_t(kParent[i])), putFloat(b + 0xC, step), putFloat(b + 0x18, at[i]);
        uint8_t* p = &m[table + 0x1C + i * 0x48];
        p[0x32] = uint8_t(kParent[i] >> 8), p[0x33] = uint8_t(kParent[i]), putFloat(p + 0x1C, step),
        putFloat(p + 0x28, at[i]);
        uint8_t* v = &m[table + vertices + i * 6];
        const int y = int(at[i]);
        v[2] = uint8_t(y >> 8), v[3] = uint8_t(y);
    }
    return m;
}

static Bytes blob(size_t n, unsigned seed) {
    Bytes b(n);
    for (auto& x : b) seed = seed * 1103515245 + 12345, x = uint8_t(seed >> 16) & 15;
    return b;
}

static Bytes pack(const std::vector<std::pair<uint32_t, std::vector<File>>>& blocks) {
    std::vector<std::pair<uint32_t, uint32_t>> e;
    Bytes body;
    for (const auto& [kind, files] : blocks) {
        Bytes data;
        std::vector<std::pair<uint32_t, uint32_t>> in;
        for (const File& f : files) {
            in.emplace_back(f.id, uint32_t(data.size()));
            data.insert(data.end(), f.data.begin(), f.data.end());
            data.resize((data.size() + 31) / 32 * 32);
        }
        uLongf n = compressBound(uLong(data.size()));
        Bytes z(n);
        compress2(z.data(), &n, data.data(), uLong(data.size()), 9);
        e.emplace_back(kind, uint32_t(data.size())), e.emplace_back(0x7E000000 | uint32_t(n), uint32_t(body.size()));
        e.insert(e.end(), in.begin(), in.end()), e.emplace_back(0x7F000000, uint32_t(data.size()));
        body.insert(body.end(), z.begin(), z.begin() + n), body.resize((body.size() + 2047) / 2048 * 2048);
    }
    e.emplace_back(0, 0);
    Bytes out((4 + e.size() * 8 + 2047) / 2048 * 2048);
    put(out.data(), uint32_t(e.size()));
    for (size_t i = 0; i < e.size(); i++) put(&out[4 + i * 8], e[i].first), put(&out[8 + i * 8], e[i].second);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

static Bytes smallStage() {
    std::vector<std::pair<std::string, Bytes>> s;
    const auto suit = [&](uint32_t seed) {
        return pack({{0x7F000002, {{0x06180720, blob(900, seed)}}},
                     {0x7F000003,
                      {{0x13413AA8, blob(5000, seed)},
                       {0x11383C45, blob(64, 1)},
                       {0x0A01DD4C, blob(333, 2)},
                       {0x0AF7A622, model(0xF7A622, 0x413AA8, 220)},
                       {0x0A55AB65, model(0x55AB65, 0x413AA8, 220, 21)},
                       {0x0A862BDD, blob(96, 3)},
                       {0x0A6F2A44, blob(96, 4)},
                       {0x0EAAAAAA, blob(77, 5)}}},
                     {0x7F000005, {{0x0C292AA0, blob(4000, 6)}}}});
    };
    s.emplace_back("r_sna", suit(7)), s.emplace_back("r_tux", suit(8));
    const auto naked = [&](uint32_t seed) {
        return pack({{0x7F000002, {{0x1369B995, blob(3000, seed)}, {0x0A69B995, model(0x69B995, 0x69B995, 221)}}}});
    };
    s.emplace_back("sna_nod", naked(9)), s.emplace_back("sna_not", naked(10));
    const auto person = [&](const char* stage, uint32_t body, uint32_t shadow, uint32_t tex, int leg) {
        std::vector<File> f = {{0x13000000 | tex, blob(2500, body)}, {0x0A000000 | body, model(body, tex, leg, 29)}};
        if (shadow) f.push_back({0x0A000000 | shadow, model(shadow, tex, leg, 21)});
        s.emplace_back(stage, pack({{0x7F000002, f}}));
    };
    person("mrl_def", 0xF13930, 0xF6172D, 0xF13930, 205), person("nja_def", 0xF3A0E7, 0xB1AB64, 0x413960, 228);
    person("area15a", 0x313AA9, 0, 0x313AA9, 210), person("area06b", 0x938C32, 0x1AD48E, 0x26F2C6, 226);
    person("area13a", 0xC139F3, 0, 0xC139F3, 240), person("area08a", 0xF13B76, 0, 0xF13B76, 250);
    s.emplace_back("area26a", pack({{0x7F000002,
                                     {{0x1369B995, blob(800, 11)},
                                      {0x13323452, blob(900, 12)},
                                      {0x0A1B5B80, model(0x1B5B80, 0x69B995, 219)},
                                      {0x0A7B4FAC, model(0x7B4FAC, 0x69B995, 219, 22)},
                                      {0x0AF39FE5, model(0xF39FE5, 0x323452, 222)}}}}));
    s.emplace_back("area01a", pack({{0x7F000002,
                                     {{0x13A5346D, blob(700, 13)},
                                      {0x1326E012, blob(750, 14)},
                                      {0x0AA5346D, model(0xA5346D, 0xA5346D, 220, 31)},
                                      {0x0A3D2B83, model(0x3D2B83, 0xA5346D, 220, 41)},
                                      {0x0A26E012, model(0x26E012, 0x26E012, 218)},
                                      {0x0A0A9E38, model(0x0A9E38, 0x26E012, 218, 40)}}},
                                    {0x7F000004, {{0x09123456, blob(5000, 15)}}}}));
    Bytes d(2048);
    d[8] = 0, d[9] = uint8_t(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        memcpy(&d[16 + i * 12], s[i].first.data(), std::min<size_t>(s[i].first.size(), 8));
        put(&d[16 + i * 12 + 8], uint32_t(d.size() / 2048));
        d.insert(d.end(), s[i].second.begin(), s[i].second.end());
    }
    return d;
}

static void checkDamaged(const Bytes& good) {
    // a stage.dat cut short or with bytes changed never crashes and never gives half a list
    unsigned seed = 1;
    int refused = 0;
    for (int round = 0; round < 400; round++) {
        Bytes d = good;
        const auto next = [&](size_t n) { return seed = seed * 1103515245 + 12345, size_t(seed >> 8) % n; };
        if (round & 1) d.resize(next(d.size()));
        else
            for (int i = 0; i < 12; i++) d[next(round % 4 ? d.size() : 4096)] = uint8_t(next(256));
        std::vector<characters::Pack> packs;
        std::string error;
        const auto read = [&](uint64_t at, void* to, size_t n) {
            if (at + n > d.size()) return false;
            memcpy(to, d.data() + at, n);
            return true;
        };
        if (!characters::build(read, d.size(), 1 + round % (characters::kCount - 1), packs, error)) {
            refused++;
            CHECK(packs.empty() && !error.empty());
        }
    }
    CHECK(refused > 100);
    printf("damaged: %d of 400 refused\n", refused);
}

static bool findStage(std::ifstream& f, uint64_t& at, uint64_t& size) {
    uint8_t h[0x440];
    if (!f.read(reinterpret_cast<char*>(h), sizeof h)) return false;
    const uint32_t fst = get(h + 0x424), n = get(h + 0x428);
    Bytes t(n);
    f.seekg(fst);
    if (!f.read(reinterpret_cast<char*>(t.data()), n)) return false;
    const uint32_t files = get(&t[8]);
    for (uint32_t i = 1; i < files; i++)
        if (!t[i * 12] &&
            !strcmp(reinterpret_cast<const char*>(&t[files * 12 + (get(&t[i * 12]) & 0xFFFFFF)]), "stage.dat")) {
            at = get(&t[i * 12 + 4]), size = get(&t[i * 12 + 8]);
            return true;
        }
    return false;
}

int main(int argc, char** argv) {
    const Bytes small = smallStage();
    checkStage(
        [&](uint64_t at, void* to, size_t n) {
            if (at + n > small.size()) return false;
            memcpy(to, small.data() + at, n);
            return true;
        },
        small.size(), "made here");
    checkDamaged(small);
    for (int i = 1; i < argc; i++) {
        std::ifstream f(argv[i], std::ios::binary);
        uint64_t at = 0, size = 0;
        const bool found = f && findStage(f, at, size);
        CHECK(found);
        if (!found) continue;
        checkStage(
            [&](uint64_t off, void* to, size_t n) {
                if (off + n > size) return false;
                f.clear(), f.seekg(std::streamoff(at + off));
                return bool(f.read(static_cast<char*>(to), std::streamsize(n)));
            },
            size, argv[i]);
    }
    printf("%d checks, %d failed\n", s_checks, s_failed);
    return s_failed ? 1 : 0;
}
