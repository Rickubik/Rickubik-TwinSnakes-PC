// The remake's cutscenes with the PlayStation game's direction (scene_remake.h).
#include "scene_remake.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <vector>

#include "cut_trim.h"
#include "file_mods.h"
#include "pack_table.h"
#include "runtime.h"
#include "scene_library.h"
#include "settings.h"

namespace rt {
namespace {
namespace fs = std::filesystem;

constexpr u32 kSector = 2048, kChecked = 4096;

struct Scene {
    u32 sector = 0, check = 0;  // the disc's: where it starts in demo.dat, and the checksum of its first 4096 bytes
    u32 at = 0, sectors = 0;    // the one made again, in scenes98.bin
    std::string name;
};
std::mutex s_mutex;
std::string s_folder;
std::vector<Scene> s_scenes;
struct Swap {
    u32 from = 0, to = 0, at = 0;
    std::string name;
};
std::vector<Swap> s_swaps[2];  // per disc
bool s_looked[2] = {};  // its demo.dat was held against the pack

// A caption record of a translation: where it goes in scenes98.bin, and its bytes in s_words
struct Words {
    std::string language;
    u64 at = 0;
    u32 bytes = 0, from = 0;
};
// An effect on the whole picture, for a stretch of a scene's clock (300 a second)
struct Effect {
    u32 at = 0, from = 0, to = 0;  // (at: the scene, as Scene::at)
    u8 kind = 0, mode = 0;         // 0 no colour; 1 a tint, mode as ScenePicture's; 2 a trail, the same
    u8 a[3] = {}, b[3] = {};  // the tint's colour as the stretch starts and as it ends; the trail: a[0] it sways
    u32 since = 0;  // when the PlayStation's own effect started (a trail waits a little)
};
std::vector<Effect> s_effects;  // by scene
std::vector<Words> s_captions;  // by place
std::vector<u8> s_words;

// scenes98.idx, little-endian: "MGSTTS98", version, how many; each: the four numbers above, its name (16); the checksum
// of all that
bool load(const fs::path& from, std::vector<Scene>& scenes, std::string& error) {
    std::vector<u8> d;
    if (const TableState state = readTable(from / "scenes98.idx", "MGSTTS98", 20, 4, d); state != TableState::Good)
        return error = tableError(state, "scenes98.idx"), false;
    const size_t n = le32(&d[12]);
    if (n > 4096 || d.size() != 20 + n * 32) return error = "scenes98.idx is damaged", false;
    std::error_code ec;
    const u64 room = fs::file_size(from / "scenes98.bin", ec);
    if (ec) return error = "scenes98.bin is not there", false;
    for (size_t i = 0; i < n; i++) {
        const u8* p = &d[16 + i * 32];
        Scene s{le32(p), le32(p + 4), le32(p + 8), le32(p + 12), {}};
        s.name.assign(reinterpret_cast<const char*>(p + 16), strnlen(reinterpret_cast<const char*>(p + 16), 16));
        if (!s.sectors || (u64(s.at) + s.sectors) * kSector > room) return error = "scenes98.bin is incomplete", false;
        scenes.push_back(std::move(s));
    }
    return true;
}
// scenes98.cap, little-endian: "MGSTTC98", version, how many; each: the language (8), its place in scenes98.bin (64
// bits), how many bytes, where they are after the table; the bytes; the checksum of all that
bool loadCaptions(const fs::path& from) {
    std::vector<u8> d;
    const TableState state = readTable(from / "scenes98.cap", "MGSTTC98", 20, 4, d);
    if (state == TableState::Missing) return true;  // (none in this pack)
    if (state != TableState::Good) return false;
    const u64 n = le32(&d[12]), words = 16 + n * 24;
    if (words > d.size() - 4) return false;
    std::vector<Words> all;
    for (u64 i = 0; i < n; i++) {
        const u8* p = &d[16 + i * 24];
        Words w;
        w.language.assign(reinterpret_cast<const char*>(p), strnlen(reinterpret_cast<const char*>(p), 8));
        w.at = le32(p + 8) | u64(le32(p + 12)) << 32, w.bytes = le32(p + 16), w.from = le32(p + 20);
        if (words + w.from + u64(w.bytes) > d.size() - 4) return false;
        if (!all.empty() && w.at < all.back().at) return false;
        all.push_back(std::move(w));
    }
    s_captions = std::move(all);
    s_words.assign(d.begin() + s64(words), d.end() - 4);
    return true;
}
// scenes98.pic, little-endian: "MGSTTP98", version, how many; each: the scene's place in scenes98.bin, from, to, kind,
// mode, the two colours (3 and 3), since; the checksum of all that
bool loadEffects(const fs::path& from) {
    std::vector<u8> d;
    const TableState state = readTable(from / "scenes98.pic", "MGSTTP98", 20, 4, d);
    if (state == TableState::Missing) return true;  // (none in this pack)
    if (state != TableState::Good || d.size() != 20 + u64(le32(&d[12])) * 24) return false;
    for (size_t i = 16; i + 24 < d.size(); i += 24) {
        const u8* p = &d[i];
        Effect e{le32(p), le32(p + 4),           le32(p + 8),           p[12],
                 p[13],   {p[14], p[15], p[16]}, {p[17], p[18], p[19]}, le32(p + 20)};
        if (e.kind > 2 || e.mode > 3 || e.to <= e.from) return s_effects.clear(), false;
        s_effects.push_back(e);
    }
    return true;
}
// the translation whose captions stand where the disc's have another language: the Korean patch's disc has no other
// text; the Brazilian one is a mod of the European disc, on with its language (on the Korean one too: textLangTick)
const char* translation() {
    const bool brazilian = settings::get().language == "pt-br";
#if defined(MGSTT_REGION_KOREAN)
    return brazilian && filemods::replacedBy(discNumber(), "stage.dat").rfind("lang-", 0) == 0 ? "pt-br" : "ko";
#else
    return brazilian ? "pt-br" : nullptr;
#endif
}
fs::path pathOf(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
}  // namespace

void sceneRemakeFound(const std::string& folder) {
    std::lock_guard lock(s_mutex);
    if (folder == s_folder && (!s_scenes.empty() || folder.empty())) return;
    s_folder = folder;
    s_scenes.clear();
    s_captions.clear();
    s_effects.clear();
    if (folder.empty()) return;
    std::string error;
    if (!load(pathOf(folder), s_scenes, error)) {
        s_scenes.clear();
        logf("scenes", "%s: %s: the cutscenes stay the disc's", folder.c_str(), error.c_str());
        return;
    }
    if (!loadCaptions(pathOf(folder))) logf("scenes", "scenes98.cap is damaged: no captions of the translations' own");
    if (!loadEffects(pathOf(folder))) logf("scenes", "scenes98.pic is damaged: no effects on the whole picture");
    std::vector<u32> streams;  // (one may stand for two discs' scenes)
    streams.reserve(s_scenes.size());
    for (const Scene& s : s_scenes) streams.push_back(s.at);
    std::sort(streams.begin(), streams.end());
    streams.erase(std::unique(streams.begin(), streams.end()), streams.end());
    logf("scenes", "%zu cutscenes with the PlayStation game's direction in %s", streams.size(), folder.c_str());
}

bool sceneRemakeInstalled() {
    std::lock_guard lock(s_mutex);
    return !s_scenes.empty();
}

std::string sceneRemakeMount(int disc, u32 sectors, const std::function<bool(u64, u8*, u32)>& read) {
    std::lock_guard lock(s_mutex);
    std::vector<Swap>& swaps = s_swaps[disc & 1];
    swaps.clear();
    s_looked[disc & 1] = true;
    std::vector<u8> there(kChecked);
    for (const Scene& s : s_scenes) {
        if (u64(s.sector) * kSector + kChecked > u64(sectors) * kSector) continue;
        if (!read(u64(s.sector) * kSector, there.data(), kChecked) || crcOf(there.data(), kChecked) != s.check)
            continue;
        const u32 to = sectors + s.at;
        if (to + s.sectors > 0x1000000u) continue;  // (a stream's id has 24 bits for its place)
        swaps.push_back({6u << 24 | s.sector, 6u << 24 | to, s.at, s.name});
    }
    logf("scenes", "disc %d: %zu cutscenes have the PlayStation game's direction", (disc & 1) + 1, swaps.size());
    return swaps.empty() ? std::string() : s_folder + "/scenes98.bin";
}

void sceneRemakeCaptions(u64 at, u8* data, u32 n) {
    const char* language = translation();
    if (!language) return;
    std::lock_guard lock(s_mutex);
    // (records do not overlap: the last one that starts before what was read may reach into it)
    auto w = std::lower_bound(s_captions.begin(), s_captions.end(), at,
                              [](const Words& a, u64 b) { return a.at + a.bytes <= b; });
    for (; w != s_captions.end() && w->at < at + n; ++w) {
        if (w->language != language) continue;
        const u64 a = std::max(at, w->at), b = std::min(at + n, w->at + w->bytes);
        if (a < b) memcpy(data + (a - at), &s_words[w->from + (a - w->at)], size_t(b - a));
    }
}

namespace {
// (s_mutex held) the effects of the scene that plays as this stream
std::pair<std::vector<Effect>::const_iterator, std::vector<Effect>::const_iterator> effectsOf(u32 stream) {
    for (const Swap& s : s_swaps[discNumber() & 1])
        if (s.to == stream)
            return std::equal_range(s_effects.cbegin(), s_effects.cend(), Effect{s.at},
                                    [](const Effect& a, const Effect& b) { return a.at < b.at; });
    return {s_effects.cend(), s_effects.cend()};
}
}  // namespace

bool sceneRemakeHasPicture(u32 stream) {
    std::lock_guard lock(s_mutex);
    const auto [a, b] = effectsOf(stream);
    return a != b;
}

bool sceneRemakePicture(u32 stream, u32 clock, ScenePicture& p) {
    std::lock_guard lock(s_mutex);
    p = {};
    bool any = false;
    const auto [a, b] = effectsOf(stream);
    for (auto e = a; e != b; ++e) {
        if (clock < e->from || clock >= e->to) continue;
        any = true;
        if (e->kind == 0) p.grey = true;
        else if (e->kind == 2) p.trail = e->mode, p.sways = e->a[0] != 0, p.waits = clock < e->since + 40u;
        else {  // (two at once, both added: one after the other)
            if (p.tint != e->mode) p.colour[0] = p.colour[1] = p.colour[2] = 0.f;
            p.tint = e->mode;
            const float t = float(clock - e->from) / float(e->to - e->from);
            for (int i = 0; i < 3; i++) p.colour[i] += (e->a[i] + (float(e->b[i]) - e->a[i]) * t) / 255.f;
        }
    }
    return any;
}

u32 labDemoSwap(u32 stream) {
    static const std::pair<u32, u32> swap = [] {
        const char* v = envGet("MGSTT_LAB_DEMO_SWAP");
        const char* p = v ? strchr(v, ':') : nullptr;
        return p ? std::pair<u32, u32>(u32(strtoul(v, nullptr, 16)), u32(strtoul(p + 1, nullptr, 16)))
                 : std::pair<u32, u32>(0, 0);
    }();
    return swap.second && stream == swap.first ? swap.second : stream;
}

bool sceneHas(int scene, int mode) {
    if (mode == kSceneVanilla) return true;
    const SceneChoice& c = kSceneList[scene];
    if (mode == kSceneReduced)
        return std::any_of(std::begin(c.pieces), std::end(c.pieces),
                           [](const auto& p) { return p.name && cutTrimHas(p.name); });
    std::lock_guard lock(s_mutex);
    return std::any_of(s_scenes.begin(), s_scenes.end(), [&](const Scene& s) {
        return std::any_of(std::begin(c.pieces), std::end(c.pieces),
                           [&](const auto& p) { return p.name && s.name == p.name; });
    });
}

bool sceneFits(int scene) {
    const SceneChoice& c = kSceneList[scene];
    std::lock_guard lock(s_mutex);
    if (s_scenes.empty() || !s_looked[c.disc]) return true;
    return std::any_of(s_swaps[c.disc].begin(), s_swaps[c.disc].end(), [&](const Swap& s) {
        return std::any_of(std::begin(c.pieces), std::end(c.pieces),
                           [&](const auto& p) { return p.name && s.name == p.name; });
    });
}

namespace {
std::atomic<int> s_theater{-1};
// the way all the scenes have (kSceneCustom: each its own): the theater's choice where it plays, else the settings'
int modeOfAll() {
    if (const int own = s_theater.load(); own >= 0 && demoTheaterOn()) return own;
    return std::clamp(settings::get().exaggeratedScenes, 0, int(kSceneCustom));
}
}  // namespace

void sceneTheaterChoose(int mode) { s_theater = std::clamp(mode, -1, int(kScenePs1)); }
int sceneTheaterChoice() { return s_theater; }

int sceneModeOf(int scene) {
    const settings::Settings& s = settings::get();
    const int all = modeOfAll();
    const int mode = all == kSceneCustom ? std::clamp(s.sceneModes[scene], 0, int(kScenePs1)) : all;
    return sceneHas(scene, mode) ? mode : int(kSceneVanilla);
}

int sceneModeOfStream(u32 stream, const char** piece) {
    const int disc = discNumber() & 1;
    if ((stream >> 24) == 6)
        for (int i = 0; i < kSceneChoices; i++)
            for (const auto& p : kSceneList[i].pieces)
                if (p.name && kSceneList[i].disc == disc &&
                    ((stream & 0xFFFFFF) == p.american || (stream & 0xFFFFFF) == p.european)) {
                    if (piece) *piece = p.name;
                    return sceneModeOf(i);
                }
    if (piece) *piece = nullptr;
    return kSceneVanilla;
}

std::string sceneSays(u32 stream) {
    static constexpr const char* kNames[] = {"VANILLA", "REDUCED", "1998"};
    const char* piece = nullptr;
    const int gets = sceneModeOfStream(stream, &piece), all = modeOfAll();
    if (!piece)
        return all == kSceneVanilla                ? ""
               : sceneRemakePick(stream) != stream ? "a scene the list does not know: the pack's plays"
                                                   : "no other version of this scene: the game's plays";
    const int scene = int(std::find_if(std::begin(kSceneList), std::end(kSceneList),
                                       [&](const SceneChoice& c) {
                                           return std::any_of(std::begin(c.pieces), std::end(c.pieces),
                                                              [&](const auto& p) { return p.name == piece; });
                                       }) -
                          std::begin(kSceneList));
    const int asked = all == kSceneCustom ? std::clamp(settings::get().sceneModes[scene], 0, int(kScenePs1)) : all;
    std::string says = std::string(kSceneList[scene].key) + "/" + piece + ": " + kNames[asked] + " asked" +
                       (s_theater.load() >= 0 && demoTheaterOn() ? " (on the theater's page)"
                        : all == kSceneCustom                    ? " (its own choice)"
                                                                 : " (for all the scenes)");
    if (asked == gets && (asked != kScenePs1 || sceneRemakePick(stream) != stream)) return says;
    return says + ", the game's plays: " +
           (asked == kSceneReduced    ? "nothing of it is left out"
            : !sceneRemakeInstalled() ? "the scenes-1998 pack is not here"
            : asked != gets           ? "the pack does not have this scene"
                                      : "the pack's is for another demo.dat than this disc's");
}

u32 sceneRemakePick(u32 stream) {
    static const bool lab = envFlag("MGSTT_SCENES_1998");
    stream = labDemoSwap(stream);
    if ((stream >> 24) != 6) return stream;
    const char* piece = nullptr;
    int mode = sceneModeOfStream(stream, &piece);
    if (!piece && modeOfAll() == kScenePs1) mode = kScenePs1;  // (one the list does not know)
    if (mode != kScenePs1 && !lab) return stream;
    std::lock_guard lock(s_mutex);
    for (const Swap& s : s_swaps[discNumber() & 1])
        if (s.from == stream) return s.to;
    return stream;
}

}  // namespace rt
