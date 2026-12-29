// Texture packs in Dolphin's format. Aurora does the work (lib/gfx/texture_replacement.cpp):
// it names each texture the game loads like Dolphin does - tex1_<w>x<h>[_m]_<XXH64 of the
// level-0 data>[_<XXH64 of the palette range it uses>]_<GX format>[_arb] - looks the name up in
// the registered folders (.dds or .png, _mipN files, "$" wildcards), and streams the files in on
// worker threads (a 64-pixel mip tail first, then the full texture). The bridge hands it each
// texture's guest memory (gx_bridge.cpp, LOAD_TEXOBJ), so the hashes match Dolphin's.
#include "game_id.h"
#include "mods.h"

#if defined(_WIN32)
#include <windows.h>
#endif

#include "os.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_stdinc.h>
#include <dolphin/gx/GXEnum.h>
#include <dolphin/gx/GXStruct.h>
#include <SDL3/SDL_timer.h>
#include <aurora/texture.hpp>
#include <cstring>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include "runtime.h"
#include "settings.h"
#include "vr/vr.h"

// Aurora internals (lib/gx/texture.hpp, which needs Aurora's private include paths): the same
// definition, so the replacement counters can be logged.
namespace aurora::gx {
struct TextureStats {
    uint64_t uploadBytes = 0;
    uint64_t hashedBytes = 0;
    uint64_t objectHits = 0;
    uint64_t contentHits = 0;
    uint64_t replacementHits = 0;
    uint64_t misses = 0;
    uint64_t evictions = 0;
    uint64_t contentCacheBytes = 0;
    uint64_t contentCacheEntries = 0;
    uint64_t copyCacheBytes = 0;
    uint64_t copyCacheEntries = 0;
    uint64_t copyCacheHits = 0;
    uint64_t copyCacheMisses = 0;
    uint64_t copyCacheEvictions = 0;
    uint64_t currentCopyBytes = 0;
    uint64_t pendingLoads = 0;
    uint64_t publishes = 0;
    uint64_t publishBytes = 0;
};
const TextureStats& texture_stats() noexcept;
}  // namespace aurora::gx

namespace rt::gfx {
bool remakeWillPlay();  // (intro4k.cpp: the PSX boot's remake plays in this run)
}

