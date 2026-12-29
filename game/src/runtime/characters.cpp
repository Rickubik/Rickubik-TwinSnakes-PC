// Playable characters (see characters.h).
#include "characters.h"

#include <algorithm>
#include <cstring>

#include "stage_pack.h"

namespace rt::characters {
namespace {

using namespace stagepack;

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using s16 = int16_t;

constexpr u32 kModel = 0x0A, kTextures = 0x13;
constexpr u32 kBones = 21, kBoneTable = 0x60, kBoneSize = 0x40, kPartSize = 0x48, kPartPicture = 0x34;
// A person: where their model is, the simpler one that casts the shadow (0: the model itself does)
struct Person {
    const char* name;
    const char* stage;
    u32 model, shadow;
};
constexpr Person kPeople[kCount] = {
    {"SNAKE", nullptr, 0, 0},
    {"SNAKE (TUXEDO)", "r_tux", 0xF7A622, 0x55AB65},
    {"MERYL", "mrl_def", 0xF13930, 0},
    {"GRAY FOX", "nja_def", 0xF3A0E7, 0xB1AB64},
    {"SNIPER WOLF", "area15a", 0x313AA9, 0},
    {"REVOLVER OCELOT", "area06b", 0x938C32, 0x1AD48E},
    {"LIQUID SNAKE", "area26a", 0xF39FE5, 0},
    {"PSYCHO MANTIS", "area13a", 0xC139F3, 0},
    {"VULCAN RAVEN", "area08a", 0xF13B76, 0},
    {"GENOME SOLDIER", "area01a", 0x26E012, 0x0A9E38},
};

// Snake's outfits: the pack, his model in it and its shadow (0: none there)
struct Outfit {
    const char* stage;
    u32 model, shadow;
};
constexpr Outfit kOutfits[] = {
    {"r_sna", 0xF7A622, 0x55AB65},    // the sneaking suit
    {"area01a", 0xA5346D, 0x3D2B83},  // the dock: the diving gear
    {"sna_nod", 0x69B995, 0},         // after the torture
    {"area26a", 0x1B5B80, 0x7B4FAC},  // the end
};
// packs with the same models as another: the tuxedo's
constexpr const char* kTwins[][2] = {{"r_tux", "r_sna"}, {"sna_not", "sna_nod"}};
// Snake's eyelids: the tuxedo's pack does without them too
constexpr u32 kEyelids[] = {0x862BDD, 0x6F2A44};

float getFloat(const u8* p) {
    const u32 v = get(p);
    float f;
    memcpy(&f, &v, 4);
    return f;
}
void addFloat(u8* p, float by) {
    const float f = getFloat(p) + by;
    u32 v;
    memcpy(&v, &f, 4);
    put(p, v);
}
// --- models --------------------------------------------------------------------------------
// +4 bones, +8 parts, +C its textures' name, +10 its own name, +40 (low half) vertices, +50 where they are from the
// parts' table, +5C the parts' table; at 60 the bones, 40h bytes each (+4 parent, +8 place from the parent, +14 place);
// in the parts' table, after 1Ch bytes, the parts, 48h each (+18 place from the parent, +24 place, +32 parent, +34 the
// name of its picture among the textures). The
// vertices are three s16 each, where they are with the body standing.

bool usable(const std::vector<u8>& m) {
    if (m.size() < kBoneTable + kBones * kBoneSize || get(&m[4]) != kBones) return false;
    const u32 parts = get(&m[8]), table = get(&m[0x5C]), count = get(&m[0x40]) & 0xFFFF, at = get(&m[0x50]);
    return parts >= kBones && uint64_t(table) + 0x1C + uint64_t(parts) * kPartSize <= m.size() && count &&
           uint64_t(table) + at + uint64_t(count) * 6 <= m.size();
}

bool sameSkeleton(const std::vector<u8>& a, const std::vector<u8>& b) {
    for (u32 i = 0; i < kBones; i++)
        if (memcmp(&a[kBoneTable + i * kBoneSize + 4], &b[kBoneTable + i * kBoneSize + 4], 4)) return false;
    return true;
}

// the soles
float lowest(const std::vector<u8>& m) {
    const u8* p = &m[size_t(get(&m[0x5C])) + get(&m[0x50])];
    s16 low = 32767;
    for (u32 n = get(&m[0x40]) & 0xFFFF; n; n--, p += 6) low = std::min(low, s16(u16(p[2]) << 8 | p[3]));
    return low;
}

// The animations put the hips where Snake's legs need them: a person with longer or shorter legs stands in the ground or
// over it. The whole body moves up by that much from the hips.
void raise(std::vector<u8>& m, float by) {
    for (u32 i = 0; i < kBones; i++) {
        u8* b = &m[kBoneTable + i * kBoneSize];
        if (!i) addFloat(b + 0x18, -by);
        else if (!get(b + 4)) addFloat(b + 0xC, by);
    }
    u8* p = &m[size_t(get(&m[0x5C])) + 0x1C];
    for (u32 i = 0, n = get(&m[8]); i < n; i++, p += kPartSize) {
        const u32 parent = u32(p[0x32]) << 8 | p[0x33];
        if (parent == 0xFFFF) addFloat(p + 0x28, -by);
        else if (!parent) addFloat(p + 0x1C, by);
    }
}

std::vector<u8> inPlaceOf(const std::vector<u8>& person, const std::vector<u8>& snake, u32 name, u32 textures) {
    std::vector<u8> m = person;
    raise(m, lowest(snake) - lowest(person));
    put(&m[0xC], textures);
    put(&m[0x10], name);
    return m;
}

// His model in one of his packs, its shadow and their textures changed for the person's
bool putIn(Contents& c, const Outfit& o, const std::vector<u8>& body, const std::vector<u8>& shadow,
           const std::vector<u8>& textures, bool inPlace = false) {
    Block* in = nullptr;
    File* his = find(c, kModel << 24 | o.model, &in);
    if (!his || !usable(his->data) || !sameSkeleton(his->data, body)) return false;
    const u32 by = inPlace ? get(&his->data[0xC]) : kOwnTextures;
    his->data = inPlaceOf(body, his->data, o.model, by);
    Block* shadowIn = nullptr;
    if (File* dark = o.shadow ? find(c, kModel << 24 | o.shadow, &shadowIn) : nullptr; dark && usable(dark->data)) {
        dark->data = inPlaceOf(shadow, dark->data, o.shadow, by);
        shadowIn->changed = true;
    }
    for (u32 id : kEyelids) std::erase_if(in->files, [&](const File& f) { return f.id == (kModel << 24 | id); });
    // the textures before the first model: a model looks for its own as it loads
    const auto first =
        std::find_if(in->files.begin(), in->files.end(), [](const File& f) { return f.id >> 24 == kModel; });
    in->changed = true;
    if (inPlace) {
        // what is left with Snake's textures (his bandana's tails, not drawn: cpu.cpp strandTick) takes one of the new ones
        const u32 any = get(&body[size_t(get(&body[0x5C])) + 0x1C + kPartPicture]);
        for (File& f : in->files) {
            if (f.id >> 24 != kModel || f.id == (kModel << 24 | o.model) || f.id == (kModel << 24 | o.shadow)) continue;
            if (f.data.size() < kBoneTable || get(&f.data[0xC]) != by) continue;
            const u32 parts = get(&f.data[8]), table = get(&f.data[0x5C]);
            for (u32 i = 0; i < parts && uint64_t(table) + 0x1C + uint64_t(i + 1) * kPartSize <= f.data.size(); i++)
                put(&f.data[size_t(table) + 0x1C + size_t(i) * kPartSize + kPartPicture], any);
        }
        File* old = find(c, kTextures << 24 | by, &in);
        if (!old) return false;
        old->data = textures;
        in->changed = true;
    } else in->files.insert(first, {kTextures << 24 | kOwnTextures, textures});
    return true;
}

}  // namespace

bool dress(Contents& snake, Contents& theirs, u32 body, u32 shadow, bool texturesToo) {
    const File *one = find(theirs, kModel << 24 | body), *dark = find(theirs, kModel << 24 | (shadow ? shadow : body));
    if (!one || !dark || !usable(one->data) || !usable(dark->data)) return false;
    const File* textures = find(theirs, kTextures << 24 | get(&one->data[0xC]));
    return textures && putIn(snake, kOutfits[0], one->data, dark->data, textures->data, texturesToo);
}

bool join(Contents& stage, u32 beside, Contents& theirs, u32 body) {
    Block* in = nullptr;
    const File *one = find(theirs, kModel << 24 | body), *his = find(stage, kModel << 24 | beside, &in);
    if (!one || !his || !usable(one->data) || !usable(his->data) || !sameSkeleton(his->data, one->data)) return false;
    const u32 by = get(&one->data[0xC]);
    const File* textures = find(theirs, kTextures << 24 | by);
    if (!textures) return false;
    std::vector<u8> model = inPlaceOf(one->data, his->data, body, by);
    const auto of = [](const File& f) { return f.id >> 24 == kModel; };
    in->files.insert(std::find_if(in->files.rbegin(), in->files.rend(), of).base(),
                     {kModel << 24 | body, std::move(model)});
    in->files.insert(std::find_if(in->files.begin(), in->files.end(), of), {kTextures << 24 | by, textures->data});
    in->changed = true;
    return true;
}

const char* name(int who) { return kPeople[who >= 0 && who < kCount ? who : 0].name; }

bool build(const Reader& read, uint64_t size, int who, std::vector<Pack>& out, std::string& error) {
    out.clear();
    if (who <= kSnake || who >= kCount) return true;
    const auto fail = [&](const std::string& why) {
        out.clear();
        error = why;
        return false;
    };
    Table table;
    if (!readTable(read, size, table)) return fail("stage.dat is not the game's");
    const Person& person = kPeople[who];
    if (who == kTuxedo) {  // the game's own outfit: only the packs change places
        for (const auto& [tuxedo, suit] : kTwins) {
            const Table::Row *to = table.find(tuxedo), *from = table.find(suit);
            if (!to || !from) return fail(std::string("no ") + tuxedo + " in stage.dat");
            out.push_back({suit, from->at, {}, tuxedo, to->sector});
        }
        return true;
    }
    const Table::Row* home = table.find(person.stage);
    Contents theirs;
    if (!home || !readPack(read, size, home->sector, theirs))
        return fail(std::string("cannot read ") + person.stage + " in stage.dat");
    const auto model = [&](u32 id) {
        const File* f = find(theirs, kModel << 24 | id);
        return f && usable(f->data) ? f->data : std::vector<u8>();
    };
    const std::vector<u8> body = model(person.model), shadow = model(person.shadow ? person.shadow : person.model);
    const File* textures = body.empty() ? nullptr : find(theirs, kTextures << 24 | get(&body[0xC]));
    if (body.empty() || shadow.empty() || !textures || get(&shadow[0xC]) != get(&body[0xC]))
        return fail(std::string(person.name) + " is not in " + person.stage);

    for (const Outfit& o : kOutfits) {
        const Table::Row* row = table.find(o.stage);
        if (!row) continue;  // (a disc without that part of the game)
        Contents c;
        if (!readPack(read, size, row->sector, c)) return fail(std::string("cannot read ") + o.stage + " in stage.dat");
        if (!putIn(c, o, body, shadow, textures->data)) return fail(std::string("no Snake in ") + o.stage);
        Pack p{o.stage, row->at, {}, {}, 0};
        if (!write(c, p.bytes)) return fail(std::string("cannot pack ") + o.stage);
        out.push_back(std::move(p));
    }
    if (out.empty()) return fail("no Snake in stage.dat");
    for (const auto& [twin, of] : kTwins)
        if (const Table::Row* row = table.find(twin))
            if (std::any_of(out.begin(), out.end(), [&](const Pack& p) { return p.stage == of && !p.bytes.empty(); }))
                out.push_back({twin, row->at, {}, of, 0});
    return true;
}

}  // namespace rt::characters
