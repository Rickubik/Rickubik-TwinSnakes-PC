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
#include "../../config/addresses.h"
#include "file_mods_internal.h"

// The 60 FPS cutscene routes (cut60_route.cpp) are linked into the PAL module only; elsewhere the two
// calls this file and hw.cpp make do nothing
#if !defined(MGSTT_REGION_PAL)
namespace rt {
void cut60Mount(unsigned, u64, bool) {}
void cut60Transfer(u64, const u8*, u32) {}
}  // namespace rt
#endif

namespace rt::filemods {
// the PT-BR CG60 demo.dat's mount (file_mods build), for cut60PreIntroOriginal
std::atomic<int> s_cut60Disc{-1};
std::atomic<u64> s_cut60Base{0};
std::atomic<bool> s_cut60Mounted{false};

std::mutex s_mutex;  // the list (menu) against the drive's reads
namespace {
std::string
    s_bootDol;  // (setBootDol) the mod whose program the game started with, and that program's hash (0: the disc's)
u64 s_bootProgram = 0;

}  // namespace
std::vector<ModFolder> s_mods;
namespace {
Overlay s_overlay[2];
bool s_started = false, s_changed = false;

}  // namespace
std::vector<size_t> s_replacing;  // per mod: files replaced on the disc last built

std::vector<DeathCall> s_death[2];
DeathDraw s_draw;
namespace {
u64 nowMs() {
    return u64(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

}  // namespace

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
namespace {
// the draw, written into the FST in the game's memory (only where it still names one of the two places)
void deathCallDraw(int number) {
    auto& calls = s_death[number & 1];
    if (calls.empty()) return;
    const u32 fst = peekGuest32(addr::kFileTable);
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

}  // namespace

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
void put32(u8* p, u32 v) { p[0] = u8(v >> 24), p[1] = u8(v >> 16), p[2] = u8(v >> 8), p[3] = u8(v); }
namespace {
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

constexpr const char* kNinjaMod = "ps1-ninja-voices";

void scan() {
    s_mods.clear();
    const fs::path dir = pathOf(modsDir());
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return;
    const auto off = offList();
    std::string voices, scenes, dub;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (!e.is_directory(ec)) continue;
        ModFolder m;
        m.name = u8str(e.path().filename());
        if (m.name.empty() || m.name[0] == '.') continue;
        if (lower(m.name) == voicepack::kFolder) {  // (not files of the disc's: AUDIO > PSX AUDIO MOD)
            voices = u8str(e.path());
            continue;
        }
        if (lower(m.name) == kSceneRemakeFolder) {  // (nor these: past demo.dat's end, mountScenes)
            scenes = u8str(e.path());
            continue;
        }
        m.on = std::find(off.begin(), off.end(), m.name) == off.end();
        if (lower(m.name) == "vr-missions") {
            if (vrMissionsOff()) m.on = false;  // (countertest)
            if (fs::is_regular_file(e.path() / "vr" / "missions.txt", ec)) m.vr = e.path() / "vr";
            s_mods.push_back(std::move(m));
            continue;
        }
        // a language's mod (lang-<code>): on only while that language is chosen
        if (lower(m.name).rfind("lang-", 0) == 0) m.on = m.on && lower(m.name).substr(5) == settings::get().language;
        // a dub's mod (voice-<code>): on only with its language chosen (GAME > Language) and the
        // dub chosen too (AUDIO > Voices; voice-es: the PlayStation game's Spanish dub, with Spanish)
        if (lower(m.name).rfind("voice-", 0) == 0) {
            const std::string code = lower(m.name).substr(6);
            // (the PSX Spanish dub chosen in the Voice option, whatever the menu's language)
            m.on = m.on && code == settings::get().voiceLanguage;
            m.scenes = fs::is_regular_file(e.path() / "scenes.idx", ec);
            if (m.on && m.scenes) dub = u8str(e.path());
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
        std::set<std::string> langOwn;  // a language's file stays ahead of the region's one
        auto collect = [&](const fs::path& root, std::map<std::string, fs::path>& into, bool skipDiscs) {
            for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
                 it != fs::recursive_directory_iterator(); it.increment(ec)) {
                if (ec) break;
                if (!it->is_regular_file(ec)) continue;
                std::string rel = lower(u8str(fs::relative(it->path(), root, ec).generic_u8string()));
                if (rel.empty()) continue;
                if (m.scenes && (rel == "scenes.idx" || rel == "scenes.bin" || rel == "scenes.cap"))
                    continue;  // (not the disc's)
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
                    if (langOwn.count(std::to_string(reinterpret_cast<uintptr_t>(&into)) + "|" + rel))
                        continue;  // (the folder's order is the file system's)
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
                const std::string ownKey = std::to_string(reinterpret_cast<uintptr_t>(&into)) + "|" + rel;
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
    // the PSX voices with a switch per character: MGSTT_VOICE_PACK=0 leaves them out. The Ninja's mod of before is one of
    // its switches (init): its files stay out
    static const bool voicesOff = rt::envGet("MGSTT_VOICE_PACK") && !strcmp(rt::envGet("MGSTT_VOICE_PACK"), "0");
    voicepack::found(voicesOff ? std::string() : voices);
    if (voicepack::installed())
        for (auto& m : s_mods)
            if (lower(m.name) == kNinjaMod) m.on = false;
    static const bool dubOff = rt::envGet("MGSTT_DUB_SCENES") && !strcmp(rt::envGet("MGSTT_DUB_SCENES"), "0");
    sceneSoundDub(voicesOff || dubOff ? std::string() : dub);
    sceneRemakeFound(scenes);
    // a language's mod (lang-<code>, the translation itself) after the others: a mod made
    // for that language (PS1 voices with its text, lang-<code>/ inside) replaces the same file
    std::sort(s_mods.begin(), s_mods.end(), [](const ModFolder& a, const ModFolder& b) {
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

}  // namespace

void init() {
    std::lock_guard lk(s_mutex);
    scan();
    // the Ninja's voices of before the switch per character, on: his switch on, the mod's folder put away
    if (voicepack::installed()) {
        const auto off = offList();
        for (const auto& m : s_mods) {
            if (lower(m.name) != kNinjaMod || std::find(off.begin(), off.end(), m.name) != off.end()) continue;
            settings::Settings& s = settings::get();
            if (!voicepack::listed(s.ps1Voices, "ninja")) s.ps1Voices = voicepack::switched(s.ps1Voices, "ninja", true);
            if (s.voiceLanguage == "en") s.voiceLanguage.clear();
            s.modsOff += (s.modsOff.empty() ? "" : "|") + m.name;
            settings::save();
            logf("mods", "%s: now the Ninja's switch in AUDIO > PSX AUDIO MOD", m.name.c_str());
            break;
        }
    }
    voicesWanted();
    if (s_mods.empty()) return;
    std::string l;
    for (const auto& m : s_mods)
        l +=
            (l.empty() ? "" : ", ") + m.name + " (" + (m.on ? "on, " : "off, ") + std::to_string(m.count()) + " files)";
    logf("mods", "file mods in %s: %s", modsDir().c_str(), l.c_str());
    for (const auto& m : s_mods)
        if (m.name == "ps1-soundtrack" && !m.files.count("shared/audio/stream/0004l"))
            logf("mods",
                 "ps1-soundtrack: only the pieces of music that are each disc's own: the ones of both discs (the "
                 "Cargo Dock's, the alert's) are not in this pack and stay the game's");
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

bool has(const std::string& name, const std::string& path) {
    std::lock_guard lk(s_mutex);
    return std::any_of(s_mods.begin(), s_mods.end(),
                       [&](const ModFolder& m) { return m.name == name && m.files.count(lower(path)); });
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

void voicesWanted() {
    const settings::Settings& s = settings::get();
    voicepack::want(s.voiceLanguage == "en-psx"                          ? voicepack::Mode::All
                    : s.voiceLanguage == "es" || s.voiceLanguage == "en" ? voicepack::Mode::None
                                                                         : voicepack::Mode::List,
                    s.ps1Voices);
}
void voicesTick() { followVoices(s_overlay[discNumber() & 1], true); }
std::string voiceFileAt(int number, u64 off) {
    const Overlay& o = s_overlay[number & 1];
    return o.voices ? o.voices->fileAt(off) : std::string();
}
u32 fileLength(int number, const std::string& path, u32 length) {
    const Overlay& o = s_overlay[number & 1];
    return o.voices && lower(path) == "shared/vox.dat" ? std::min(length, o.voices->voxSize()) : length;
}

bool changedSinceStart() { return s_changed; }
bool characterOn() { return s_characterOn.load(); }
void characterChanged() {
    std::lock_guard lk(s_mutex);
    if (!s_started) s_overlay[0].built = s_overlay[1].built = false;
}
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
        if (voicepack::installed()) sig += voicepack::kFolder;
        if (sceneRemakeInstalled()) sig += kSceneRemakeFolder;
        return sig;
    };
    const std::string before = signature();
    scan();
    if (signature() != before) s_overlay[0].built = s_overlay[1].built = false;
}
void gameStarted() { s_started = true; }
unsigned long long signature(int number) {
    std::lock_guard lk(s_mutex);
    const Overlay& o = s_overlay[number & 1];
    return (o.built ? o.signature : signatureNow()) ^ s_bootProgram;
}
void stateLoaded() {
    std::lock_guard lk(s_mutex);
    for (Overlay& o : s_overlay) o.voicesTold = false;
    s_draw.mod = -1;  // (the death call in that table: drawn again)
}

bool read(disc::Image& img, int number, u64 off, void* dst, u32 len) {
    Overlay& o = s_overlay[number & 1];
    // (what the VR Missions' stages and their music go by is of the disc in the drive: made again as the discs change)
    static int in = -1;
    if (std::exchange(in, number) != number) o.built = false;
    if (!o.built || o.img != &img || o.imgSize != img.size()) {
        // The game started from its second disc: what the VR Missions have from the first alone - the heliport, its sound
        // bank - is taken from that disc's image once, as if it had been in the drive
        static bool first = false;
        const bool ours = [] {
            std::lock_guard lk(s_mutex);
            return std::any_of(s_mods.begin(), s_mods.end(), [](const ModFolder& m) { return m.on && !m.vr.empty(); });
        }();
        if (number == 0) first = true;
        else if (ours && !std::exchange(first, true)) {
            std::string why;
            if (const auto other = discPath(0).empty() ? nullptr : disc::open(discPath(0), why)) {
                Overlay there;
                build(there, *other, 0);
                logf("vr", "started from the second disc: the heliport taken from the first one's image");
            }
        }
        build(o, img, number);
        s_audioFor[number & 1] = nullptr;
    }
    if (!s_audioFor[number & 1] || s_audioImgSize[number & 1] != img.size()) audioSpansBuild(o, img, number);
    s_lastAudioKind = audioKindAt(number, off);
    if (o.files.empty() && o.patches.empty() && !o.voices) return img.read(off, dst, len);
    deathCallRead(number, off, len);
    u8* d = static_cast<u8*>(dst);
    const u64 from = off, end = off + len;
    bool ok = true;
    const u64 last = end;
    while (off < last) {
        u32 n;
        u64 end = last;
        if (o.voices) {
            if ((n = o.voices->read(off, d, u32(last - off), ok)) != 0) {
                off += n;
                d += n;
                continue;
            }
            end = std::min(end, o.voices->next(off));  // (up to the next place of theirs)
        }
        if (off >= kVirtualBase) {
            // the replaced file there (by offset), or zeros up to the next one
            auto it = std::upper_bound(o.files.begin(), o.files.end(), off,
                                       [](u64 a, const Replaced& r) { return a < r.voff; });
            const Replaced* r = it == o.files.begin() ? nullptr : &*(it - 1);
            if (r && off < r->voff + r->size) {
                n = u32(std::min<u64>(end, r->voff + r->size) - off);
                const u64 at = codecRemap(img, *r, off - r->voff, n);  // (stale call places of a replaced codec.dat)
                ok &= r->disc ? img.read(r->origOff + at, d, n) : readReplaced(*r, at, d, n);
                ptbrSavePrompt(*r, at, d, n);  // (Mei Ling's save prompt: the Spanish pair in Portuguese)
                if (r->scenes) sceneRemakeCaptions(at, d, n);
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
            followVoices(o, false);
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
    for (const Patch& p : o.patches)
        for (u32 i = 0; i < sizeof p.bytes; i++)
            if (p.off + i >= from && p.off + i < end) static_cast<u8*>(dst)[p.off + i - from] = p.bytes[i];
    return ok;
}

void setBootDol(const std::string& modName, const std::string& program) {
    s_bootDol = modName;
    s_bootProgram = XXH3_64bits(program.data(), program.size());
}
const std::string& bootDol() { return s_bootDol; }
bool cameraModThere() {
    std::lock_guard lk(s_mutex);
    return std::any_of(s_mods.begin(), s_mods.end(), [](const ModFolder& m) { return !m.dol.empty(); });
}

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

namespace rt::filemods {
bool vrMissionsOff() {  // MGSTT_VR_MISSIONS=0: left out (the game as without it)
    static const bool off = rt::envGet("MGSTT_VR_MISSIONS") && !strcmp(rt::envGet("MGSTT_VR_MISSIONS"), "0");
    return off;
}
bool vrMissionsOn() { return vr::on(); }
// a stage is asked for: with the second disc in the drive, whose the lines of the lent sound bank are (mountVrBank)
void vrStageAsked(const std::string& stage) {
    const bool ours = stage == vr::kStageNames[0] || stage == vr::kStageNames[1];
    std::lock_guard lk(s_mutex);
    const u32 fst = peekGuest32(addr::kFileTable);
    if (s_lent.empty() || fst < 0x80000000u || fst >= 0x82000000u) return;
    const u32 names = fst + peekGuest32(fst + 8) * 12;
    for (const Lent& l : s_lent) {
        const u32 e = fst + l.entry * 12, digits = names + l.name + 4;  // (bank017.spd)
        if (names < fst || digits >= 0x82000000u || (peekGuest32(e) & 0xFFFFFF) != l.name) return;
        wr32(e + 4, ours ? l.vrOff : l.off);
        wr32(e + 8, ours ? l.vrSize : l.size);
        for (u32 i = 0; i < 3; i++) wr8(digits + i, u8((ours ? "002" : "017")[i]));
    }
    if (ours) logf("vr", "the heliport's sound bank, from the first disc");
}
// the game told 32 MiB while it is on (the port maps them anyway): the next stage loads while this one is still there
bool vrMissionsMem32() {
    static const bool no = rt::envGet("MGSTT_VR_MEM32") && !strcmp(rt::envGet("MGSTT_VR_MEM32"), "0");
    return vr::on() && !no;
}

}  // namespace rt::filemods