namespace rt::mods {
namespace fs = std::filesystem;

namespace {

fs::path u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string str(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}
bool ieq(const std::string& a, const char* b) {
    size_t i = 0;
    for (; i < a.size() && b[i]; i++)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return i == a.size() && !b[i];
}

// texture pack folder names, in the order a folder holding more than one is taken
constexpr const char* kPackIds[] = {MGSTT_GAME_ID, "GGS", "GGSPA4", "GGSEA4", "GGSJA4"};

bool automated() { return envFlag("MGSTT_BACKGROUND") || envFlag("MGSTT_HEADLESS") || rt::envGet("MGSTT_INPUT"); }

std::vector<PackInfo> s_packs;
std::vector<aurora::texture::ReplacementGroup> s_groups;
bool s_aurora = false;  // Aurora is up (textures can be registered)
bool s_packsHidden = false;  // hidden by the hotkey (toggleTexturesShown)

void showPacks(bool show) {
    if (s_packsHidden == !show) return;
    s_packsHidden = !show;
    // (packs register at priority 0, the button prompts at 1000)
    aurora::texture::set_replacement_priority_floor(show ? INT32_MIN : 1);
}

// the textures root this run uses ("" = none)
std::string texturesRoot() {
    if (const char* d = rt::envGet("MGSTT_TEXTURES_DIR")) return d;
    if (automated() && !envFlag("MGSTT_TEXTURES")) return {};
    return texturesDir();
}

void unload() {
    for (auto& g : s_groups) aurora::texture::unregister_replacements(g);
    aurora::texture::clear_prefetched_replacements();
    s_groups.clear();
    s_packs.clear();
}

extern std::vector<aurora::texture::ReplacementGroup> s_texMods;

void load() {
    unload();
    // (the texture mods come back right after, loadTexMods(): the packs' prefetch must not read them all too)
    for (auto& g : s_texMods) aurora::texture::unregister_replacements(g);
    s_texMods.clear();
    // MGSTT's own textures folder (Dolphin's rules), then the folder chosen in the menu
    std::vector<std::pair<std::string, bool>> dirs;  // pack folder, chosen
    if (const std::string root = texturesRoot(); !root.empty())
        for (const std::string& dir : packFolders(root)) dirs.emplace_back(dir, false);
    if (const std::string& chosen = settings::get().texturesFolder; !chosen.empty()) {
        std::string pack;
        if (textureFolderKind(chosen, &pack) == FolderKind::Missing)
            logf("mods", "texture folder %s: not found", chosen.c_str());
        else dirs.emplace_back(pack, true);
    }
    for (size_t i = 0; i < dirs.size(); i++) {
        const auto& [dir, chosen] = dirs[i];
        bool seen = false;  // (the chosen folder may be MGSTT's own pack)
        for (size_t j = 0; j < i; j++) seen |= ieq(dirs[j].first, dir.c_str());
        if (seen) continue;
        auto group = aurora::texture::load_replacement_directory(u8(dir));
        PackInfo info{dir, group.registrations.size(), chosen};
        logf("mods", "texture pack %s: %zu textures%s", dir.c_str(), info.textures, chosen ? " (chosen folder)" : "");
        s_groups.push_back(std::move(group));
        s_packs.push_back(std::move(info));
    }
    // Prefetch (Dolphin's "Prefetch Custom Textures", the player's setting there too): the packs'
    // textures read into memory by Aurora's texture workers, up to half the RAM as Dolphin does;
    // a texture then appears sharp the first time it is used (no preview while it loads from disk).
    // The game waits for it at startup (gx_bridge.cpp precompileShaders).
    if (settings::get().prefetchTextures && !s_packs.empty()) {
#if defined(_WIN32)
        MEMORYSTATUSEX ms{};
        ms.dwLength = sizeof ms;
        const u64 budget = GlobalMemoryStatusEx(&ms) ? ms.ullTotalPhys / 2 : (u64(4) << 30);
#else
        const long pages = sysconf(_SC_PHYS_PAGES), pageSize = sysconf(_SC_PAGESIZE);
        const u64 budget = pages > 0 && pageSize > 0 ? u64(pages) * u64(pageSize) / 2 : (u64(4) << 30);
#endif
        aurora::texture::prefetch_replacements(budget);
    }
}

// texture mods over everything else: userDir/texmods/<mod>/hd with the HD packs on,
// .../native with them off, each on by its own setting (the Solid Pliskin face: face_pliskin).
// Priority 100: over every pack (0) whatever its order, under the button prompts (1000).
std::vector<aurora::texture::ReplacementGroup> s_texMods;
std::atomic<bool> s_hudAccentsReady{false};

// a language's animated texture:
// texmods/lang-<code>/hd-anim/<texture name>.anim ("MGAN"; u32 width, height, frames, f32 frames a second, then the
// frames' RGBA), each frame registered in turn over the pack and the language's still pictures (priority 105)
struct TexAnim {
    std::string name;
    aurora::texture::TextureSourceKey key;
    u32 w = 0, h = 0, n = 0;
    float fps = 12.f;
    std::vector<std::uint8_t> frames;  // (u8 is a function in this namespace: the path helper)
    int cur = -1;
    aurora::texture::ReplacementRegistration reg;
};
std::vector<TexAnim> s_anims;

void unloadTexAnims() {
    for (TexAnim& a : s_anims)
        if (a.cur >= 0) aurora::texture::unregister_replacement(a.reg);
    s_anims.clear();
}

void loadTexAnims(const fs::path& dir) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (e.path().extension() != ".anim") continue;
        TexAnim a;
        a.name = str(e.path().stem());
        const auto key = aurora::texture::parse_replacement_filename(a.name + ".png");
        if (!key) {
            logf("mods", "animated texture %s: not a texture name", a.name.c_str());
            continue;
        }
        a.key = *key;
        FILE* f = fopen(str(e.path()).c_str(), "rb");
        if (!f) continue;
        char magic[4]{};
        u32 head[3]{};
        const bool ok = fread(magic, 1, 4, f) == 4 && (!memcmp(magic, "MGAN", 4) || !memcmp(magic, "R2AN", 4)) &&
                        fread(head, 4, 3, f) == 3 && fread(&a.fps, 4, 1, f) == 1 && head[0] && head[1] && head[2] &&
                        head[2] <= 512 && head[0] <= 4096 && head[1] <= 4096 && a.fps > 0.f && a.fps <= 120.f;
        if (ok) {
            a.w = head[0], a.h = head[1], a.n = head[2];
            a.frames.resize(size_t(a.w) * a.h * 4 * a.n);
            if (fread(a.frames.data(), 1, a.frames.size(), f) != a.frames.size()) a.frames.clear();
        }
        fclose(f);
        if (a.frames.empty()) {
            logf("mods", "animated texture %s: unreadable", a.name.c_str());
            continue;
        }
        logf("mods", "animated texture %s: %u frames of %ux%u at %.0f a second", a.name.c_str(), a.n, a.w, a.h,
             double(a.fps));
        s_anims.push_back(std::move(a));
    }
}

