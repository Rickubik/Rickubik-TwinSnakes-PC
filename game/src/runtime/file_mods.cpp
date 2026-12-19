// File mods (see file_mods.h).
//
// The game finds its files through the disc's FST (file system table: each file's offset on the
// disc and its length), which it reads from the disc like any other data - at boot, and again
// when the disc changes. A replaced file's FST entry is rewritten as the FST is read: its offset
// moves past the end of the disc (from kVirtualBase, where no disc has data) and its length becomes
// the replacement's, and reads there are served from the mod's file. The rest of the disc is read
// as it is. So the game, the SDK's DVD library and the port's fast loading all see one disc with
// the mods' files in it, of any size.
//
// the death call drawn: with a mod that replaces the
// calls the codec makes when Snake dies (shared/audio/stream/0201-0218 and 0364, L and R: the ps1-game-over
// mod's PlayStation recordings), each death draws the mod's recording or the game's own (death_call_mix: the
// mod's share in percent, 50 by default; never three of the same in a row). The game took the files'
// offsets and lengths from the FST at boot, so the draw rewrites their entries in the FST in the game's memory
// (its address at 0x80000038) - the mod's place past the disc, or the file's own place on it - once no death
// call has been read for four seconds (a call streams with gaps under two), before the next death opens them.
#include "file_mods.h"
#include "cut60_route.h"
#include <atomic>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <memory>
#include <mutex>

#include "../common/disc_image.h"
#include "game_id.h"
#include "mods.h"
#include "runtime.h"
#include "settings.h"

