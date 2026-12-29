// VR Missions: the title's pack with the VR screens, and the missions' stages: the heliport's pack from the player's own
// stage.dat with some of its files changed for the converter's, and a few more. stage.dat's table has two rooms for them
// (vr_a, vr_b: file_mods.cpp); what is in a room is the mission last asked for there, made on a thread of its own as soon
// as it is known and waited for when the game reads it. The missions' other players have a room each: Snake's own pack
// (r_sna) with the body, what goes with it and the motions of someone else of the player's disc.
#include "vr_stage.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <mutex>

#include "../characters.h"
#include "../game_id.h"
#include "vr.h"
#include "vr_core.h"

#if defined(MGSTT_REGION_KOREAN)
#define VR_EDITION "GGSJA4-KO"  // (the patch on the Japanese disc: its scripts are its own)
#else
#define VR_EDITION MGSTT_GAME_ID
#endif

namespace rt::vr {
namespace {

using Bytes = std::shared_ptr<const std::vector<u8>>;
using Pack = std::shared_ptr<const stagepack::Contents>;
Pack s_title, s_heliport, s_snake, s_meryl;  // as on the disc
bool s_translated = false;  // the disc's stage.dat is a translation's
struct Room {
    std::shared_future<Bytes> pack;
    int stage = -1;
};
std::mutex s_mutex;
Room s_room[kRooms];

// Who the other players are: the pack with his body, the body and its shadow, what goes with him (with his textures),
// and the pack with his motions. Those do not go in Snake's pack: the game has little more room for it than his own takes
struct Outfit {
    const char* home;
    u32 body, shadow, props[2];
    const char* acts;
    u32 archives[6];
    Pack homePack, movesPack;
    Moves moves;
};
Outfit s_outfit[kOutfits] = {
    {"nja_def", 0xF3A0E7, 0xB1AB64, {0xDEB3A9}, "area12b", {0x1645A8}, {}, {}, {}},
    {"area06b", 0x938C32, 0x1AD48E, {0x938C48}, "area06b", {0x913A57, 0x313635}, {}, {}, {}},
    {"area13a", 0xC139F3, 0, {}, "area13a", {0x01C2AC, 0x87CFB9, 0x01CED9, 0xC55670, 0x695679}, {}, {}, {}},
};

std::filesystem::path pathOf(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

// A file named for this edition goes before the common one ("06180720.bin": 06180720.GGSEA4.bin), if the stage.dat is this
// edition's own. A translation's comes from the European disc: its scripts, Snake's among them, name the variables as that
// one's do, and on the American disc the game's reader moves every name back (hle_hud_text.cpp, hle_GclReadWord). The
// missions' scripts are then to name them the same way, which is the common file's
bool readFile(const std::string& path, bool translated, std::vector<u8>& out) {
    const size_t dot = path.rfind('.');
    for (const std::string& p : {path.substr(0, dot) + "." VR_EDITION + path.substr(dot), path}) {
        if (translated && p != path) continue;
        std::ifstream in(pathOf(p), std::ios::binary);
        if (!in) continue;
        out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        contentChanged(p, out);
        return !out.empty();
    }
    return false;
}

// The pack with files changed for others or added after the last of their kind (in the first block that has the kind)
Bytes make(const stagepack::Contents& from, const std::vector<PackFile>& files, const std::string& folder,
           bool translated, const std::string& what, const Pack& meryl) {
    const u64 began = tbNow();
    stagepack::Contents c = from;
    int changed = 0;
    for (const PackFile& f : files) {
        std::vector<u8> data;
        if (!readFile(folder + "/" + f.path, translated, data)) {
            logf("vr", "%s: no file %s", what.c_str(), f.path.c_str());
            continue;
        }
        data.resize((data.size() + 31) & ~size_t(31));
        if (!f.add) {
            stagepack::Block* in = nullptr;
            stagepack::File* at = stagepack::find(c, f.id, &in);
            if (!at) {
                logf("vr", "%s: %08X is not in this stage.dat", what.c_str(), f.id);
                continue;
            }
            at->data = std::move(data);
            in->changed = true;
            changed++;
            continue;
        }
        for (stagepack::Block& b : c.blocks) {
            const auto alike = [&](u32 id) { return id >> 24 == f.id >> 24; };
            if (std::none_of(b.entries.begin(), b.entries.end(), [&](const auto& e) { return alike(e.first); }))
                continue;
            if (!stagepack::open(b)) break;
            size_t last = 0;
            for (size_t i = 0; i < b.files.size(); i++)
                if (alike(b.files[i].id)) last = i + 1;
            b.files.insert(b.files.begin() + std::ptrdiff_t(last), {f.id, std::move(data)});
            b.changed = true;
            changed++;
            break;
        }
    }
    if (meryl) {
        stagepack::Contents hers = *meryl;
        if (!characters::join(c, kGenome, hers, kMeryl)) logf("vr", "%s: no Meryl in this stage.dat", what.c_str());
    }
    auto out = std::make_shared<std::vector<u8>>();
    if (!stagepack::write(c, *out, 1)) {
        logf("vr", "%s: cannot be packed", what.c_str());
        return nullptr;
    }
    logf("vr", "%s: %d files of %zu, %.1f MB, made in %.0f ms", what.c_str(), changed, files.size(),
         double(out->size()) / 1e6, double(tbNow() - began) * 1000. / double(kTbClock));
    return out;
}

// --- the players' packs ---------------------------------------------------------------------
constexpr u32 kModel = 0x0A, kMotions = 0x0C, kTextures = 0x13, kOutfitBody = 0xF7A622;

Bytes makeOutfit(int k, const Pack& snake) {
    const u64 began = tbNow();
    Outfit& o = s_outfit[k];
    auto out = std::make_shared<std::vector<u8>>();
    auto moves = std::make_shared<std::vector<std::vector<u8>>>();
    stagepack::Contents c = *snake;
    const char* missing = "his pack";
    if (o.homePack && o.movesPack) {
        stagepack::Contents home = *o.homePack, other;
        if (o.movesPack != o.homePack) other = *o.movesPack;
        for (u32 id : o.archives) {
            const stagepack::File* f =
                id ? stagepack::find(o.movesPack == o.homePack ? home : other, kMotions << 24 | id) : nullptr;
            if (f) moves->push_back(f->data);
        }
        missing = moves->empty()                                       ? "his motions"
                  : characters::dress(c, home, o.body, o.shadow, true) ? nullptr
                                                                       : "his body";
        for (u32 id : o.props) {
            stagepack::Block* in = nullptr;
            const stagepack::File* f = id && !missing ? stagepack::find(home, kModel << 24 | id) : nullptr;
            if (!f || !stagepack::find(c, kModel << 24 | kOutfitBody, &in)) continue;
            std::vector<u8> data = f->data;
            // (its textures are the body's, which go by the name of Snake's here, or its own: those come with it)
            const stagepack::File *body = stagepack::find(home, kModel << 24 | o.body), *own = nullptr;
            if (const u32 by = stagepack::get(&data[0xC]); by != stagepack::get(&body->data[0xC]))
                own = stagepack::find(home, kTextures << 24 | by);
            if (own) {
                const auto first = std::find_if(in->files.begin(), in->files.end(),
                                                [](const stagepack::File& e) { return e.id >> 24 == kModel; });
                in->files.insert(first, {own->id, own->data});
            } else stagepack::put(&data[0xC], characters::kSnakeTextures);
            size_t last = 0;
            for (size_t i = 0; i < in->files.size(); i++)
                if (in->files[i].id >> 24 == kModel) last = i + 1;
            in->files.insert(in->files.begin() + std::ptrdiff_t(last), {kModel << 24 | id, std::move(data)});
        }
    }
    if (missing) {  // (not this disc's: Snake himself)
        logf("vr", "%s: not in this stage.dat (%s): Snake stays", kOutfitNames[k], missing);
        moves->clear();
        c = *snake;
    }
    if (!stagepack::write(c, *out, 1)) return nullptr;
    logf("vr", "%s: %.1f MB, made in %.0f ms", kOutfitNames[k], double(out->size()) / 1e6,
         double(tbNow() - began) * 1000. / double(kTbClock));
    std::lock_guard lk(s_mutex);
    o.moves = std::move(moves);
    return out;
}

void ask(int which, int stage) {  // (s_mutex held)
    Room& r = s_room[which];
    if (r.stage == stage && r.pack.valid()) return;
    r.stage = stage;
    const auto from = which ? s_heliport : s_title;
    const Data* d = data();
    if (!from || !d) return;
    const auto it = d->files.find(stage);
    std::vector<PackFile> files = it == d->files.end() ? std::vector<PackFile>() : it->second;
    const Mission* q = stage ? d->find(stage, 0) : nullptr;
    const bool withHer =
        q && std::any_of(q->prog.men.begin(), q->prog.men.end(), [](const auto& m) { return m.kind == kFriend; });
    r.pack = std::async(std::launch::async, [from, files, folder = d->folder, translated = s_translated, stage,
                                             meryl = withHer ? s_meryl : nullptr] {
                 return make(*from, files, folder, translated,
                             stage ? "stage " + std::to_string(stage) : std::string("the title"), meryl);
             }).share();
}

}  // namespace

bool stagesFrom(const stagepack::Reader& read, u64 size, bool translated, stagepack::Table& table, std::string& error) {
    if (!stagepack::readTable(read, size, table)) return error = "stage.dat is not the game's", false;
    const auto one = [&](const char* name) -> std::shared_ptr<const stagepack::Contents> {
        const stagepack::Table::Row* row = table.find(name);
        auto c = std::make_shared<stagepack::Contents>();
        return row && stagepack::readPack(read, size, row->sector, *c) ? c : nullptr;
    };
    auto title = one("n_title"), heliport = one("area02a"), snake = one("r_sna");
    std::lock_guard lk(s_mutex);
    // The story's second disc has the title and everybody they take, not the heliport: the first one's, read as the game
    // began (whoever leaves the story there comes back to the title, and to the missions, without changing discs)
    if (!heliport) heliport = s_heliport;
    if (!title || !heliport || !snake) return error = "no title or heliport in stage.dat", false;
    s_title = title, s_heliport = heliport, s_snake = snake, s_meryl = one("mrl_def");
    if (s_translated = translated; translated)
        logf("vr", "stage.dat is a translation's: the missions' scripts with the European names");
    for (Outfit& o : s_outfit) {
        o.homePack = one(o.home);
        o.movesPack = strcmp(o.home, o.acts) ? one(o.acts) : o.homePack;
    }
    for (Room& r : s_room) r = {};
    ask(0, 0);
    return true;
}

void stageHolds(int which, int stage) {
    std::lock_guard lk(s_mutex);
    ask(which, stage);
}

void outfitWanted(int who) {
    std::lock_guard lk(s_mutex);
    if (who < 1 || who > kOutfits || !s_snake) return;
    Room& r = s_room[2 + who];
    if (!r.pack.valid())
        r.pack =
            std::async(std::launch::async, [k = who - 1, snake = s_snake] { return makeOutfit(k, snake); }).share();
}
Moves outfitMoves(int who) {
    std::lock_guard lk(s_mutex);
    return who < 1 || who > kOutfits ? nullptr : s_outfit[who - 1].moves;
}

bool readPack(int which, u64 at, u8* to, u32 n) {
    std::shared_future<Bytes> f;
    {
        std::lock_guard lk(s_mutex);
        f = s_room[which].pack;
    }
    const Bytes pack = f.valid() ? f.get() : nullptr;
    const size_t got = pack && at < pack->size() ? std::min<size_t>(n, pack->size() - size_t(at)) : 0;
    if (got) memcpy(to, pack->data() + at, got);
    memset(to + got, 0, n - got);
    return pack != nullptr;
}

}  // namespace rt::vr