// once a frame (textureFrame, the GX thread drained): the frame of each animation for this moment
void tickTexAnims() {
    if (s_anims.empty()) return;
    const u64 ms = SDL_GetTicks();
    for (TexAnim& a : s_anims) {
        const int idx = int(u64(double(ms) * a.fps / 1000.0) % a.n);
        if (idx == a.cur) continue;
        if (a.cur >= 0) aurora::texture::unregister_replacement(a.reg);
        const size_t frame = size_t(a.w) * a.h * 4;
        aurora::texture::RawTextureReplacement r{.bytes = {a.frames.data() + frame * size_t(idx), frame},
                                                 .width = a.w,
                                                 .height = a.h,
                                                 .mipCount = 1,
                                                 .gxFormat = GX_TF_RGBA8_PC,
                                                 .label = "animated language texture"};
        a.reg = aurora::texture::register_replacement(a.key, r, {.priority = 105});
        a.cur = idx;
    }
}

struct FolderSwitch {
    const char* folder;
    bool on;
};
void ownTexMods(const settings::Settings& st, const FolderSwitch (&mods)[2], const fs::path& texmods) {
    for (const FolderSwitch& m : mods) {
        if (!m.on) continue;
        std::error_code ec;
        const fs::path dir = texmods / m.folder / (st.customTextures ? "hd" : "native");
        if (!fs::is_directory(dir, ec)) {
            logf("mods", "texture mod %s: %s not found", m.folder, str(dir).c_str());
            continue;
        }
        aurora::texture::ReplacementOptions o;
        o.priority = 100;
        auto g = aurora::texture::load_replacement_directory(dir, o);
        logf("mods", "texture mod %s (%s): %zu textures", m.folder, st.customTextures ? "hd" : "native",
             g.registrations.size());
        s_texMods.push_back(std::move(g));
    }
    // the Codec's faces (texmods/codec-4k: the game's pictures upscaled), with the HD textures on;
    // over our own 4x enlargement of them (subtitles_hd.cpp, priority -10)
    if (st.codecFaces > 0 && st.customTextures) {
        std::error_code ec;
        const char* folder = "codec-4k";
        const fs::path dir = texmods / folder / "hd";
        if (fs::is_directory(dir, ec)) {
            aurora::texture::ReplacementOptions o;
            o.priority = 100;
            o.immediate =
                true;  // (each mouth was the game's own, coarse, the first times it was shown: seen in the live call)
            auto g = aurora::texture::load_replacement_directory(dir, o);
            logf("mods", "texture mod %s: %zu textures", folder, g.registrations.size());
            s_texMods.push_back(std::move(g));
        } else {
            logf("mods", "texture mod %s: %s not found", folder, str(dir).c_str());
        }
    }
    // both on: the sheet they share (body and head in one texture) as one - the 1998 suit
    // with the Pliskin head block (texmods/snake-1998/hd-pliskin, native-pliskin), over both
    if (st.skin1998 && st.pliskinFace) {
        std::error_code ec;
        const fs::path dir = texmods / "snake-1998" / (st.customTextures ? "hd-pliskin" : "native-pliskin");
        if (fs::is_directory(dir, ec)) {
            aurora::texture::ReplacementOptions o;
            o.priority = 101;
            auto g = aurora::texture::load_replacement_directory(dir, o);
            logf("mods", "texture mods snake-1998 + pliskin-face: %zu textures", g.registrations.size());
            s_texMods.push_back(std::move(g));
        }
    }
}