namespace rt::filemods {
// the PT-BR CG60 demo.dat's mount (file_mods build), for cut60PreIntroOriginal
std::atomic<int> s_cut60Disc{-1};
std::atomic<u64> s_cut60Base{0};
std::atomic<bool> s_cut60Mounted{false};
namespace {

namespace fs = std::filesystem;

constexpr u64 kVirtualBase = 0x60000000ull;  // 1.5 GiB: past the end of any GameCube disc (1.36 GiB)
constexpr u32 kAlign = 0x8000;

struct ModFolder {
    std::string name;
    fs::path root;  // where the disc's layout starts (the folder, or its files/)
    bool on = true;
    // lower-case disc path -> the file
    std::map<std::string, fs::path> files;
    std::map<std::string, fs::path> discFiles[2];  // <mod>/disc1, <mod>/disc2: for that disc only (first)
    fs::path dol;  // <mod>/sys/main.dol: the game's main.dol, both discs
    unsigned long long bytes = 0;
    size_t count() const { return files.size() + discFiles[0].size() + discFiles[1].size() + (dol.empty() ? 0 : 1); }
};

struct Replaced {
    u64 voff = 0;  // where it is on the virtual disc
    u64 size = 0;
    fs::path file;
    std::string path;  // as on the disc
    int mod = 0;
    u32 origOff = 0, origSize = 0;  // (the disc's own file: codecRemap)
};

struct Overlay {
    const disc::Image* img = nullptr;  // the image it was built for
    u64 imgSize = 0;
    bool built = false;
    u32 fstOff = 0;
    std::vector<u8> fst;              // the FST as the game gets it
    std::vector<Replaced> files;      // by voff
    std::map<std::string, size_t> byPath;  // lower-case path -> files index
};

std::mutex s_mutex;  // the list (menu) against the drive's reads
std::vector<ModFolder> s_mods;
Overlay s_overlay[2];
bool s_started = false, s_changed = false;
std::vector<size_t> s_replacing;  // per mod: files replaced on the disc last built

// the death calls replaced on each disc: their FST entry, the disc's place and the mod's
struct DeathCall {
    u32 entry = 0;
    u32 discOff = 0, discSize = 0, modOff = 0, modSize = 0;
};
std::vector<DeathCall> s_death[2];
struct DeathDraw {
    int mod = -1;  // the recording the FST in memory names: 1 the mod's, 0 the game's, -1 not drawn yet
    int run = 0;
    bool heard = false;  // a death call was read since the last draw
    u64 lastMs = 0, seed = 0;
    unsigned draws = 0, modDraws = 0;
} s_draw;

u64 nowMs() {
    return u64(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

bool deathCallPath(const std::string& rel) {  // shared/audio/stream/NNNN[lr], NNNN 201-218 or 364 (lower case)
    const std::string dir = "shared/audio/stream/";
    if (rel.size() != dir.size() + 5 || rel.compare(0, dir.size(), dir) != 0) return false;
    const char* s = rel.c_str() + dir.size();
    if (s[4] != 'l' && s[4] != 'r') return false;
    unsigned id = 0;
    for (int i = 0; i < 4; i++) {
        if (s[i] < '0' || s[i] > '9') return false;
        id = id * 10 + unsigned(s[i] - '0');
    }
    return (id >= 201 && id <= 218) || id == 364;
}

// the draw, written into the FST in the game's memory (only where it still names one of the two places)
void deathCallDraw(int number) {
    auto& calls = s_death[number & 1];
    if (calls.empty()) return;
    const u32 fst = peekGuest32(0x80000038);
    if (fst < 0x80000000u || fst >= 0x82000000u) return;  // (not loaded yet; (VR Missions) the FST at 32 MiB)
    const int percent = std::clamp(settings::get().deathCallMix, 0, 100);
    DeathDraw& d = s_draw;
    if (!d.seed) d.seed = nowMs() * 0x9E3779B97F4A7C15ull ^ reinterpret_cast<uintptr_t>(&d);
    u64 z = (d.seed += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    int pick = int(z % 100u) < percent;
    if (d.mod >= 0 && d.run >= 2 && pick == d.mod && percent > 0 && percent < 100)
        pick = !pick;  // (never three in a row)
    int written = 0;
    for (const DeathCall& c : calls) {
        const u32 e = fst + c.entry * 12;
        const u32 off = peekGuest32(e + 4);
        if (off != c.modOff && off != c.discOff) continue;  // (not this disc's FST)
        wr32(e + 4, pick ? c.modOff : c.discOff);
        wr32(e + 8, pick ? c.modSize : c.discSize);
        written++;
    }
    if (!written) return;
    d.run = d.mod == pick ? d.run + 1 : 1;
    d.mod = pick;
    d.heard = false;
    d.draws++;
    d.modDraws += unsigned(pick);
    logf(
        "mods",
        "death call: the next one is the %s recording (%d%% the mod's; draw %u: %u the mod's, %u the game's; %d entries)",
        pick ? "mod's (PlayStation)" : "game's own (Twin Snakes)", percent, d.draws, d.modDraws, d.draws - d.modDraws,
        written);
}

// a read of the drive: a death call heard, and the next draw once none has been read for four seconds
void deathCallRead(int number, u64 off, u32 len) {
    auto& calls = s_death[number & 1];
    if (calls.empty()) return;
    const u64 now = nowMs();
    for (const DeathCall& c : calls)
        if ((off < u64(c.modOff) + c.modSize && off + len > c.modOff) ||
            (off < u64(c.discOff) + c.discSize && off + len > c.discOff)) {
            s_draw.heard = true;
            s_draw.lastMs = now;
            return;
        }
    static const u64 every = [] {
        const char* e = rt::envGet("MGSTT_DEATHCALL_EVERY_MS");  // (tests: a draw this often)
        return e ? u64(atoll(e)) : 0;
    }();
    if (s_draw.mod < 0 || (s_draw.heard && now - s_draw.lastMs > 4000) || (every && now - s_draw.lastMs > every)) {
        if (every) s_draw.lastMs = now;
        deathCallDraw(number);
    }
}

// open replacement files (the drive reads one file in many pieces)
struct Open {
    fs::path path;
    std::ifstream in;
    u64 used = 0;
};
std::vector<std::unique_ptr<Open>> s_open;
u64 s_useClock = 0;

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string u8str(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}
fs::path pathOf(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
u32 be32(const u8* p) { return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3]; }
void put32(u8* p, u32 v) { p[0] = u8(v >> 24), p[1] = u8(v >> 16), p[2] = u8(v >> 8), p[3] = u8(v); }

std::vector<std::string> offList() {
    std::vector<std::string> out;
    const std::string& s = settings::get().modsOff;
    size_t a = 0;
    while (a <= s.size()) {
        const size_t b = s.find('|', a);
        const std::string n = s.substr(a, b == std::string::npos ? std::string::npos : b - a);
        if (!n.empty()) out.push_back(n);
        if (b == std::string::npos) break;
        a = b + 1;
    }
    return out;
}

void scan() {
    s_mods.clear();
    const fs::path dir = pathOf(modsDir());
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return;
    const auto off = offList();
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (!e.is_directory(ec)) continue;
        ModFolder m;
        m.name = u8str(e.path().filename());
        if (m.name.empty() || m.name[0] == '.') continue;
        m.on = std::find(off.begin(), off.end(), m.name) == off.end();
        if (lower(m.name) == "vr-missions" && vrMissionsOff()) m.on = false;  // (VR Missions) countertest
        // a language's mod (lang-<code>): on only while that language is chosen
        if (lower(m.name).rfind("lang-", 0) == 0) m.on = m.on && lower(m.name).substr(5) == settings::get().language;
        // a dub's mod (voice-<code>): on only with its language chosen (GAME > Language) and the
        // dub chosen too (AUDIO > Voices; voice-es: the PlayStation game's Spanish dub, with Spanish)
        if (lower(m.name).rfind("voice-", 0) == 0) {
            const std::string code = lower(m.name).substr(6);
            // (the PSX Spanish dub chosen in the Voice option, whatever the menu's language)
            m.on = m.on && code == settings::get().voiceLanguage;
        }
        // in development: off whatever the list says, until they are finished (the secret menu shows them so)
        if (locked(m.name)) m.on = false;
        m.root = e.path();
        // <mod>/common: the files both discs take, next to <mod>/disc1 and <mod>/disc2
        if (fs::is_directory(m.root / "common", ec)) m.root /= "common";
        if (fs::is_directory(m.root / "files", ec)) m.root /= "files";  // (an extracted disc's layout)
        // <mod>/lang-<code>/...: files for that language only (the chosen one), ahead of the
        // mod's other files - a mod with a version per language
        const std::string langDir =
            "lang-" + (settings::get().language.empty() ? std::string("en") : settings::get().language);
        std::set<std::string> korean;  // (the Korean patch's own files, ahead of Japan's)
        std::set<std::string> langOwn;  // (VR Missions) a language's file stays ahead of the region's one
        auto collect = [&](const fs::path& root, std::map<std::string, fs::path>& into, bool skipDiscs) {
            for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
                 it != fs::recursive_directory_iterator(); it.increment(ec)) {
                if (ec) break;
                if (!it->is_regular_file(ec)) continue;
                std::string rel = lower(u8str(fs::relative(it->path(), root, ec).generic_u8string()));
                if (rel.empty()) continue;
                if (skipDiscs &&
                    (rel.rfind("disc1/", 0) == 0 || rel.rfind("disc2/", 0) == 0 || rel.rfind("common/", 0) == 0))
                    continue;
                bool own = false;  // a region's or a language's own file: ahead of the mod's other ones
                // <game ID>/...: that region's disc only (GGSPA4/shared/vox.dat: Europe's)
                // GGSJA4-KO/...: the Korean patch's (its main.dol is not Japan's: the camera mod's
                // sys/main.dol), ahead of GGSJA4/ in the Korean build and left out by the others
                if (rel.size() > 10 && rel.compare(0, 10, "ggsja4-ko/") == 0) {
#if defined(MGSTT_REGION_KOREAN)
                    rel.erase(0, 10);
                    korean.insert(rel);
                    into[rel] = it->path();
                    m.bytes += it->file_size(ec);
#endif
                    continue;
                }
                if (rel.size() > 7 && rel.compare(0, 3, "ggs") == 0 && rel[6] == '/') {
                    if (rel.compare(0, 6, lower(MGSTT_GAME_ID)) != 0) continue;
                    rel.erase(0, 7);
                    if (korean.count(rel)) continue;
                    own = true;
                }
                bool fromLang = false;
                if (rel.rfind("lang-", 0) == 0) {  // another language's, or this one's
                    const size_t slash = rel.find('/');
                    if (slash == std::string::npos || rel.substr(0, slash) != lower(langDir)) continue;
                    rel.erase(0, slash + 1);
                    own = true;
                    fromLang = true;
                }
                if (rel.empty()) continue;
                const std::string ownKey =
                    std::to_string(reinterpret_cast<uintptr_t>(&into)) + "|" + rel;  // (VR Missions)
                if (own && fromLang) langOwn.insert(ownKey);
                if (own && !fromLang && langOwn.count(ownKey)) continue;
                if (own) into[rel] = it->path();
                else into.emplace(rel, it->path());  // (a region's or language's one already there stays)
                m.bytes += it->file_size(ec);
            }
        };
        collect(m.root, m.files, true);
        for (int d = 0; d < 2; d++) {  // the two discs share paths with other contents: <mod>/discN[/files]
            fs::path pd = e.path() / (d ? "disc2" : "disc1");
            if (!fs::is_directory(pd, ec)) continue;
            if (fs::is_directory(pd / "files", ec)) pd /= "files";
            collect(pd, m.discFiles[d], false);
        }
        // a main.dol: <mod>/<game ID>/sys/main.dol (that region's), else <mod>/sys/main.dol
        // (Dolphin's extracted layout) or <mod>/common/sys/main.dol
        // the Korean build: <mod>/GGSJA4-KO/sys/main.dol first (the patch's main.dol is its own)
#if defined(MGSTT_REGION_KOREAN)
        const fs::path koreanDol = e.path() / "GGSJA4-KO" / "sys" / "main.dol";
#else
        const fs::path koreanDol;
#endif
        for (const fs::path& p : {koreanDol, e.path() / MGSTT_GAME_ID / "sys" / "main.dol",
                                  e.path() / "sys" / "main.dol", m.root / "sys" / "main.dol"}) {
            if (p.empty()) continue;
            if (!fs::is_regular_file(p, ec)) continue;
            m.dol = p;
            m.files.erase("sys/main.dol");
            break;
        }
        s_mods.push_back(std::move(m));
    }
    // a language's mod (lang-<code>, the translation itself) after the others: a mod made
    // for that language (PS1 voices with its text, lang-<code>/ inside) replaces the same file
    std::sort(s_mods.begin(), s_mods.end(), [](const ModFolder& a, const ModFolder& b) {
        // (VR Missions) the VR Missions' files first: their stage.dat has the language's inside, their main.dol the camera's
        const bool xa = lower(a.name) == "vr-missions", xb = lower(b.name) == "vr-missions";
        if (xa != xb) return xa;
        const bool la = lower(a.name).rfind("lang-", 0) == 0, lb = lower(b.name).rfind("lang-", 0) == 0;
        // (a dub's mod, voice-<code>, ahead of all: the first mod's file is used, and the dub's voices and
        // the text timed to them win over the PS1 English voice mods' - the Ninja's, Game Over's)
        const bool va = lower(a.name).rfind("voice-", 0) == 0, vb = lower(b.name).rfind("voice-", 0) == 0;
        if (va != vb) return va;
        if (la != lb) return lb;
        return lower(a.name) < lower(b.name);
    });
    s_replacing.assign(s_mods.size(), 0);
}

bool anyOn() {
    for (const auto& m : s_mods)
        if (m.on && m.count()) return true;
    return false;
}

// the disc's FST with the mods' files in it (the drive's lock is held)
void build(Overlay& o, disc::Image& img, int number) {
    std::lock_guard lk(s_mutex);
    cut60Mount(number, 0, false);
    s_cut60Mounted = false;
    o = {};
    o.img = &img;
    o.imgSize = img.size();
    o.built = true;
    if (!anyOn()) return;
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
    const u32 n = be32(&fst[8]);
    if (u64(n) * 12 > fst.size()) {
        o.fst.clear();
        return;
    }
    const char* names = reinterpret_cast<const char*>(&fst[n * 12]);
    const size_t namesLen = fst.size() - n * 12;
    std::map<std::string, u32> entries;
    std::map<u32, std::string> paths;
    std::vector<std::pair<std::string, u32>> dirs{{"", n}};
    for (u32 i = 1; i < n; i++) {
        while (dirs.size() > 1 && i >= dirs.back().second) dirs.pop_back();
        const u8* e = &fst[i * 12];
        const u32 no = be32(e) & 0xFFFFFF;
        if (no >= namesLen) continue;
        const std::string name(names + no, strnlen(names + no, namesLen - no));
        const std::string path = dirs.back().first + name;
        if (e[0]) dirs.push_back({path + "/", be32(e + 8)});
        else entries[lower(path)] = i, paths[i] = path;
    }
    // each disc file the first mod (by name) has
    u64 voff = kVirtualBase;
    size_t left = 0;
    std::vector<std::string> leftNames;
    std::vector<size_t> perMod(s_mods.size(), 0);
    s_death[number & 1].clear();
    s_draw.mod = -1;  // (a disc's FST: drawn again once in memory)
    // vox.dat is one
    // file for the Codec voices and the Ninja's: the first mod's whole file was used, so Codec + Ninja could not be
    // told from Codec alone. A Codec mod (ps1-codec-*) carries vox.ninja.dat next to its vox.dat (the same with the
    // Ninja's blocks): used while ps1-ninja-voices is on too. MGSTT_VOX_NINJA_PAIR=0: as before.
    static const bool pairOn = !rt::envGet("MGSTT_VOX_NINJA_PAIR") || atoi(rt::envGet("MGSTT_VOX_NINJA_PAIR")) != 0;
    bool ninjaOn = false;
    for (const auto& m : s_mods) ninjaOn = ninjaOn || (m.on && lower(m.name) == "ps1-ninja-voices");
    for (size_t k = 0; k < s_mods.size(); k++) {
        const ModFolder& m = s_mods[k];
        if (!m.on) continue;
        std::map<std::string, fs::path> mine = m.discFiles[number & 1];  // this disc's own first
        for (const auto& [rel, file] : m.files) mine.emplace(rel, file);
        for (auto [rel, file] : mine) {
            if (rel.size() >= 13 && rel.compare(rel.size() - 13, 13, "vox.ninja.dat") == 0)
                continue;  // (the pair's other half)
            if (pairOn && ninjaOn && rel == "shared/vox.dat" && lower(m.name).rfind("ps1-codec-", 0) == 0) {
                std::error_code pec;
                const fs::path withNinja = file.parent_path() / "vox.ninja.dat";
                if (fs::is_regular_file(withNinja, pec)) {
                    file = withNinja;
                    logf("mods", "%s: vox.dat with the Ninja's voices too (ps1-ninja-voices on)", m.name.c_str());
                }
            }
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
            perMod[k]++;
            voff += (size + kAlign - 1) / kAlign * kAlign;
        }
    }
    // Frame rate 30: the cutscenes as on the disc - the pt-br CG60 demo.dat (60 poses) left out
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
    std::string per;
    for (size_t k = 0; k < s_mods.size(); k++)
        if (perMod[k]) per += (per.empty() ? "" : ", ") + s_mods[k].name + " " + std::to_string(perMod[k]);
    logf("mods", "disc %d: %zu files replaced by mods%s%s%s", number + 1, o.files.size(), per.empty() ? "" : " (",
         per.c_str(), per.empty() ? "" : ")");
    if (left) {
        std::string l;
        for (const auto& s : leftNames) l += (l.empty() ? "" : ", ") + s;
        logf("mods", "disc %d: %zu files in mods are not on this disc and were left out (%s%s)", number + 1, left,
             l.c_str(), left > leftNames.size() ? ", ..." : "");
    }
    s_replacing = perMod;
}

bool readReplaced(const Replaced& r, u64 at, u8* dst, u32 len) {
    Open* o = nullptr;
    for (auto& p : s_open)
        if (p->path == r.file) o = p.get();
    if (!o) {
        if (s_open.size() >= 8) {
            auto oldest =
                std::min_element(s_open.begin(), s_open.end(), [](auto& a, auto& b) { return a->used < b->used; });
            s_open.erase(oldest);
        }
        auto n = std::make_unique<Open>();
        n->path = r.file;
        n->in.open(r.file, std::ios::binary);
        if (!n->in) {
            logf("mods", "cannot open %s", u8str(r.file).c_str());
            return false;
        }
        o = n.get();
        s_open.push_back(std::move(n));
    }
    o->used = ++s_useClock;
    o->in.clear();
    o->in.seekg(std::streamoff(at));
    o->in.read(reinterpret_cast<char*>(dst), len);
    const std::streamsize got = o->in.gcount();
    if (got < std::streamsize(len)) memset(dst + got, 0, len - size_t(got));
    return got == std::streamsize(len);
}

// Regression: disc 2, Communication Tower A, Otacon 141.12; Codec call closes immediately.
// The PT-BR translation's codec.dat is 15,824 bytes smaller than the disc's and its calls moved; the game still asks
// for some of them where the disc's file has them (the place comes from the stage's scripts): that call is read at
// 0x92E800, where the disc's file starts it on a sector, but the translation's file has other data there (it put the
// call at 0x92C094) - the codec opens on nothing and closes. A read of a replaced codec.dat that starts on a sector
// where the two files differ, while the replacement has there something that starts none of the disc file's sectors,
// is a stale place: it is read from where the replacement has the disc's block (its first 128 bytes, the nearest
// place). Reads that go on from there keep the shift. Any call, either disc. MGSTT_CODEC_REMAP=0: as it is.
struct CodecFiles {
    std::vector<u8> disc, mod;
    bool tried = false;
    u64 lastFrom = 0, lastTo = 0, lastEnd = 0;  // the last shift: [from, end) read from to
    std::map<u64, u64> known;
} s_codecFiles;

u64 codecRemap(disc::Image& img, const Replaced& r, u64 at, u32 len) {
    // (this guess missed block starts by 0x14/0xC bytes and would move disc 1's right reads; the real fix
    // is disc 2's stage.dat with its 409 references moved. Only a diagnosis now: =1)
    static const bool off = !(rt::envGet("MGSTT_CODEC_REMAP") && !strcmp(rt::envGet("MGSTT_CODEC_REMAP"), "1"));
    if (off || lower(r.path) != "shared/codec.dat" || !r.origSize) return at;
    CodecFiles& c = s_codecFiles;
    if (!c.tried) {
        c.tried = true;
        c.disc.resize(r.origSize);
        if (!img.read(r.origOff, c.disc.data(), r.origSize)) c.disc.clear();
        std::ifstream in(r.file, std::ios::binary);
        c.mod.resize(size_t(r.size));
        if (!in.read(reinterpret_cast<char*>(c.mod.data()), std::streamsize(r.size))) c.mod.clear();
        logf(
            "mods",
            "codec.dat replaced (%u bytes on the disc, %llu in the mod): stale call places are read where the mod has them",
            r.origSize, (unsigned long long)r.size);
    }
    if (c.disc.empty() || c.mod.empty()) return at;
    if (c.lastEnd && at == c.lastEnd && at - c.lastFrom + c.lastTo + len <= c.mod.size()) {  // (the same read going on)
        c.lastEnd = at + len;
        return at - c.lastFrom + c.lastTo;
    }
    constexpr size_t kCmp = 128;
    if ((at & 0x7FF) || at + kCmp > c.disc.size() || at + kCmp > c.mod.size()) {
        c.lastEnd = 0;
        return at;
    }
    c.lastEnd = 0;
    if (const auto k = c.known.find(at); k != c.known.end()) {
        c.lastFrom = at, c.lastTo = k->second, c.lastEnd = at + len;
        return k->second;
    }
    const u8* want = &c.disc[at];
    if (!memcmp(want, &c.mod[at], kCmp)) return at;  // (the same data: nothing moved here)
    // the mod's data here: does it start one of the disc file's sectors (a block the mod moved here)?
    for (size_t s = 0; s + kCmp <= c.disc.size(); s += 0x800)
        if (!memcmp(&c.disc[s], &c.mod[at], kCmp)) return at;
    // where the mod has the disc's block that starts here (the nearest)
    u64 best = ~0ull;
    for (auto it = c.mod.begin(); (it = std::search(it, c.mod.end(), want, want + kCmp)) != c.mod.end(); ++it) {
        const u64 y = u64(it - c.mod.begin());
        if (best == ~0ull || (y > at ? y - at : at - y) < (best > at ? best - at : at - best)) best = y;
    }
    if (best == ~0ull || best + len > c.mod.size()) return at;
    c.known[at] = best;
    c.lastFrom = at, c.lastTo = best, c.lastEnd = at + len;
    logf("mods",
         "codec.dat: a call asked at 0x%llX (the disc's place) is read at 0x%llX (where the mod has it; %u bytes)",
         (unsigned long long)at, (unsigned long long)best, len);
    return best;
}

// (the stamps: the disc's file's first word and the mod's, read once per file)
void codecStamp(disc::Image& img, const Replaced& r, u64 at, u8* d, u32 n) {
    static fs::path forFile;
    static u8 disc[4], mod[4];
    static bool differ = false;
    if (forFile != r.file) {
        forFile = r.file;
        differ = false;
        std::ifstream in(r.file, std::ios::binary);
        if (img.read(r.origOff, disc, 4) && in.read(reinterpret_cast<char*>(mod), 4))
            differ = memcmp(disc, mod, 4) != 0;
        logf("mods", "codec.dat's stamp (the saves'): the mod's %02X%02X%02X%02X %s the disc's %02X%02X%02X%02X",
             mod[3], mod[2], mod[1], mod[0], differ ? "reads as" : "is", disc[3], disc[2], disc[1], disc[0]);
    }
    if (!differ) return;
    for (u64 p = (16 - (at & 15)) & 15; p + 4 <= n; p += 16)
        if (!memcmp(d + p, mod, 4)) memcpy(d + p, disc, 4);
}

// Mei Ling's save prompt in PT-BR read "GUARDAR / NO GUARDAR": the
// codec.dat's choice tables hold one pair per European language (SAVE, SAUVEGARDER, SPEICHERN, SALVA, GUARDAR), the
// PT-BR translation was made over the Spanish slot and left that pair in Spanish. Reads of the lang-pt-br codec.dat
// get "Salvar / Agora não" in its place, the same 19 bytes (ã: 0x1F 0x0C, as in every line of the translation), so
// nothing after it moves. The second choice is read from where NO GUARDAR starts (+9 past the pair's 0), not after
// the first's end: "Salvar" keeps a spare 0 so the second starts there, which leaves it 10 bytes - "Não salvar" takes
// 11 (lab 18/12: it lost its first letter). The places are found once in the mod's file, then patched in every read that covers any part of them
// (a read may cut a pair). MGSTT_PTBR_SAVE_PROMPT=0: as the mod has it.
void ptbrSavePrompt(const Replaced& r, u64 at, u8* d, u32 n) {
    static const bool off = rt::envGet("MGSTT_PTBR_SAVE_PROMPT") && !strcmp(rt::envGet("MGSTT_PTBR_SAVE_PROMPT"), "0");
    static const char kEs[] = "\0GUARDAR\0NO GUARDAR\0";  // (the leading 0 ends the Italian pair)
    static const char kPt[] = "\0Salvar\0\0Agora n\x1F\x0Co\0";
    static_assert(sizeof(kEs) == sizeof(kPt), "the pair must keep its length");
    constexpr size_t kLen = sizeof(kEs) - 1;
    static std::mutex mu;
    static std::map<fs::path, std::vector<u64>> places;  // per file (disc 1's and disc 2's)
    if (off || lower(r.path) != "shared/codec.dat") return;
    std::string where = lower(r.file.generic_string());
    if (where.find("lang-pt-br") == std::string::npos) return;
    const std::vector<u64>* at0;
    {
        std::lock_guard<std::mutex> lk(mu);
        auto it = places.find(r.file);
        if (it == places.end()) {
            std::vector<u64> found;
            std::ifstream in(r.file, std::ios::binary);
            std::vector<char> all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            for (auto p = all.begin(); (p = std::search(p, all.end(), kEs, kEs + kLen)) != all.end(); ++p)
                found.push_back(u64(p - all.begin()));
            logf("mods", "codec.dat (PT-BR): %zu save prompts in Spanish, read as Salvar / Agora nao", found.size());
            it = places.emplace(r.file, std::move(found)).first;
        }
        at0 = &it->second;
    }
    for (const u64 p : *at0) {
        const u64 lo = std::max<u64>(p, at), hi = std::min<u64>(p + kLen, at + n);
        if (lo < hi) memcpy(d + (lo - at), kPt + (lo - p), size_t(hi - lo));
    }
}

// the audio files' places on the
// disc as the game sees it (the FST it reads: a mod's file past the disc's end), for lastReadAudioKind. Music and
// speech are both ADPCM streams in audio/stream and shared/audio/stream (NNNNL/R): 0001-0184 are the soundtrack (the
// ps1-soundtrack mod replaces only ids under 200), 0200-0514 the death and Codec calls, 3000-3687 and 5007-6014 the
// lines spoken in play; vox.dat, demo.dat (cutscenes) and movie.dat carry speech too. Everything else is an effect.
struct AudioSpan {
    u64 off = 0, end = 0;
    int kind = 0;
    int pcm = 0;  // a source of the CPU-decoded streams: movie.dat 1, demo.dat / vox.dat 2
    const char* name = "";
};
std::vector<AudioSpan> s_audioSpans[2];
const void* s_audioFor[2] = {nullptr, nullptr};  // the overlay build (its FST) the spans were made from
u64 s_audioImgSize[2] = {0, 0};
int s_lastAudioKind = 0;

// the game decodes some sound on the CPU and plays it as a 44.1 kHz PCM16 stream
// voice whose ARAM carries no file's mark: the briefing's lines (area99a), the cutscenes', the movies' (logos, the title's
// background). Such a voice follows the last of these files read (pcmStreamKind): movie.dat music, the others speech.
int s_pcmSourceKind = 2;
std::string s_pcmSourceName;
int pcmSourceOfPath(const std::string& lowerPath) {
    if (lowerPath == "shared/movie.dat") return 1;
    if (lowerPath == "shared/vox.dat" || lowerPath == "demo.dat") return 2;
    return 0;
}

int audioKindOfPath(const std::string& lowerPath) {
    if (const int k = pcmSourceOfPath(lowerPath)) return k;
    const size_t at = lowerPath.find("audio/stream/");
    if (at == std::string::npos || (at != 0 && lowerPath.compare(0, at, "shared/") != 0)) return 0;
    const char* s = lowerPath.c_str() + at + 13;
    if (strchr(s, '/')) return 0;  // (.sbas/)
    unsigned id = 0;
    int digits = 0;
    while (digits < 4 && s[digits] >= '0' && s[digits] <= '9') id = id * 10 + unsigned(s[digits++] - '0');
    if (digits != 4) return 0;
    return id < 200 ? 1 : 2;
}

void audioSpansBuild(const Overlay& o, disc::Image& img, int number) {
    std::vector<AudioSpan>& spans = s_audioSpans[number & 1];
    spans.clear();
    s_audioFor[number & 1] = &o;
    s_audioImgSize[number & 1] = img.size();
    std::vector<u8> fst = o.fst;
    if (fst.empty()) {  // (no mod on: the disc's own FST)
        u8 hdr[0x440];
        if (!img.read(0, hdr, sizeof hdr)) return;
        const u32 fstOff = be32(hdr + 0x424), fstSize = be32(hdr + 0x428);
        if (fstSize < 12 || fstSize > 0x200000) return;
        fst.resize(fstSize);
        if (!img.read(fstOff, fst.data(), fstSize)) return;
    }
    const u32 n = be32(&fst[8]);
    if (u64(n) * 12 > fst.size()) return;
    const char* names = reinterpret_cast<const char*>(&fst[n * 12]);
    const size_t namesLen = fst.size() - n * 12;
    std::vector<std::pair<std::string, u32>> dirs{{"", n}};
    for (u32 i = 1; i < n; i++) {
        while (dirs.size() > 1 && i >= dirs.back().second) dirs.pop_back();
        const u8* e = &fst[i * 12];
        const u32 no = be32(e) & 0xFFFFFF;
        if (no >= namesLen) continue;
        const std::string path = dirs.back().first + std::string(names + no, strnlen(names + no, namesLen - no));
        if (e[0]) {
            dirs.push_back({path + "/", be32(e + 8)});
            continue;
        }
        const std::string lp = lower(path);
        const int kind = audioKindOfPath(lp), pcm = pcmSourceOfPath(lp);
        const char* name = pcm == 1 ? "movie.dat" : lp == "demo.dat" ? "demo.dat" : "vox.dat";
        if (kind && be32(e + 8)) spans.push_back({be32(e + 4), u64(be32(e + 4)) + be32(e + 8), kind, pcm, name});
    }
    // a replaced file's own place too (the death call drawn: the game's recording, read from the disc)
    for (const Replaced& r : o.files)
        if (const int kind = r.origSize ? audioKindOfPath(lower(r.path)) : 0)
            spans.push_back({r.origOff, u64(r.origOff) + r.origSize, kind});
    // (the demo.dat the CG60 overlay mounted past the disc: a source like the disc's)
    for (const Replaced& r : o.files)
        if (lower(r.path) == "demo.dat") spans.push_back({r.voff, r.voff + r.size, 2, 2, "demo.dat"});
    std::sort(spans.begin(), spans.end(), [](const AudioSpan& a, const AudioSpan& b) { return a.off < b.off; });
    size_t music = 0, speech = 0;
    for (const AudioSpan& a : spans) (a.kind == 1 ? music : speech)++;
    logf("mods", "disc %d: audio files for the volumes: %zu music, %zu speech (the rest: effects)", number + 1, music,
         speech);
}

int audioKindAt(int number, u64 off) {
    const std::vector<AudioSpan>& spans = s_audioSpans[number & 1];
    auto it = std::upper_bound(spans.begin(), spans.end(), off, [](u64 a, const AudioSpan& s) { return a < s.off; });
    if (it == spans.begin()) return 0;
    --it;
    if (off >= it->end) return 0;
    if (it->pcm && (it->pcm != s_pcmSourceKind || s_pcmSourceName != it->name)) {
        s_pcmSourceKind = it->pcm;
        s_pcmSourceName = it->name;
        logf("mods", "decoded sound now from %s: the %s volume", it->name, it->pcm == 1 ? "music" : "speech");
    }
    return it->kind;
}

}  // namespace

std::string modsDir() {
    if (const char* d = rt::envGet("MGSTT_MODS_DIR"); d && *d) {  // (tests)
        std::string s = d;
        if (s.back() != '/' && s.back() != '\\') s += '/';
        return s;
    }
    const std::string u = mods::userDir();
    return u.empty() ? std::string() : u + "mods/";
}

void init() {
    std::lock_guard lk(s_mutex);
    scan();
    if (s_mods.empty()) return;
    std::string l;
    for (const auto& m : s_mods)
        l +=
            (l.empty() ? "" : ", ") + m.name + " (" + (m.on ? "on, " : "off, ") + std::to_string(m.count()) + " files)";
    logf("mods", "file mods in %s: %s", modsDir().c_str(), l.c_str());
}

std::vector<Mod> list() {
    std::lock_guard lk(s_mutex);
    std::vector<Mod> out;
    for (size_t k = 0; k < s_mods.size(); k++) {
        Mod m;
        m.name = s_mods[k].name;
        m.on = s_mods[k].on;
        m.files = s_mods[k].count();
        m.replacing = k < s_replacing.size() ? s_replacing[k] : 0;
        m.bytes = s_mods[k].bytes;
        out.push_back(m);
    }
    return out;
}

// The PSX Codec voices (Naomi, Mei Ling, both): in development, kept off and not switchable until they are finished.
bool locked(const std::string& name) {
    const std::string l = lower(name);
    return l == "ps1-codec-naomi" || l == "ps1-codec-mei-ling" || l == "ps1-codec-naomi-mei-ling";
}

void setOn(const std::string& name, bool on) {
    if (locked(name)) on = false;
    {
        std::lock_guard lk(s_mutex);
        for (auto& m : s_mods)
            if (m.name == name) m.on = on;
        // a language's or a dub's mod is "off" while another language is chosen: that is
        // not the player's switch - it keeps what the list said (else choosing PT-BR later found its translation off)
        const auto was = offList();
        std::string off;
        for (const auto& m : s_mods) {
            const std::string l = lower(m.name);
            const bool gated = m.name != name && (l.rfind("lang-", 0) == 0 || l.rfind("voice-", 0) == 0);
            const bool isOff = gated ? std::find(was.begin(), was.end(), m.name) != was.end() : !m.on;
            if (isOff) off += (off.empty() ? "" : "|") + m.name;
        }
        if (std::find(was.begin(), was.end(), "mgstt-nextgen-save-menu") != was.end())
            off += (off.empty() ? "" : "|") + std::string("mgstt-nextgen-save-menu");
        if (std::find(was.begin(), was.end(), "mgstt-save-menu-snakes") != was.end())
            off += (off.empty() ? "" : "|") + std::string("mgstt-save-menu-snakes");
        settings::get().modsOff = off;
    }
    settings::save();
    logf("mods", "file mod %s switched %s%s", name.c_str(), on ? "on" : "off",
         s_started ? " (from the next start)" : "");
    if (s_started) s_changed = true;
    else s_overlay[0].built = s_overlay[1].built = false;  // (the launcher: the game reads the disc after this)
}

bool changedSinceStart() { return s_changed; }
int lastReadAudioKind() { return s_lastAudioKind; }
int pcmStreamKind() { return s_pcmSourceKind; }

void refresh() {
    static u64 last = 0;
    const u64 now = tbNow();
    if (s_started || (last && now - last < 2 * kTbClock)) return;
    last = now;
    std::lock_guard lk(s_mutex);
    auto signature = [] {
        std::string sig;
        for (const auto& m : s_mods)
            sig += m.name + "/" + std::to_string(m.count()) + "/" + std::to_string(m.bytes) + ";";
        return sig;
    };
    const std::string before = signature();
    scan();
    if (signature() != before) s_overlay[0].built = s_overlay[1].built = false;
}
void gameStarted() { s_started = true; }

bool read(disc::Image& img, int number, u64 off, void* dst, u32 len) {
    Overlay& o = s_overlay[number & 1];
    if (!o.built || o.img != &img || o.imgSize != img.size()) {
        build(o, img, number);
        s_audioFor[number & 1] = nullptr;
    }
    if (!s_audioFor[number & 1] || s_audioImgSize[number & 1] != img.size()) audioSpansBuild(o, img, number);
    s_lastAudioKind = audioKindAt(number, off);
    if (o.files.empty()) return img.read(off, dst, len);
    deathCallRead(number, off, len);
    u8* d = static_cast<u8*>(dst);
    const u64 end = off + len;
    bool ok = true;
    while (off < end) {
        u32 n;
        if (off >= kVirtualBase) {
            // the replaced file there (by offset), or zeros up to the next one
            auto it = std::upper_bound(o.files.begin(), o.files.end(), off,
                                       [](u64 a, const Replaced& r) { return a < r.voff; });
            const Replaced* r = it == o.files.begin() ? nullptr : &*(it - 1);
            if (r && off < r->voff + r->size) {
                n = u32(std::min<u64>(end, r->voff + r->size) - off);
                const u64 at = codecRemap(img, *r, off - r->voff, n);  // (stale call places of a replaced codec.dat)
                ok &= readReplaced(*r, at, d, n);
                ptbrSavePrompt(*r, at, d, n);  // (Mei Ling's save prompt: the Spanish pair in Portuguese)
                // a codec.dat's call blocks each start with the file's stamp (its first word, on
                // 16-byte places), and a block's stamp is what the saves carry (USA 0x7F3C7898 keeps it; a save with
                // another is "corrupted"): the PT-BR codec (Europe's stamp) made a save from one language unreadable in
                // another, and every save of the other regions unreadable with it. A replaced codec.dat reads with the
                // disc's own stamp.
                // (the stamp the saves are checked against comes from stage.dat, not here - hle_game.cpp
                // saveStampFix; this stays an experiment: MGSTT_CODEC_STAMP=1)
                static const bool stampKeep =
                    rt::envGet("MGSTT_CODEC_STAMP") && !strcmp(rt::envGet("MGSTT_CODEC_STAMP"), "1");
                static const bool readLog = envFlag("MGSTT_MODS_READ_LOG");  // (diagnosis: each replaced file's reads)
                if (readLog) {
                    static int nLog = 0;
                    if (nLog++ < 400)
                        logf("mods", "read %s +0x%llX, %u bytes (origSize %u)", r->path.c_str(),
                             (unsigned long long)(off - r->voff), n, r->origSize);
                }
                if (stampKeep && r->origSize >= 4 && lower(r->path) == "shared/codec.dat")
                    codecStamp(img, *r, off - r->voff, d, n);
            } else {
                const u64 next = it == o.files.end() ? end : std::min<u64>(end, it->voff);
                n = u32(next - off);
                memset(d, 0, n);
            }
        } else if (off >= o.fstOff && off < o.fstOff + o.fst.size()) {
            n = u32(std::min<u64>(end, o.fstOff + o.fst.size()) - off);
            memcpy(d, o.fst.data() + (off - o.fstOff), n);
        } else {
            u64 stop = std::min<u64>(end, kVirtualBase);
            if (off < o.fstOff) stop = std::min<u64>(stop, o.fstOff);
            n = u32(stop - off);
            ok &= img.read(off, d, n);
        }
        off += n;
        d += n;
    }
    return ok;
}

static std::string s_bootDol;
void setBootDol(const std::string& modName) { s_bootDol = modName; }
const std::string& bootDol() { return s_bootDol; }

bool mainDol(std::string& out, std::string* modName) {
    fs::path p;
    {
        std::lock_guard lk(s_mutex);
        for (const auto& m : s_mods)
            if (m.on && !m.dol.empty()) {
                p = m.dol;
                if (modName) *modName = m.name;
                break;
            }
    }
    if (p.empty()) return false;
    p = pathOf(vrMissionsDol(u8str(p)));  // (VR Missions) without the camera mod: its main.dol without the camera
    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return out.size() >= 0x100;
}

bool replacement(int number, const std::string& path, std::string& out) {
    Overlay& o = s_overlay[number & 1];
    if (!o.built) return false;
    std::string p = lower(path);
    while (!p.empty() && p[0] == '/') p.erase(0, 1);
    const auto it = o.byPath.find(p);
    if (it == o.byPath.end()) return false;
    const Replaced& r = o.files[it->second];
    out.resize(size_t(r.size));
    return readReplaced(r, 0, reinterpret_cast<u8*>(out.data()), u32(r.size));
}

std::string replacedBy(int number, const std::string& path) {
    Overlay& o = s_overlay[number & 1];
    if (!o.built) return {};
    std::string p = lower(path);
    while (!p.empty() && p[0] == '/') p.erase(0, 1);
    const auto it = o.byPath.find(p);
    if (it == o.byPath.end()) return {};
    const int m = o.files[it->second].mod;
    return m >= 0 && size_t(m) < s_mods.size() ? s_mods[size_t(m)].name : std::string();
}

}  // namespace rt::filemods

// The 60 FPS cutscene routes (cut60_route.cpp) are linked into the PAL module only; elsewhere the two
// calls this file and hw.cpp make do nothing
#if !defined(MGSTT_REGION_PAL)
namespace rt {
void cut60Mount(unsigned, u64, bool) {}
void cut60Transfer(u64, const u8*, u32) {}
}  // namespace rt
#endif

// The PT-BR CG60 demo.dat's 60-pose pre-intro (demo50a's route 06007BA0 -> 0604975F) is broken: the
// green views, the SDV in teal, the swim's lit surface and distortion missing, all in the dark fog (tested on the English and
// -pt30: right with the disc's demo.dat). While demo50a is the stage the gate is unmounted - its select then gives
// the original demo, which is in the same file (the CG60 demo.dat is the disc's with the 60-pose ones after it) - and
// mounted again after. MGSTT_PREINTRO_CG60=1: the 60-pose pre-intro as before.
namespace rt {
void cut60PreIntroOriginal(bool preIntro) {
    static const bool keep = rt::envGet("MGSTT_PREINTRO_CG60") && atoi(rt::envGet("MGSTT_PREINTRO_CG60")) != 0;
    static bool off = false;
    if (keep || !filemods::s_cut60Mounted.load() || preIntro == off) return;
    off = preIntro;
    cut60Mount(unsigned(filemods::s_cut60Disc.load()), filemods::s_cut60Base.load(), !preIntro);
    logf("cut60", "pre-intro: the CG60 demo.dat's %s",
         preIntro ? "60-pose demo50a left out (the disc's own)" : "cutscenes back");
}
}  // namespace rt

#include "vr_missions.inc"  // (VR Missions)
