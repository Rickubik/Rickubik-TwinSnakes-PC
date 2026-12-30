// A disc with the mods over it: which files are replaced, and the table of files the game is given.
#include "../../config/addresses.h"
#include "file_mods_internal.h"

namespace rt::filemods {
namespace {
bool anyOn() {
    if (voicepack::installed() || sceneRemakeInstalled() || vr::loaded()) return true;
    for (const auto& m : s_mods)
        if (m.on && m.count()) return true;
    return false;
}

// (playable characters) The packs characters.cpp made from this disc's stage.dat (or from the one a mod has in its
// place) go past the end of the disc like a mod's files, and the table at stage.dat's start, which the game reads at
// boot, says they start there: it adds the sector it finds in it to stage.dat's own. The game refuses a read past the
// length its file table gives, and reads up to 2 GiB from a file's start: stage.dat's length grows to the last pack, and
// the packs have a room of their own near it (at, kMadeRoom bytes).
constexpr u64 kMadeRoom = 64ull << 20;
// stage.dat as the mods left it: a mod's, or the disc's own
stagepack::Reader stageReader(const Overlay& o, disc::Image& img, const u8* entry) {
    const u64 start = be32(entry + 4), size = be32(entry + 8);
    const auto by = o.byPath.find("stage.dat");
    if (by == o.byPath.end())
        return [&img, start, size](u64 at, void* to, size_t n) {
            return at <= size && n <= size - at && img.read(start + at, to, u32(n));
        };
    return [mod = o.files[by->second], size](u64 at, void* to, size_t n) {
        return at <= size && n <= size - at && readReplaced(mod, at, static_cast<u8*>(to), u32(n));
    };
}

}  // namespace
std::atomic<bool> s_characterOn{false};
namespace {
void putCharacter(Overlay& o, disc::Image& img, u8* entry, u64 at, int who) {
    u64 voff = at;
    const u64 roomEnd = at + kMadeRoom;
    const u64 start = be32(entry + 4), size = be32(entry + 8);
    const stagepack::Reader read = stageReader(o, img, entry);
    const u64 began = tbNow();
    std::vector<characters::Pack> packs;
    std::string error;
    if (!characters::build(read, size, who, packs, error)) {
        logf("mods", "character %s: %s: Snake stays", characters::name(who), error.c_str());
        return;
    }
    std::map<std::string, u32> sectors;
    u64 bytes = 0;
    for (auto& p : packs) {
        u32 sector = p.sector;
        if (!p.bytes.empty()) {
            voff += (2048 - (voff - start) % 2048) % 2048;  // whole sectors from stage.dat's start
            const u64 n = p.bytes.size();
            if (voff + n > roomEnd || voff + n - start > 0x7FFFFFFFull) {
                logf("mods", "character %s: no room past the disc: Snake stays in %s", characters::name(who),
                     p.stage.c_str());
                continue;
            }
            sector = u32((voff - start) / 2048);
            o.files.push_back({voff,
                               n,
                               {},
                               "stage.dat:" + p.stage,
                               -1,
                               0,
                               0,
                               std::make_shared<const std::vector<u8>>(std::move(p.bytes))});
            put32(entry + 8, u32(std::max<u64>(be32(entry + 8), voff + n - start)));
            voff += (n + kAlign - 1) / kAlign * kAlign;
            bytes += n;
        } else if (!p.sameAs.empty() && !sector) {
            const auto it = sectors.find(p.sameAs);
            if (it == sectors.end()) continue;
            sector = it->second;
        }
        sectors[p.stage] = sector;
        Patch change;
        change.off = start + p.tableAt;
        put32(change.bytes, sector);
        o.patches.push_back(change);
    }
    if (bytes) s_characterOn.store(true);
    logf("mods", "character %s: %zu packs, %.1f MB, made in %.0f ms", characters::name(who), packs.size(),
         double(bytes) / 1e6, double(tbNow() - began) * 1000. / double(kTbClock));
}

// (VR Missions, vr/vr.h) The title's pack with the VR screens and the rooms for the missions' stages and their players go
// past the end of the disc, as a character's packs do; stage.dat's table says so: the title's new place, and a row more
// for each of the others after its last.
constexpr u64 kVrBankRoom = 4ull << 20;
constexpr u64 kVrRooms = vr::kTitleRoom + 2 * vr::kStageRoom + vr::kOutfits * vr::kOutfitRoom + kAlign + kVrBankRoom;
bool putVr(Overlay& o, disc::Image& img, u8* entry, u64 at) {
    const u64 start = be32(entry + 4), size = be32(entry + 8);
    const stagepack::Reader read = stageReader(o, img, entry);
    stagepack::Table table;
    std::string error;
    u8 count[4];
    const auto by = o.byPath.find("stage.dat");
    const int m = by == o.byPath.end() ? -1 : o.files[by->second].mod;
    const bool translated = m >= 0 && s_mods[size_t(m)].name.rfind("lang-", 0) == 0;  // (as hle_GclReadWord asks)
    // (stage.dat may start inside a disc sector, as on the second European disc: its own sectors count from its start)
    if (!vr::stagesFrom(read, size, translated, table, error) || !read(8, count, sizeof count)) {
        logf("vr", "VR Missions: %s: left out", error.empty() ? "stage.dat is not the game's" : error.c_str());
        return false;
    }
    u32 first = ~0u;  // the table has the sectors before the first stage's
    for (const auto& r : table.rows) first = std::min(first, r.sector);
    const u32 rows = u32(table.rows.size());
    at += (2048 - (at - start) % 2048) % 2048;
    if (16 + 12 * (u64(rows) + vr::kRooms - 1) > u64(first) * 2048 || at + kVrRooms - start > 0x7FFFFFFFull) {
        logf("vr", "VR Missions: no room for their stages: left out");
        return false;
    }
    const auto patch = [&](u64 off, u32 v) {
        Patch p;
        p.off = start + off;
        put32(p.bytes, v);
        o.patches.push_back(p);
    };
    const auto text = [](const char* s) {
        u8 b[4] = {};
        memcpy(b, s, strnlen(s, 4));
        return be32(b);
    };
    const auto* snake = table.find("r_sna");
    for (int k = 0; k < vr::kRooms; k++) {
        const char* name = vr::roomName(k);
        const u64 room = vr::roomSize(k);
        const auto* row0 = k > 2 && snake ? snake : table.find("area02a");  // (the second disc has no such stage)
        const u32 like = row0 ? row0->flags : 0;
        Replaced r;
        r.voff = at, r.size = room, r.path = std::string("stage.dat:") + name, r.mod = -1, r.vr = k + 1;
        o.files.push_back(r);
        const u32 sector = u32((at - start) / 2048);
        if (!k) patch(table.find("n_title")->at, table.find("n_title")->flags | sector);
        else {
            const u64 row = 16 + 12 * (u64(rows) + u64(k) - 1);
            patch(row, text(name));
            patch(row + 4, strlen(name) > 4 ? text(name + 4) : 0);
            patch(row + 8, like | sector);
        }
        at += room;
    }
    patch(8, (rows + vr::kRooms - 1) << 16 | u32(count[2]) << 8 | count[3]);
    put32(entry + 8, u32(std::max<u64>(be32(entry + 8), at - start)));
    return true;
}

}  // namespace
std::vector<Lent> s_lent;
namespace {
void mountVrBank(Overlay& o, disc::Image& img, const std::map<std::string, u32>& entries, u64 at) {
    static std::shared_ptr<const std::vector<u8>> kept[2];
    for (int k = 0; k < 2; k++) {
        const std::string end = k ? ".spt" : ".spd", path = "audio/banks/bank002" + end;
        const auto own = entries.find(path), other = entries.find("audio/banks/bank017" + end);
        if (own != entries.end()) {
            const u8* e = &o.fst[own->second * 12];
            auto d = std::make_shared<std::vector<u8>>(be32(e + 8));
            const auto by = o.byPath.find(path);
            if (by == o.byPath.end() ? img.read(be32(e + 4), d->data(), u32(d->size()))
                                     : readReplaced(o.files[by->second], 0, d->data(), u32(d->size())))
                kept[k] = std::move(d);
        } else if (kept[k] && other != entries.end() && kept[k]->size() <= kVrBankRoom / 4 * (k ? 1 : 3)) {
            const u8* e = &o.fst[other->second * 12];
            o.files.push_back({at, kept[k]->size(), {}, path, -1, 0, 0, kept[k]});
            s_lent.push_back(
                {other->second, be32(e) & 0xFFFFFF, be32(e + 4), be32(e + 8), u32(at), u32(kept[k]->size())});
            at += kVrBankRoom / 4 * 3;
        }
    }
}
// their music, past everything else
void mountSongs(Overlay& o) {
    u64 at = kVirtualBase;
    for (const Replaced& r : o.files) at = std::max(at, (r.voff + r.size + kAlign - 1) / kAlign * kAlign);
    std::vector<vr::Song> songs;
    for (const auto& [left, right] : vr::songFiles()) {
        vr::Song song;
        for (int k = 0; k < 2; k++) {
            Replaced r;
            r.file = pathOf(k ? right : left);
            std::error_code ec;
            r.size = fs::file_size(r.file, ec);
            if (ec || at + r.size > 0xFFFFFFFFull) break;
            r.voff = at, r.mod = -1, r.song = true;
            song.at[k] = u32(at), song.size[k] = u32(r.size);
            at += (r.size + kAlign - 1) / kAlign * kAlign;
            o.files.push_back(r);
        }
        songs.push_back(song);
    }
    vr::songsAre(std::move(songs));
}

// The cutscenes with the PlayStation game's direction (scene_remake.h): demo.dat, the disc's or a mod's, stands again
// past the disc with them right after its end, as one longer file. entry: its line of the table
void mountScenes(Overlay& o, disc::Image& img, int number, u8* entry) {
    Replaced demo;
    const auto by = o.byPath.find("demo.dat");
    if (by != o.byPath.end()) demo = o.files[by->second];
    else demo.disc = true, demo.origOff = be32(entry + 4), demo.origSize = demo.size = be32(entry + 8);
    if (demo.made || demo.size % 2048) return;
    const auto get = [&](u64 at, u8* to, u32 n) { return readMounted(img, demo, at, to, n); };
    const std::string made = sceneRemakeMount(number, u32(demo.size / 2048), get);
    std::error_code ec;
    const u64 more = made.empty() ? 0 : fs::file_size(pathOf(made), ec);
    if (!more || ec) return;
    u64 at = kVirtualBase;
    for (const Replaced& r : o.files) at = std::max(at, (r.voff + r.size + kAlign - 1) / kAlign * kAlign);
    if (at + demo.size + more > 0xFFFFFFFFull) {
        logf("mods", "disc %d: no room past the disc for the cutscenes with the PlayStation game's direction",
             number + 1);
        sceneRemakeMount(number, 0, get);
        return;
    }
    demo.voff = at, demo.path.clear();  // (the table's line of it reaches over both)
    Replaced scenes;
    scenes.voff = at + demo.size, scenes.size = more, scenes.file = pathOf(made), scenes.scenes = true;
    put32(entry + 4, u32(at));
    put32(entry + 8, u32(demo.size + more));
    if (by != o.byPath.end()) by->second = o.files.size();
    o.files.push_back(demo);
    o.files.push_back(scenes);
}

// The PSX voices over the disc as the mods left it (voice_pack.h). vox.dat stays in the disc's own place, a mod's too:
// every codec.dat and vox.dat the voices are made for have the disc's lengths, and the calls' places have to be
// within 2 GiB of it.
void mountVoices(Overlay& o, disc::Image& img, int number, const std::map<std::string, u32>& entries, u64 tail) {
    using voicepack::Status;
    for (const auto& m : s_mods)
        if (m.on && lower(m.name).rfind("voice-", 0) == 0) {
            voicepack::setStatus(Status::Dub);
            logf("mods", "disc %d: %s is on: the PSX voices are left out", number + 1, m.name.c_str());
            return;
        }
    struct Source {
        bool mod = false;
        Replaced file;
        u64 off = 0;
    };
    std::map<u32, Source> sources;
    voicepack::Disc disc;
    for (const char* path : {"shared/codec.dat", "shared/vox.dat"}) {
        const auto e = entries.find(path);
        if (e == entries.end()) continue;
        Source s;
        s.off = be32(&o.fst[e->second * 12 + 4]);
        u32 size = be32(&o.fst[e->second * 12 + 8]);
        if (const auto r = o.byPath.find(path); r != o.byPath.end()) {
            s.mod = true, s.file = o.files[r->second];
            s.off = s.file.origOff, size = s.file.origSize;
            if (!strcmp(path, "shared/codec.dat")) {
                const Replaced file = s.file;
                disc.prepare = [file](std::vector<u8>& codec) {
                    ptbrSavePrompt(file, 0, codec.data(), u32(codec.size()));
                };
            }
        }
        if (!strcmp(path, "shared/vox.dat")) disc.voxAt = u32(s.off), disc.voxRoom = size;
        sources[e->second] = s;
    }
    disc.fst = &o.fst;
    disc.entry = [&entries](const char* path) {
        const auto e = entries.find(lower(path));
        return e == entries.end() ? 0u : e->second;
    };
    disc.read = [sources, &img](u32 entry, u64 at, u8* to, u32 n) {
        const auto s = sources.find(entry);
        if (s == sources.end()) return false;
        return s->second.mod ? readReplaced(s->second.file, at, to, n) : img.read(s->second.off + at, to, n);
    };
    disc.language = [] {  // (the script engine's own copy picks the routines; before a stage has started, the byte)
        static const u32 gcl = gameSym("GclState"), byte = gameSym("TextLanguage");
        const u32 now = gcl ? peekGuest32(gcl + 8) >> 24 : 0;
        if (now >= 1 && now <= 7) return int(now);
        return byte ? int(peekGuest32(byte & ~3u) >> (8 * (3 - (byte & 3))) & 0xFF) : 0;
    };
    disc.tail = tail;
    for (size_t i = 0; i < o.files.size();
         i++) {  // (vox.dat's place as a mod's file; a file another took the place of)
        const Replaced& r = o.files[i];
        const auto now = o.byPath.find(lower(r.path));
        if (!r.made && now != o.byPath.end() && (now->second != i || now->first == "shared/vox.dat"))
            disc.free.push_back({r.voff, r.voff + r.size});
    }
    Status why = Status::OtherFiles;
    o.voices = voicepack::Mount::make(std::move(disc), why);
    voicepack::setStatus(why);
    if (!o.voices)
        logf("mods", "disc %d: the PSX voices are left out (%s)", number + 1,
             why == Status::NoRoom ? "no room for them past the disc" : "another codec.dat or vox.dat");
}

}  // namespace

// the lines' files as the switches ask for, in the table the game gets and in the one it has in memory (on the game's
// thread). A line that is playing has its file open: it goes on as it is
void followVoices(Overlay& o, bool inMemory) {
    if (!o.voices) return;
    if (o.voices->follow()) o.voices->writeTable(o.fst), o.voicesTold = false;
    if (!inMemory || o.voicesTold) return;
    const u32 fst = peekGuest32(addr::kFileTable);
    if (fst < 0x80000000u || fst >= 0x82000000u) return;  // (not loaded yet)
    o.voicesTold = true;
    size_t written = 0;
    for (const auto& f : o.voices->lineFiles()) {
        const u32 e = fst + f.entry * 12, off = peekGuest32(e + 4);
        const auto& p = f.places;
        if (std::none_of(p.begin(), p.end(), [&](const auto& x) { return x.first == off; }))
            continue;  // (another disc's)
        if (off == p[f.now].first) continue;
        wr32(e + 4, p[f.now].first);
        wr32(e + 8, p[f.now].second);
        written++;
    }
    if (written) logf("mods", "PSX voices: %zu files of lines in play changed place", written);
}

// (s_mutex held) the mods that are on and all else that moves a file of the disc: their names, how many files, how large
u64 signatureNow() {
    std::string all = std::to_string(settings::get().character);
    for (const auto& m : s_mods)
        if (m.on && !m.programOnly())
            all += "|" + m.name + "/" + std::to_string(m.count()) + "/" + std::to_string(m.bytes);
    if (voicepack::installed()) all += "|" + std::string(voicepack::kFolder);
    if (sceneRemakeInstalled()) all += "|" + std::string(kSceneRemakeFolder);
    u64 h = 0xcbf29ce484222325ull;  // (FNV-1a)
    for (const char ch : all) h = (h ^ u8(ch)) * 0x100000001b3ull;
    return h;
}

namespace {
// what decides, for a disc, which of a mod's files are not used (modRules, leftOut)
struct ModRules {
    bool pairOn, ninjaOn, demoAny, modStage, langDemo;
    u64 langMovie, discDemoSize;
};

ModRules modRules(int number, const std::vector<u8>& fst, const std::map<std::string, u32>& entries) {
    // vox.dat is one
    // file for the Codec voices and the Ninja's: the first mod's whole file was used, so Codec + Ninja could not be
    // told from Codec alone. A Codec mod (ps1-codec-*) carries vox.ninja.dat next to its vox.dat (the same with the
    // Ninja's blocks): used while ps1-ninja-voices is on too. MGSTT_VOX_NINJA_PAIR=0: as before.
    static const bool pairOn = !rt::envGet("MGSTT_VOX_NINJA_PAIR") || atoi(rt::envGet("MGSTT_VOX_NINJA_PAIR")) != 0;
    bool ninjaOn = false;
    for (const auto& m : s_mods) ninjaOn = ninjaOn || (m.on && lower(m.name) == "ps1-ninja-voices");
    // A cutscene is asked for by its first sector in demo.dat, and the sectors are the edition's own: the European
    // demo.dat (426,387,456 bytes on disc 1) and the American / Japanese one (493,955,072) hold the same scenes at
    // other places. A mod's demo.dat made from another edition's (the PSX Spanish dub, voice-es, is the European
    // disc's) with this disc's own stage.dat in play sent each cutscene to another scene's bytes. Such a demo.dat is
    // left out: the disc's cutscenes stay (the mod's other files are used). With a mod's stage.dat (lang-pt-br: both
    // from the European disc) it is used. MGSTT_MOD_DEMO_ANY=1: as before.
    static const bool demoAny = envFlag("MGSTT_MOD_DEMO_ANY");
    bool modStage = false;
    for (const auto& m : s_mods)
        if (m.on && (m.discFiles[number & 1].count("stage.dat") || m.files.count("stage.dat"))) modStage = true;
    // A dub that has the cutscenes' lines in a pack (sceneSoundDub) does without its own demo.dat where a translation has
    // one: the translation's stays, with its captions, its scenes at the places its stage.dat names and its 60 poses, and
    // the dub's lines are heard over it. MGSTT_DUB_DEMO=0: the dub's demo.dat is always left out, 1: never
    static const char* const dubDemo = rt::envGet("MGSTT_DUB_DEMO");
    bool langDemo = dubDemo && !strcmp(dubDemo, "0");
    for (const auto& m : s_mods)
        langDemo = langDemo || (m.on && lower(m.name).rfind("lang-", 0) == 0 &&
                                (m.discFiles[number & 1].count("demo.dat") || m.files.count("demo.dat")));
    if (dubDemo && !strcmp(dubDemo, "1")) langDemo = false;
    // A translation's movie.dat may end with a movie of its own, which its stage.dat asks for at the boot: under a dub's
    // shorter movie.dat (a pack made without that translation) the read went past the end of the file and the game stopped.
    u64 langMovie = 0;
    for (const auto& m : s_mods)
        if (m.on && lower(m.name).rfind("lang-", 0) == 0)
            for (const auto* files : {&m.files, &m.discFiles[number & 1]})  // (this disc's own counts)
                if (const auto f = files->find("shared/movie.dat"); f != files->end()) {
                    std::error_code mec;
                    if (const u64 n = fs::file_size(f->second, mec); !mec) langMovie = n;
                }
    const auto discDemo = entries.find("demo.dat");
    const u64 discDemoSize = discDemo == entries.end() ? 0 : be32(&fst[discDemo->second * 12 + 8]);
    return {pairOn, ninjaOn, demoAny, modStage, langDemo, langMovie, discDemoSize};
}

// The scenes a dub's demo.dat has with too little sound (dub_cuts.h) are read from the disc, and its lines are heard over
// them: only from a dub that has them in a pack (sceneSoundDub). MGSTT_DUB_CUTS=0: they are left as the dub has them
void dubCuts(Replaced& r, const ModFolder& m) {
    static const bool off = rt::envGet("MGSTT_DUB_CUTS") && !strcmp(rt::envGet("MGSTT_DUB_CUTS"), "0");
    if (off || !m.scenes || r.size != r.origSize) return;
    r.fromDisc = dubCutScenes(r.size, [&](u64 at, u8* to, u32 n) { return readReplaced(r, at, to, n); });
    if (!r.fromDisc.empty())
        logf("mods", "%s: %zu cutscenes whose sound ends early in its demo.dat: the disc's, with its lines over them",
             m.name.c_str(), r.fromDisc.size());
}

// a mod's file that stays out under these rules; file: its vox.dat may be another one of the mod's
bool leftOut(const ModFolder& m, const std::string& rel, fs::path& file, const ModRules& rules) {
    const auto& [pairOn, ninjaOn, demoAny, modStage, langDemo, langMovie, discDemoSize] = rules;
    if (rel.size() >= 13 && rel.compare(rel.size() - 13, 13, "vox.ninja.dat") == 0)
        return true;  // (the pair's other half)
    if (rel == "demo.dat" && langDemo && m.scenes) {
        logf("mods",
             "%s: its demo.dat is left out: its lines are heard over the cutscenes of the disc or of the translation",
             m.name.c_str());
        return true;
    }
    if (rel == "demo.dat" && !modStage && !demoAny && discDemoSize) {
        std::error_code dec;
        const u64 size = fs::file_size(file, dec);
        if (!dec && size != discDemoSize) {
            logf("mods",
                 "%s: its demo.dat (%llu bytes) is another edition's (the disc's: %llu), with the disc's "
                 "stage.dat: left out, the disc's cutscenes stay",
                 m.name.c_str(), (unsigned long long)size, (unsigned long long)discDemoSize);
            return true;
        }
    }
    if (rel == "shared/movie.dat" && langMovie) {
        std::error_code mec;
        const u64 size = fs::file_size(file, mec);
        if (!mec && size < langMovie) {
            logf("mods", "%s: its movie.dat (%llu bytes) has not every movie of the translation's (%llu): left out",
                 m.name.c_str(), (unsigned long long)size, (unsigned long long)langMovie);
            return true;
        }
    }
    if (pairOn && ninjaOn && rel == "shared/vox.dat" && lower(m.name).rfind("ps1-codec-", 0) == 0) {
        std::error_code pec;
        const fs::path withNinja = file.parent_path() / "vox.ninja.dat";
        if (fs::is_regular_file(withNinja, pec)) {
            file = withNinja;
            logf("mods", "%s: vox.dat with the Ninja's voices too (ps1-ninja-voices on)", m.name.c_str());
        }
    }
    return false;
}
}  // namespace

namespace {
// Frame rate 30: the cutscenes as on the disc - the pt-br CG60 demo.dat (60 poses) left out
void mountCut60(Overlay& o, int number, u8 (&hdr)[1088], std::vector<u8>& fst, std::map<std::string, u32>& entries,
                u64 voff) {
    if (number >= 0 && number < 2 && !memcmp(hdr, "GGSPA4", 6) && settings::get().language == "pt-br" &&
        settings::get().fps != 30) {
        const char* payload = rt::envGet(number == 0 ? "MGSTT_CUT60_DISC1" : "MGSTT_CUT60_DISC2");
        const auto it = o.byPath.find("demo.dat");
        if (payload && *payload && it != o.byPath.end()) {
            const auto old = o.files[it->second];
            std::error_code ec;
            const auto file = pathOf(payload);
            const u64 size = fs::file_size(file, ec);
            const u64 originalSize = number == 0 ? 493799424ull : 517115904ull;
            const u64 expected = number == 0 ? 1689950208ull : 1449195520ull;
            if (!ec && old.size == originalSize && size == expected && voff + size <= 0xffffffffull) {
                auto e = &fst[entries.at("demo.dat") * 12];
                put32(e + 4, u32(voff));
                put32(e + 8, u32(size));
                o.byPath["demo.dat"] = o.files.size();
                o.files.push_back({voff, size, file, old.path, old.mod});
                cut60Mount(number, voff, true);
                s_cut60Disc = number;
                s_cut60Base = voff;
                s_cut60Mounted = true;  // (cut60PreIntroOriginal)
            } else logf("cut60", "overlay refused; all original mods retained");
        }
    }
}
}  // namespace

// the disc's FST with the mods' files in it (the drive's lock is held)
void build(Overlay& o, disc::Image& img, int number) {
    std::lock_guard lk(s_mutex);
    cut60Mount(number, 0, false);
    s_cut60Mounted = false;
    s_lent.clear();
    o = {};
    o.signature = signatureNow();
    o.img = &img;
    o.imgSize = img.size();
    o.built = true;
    const int who = settings::get().character;
    std::string vrFolder;
    for (const auto& m : s_mods)
        if (m.on && !m.vr.empty()) vrFolder = u8str(m.vr);
    vr::init(vrFolder);
    if (!anyOn() && who == characters::kSnake) return;
    u8 hdr[0x440];
    if (!img.read(0, hdr, sizeof hdr)) return;
    o.fstOff = be32(hdr + 0x424);
    const u32 fstSize = be32(hdr + 0x428);
    if (fstSize < 12 || fstSize > 0x200000) return;
    o.fst.resize(fstSize);
    if (!img.read(o.fstOff, o.fst.data(), fstSize)) {
        o.fst.clear();
        return;
    }
    // the disc's files: lower-case path -> entry
    std::vector<u8>& fst = o.fst;
    std::map<std::string, u32> entries;
    std::map<u32, std::string> paths;
    if (!eachFile(fst, [&](u32 i, const std::string& path, u32, u32) { entries[lower(path)] = i, paths[i] = path; })) {
        o.fst.clear();
        return;
    }
    // each disc file the first mod (by name) has
    u64 voff = kVirtualBase;
    u64 madeAt = 0;  // (putCharacter's room: by the disc's own stage.dat, or right after a mod's)
    if (who != characters::kSnake) madeAt = voff, voff += kMadeRoom;
    u64 vrAt = 0;  // (putVr's: the same)
    if (vr::loaded()) vrAt = voff, voff += (kVrRooms + kAlign - 1) / kAlign * kAlign;
    size_t left = 0;
    std::vector<std::string> leftNames;
    std::vector<size_t> perMod(s_mods.size(), 0);
    s_death[number & 1].clear();
    s_draw.mod = -1;  // (a disc's FST: drawn again once in memory)
    const ModRules rules = modRules(number, fst, entries);
    for (size_t k = 0; k < s_mods.size(); k++) {
        const ModFolder& m = s_mods[k];
        if (!m.on) continue;
        std::map<std::string, fs::path> mine = m.discFiles[number & 1];  // this disc's own first
        for (const auto& [rel, file] : m.files) mine.emplace(rel, file);
        for (auto [rel, file] : mine) {
            if (leftOut(m, rel, file, rules)) continue;
            const auto it = entries.find(rel);
            if (it == entries.end()) {
                left++;
                if (leftNames.size() < 4) leftNames.push_back(m.name + "/" + rel);
                continue;
            }
            if (o.byPath.count(rel)) {
                logf("mods", "%s in %s is also in %s: %s's is used", rel.c_str(), m.name.c_str(),
                     s_mods[o.files[o.byPath[rel]].mod].name.c_str(), s_mods[o.files[o.byPath[rel]].mod].name.c_str());
                continue;
            }
            std::error_code ec;
            const u64 size = fs::file_size(file, ec);
            if (ec || size > 0xFFFFFFFFull || voff + size > 0xFFFFFFFFull) {
                logf("mods", "%s in %s cannot be used (%s)", rel.c_str(), m.name.c_str(),
                     ec ? ec.message().c_str() : "too big");
                continue;
            }
            u8* e = &fst[it->second * 12];
            if (deathCallPath(rel) && settings::get().deathCallMix < 100)  // drawn at each death
                s_death[number & 1].push_back({it->second, be32(e + 4), be32(e + 8), u32(voff), u32(size)});
            const u32 origOff = be32(e + 4), origSize = be32(e + 8);
            put32(e + 4, u32(voff));
            put32(e + 8, u32(size));
            o.byPath[rel] = o.files.size();
            o.files.push_back({voff, size, file, paths[it->second], int(k), origOff, origSize});
            if (rel == "demo.dat") dubCuts(o.files.back(), m);
            perMod[k]++;
            voff += (size + kAlign - 1) / kAlign * kAlign;
            if (who != characters::kSnake && rel == "stage.dat") madeAt = voff, voff += kMadeRoom;
            if (vr::loaded() && rel == "stage.dat") vrAt = voff, voff += (kVrRooms + kAlign - 1) / kAlign * kAlign;
        }
    }
    mountCut60(o, number, hdr, fst, entries, voff);
    const size_t fromMods = o.files.size();
    if (const auto stage = entries.find("stage.dat"); who != characters::kSnake && stage != entries.end())
        putCharacter(o, img, &fst[stage->second * 12], madeAt, who);
    bool vrHere = false;  // (each disc asked for itself: the first has them again after the second)
    if (vr::loaded()) {
        const auto stage = entries.find("stage.dat");
        vrHere = stage != entries.end() && putVr(o, img, &fst[stage->second * 12], vrAt);
        vr::discHasThem(number, vrHere);
        if (vrHere) mountVrBank(o, img, entries, vrAt + kVrRooms - kVrBankRoom);
    }
    if (o.files.size() > fromMods) {  // (read finds a file by its place)
        std::vector<u64> places;
        places.reserve(o.byPath.size());
        for (const auto& [path, i] : o.byPath) places.push_back(o.files[i].voff);
        std::sort(o.files.begin(), o.files.end(), [](const Replaced& a, const Replaced& b) { return a.voff < b.voff; });
        size_t k = 0;
        for (auto& [path, i] : o.byPath) {
            const u64 place = places[k++];
            i = size_t(
                std::find_if(o.files.begin(), o.files.end(), [&](const Replaced& r) { return r.voff == place; }) -
                o.files.begin());
        }
    }
    std::string per;
    for (size_t k = 0; k < s_mods.size(); k++)
        if (perMod[k]) per += (per.empty() ? "" : ", ") + s_mods[k].name + " " + std::to_string(perMod[k]);
    logf("mods", "disc %d: %zu files replaced by mods%s%s%s", number + 1, fromMods, per.empty() ? "" : " (",
         per.c_str(), per.empty() ? "" : ")");
    if (left) {
        std::string l;
        for (const auto& s : leftNames) l += (l.empty() ? "" : ", ") + s;
        logf("mods", "disc %d: %zu files in mods are not on this disc and were left out (%s%s)", number + 1, left,
             l.c_str(), left > leftNames.size() ? ", ..." : "");
    }
    s_replacing = perMod;
    if (const auto demo = entries.find("demo.dat"); sceneRemakeInstalled() && demo != entries.end())
        mountScenes(o, img, number, &fst[demo->second * 12]);
    if (vrHere) mountSongs(o);
    if (voicepack::installed()) {
        u64 tail = voff;
        for (const Replaced& r : o.files) tail = std::max(tail, (r.voff + r.size + kAlign - 1) / kAlign * kAlign);
        mountVoices(o, img, number, entries, tail);
    }
}

}  // namespace rt::filemods