void loadTexMods() {
    s_hudAccentsReady = false;
    for (auto& g : s_texMods) aurora::texture::unregister_replacements(g);
    s_texMods.clear();
    unloadTexAnims();
    if (!s_aurora) return;
    const settings::Settings& st = settings::get();
    const FolderSwitch mods[] = {{"pliskin-face", st.pliskinFace}, {"snake-1998", st.skin1998}};
    const std::string u = userDir();

    // they looked in the user folder's texmods only - the package keeps them in Data/texmods (MGSTT_TEXMODS_DIR, as the
    // language mods below): a Pliskin HD texture lookup failed under the PAL profile,
    // neither ever loaded. Now the same folder as the language mods (the user folder's when it is not set).
    const char* texmodsEnv = rt::envGet("MGSTT_TEXMODS_DIR");
    const fs::path texmods = texmodsEnv && *texmodsEnv ? u8(texmodsEnv) : u8(u) / "texmods";
    ownTexMods(st, mods, texmods);
    // a language's texture mod: texmods/lang-<code>/hd (its native/ with the HD
    // packs off, if it has one), on while that language is chosen - pictures with words in them that the
    // disc only has in English (the memory card list's area names: lang-pt-br, from
    // C9 art). MGSTT_TEXMODS_DIR: another texmods folder (tests).
    if (const std::string& code = st.language; !code.empty()) {
        std::error_code ec;
        const char* e = rt::envGet("MGSTT_TEXMODS_DIR");
        const fs::path base = (e && *e ? u8(e) : u8(u) / "texmods") / ("lang-" + code);
        fs::path dir = base / "hd";
        if (!st.customTextures && fs::is_directory(base / "native", ec) &&
            !(rt::envGet("MGSTT_TEX_NATIVE") && atoi(rt::envGet("MGSTT_TEX_NATIVE")) == 0))
            dir = base / "native";
        if (fs::is_directory(dir, ec)) {
            aurora::texture::ReplacementOptions o;
            o.priority = 100;
            auto g = aurora::texture::load_replacement_directory(dir, o);
            logf("mods", "texture mod lang-%s (%s): %zu textures", code.c_str(), str(dir.filename()).c_str(),
                 g.registrations.size());
            s_texMods.push_back(std::move(g));
        }
        loadTexAnims(base /
                     (st.customTextures || (rt::envGet("MGSTT_TEX_NATIVE") && atoi(rt::envGet("MGSTT_TEX_NATIVE")) == 0)
                          ? "hd-anim"
                          : "native-anim"));
    }
    // VR Missions' own (the converter's vr/textures): what has no words in it, in HD, shown and hidden with the packs; and its
    // words and briefings in the language now, HD or at the disc's size
    if (const std::string v = vr::folder(); !v.empty()) {
        const auto put = [&](const fs::path& dir, int priority) {
            std::error_code ec;
            if (!fs::is_directory(dir, ec)) return;
            aurora::texture::ReplacementOptions o;
            o.priority = priority;
            auto g = aurora::texture::load_replacement_directory(dir, o);
            logf("mods", "VR Missions' textures (%s): %zu", str(dir.lexically_relative(u8(v))).c_str(),
                 g.registrations.size());
            s_texMods.push_back(std::move(g));
        };
        const fs::path base = u8(v) / "textures";
        if (st.customTextures) put(base / "hd", 0);
        put(base / settings::languageNow() / (st.customTextures ? "hd" : "native"), 100);
    }
    const char* basePath = SDL_GetBasePath();
    if (!basePath) return;
    const fs::path art = u8(basePath) / "ui-reference";
    // with the HD packs off, our
    // pictures at the size of the disc's own texture (ui-reference/native/<folder>), never the 4x ones.
    // MGSTT_TEX_NATIVE=0: the HD pictures in both cases, as before.
    static const bool nativeOn = !rt::envGet("MGSTT_TEX_NATIVE") || atoi(rt::envGet("MGSTT_TEX_NATIVE")) != 0;
    const bool useNative = nativeOn && !st.customTextures;
    const auto add = [&](const fs::path& relative) {
        fs::path dir = art / relative;
        std::error_code ec;
        if (useNative && fs::is_directory(art / "native" / relative, ec)) dir = art / "native" / relative;
        if (!fs::is_directory(dir, ec)) return;
        aurora::texture::ReplacementOptions options;
        options.priority = 1100;
        // (words: the first time each came up it was in English for two frames, ALERT over the map's place among them)
        options.immediate = relative != fs::path("common");
        auto group = aurora::texture::load_replacement_directory(dir, options);
        logf("mods", "UI reference (%s%s): %zu textures", str(relative).c_str(),
             dir != art / relative ? ", native" : "", group.registrations.size());
        s_texMods.push_back(std::move(group));
    };
    const std::string language = settings::languageNow();
    // the proven 320x42 font, at original or HD resolution. The guest font remains untouched.
    // Keep source images and register/unregister together with the selected language.
    if (language == "pt-br" && !(rt::envGet("MGSTT_HUD_ACCENTS") && atoi(rt::envGet("MGSTT_HUD_ACCENTS")) == 0)) {
        const auto base = art / "hud-accents" / "pt-br";
        const auto name = "tex1_320x42_2028da19363b0c0d_019e9d5244a365be_8.png";
        std::error_code ec;
        if (fs::is_regular_file(base / "native" / name, ec) && fs::is_regular_file(base / "hd" / name, ec)) {
            aurora::texture::ReplacementOptions o;
            o.priority = 1300;
            auto group = aurora::texture::load_replacement_directory(base / (st.customTextures ? "hd" : "native"), o);
            const auto count = group.registrations.size();
            s_texMods.push_back(std::move(group));
            s_hudAccentsReady = count == 1;
            logf("mods", "HUD accents: %s, %zu exact replacement(s)", st.customTextures ? "HD" : "native", count);
        }
    }
    if (st.customTextures) {
        add("common");
        if (language == "pt-br") add("pt-br");
    } else if (useNative && language == "pt-br") {
        add("pt-br");  // the translation's words at the native size too
    }
    // the other languages' own words (Options' Scroll / Setting...), with
    // or without the HD packs (drawn at 4x)
    // English too (NEW GAME's YES / NO - the pack's line 0 is PT-BR's SIM / NAO)
    if (language != "pt-br" && !language.empty()) add(language);
    add(fs::path("map") / language);
    // the European disc's area name cards (C8, "Heliport" over its Japanese name in every language):
    // the name in the language, the Japanese gone
    add(fs::path("cards") / language);
    // Boss Survival's words (READY / FIGHT!,
    // RESULT, CLEAR TIMES, PAUSE, RETRY...: English in every language of the European disc) in the language, in the
    // game's techno face, with or without the HD packs. MGSTT_BOSS_LANG=0: English.
    if (!(rt::envGet("MGSTT_BOSS_LANG") && atoi(rt::envGet("MGSTT_BOSS_LANG")) == 0)) add(fs::path("boss") / language);
    // ("KONAMI COMPUTER ENTERTAINMENT JAPAN / APRESENTA" still shown with the PSX boot on -
    // it is the opening's own card, C8 379x39 182163dfe8190fcc, not the boot screen the covers) with the PSX boot
    // (the remake) playing, that card is transparent, over every language and the HD packs: the remake already has it.
    // MGSTT_KCEJ_CARD=1: the card as before.
    // (sooner with the PSX boot, right where that card was) psx-boot/<language>
    //: the KCEJ card's texture holds the Kojima line, the Kojima card transparent.
    // MGSTT_BOOT_KOJIMA=0: only the KCEJ card hidden, as the.
    if (gfx::remakeWillPlay() && !(rt::envGet("MGSTT_KCEJ_CARD") && atoi(rt::envGet("MGSTT_KCEJ_CARD")) == 1)) {
        fs::path dir = art / "psx-boot";
        std::error_code ec;
        if (!(rt::envGet("MGSTT_BOOT_KOJIMA") && atoi(rt::envGet("MGSTT_BOOT_KOJIMA")) == 0) &&
            fs::is_directory(dir / language, ec))
            dir /= language;
        if (fs::is_directory(dir, ec)) {
            aurora::texture::ReplacementOptions options;
            options.priority = 1200;
            auto group = aurora::texture::load_replacement_directory(dir, options);
            logf("mods", "PSX boot on: the opening's KONAMI COMPUTER ENTERTAINMENT JAPAN card %s (%zu textures)",
                 dir.filename() == "psx-boot" ? "hidden" : "holds A Hideo Kojima Game, that card hidden",
                 group.registrations.size());
            s_texMods.push_back(std::move(group));
        }
    }
}

std::string s_dataArg;  // --data=<folder> (setDataDir)
std::string s_dataNote;  // the data folder given and by what, for the session log (userDirNote)
bool s_dataGiven = false;  // userDir is that folder

// The data folder given from outside (--data, else the launcher's MGSTT_DATA), made if
// missing; "" if none (or it cannot be made: then the usual folder, said in the log)
std::string givenDataDir() {
    std::string d = s_dataArg;
    const char* from = "--data";
    if (d.empty()) {
        if (const char* supplied = rt::envGet("MGSTT_DATA"); supplied && *supplied) {
            d = supplied;
            from = "MGSTT_DATA";
        }
    }
    if (d.empty()) return {};
    std::error_code ec;
    fs::create_directories(u8(d), ec);
    if (!fs::is_directory(u8(d), ec)) {
        s_dataNote = "user folder: cannot make " + d + " (" + from + "): the usual one instead";
        return {};
    }
    if (d.back() != '\\' && d.back() != '/') d += MGSTT_SLASH;
    s_dataNote = "user folder: " + d + " (" + from + ")";
    s_dataGiven = true;
    return d;
}

}  // namespace

void setDataDir(const std::string& dir) { s_dataArg = dir; }
bool dataDirGiven() {
    userDir();
    return s_dataGiven;
}

namespace {
namespace fs = std::filesystem;
std::string s_userDirNote;  // what portableDir found or did, for the session log (userDirNote)
bool s_portable = false;

std::string utf8(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}
fs::path u8path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

// A new portable folder takes over a previous install's small files: settings.ini and input.json
// from %APPDATA%\MGSTT (with its texture packs kept where they are, as the textures folder),
// and the memory card from saves\ in the program's or the working folder (where 1.0 kept it).
// Copies: the old ones stay.
void migrate(const fs::path& user, const fs::path& appData, const fs::path& base) {
    std::error_code ec;
    std::string copied;
    auto note = [&](const char* what) { copied += copied.empty() ? what : std::string(", ") + what; };
    if (!fs::exists(user / "settings.ini", ec) && fs::exists(appData / "settings.ini", ec)) {
        std::string text;
        if (FILE* f = os::openFile(appData / "settings.ini", "rb")) {
            char buf[4096];
            for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
            fclose(f);
        }
        const fs::path packs = appData / "textures";
        if (fs::is_directory(packs / MGSTT_GAME_ID, ec) || fs::is_directory(packs / "GGS", ec)) {
            const std::string key = "\ntextures_folder=";
            const size_t at = text.rfind(key), v = at + key.size();
            const bool unset = at == std::string::npos || v >= text.size() || text[v] == '\r' || text[v] == '\n';
            if (unset) {
                text += "\ntextures_folder=" + utf8(packs) + "\n";  // (a later line wins)
                note("texture packs (left in place)");
            }
        }
        if (FILE* f = os::openFile(user / "settings.ini", "wb")) {
            fwrite(text.data(), 1, text.size(), f);
            fclose(f);
            note("settings");
        }
    }
    if (!fs::exists(user / "input.json", ec) && fs::exists(appData / "input.json", ec) &&
        fs::copy_file(appData / "input.json", user / "input.json", ec))
        note("controls");
    if (!fs::exists(user / "saves" / MGSTT_CARD_FILE, ec))
        for (const fs::path& dir : {base, fs::current_path(ec)}) {
            const fs::path card = dir / "saves" / MGSTT_CARD_FILE;
            if (dir.empty() || !fs::exists(card, ec)) continue;
            fs::create_directories(user / "saves", ec);
            if (fs::copy_file(card, user / "saves" / MGSTT_CARD_FILE, ec)) {
                note("memory card");
                break;
            }
        }
    if (!copied.empty()) s_userDirNote += "; copied from the previous install: " + copied;
}

// Windows: portable. A folder named "user" next to MGSTT.exe (the release zip has one) holds
// settings, the memory card, save states, session logs, the shader cache, texture packs and
// codes, so the whole program folder can live anywhere (a NAS, a USB stick). Without
// one, an existing %APPDATA%\MGSTT (an install from before) stays in use; a new install gets
// the user folder, or %APPDATA%\MGSTT where the program's folder cannot be written.
std::string portableDir() {
    const char* baseUtf8 = SDL_GetBasePath();
    if (!baseUtf8 || !*baseUtf8) return {};
    const fs::path base = u8path(baseUtf8);
    const fs::path user = base / "user";
    fs::path appData;
#if defined(_WIN32)
    if (const wchar_t* a = _wgetenv(L"APPDATA"); a && *a) appData = fs::path(a) / "MGSTT";
#else
    if (const char* a = getenv("XDG_DATA_HOME"); a && *a) appData = fs::path(a) / "MGSTT";
    else if (const char* h = getenv("HOME"); h && *h) appData = fs::path(h) / ".local/share/MGSTT";
#endif
#if !defined(_WIN32)
    // an AppImage: its folder is read-only, or a fresh copy each start (--appimage-extract-and-run): the player's
    // folder, always
    if (const char* image = getenv("APPIMAGE"); image && *image) {
        s_userDirNote = "user folder: " + utf8(appData) + " (AppImage)";
        return {};
    }
#endif
    std::error_code ec;
    bool fresh = false;
    if (!fs::is_directory(user, ec)) {
        if (!appData.empty() && fs::is_directory(appData, ec)) {
            s_userDirNote = "user folder: " + utf8(appData) +
                            " (an existing install; a folder named user next to MGSTT.exe makes it portable)";
            return {};
        }
        if (!fs::create_directory(user, ec)) {
            s_userDirNote = "user folder: cannot create " + utf8(user) + " (" + ec.message() + "): " + utf8(appData);
            return {};
        }
        fresh = true;
    }
    s_portable = true;
    s_userDirNote = "user folder: " + utf8(user) + " (portable)";
    if (!appData.empty() && (fresh || !fs::exists(user / "settings.ini", ec))) migrate(user, appData, base);
    return utf8(user) + MGSTT_SLASH;
}
}  // namespace

bool portable() {
    userDir();
    return s_portable;
}
std::string userDirNote() {
    userDir();
    return s_dataNote.empty() ? s_userDirNote : s_dataNote;
}

std::string userDir() {
    static const std::string dir = [] {
        std::string d = givenDataDir();
        if (!d.empty()) return d;
        if (d = portableDir(); !d.empty()) return d;
        if (char* p = SDL_GetPrefPath(nullptr, "MGSTT")) {
            d = p;
            SDL_free(p);
        }
        return d;
    }();
    return dir;
}

std::string texturesDir() {
    const std::string u = userDir();
    return u + "textures" MGSTT_SLASH;
}

std::vector<std::string> packFolders(const std::string& root) {
    std::vector<std::string> out;
    std::error_code ec;
    const fs::path r = u8(root);
    if (!fs::is_directory(r, ec)) return out;
    auto add = [&](const fs::path& p) {
        const std::string s = str(p.lexically_normal());
        for (const auto& o : out)
            if (ieq(o, s.c_str())) return;
        out.push_back(s);
    };
    // this region's folder, else the game's own one (GGS), else another region's: a texture
    // has the same hash on every disc that has it (an Europe pack's 3D textures are the USA's too)
    for (const char* id : kPackIds)
        if (fs::is_directory(r / id, ec)) {
            add(r / id);
            break;
        }
    // marker files: <root>/<pack>/.../GGSEA4.txt (or GGS.txt, all.txt) claims <root>/<pack>
    for (fs::recursive_directory_iterator it(r, fs::directory_options::skip_permission_denied, ec), end; it != end;
         it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        const std::string name = str(it->path().filename());
        if (!ieq(name, MGSTT_GAME_ID ".txt") && !ieq(name, "GGS.txt") && !ieq(name, "all.txt")) continue;
        const fs::path rel = it->path().lexically_relative(r);
        if (std::distance(rel.begin(), rel.end()) < 2) continue;  // a marker in the root itself
        add(r / *rel.begin());
    }
    return out;
}

FolderKind textureFolderKind(const std::string& dir, std::string* packDir) {
    std::error_code ec;
    if (dir.empty() || !fs::is_directory(u8(dir), ec)) return FolderKind::Missing;
    fs::path p = u8(dir).lexically_normal();
    if (!p.has_filename() && p != p.root_path()) p = p.parent_path();  // (a trailing separator)
    const auto found = [&](const fs::path& pack, FolderKind kind) {
        if (packDir) *packDir = str(pack);
        return kind;
    };
    const std::string name = str(p.filename());
    for (const char* id : kPackIds)
        if (ieq(name, id)) return found(p, FolderKind::Pack);
    for (const char* id : kPackIds)
        if (fs::is_directory(p / id, ec)) return found(p / id, FolderKind::HoldsPack);
    return found(p, FolderKind::Other);
}

void texturesInit() {
    s_aurora = true;
    if (settings::get().customTextures) load();
    loadTexMods();
}

bool hudAccentsReady() { return s_hudAccentsReady.load(); }
void reloadTexMods() { loadTexMods(); }

void setTexturesEnabled(bool on) {
    if (!s_aurora) return;
    showPacks(true);
    if (on) load();
    else unload();
    loadTexMods();  // (the face: its HD or its native picture)
}

// The hotkey (hotkey_toggle_textures, Dolphin's "Toggle Custom Textures"): the packs hidden or
// shown again at once, to compare. Aurora patch 0029 ignores registrations below a priority
// floor: the packs' 0 while the button prompts (1000) stay; nothing is unloaded and prefetched
// textures stay in memory. With custom textures off in the settings it turns them on (loads).
std::string toggleTexturesShown() {
    if (!s_aurora) return "TEXTURE PACKS: NOT AVAILABLE";
    settings::Settings& s = settings::get();
    if (!s.customTextures) {
        s.customTextures = true;
        settings::save();
        setTexturesEnabled(true);
        logf("mods", "texture packs: turned on by the hotkey");
        return s_packs.empty() ? "NO TEXTURE PACK FOUND" : "TEXTURE PACKS ON";
    }
    if (s_packs.empty()) return "NO TEXTURE PACK FOUND";
    showPacks(s_packsHidden);
    logf("mods", "texture packs %s by the hotkey", s_packsHidden ? "hidden" : "shown");
    return s_packsHidden ? "TEXTURE PACKS OFF" : "TEXTURE PACKS ON";
}

bool texturesHidden() { return s_packsHidden; }

void reloadTextures() {
    if (s_aurora && settings::get().customTextures) load();
    loadTexMods();
}

const std::vector<PackInfo>& loadedPacks() { return s_packs; }

std::string findPackFile(const std::string& name) {
    std::error_code ec;
    for (const PackInfo& p : s_packs)
        for (fs::recursive_directory_iterator it(u8(p.path), fs::directory_options::skip_permission_denied, ec), end;
             it != end; it.increment(ec)) {
            if (ec) break;
            if (it->is_regular_file(ec) && ieq(str(it->path().filename()), name.c_str())) return str(it->path());
        }
    return {};
}

size_t loadedTextureCount() {
    size_t n = 0;
    for (const auto& p : s_packs) n += p.textures;
    return n;
}

namespace {
u64 s_hits = 0, s_published = 0, s_publishedBytes = 0, s_pending = 0;
}

void textureFrame(bool ended) {
    if (!ended) tickTexAnims();
    if (!ended && vr::folderIsNew())
        loadTexMods();  // (the disc, and VR Missions with it, is mounted after the textures' start)
    if (s_packs.empty()) return;
    const auto& st = aurora::gx::texture_stats();  // (the GX thread is drained by now)
    if (!ended) {
        s_hits += st.replacementHits;
    } else {
        s_published += st.publishes;
        s_publishedBytes += st.publishBytes;
        s_pending = st.pendingLoads;
    }
}

std::string textureStats() {
    char b[160];
    snprintf(b, sizeof b, "replacements: %llu bound, %llu loaded (%llu MiB), %llu loading", (unsigned long long)s_hits,
             (unsigned long long)s_published, (unsigned long long)(s_publishedBytes >> 20),
             (unsigned long long)s_pending);
    return b;
}

}  // namespace rt::mods
