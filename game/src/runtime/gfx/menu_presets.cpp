// The settings menu: presets, the 4:3 side art and the game case.
#include "menu_internal.h"
#include "art_pack.h"

// --- presets ---------------------------------------------------------------------
namespace rt::gfx {
namespace menu_impl {

bool isVoiceMod(const std::string& name) { return name.size() > 6 && name.compare(0, 6, "voice-") == 0; }
bool isBetaMod(const std::string& name) {  // (the secret menu's BETA voices)
    return sameName(name, "ps1-ninja-voices") || sameName(name, "ps1-codec-naomi") ||
           sameName(name, "ps1-codec-mei-ling") || sameName(name, "ps1-codec-naomi-mei-ling");
}

// MIX (preset 3, "mix" in the installer): next gen's picture (4K, 4x
// MSAA, HD textures, the night sky, HD subtitles, fast loading) in the
// GameCube's frame and feel: 4:3 with the side art, the original camera and light, the remake's soundtrack, and
// the PlayStation extras (title screen, menu sounds and music, Game Over, the 4K intro)
bool mixModOn(const std::string& name) {
    return !sameName(name, "camera") && !sameName(name, "ps1-soundtrack") && !isBetaMod(name);
}
bool presetMod(const std::string& name) {
    return !isVoiceMod(name) && !(name.size() > 5 && name.compare(0, 5, "lang-") == 0);
}

// what
// ORIGINAL GAMECUBE sets besides the picture: the game's own frame rate ("Game native"), the game's own Codec, the
// logos, and every cheat / helper off. The controls stay the player's. MGSTT_VANILLA_REST=0: as before
bool vanillaRestOn() {
    static const bool off = rt::envGet("MGSTT_VANILLA_REST") && std::atoi(rt::envGet("MGSTT_VANILLA_REST")) == 0;
    return !off;
}
void vanillaRest(settings::Settings& s) {
    if (!vanillaRestOn()) return;
    s.fps = 30;
    s.codecHud = false;
    s.skipLogos = false;
    s.invincible = s.passTorture = s.infiniteAmmo = s.infiniteO2 = s.infiniteGrip = s.noReload = false;
    s.stealthSuit = s.bandana = s.maxGrip = s.radarAlert = false;
    s.rankLowTime = s.rankNoSaves = s.rankNoContinues = s.rank999Kills = s.rankNoRations = false;
    s.palKey = -1;
}
bool vanillaRestMatches(const settings::Settings& s) {
    if (!vanillaRestOn()) return true;
    return s.fps == 30 && !s.codecHud && !s.skipLogos && !s.invincible && !s.passTorture && !s.infiniteAmmo &&
           !s.infiniteO2 && !s.infiniteGrip && !s.noReload && !s.stealthSuit && !s.bandana && !s.maxGrip &&
           !s.radarAlert && !s.rankLowTime && !s.rankNoSaves && !s.rankNoContinues && !s.rank999Kills &&
           !s.rankNoRations && s.palKey == -1;
}

// PSX HD (preset 4): his PAL profile of
// 4K, 8x MSAA, 16x anisotropic, 4:3 with side art 7 (no cutscene bars), HD textures, shadows 2, the night sky,
// CRT gamma 100, 60 a second with V-Sync, the 1998 suit, the game's own Codec, infinite O2 and grip, DEV saves off; every
// mod on but the BETA voices (as NEXT GEN), the glass save menu on.
void psxHdSet(settings::Settings& s) {
    using settings::Aspect;
    using settings::Resolution;
    s.resolution = Resolution::X4K;
    s.msaa = 8;
    s.anisotropy = 16;
    s.aspect = Aspect::R4_3;
    s.noLetterbox = true;
    s.subtitles = 1;
    s.shadows = 2;
    s.darkSky = true;
    s.customTextures = true;
    s.prefetchTextures = true;
    s.gameDither = false;
    s.crtGamma = 100;
    s.fastDisc = true;
    s.hudEdges = true;
    s.tileMenus = true;
    s.bezel = 7;
    s.crawlShade = true;
    s.pliskinFace = false;
    s.skin1998 = true;
    s.fps = 60;
    s.vsync = true;
    s.codecHud = false;
    s.devSaves = false;
    s.skipLogos = false;
    s.infiniteO2 = s.infiniteGrip = true;
    s.invincible = s.passTorture = s.infiniteAmmo = s.noReload = s.stealthSuit = s.bandana = s.maxGrip = s.radarAlert =
        false;
}
bool psxHdIs(const settings::Settings& s) {
    settings::Settings t = s;
    psxHdSet(t);
    return s.resolution == t.resolution && s.msaa == t.msaa && s.anisotropy == t.anisotropy && s.aspect == t.aspect &&
           s.noLetterbox == t.noLetterbox && s.subtitles == t.subtitles && s.shadows == t.shadows &&
           s.darkSky == t.darkSky && s.customTextures == t.customTextures && s.prefetchTextures == t.prefetchTextures &&
           s.gameDither == t.gameDither && s.crtGamma == t.crtGamma && s.fastDisc == t.fastDisc &&
           s.hudEdges == t.hudEdges && s.tileMenus == t.tileMenus && s.bezel == t.bezel &&
           s.crawlShade == t.crawlShade && s.pliskinFace == t.pliskinFace && s.skin1998 == t.skin1998 &&
           s.fps == t.fps && s.vsync == t.vsync && s.codecHud == t.codecHud && s.devSaves == t.devSaves &&
           s.infiniteO2 == t.infiniteO2 && s.infiniteGrip == t.infiniteGrip && s.invincible == t.invincible &&
           s.infiniteAmmo == t.infiniteAmmo && s.noReload == t.noReload;
}

// VANILLA HD (preset 5): the game as
// the disc has it - its menus, boot, light, sky, Codec and sound, every mod off, the original save list over the snakes -
// in NEXT GEN's picture: 4K, 4x MSAA, 16x anisotropic, widescreen without bars, HD textures, HD subtitles, 60 a second.
void vanillaHdSet(settings::Settings& s) {
    using settings::Aspect;
    using settings::Resolution;
    s.resolution = Resolution::X4K;
    s.msaa = 4;
    s.anisotropy = 16;
    s.aspect = Aspect::R16_9;
    s.noLetterbox = true;
    s.subtitles = 1;
    s.shadows = 0;
    s.darkSky = false;
    s.customTextures = true;
    s.prefetchTextures = true;
    s.gameDither = false;
    s.crtGamma = 0;
    s.fastDisc = true;
    s.hudEdges = true;
    s.tileMenus = true;
    s.bezel = 0;
    s.crawlShade = true;
    s.pliskinFace = s.skin1998 = false;
    s.codecFaces = 0;
    s.fps = 60;
    s.codecHud = false;
    s.devSaves = false;
    s.skipLogos = false;
    s.invincible = s.passTorture = s.infiniteAmmo = s.infiniteO2 = s.infiniteGrip = s.noReload = false;
    s.stealthSuit = s.bandana = s.maxGrip = s.radarAlert = false;
}
bool vanillaHdIs(const settings::Settings& s) {
    settings::Settings t = s;
    vanillaHdSet(t);
    return s.resolution == t.resolution && s.msaa == t.msaa && s.anisotropy == t.anisotropy && s.aspect == t.aspect &&
           s.noLetterbox == t.noLetterbox && s.subtitles == t.subtitles && s.shadows == t.shadows &&
           s.darkSky == t.darkSky && s.customTextures == t.customTextures && s.gameDither == t.gameDither &&
           s.crtGamma == t.crtGamma && s.fastDisc == t.fastDisc && s.hudEdges == t.hudEdges &&
           s.tileMenus == t.tileMenus && s.bezel == t.bezel && s.pliskinFace == t.pliskinFace &&
           s.codecFaces == t.codecFaces && s.skin1998 == t.skin1998 && s.fps == t.fps && s.codecHud == t.codecHud &&
           s.devSaves == t.devSaves && s.infiniteO2 == t.infiniteO2 && s.infiniteGrip == t.infiniteGrip &&
           s.invincible == t.invincible && s.infiniteAmmo == t.infiniteAmmo;
}

bool presetMatches(const settings::Settings& s, int p) {
    using settings::Aspect;
    using settings::Resolution;
    const bool next = p == 2;
    if (p == 3) {
        if (s.resolution != Resolution::X4K || s.msaa != 4 || s.anisotropy != 16 || s.aspect != Aspect::R4_3 ||
            s.noLetterbox || s.subtitles != 1 || s.shadows != 0 || !s.darkSky || !s.customTextures ||
            !s.prefetchTextures || s.gameDither || !s.fastDisc || s.hudEdges || s.tileMenus || s.bezel <= 0)
            return false;
        for (const auto& m : filemods::list())
            if (presetMod(m.name) && m.on != mixModOn(m.name)) return false;
        return true;
    }
    if (p == 5) {
        if (!vanillaHdIs(s)) return false;
        for (const auto& m : filemods::list())
            if (presetMod(m.name) && m.on) return false;
        return true;
    }
    if (p == 4) {
        if (!psxHdIs(s)) return false;
        for (const auto& m : filemods::list())
            if (presetMod(m.name) && !isBetaMod(m.name) && !m.on) return false;
        return true;
    }
    if (p == 1) {
        if (s.resolution != Resolution::X1 || s.msaa != 1 || s.anisotropy != 1 || s.aspect != Aspect::R4_3 ||
            s.noLetterbox || s.subtitles != 0 || s.shadows != 0 || s.darkSky || s.customTextures || !s.gameDither ||
            s.crtGamma != 0 || s.fastDisc || s.hudEdges || s.tileMenus || s.bezel != 0 || !s.crawlShade ||
            s.pliskinFace || s.skin1998 || s.codecFaces || !vanillaRestMatches(s))
            return false;
    } else if (next) {
        if (s.resolution != Resolution::X4K || s.msaa != 4 || s.anisotropy != 16 || s.aspect != Aspect::R16_9 ||
            !s.noLetterbox || s.subtitles != 1 || s.shadows != 2 || !s.darkSky || !s.customTextures ||
            !s.prefetchTextures || s.gameDither || !s.fastDisc || !s.hudEdges || !s.tileMenus ||
            (vanillaRestOn() && s.fps != 60))
            return false;
    } else {
        return false;
    }
    for (const auto& m : filemods::list()) {
        if (!presetMod(m.name) || (next && isBetaMod(m.name)))
            continue;  // (the dubs and translations follow the language)
        if (m.on != next) return false;
    }
    return true;
}

// early: before the window and the textures exist (launcherPresetEarly) - the settings and the file mods only
void applyPreset(settings::Settings& s, int p, bool early) {
    using settings::Aspect;
    using settings::Resolution;
    const bool texturesBefore = s.customTextures;
    if (p == 3) {
        s.resolution = Resolution::X4K;
        s.msaa = 4;
        s.anisotropy = 16;
        s.aspect = Aspect::R4_3;
        s.noLetterbox = false;
        s.subtitles = 1;
        s.shadows = 0;
        s.darkSky = true;
        s.customTextures = true;
        s.prefetchTextures = true;
        s.gameDither = false;
        s.crtGamma = 0;
        s.fastDisc = true;
        s.hudEdges = false;
        s.tileMenus = false;
        if (s.bezel <= 0) s.bezel = 1;
    } else if (p == 4) {
        psxHdSet(s);
    } else if (p == 5) {
        vanillaHdSet(s);
        if (!early) mods::reloadTexMods();
    } else if (p == 1) {
        s.resolution = Resolution::X1;
        s.msaa = 1;
        s.anisotropy = 1;
        s.aspect = Aspect::R4_3;
        s.noLetterbox = false;
        s.subtitles = 0;
        s.shadows = 0;
        s.darkSky = false;
        s.customTextures = false;
        s.gameDither = true;
        s.crtGamma = 0;
        s.fastDisc = false;
        s.hudEdges = false;
        s.tileMenus = false;
        s.bezel = 0;  // (the GameCube's black sides)
        s.crawlShade = true;  // (the game's own vent ring)
        s.pliskinFace = s.skin1998 = false;
        s.codecFaces = 0;
        // the rest of the original game: its own frame rate,
        // its own Codec (not the HUD one), its logos, and no cheat or helper (the secret menu's)
        vanillaRest(s);
        if (!early) mods::reloadTexMods();
    } else {
        s.resolution = Resolution::X4K;
        s.msaa = 4;  // (8x (BETA) made the GPU the wall at 4K - 4x keeps 60)
        s.anisotropy = 16;
        s.aspect = Aspect::R16_9;
        s.noLetterbox = true;
        s.subtitles = 1;
        s.shadows = 2;
        s.darkSky = true;
        s.customTextures = true;
        s.prefetchTextures = true;
        s.gameDither = false;
        s.fastDisc = true;
        s.hudEdges = true;
        s.tileMenus = true;
        if (vanillaRestOn()) s.fps = 60;  // (the vanilla's "Game native" undone)
    }
    for (const auto& m : filemods::list()) {
        if (!presetMod(m.name) || ((p == 2 || p == 4) && isBetaMod(m.name))) continue;
        const bool on = p == 3 ? mixModOn(m.name) : p == 2 || p == 4;  // (VANILLA HD (5): every mod off, as ORIGINAL)
        if (m.on != on) filemods::setOn(m.name, on);
    }
    nextGenSaveMenuSet(s.modsOff, p == 2 || p == 4);
    if (p == 1 || p == 5) saveMenuSnakesSet(s.modsOff, true);  // (the vanilla presets' LOAD over the snakes, low)
    s.preset = p;
    if (early) return;
    if (s.customTextures != texturesBefore) mods::setTexturesEnabled(s.customTextures);
    AuroraSetColorCorrection(float(s.crtGamma) / 100.f);
    s_changed = s_display = true;
    logf("menu", "preset %s applied",
         p == 1   ? "original GameCube"
         : p == 3 ? "mix"
         : p == 4 ? "PSX HD"
         : p == 5 ? "VANILLA HD"
                  : "next gen");
}

const char* presetHelp() {
    return lang::t(
        "ORIGINAL GAMECUBE: the game as the GameCube shows it, every mod off. NEXT GEN: 4K, 4x MSAA, widescreen, HD textures and every mod on. PSX HD: 4K, 8x MSAA, 4:3 with side art, HD textures, the PlayStation extras and every mod on. VANILLA HD: the game's own menus, boot, light and sound in 4K widescreen with HD textures, every mod off. CUSTOM: your own settings. Some take effect at the next start.");
}

// ORIGINAL GAMECUBE, NEXT GEN and
// CUSTOM: the player's own settings - those before the last preset was chosen (kept for this session), or what is set
// now when no preset matches. MGSTT_PRESET_MIX=1: the MIX back.
struct CustomSnap {
    bool has = false;
    settings::Settings s;
    std::vector<std::pair<std::string, bool>> mods;
} s_customSnap;

void presetRow(settings::Settings& s) {
    static const char* const kNames[] = {"CUSTOM", "ORIGINAL GAMECUBE", "NEXT GEN", "MIX", "PSX HD", "VANILLA HD"};
    static const bool mix = envFlag("MGSTT_PRESET_MIX");
    const int shown = presetMatches(s, 1)          ? 1
                      : presetMatches(s, 5)        ? 5
                      : presetMatches(s, 2)        ? 2
                      : presetMatches(s, 4)        ? 4
                      : mix && presetMatches(s, 3) ? 3
                                                   : 0;
    if (shown != s.preset) {  // (changed by hand: custom)
        s.preset = shown;
        s_changed = true;
    }
    const char* text = lang::t("Preset");
    const bool sel = rowBegin(text, presetHelp());
    // in order: original, next gen, custom (and the mix, with MGSTT_PRESET_MIX)
    // PSX HD between NEXT GEN and CUSTOM
    // VANILLA HD after ORIGINAL GAMECUBE
    static const int kOrderMix[] = {1, 5, 3, 2, 4}, kOrder[] = {1, 5, 2, 4, 0};
    constexpr int kN = 5;
    const int* order = mix ? kOrderMix : kOrder;
    int at = -1;
    for (int i = 0; i < kN; i++)
        if (order[i] == shown) at = i;
    const int click = selector("preset", lang::t(kNames[shown]), at != 0, at != kN - 1, sel);
    int step = click != 0 ? click : sel ? s_in.dx : 0;
    if (sel && s_in.accept) step = 1;
    if (step) {
        const int next = at < 0 ? (step > 0 ? kN - 1 : 0) : at + step;
        const int want = order[(next % kN + kN) % kN];
        if (want == shown) return;
        if (shown == 0) {  // (leaving the player's own: kept to come back to)
            s_customSnap.has = true;
            s_customSnap.s = s;
            s_customSnap.mods.clear();
            for (const auto& m : filemods::list()) s_customSnap.mods.push_back({m.name, m.on});
        }
        if (want != 0) {
            applyPreset(s, want);
        } else if (s_customSnap.has) {  // CUSTOM: the player's settings back
            const bool texturesBefore = s.customTextures;
            s = s_customSnap.s;
            s.preset = 0;
            for (const auto& [name, on] : s_customSnap.mods)
                for (const auto& m : filemods::list())
                    if (m.name == name && m.on != on) filemods::setOn(name, on);
            if (s.customTextures != texturesBefore) mods::setTexturesEnabled(s.customTextures);
            AuroraSetColorCorrection(float(s.crtGamma) / 100.f);
            s_changed = s_display = true;
            logf("menu", "preset: custom (the player's settings back)");
        }
    }
}

void hdTexturesChanged(settings::Settings& s) {
    s_changed = true;
    mods::setTexturesEnabled(s.customTextures);
}

// --- 4:3 side art ----------------------------------------------------------------
struct BezelTex {
    ImTextureID id = 0, fx = 0;
    int w = 0, h = 0;
    int fxKind = 0;  // the animation: 1 the meter (Codec), 2 the pulse (alert)
    std::vector<std::pair<int, int>> bands[2];  // the meter's bars: rows in each half, the lowest first
    bool tried = false;
};
BezelTex s_bezel[kBezelCount];

void drawSettingsWatermark(ImDrawList* draw, ImVec2 a, ImVec2 b) {
    int width = 0, height = 0;
    const ImTextureID texture = foxhoundTexture(width, height);
    if (!texture || width <= 0 || height <= 0) return;
    const float scale = std::min((b.x - a.x) * 0.34f / width, (b.y - a.y) * 0.47f / height);
    const float x = (a.x + b.x - width * scale) * 0.5f;
    const float y = a.y + (b.y - a.y) * 0.53f - height * scale * 0.5f;
    // (the FOX HOUND mark discreet, in the palette's inactive colour) kDim's rgb, low alpha:
    // the HUE background behind the translucent panel stays the thing that shows
    draw->AddImage(texture, ImVec2(x, y), ImVec2(x + width * scale, y + height * scale), ImVec2(0.f, 0.f),
                   ImVec2(1.f, 1.f), IM_COL32(110, 150, 155, 28));
}

ImTextureID foxhoundTexture(int& w, int& h) {
    static ImTextureID texture = 0;
    static int width = 0, height = 0;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        const char* basePath = SDL_GetBasePath();
        std::vector<unsigned char> image;
        if (basePath && readPng(u8path(basePath) / "ui-reference" / "foxhound.png", image, width, height)) {
            for (size_t i = 0; i < image.size(); i += 4) {
                const unsigned luminance = (54u * image[i] + 183u * image[i + 1] + 19u * image[i + 2]) / 256u;
                image[i + 3] = static_cast<unsigned char>(image[i + 3] * luminance / 255u);
                image[i] = image[i + 1] = image[i + 2] = 255;
            }
            texture = aurora_imgui_add_texture(width, height, image.data());
        }
    }
    w = width;
    h = height;
    return texture;
}

// SAIR is drawn INTO the game's own picture, in
// the pass that draws its sibling EXTRAS (gx_bridge titleExtrasWatch -> a custom draw right there): the ImGui overlay
// came on screen with another latency than the game's picture (PT-BR take: SAIR fading 2 pictures before the rows).
// Here: the art, its UV box and its quad in fractions of the picture (the measured placement), and its alpha from the
// label's own (labelAlpha: 128 standing, 220 lit; below 128 the row is fading).
bool titleExitQuadImpl(int labelAlpha, const std::vector<unsigned char>*& pixels, int& w, int& h, float quad[4],
                       float uv[4], float& alpha) {
    if (!titleExitRowOn() || s_open || labelAlpha <= 0) return false;
    const unsigned flags = titleExitFlags();
    const std::string language = settings::languageNow();
    struct Art {
        std::vector<unsigned char> px;
        int w = 0, h = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        bool tried = false;
    };
    static std::mutex m;
    static std::map<std::string, Art> arts;
    std::lock_guard lk(m);
    Art& a = arts[language];
    if (!a.tried) {
        a.tried = true;
        const char* root = SDL_GetBasePath();
        if (root && readPng(u8path(root) / "ui-reference" / "title-exit" / (language + ".png"), a.px, a.w, a.h)) {
            a.x0 = a.w, a.y0 = a.h, a.x1 = 0, a.y1 = 0;
            for (int y = 0; y < a.h; y++)
                for (int x = 0; x < a.w; x++)
                    if (a.px[(size_t(y) * a.w + x) * 4 + 3] > 40)
                        a.x0 = std::min(a.x0, x), a.y0 = std::min(a.y0, y), a.x1 = std::max(a.x1, x + 1),
                        a.y1 = std::max(a.y1, y + 1);
            if (!(a.x1 > a.x0 && a.y1 > a.y0)) a.px.clear();
            logf("menu", "title EXIT row in the picture (%s): art %dx%d, ink %d..%d x %d..%d", language.c_str(), a.w,
                 a.h, a.x0, a.x1, a.y0, a.y1);
        } else {
            a.px.clear();
            logf("menu", "title EXIT row in the picture (%s): no art", language.c_str());
        }
    }
    if (a.px.empty()) return false;
    float nativeX = 0.f, nativeY = 0.f;
    titleExtrasOffsetThisFrame(nativeX, nativeY);
    const float ax = 0.039f + nativeX, ay = 0.343f + nativeY, bw = 53.5f / 512.f, bh = 10.5f / 384.f;
    if (language == "pt-br" || language == "en") {
        const bool portuguese = language == "pt-br";
        const float top = portuguese ? 15.f : 7.f, right = portuguese ? 225.f : 234.f;
        quad[0] = ax, quad[1] = ay, quad[2] = ax + bw, quad[3] = ay + bh;
        uv[0] = 11.f / a.w, uv[1] = top / a.h, uv[2] = right / a.w, uv[3] = (top + 42.f) / a.h;
    } else {
        const float sx = bw / 223.f, sy = bh / 42.f;
        const float y0 = ay + (float(a.y0) - 7.f - ((float(a.y0 + a.y1) * 0.5f) - 28.f)) * sy;
        quad[0] = ax, quad[1] = y0, quad[2] = ax + float(a.x1 - a.x0) * sx, quad[3] = y0 + float(a.y1 - a.y0) * sy;
        uv[0] = float(a.x0) / a.w, uv[1] = float(a.y0) / a.h, uv[2] = float(a.x1) / a.w, uv[3] = float(a.y1) / a.h;
    }
    const bool selected = (flags & MGS_MENU_EXIT_FOCUS) && (((flags >> 4) & 15u) == 4u);
    alpha = (selected ? 220.f : 128.f) / 255.f * std::clamp(float(labelAlpha) / 128.f, 0.f, 1.f);
    pixels = &a.px, w = a.w, h = a.h;
    return true;
}

void drawTitleExit(ImDrawList* draw, ImVec2 window, settings::Aspect aspect) {
    if (envFlag("MGSTT_TITLE_EXIT_TRACE")) {  // (test: the signals the EXIT row follows, on each change)
        static int last[4] = {-9, -9, -9, -9};
        const int now[4] = {int(titleExitRowOn()), int(titleMenuUp()), int(titleExitFlags()),
                            titleExtrasAlphaThisFrame()};
        if (memcmp(now, last, sizeof now)) {
            static unsigned n = 0;
            if (n++ < 600) logf("menu", "exit trace: row %d up %d flags %X a %d", now[0], now[1], now[2], now[3]);
            memcpy(last, now, sizeof now);
        }
    }
    // SAIR is
    // the native root list's sixth row: drawn in exactly the host frames the game draws its sibling EXTRAS, with that
    // label's own alpha (gx_bridge titleExtrasWatch). No timer, no ramp, no switch: a take checked frame by frame had
    // the rows standing solid and leaving all in one picture, and EXIT (90 ms ramp) outliving them by 5 pictures.
    if (!titleExitRowOn() || s_open) return;
    const unsigned flags = titleExitFlags();
    const int a = titleExtrasAlphaThisFrame();
    {  // the root menu's labels lit again: the glass return (B from LOAD) hands the title back
        static int prevAny = -1;
        if (a >= 128 && prevAny < 128) cardGlassReturnEnd();
        prevAny = a;
    }
    if (a <= 0) return;
    const std::string language = settings::languageNow();
    const bool portuguese = language == "pt-br";
    // the group is whole at 128 or more (EXTRAS unselected 128, lit 220); below 128 it is fading
    const float fade = std::clamp(float(a) / 128.f, 0.f, 1.f);
    if (fade <= 0.004f) return;
    {  // the art is drawn in the game's picture (titleExitQuadImpl); ImGui only without it (the glyph fallback below)
        const std::vector<unsigned char>* px = nullptr;
        int aw = 0, ah = 0;
        float q[4], t[4], al = 0.f;
        if (titleExitQuadImpl(128, px, aw, ah, q, t, al)) return;
    }
    // placed in the PICTURE, not the window: the picture keeps its aspect inside the window (bars
    // above and below, or at the sides), so with a window of another shape - a 4:3 window at 16:9, a 21:9 screen at
    // 16:9 - the row went over EXTRAS (test shots). origin/display: the picture's rectangle in the window.
    const float wanted = settings::aspectValue(aspect);
    ImVec2 display = window, origin(0.f, 0.f);
    if (wanted > 0.f && window.y > 0.f) {
        if (window.x / window.y > wanted) display.x = window.y * wanted;
        else display.y = window.x / wanted;
        origin = ImVec2((window.x - display.x) * 0.5f, (window.y - display.y) * 0.5f);
    }
    const float width = aspect == settings::Aspect::R4_3 ? std::min(display.x, display.y * 4.f / 3.f) : display.x;
    float nativeX = 0.f, nativeY = 0.f;
    titleExtrasOffsetThisFrame(nativeX, nativeY);
    const ImVec2 at(origin.x + (display.x - width) * 0.5f + width * (0.039f + nativeX),
                    origin.y + display.y * (0.343f + nativeY));
    const bool selected = (flags & MGS_MENU_EXIT_FOCUS) && (((flags >> 4) & 15u) == 4u);
    const int shade = 255;
    const int opacity = selected ? 220 : 128;
    const ImU32 colour = IM_COL32(shade, shade, shade, int(float(opacity) * fade + 0.5f));
    if (portuguese || language == "en") {
        struct Art {
            ImTextureID texture = 0;
            int w = 0, h = 0;
            bool tried = false;
        };
        static Art art[2];
        Art& a = art[portuguese];
        if (!a.tried) {
            a.tried = true;
            const char* root = SDL_GetBasePath();
            std::vector<unsigned char> pixels;
            if (root && readPng(u8path(root) / "ui-reference" / "title-exit" / (portuguese ? "pt-br.png" : "en.png"),
                                pixels, a.w, a.h))
                a.texture = aurora_imgui_add_texture(a.w, a.h, pixels.data());
        }
        if (a.texture) {
            const float top = portuguese ? 15.f : 7.f;
            const float right = portuguese ? 225.f : 234.f;
            draw->AddImage(a.texture, at, ImVec2(at.x + width * (53.5f / 512.f), at.y + display.y * (10.5f / 384.f)),
                           ImVec2(11.f / a.w, top / a.h), ImVec2(right / a.w, (top + 42.f) / a.h), colour);
            return;
        }
    } else {
        // the other languages' word (title-exit/<language>.png), by its ink box at the English art's scale:
        // 223 art pixels across are 53.5/512 of the picture's width, 42 down are 10.5/384 of its height (the band
        // 7..49 the English art's letters fill; a word of other height is centred on it)
        struct Art {
            ImTextureID texture = 0;
            int w = 0, h = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            bool tried = false;
        };
        static std::map<std::string, Art> arts;
        Art& a = arts[language];
        if (!a.tried) {
            a.tried = true;
            const char* root = SDL_GetBasePath();
            std::vector<unsigned char> pixels;
            if (root && readPng(u8path(root) / "ui-reference" / "title-exit" / (language + ".png"), pixels, a.w, a.h)) {
                a.x0 = a.w, a.y0 = a.h, a.x1 = 0, a.y1 = 0;
                for (int y = 0; y < a.h; y++)
                    for (int x = 0; x < a.w; x++)
                        if (pixels[(size_t(y) * a.w + x) * 4 + 3] > 40)
                            a.x0 = std::min(a.x0, x), a.y0 = std::min(a.y0, y), a.x1 = std::max(a.x1, x + 1),
                            a.y1 = std::max(a.y1, y + 1);
                if (a.x1 > a.x0 && a.y1 > a.y0) a.texture = aurora_imgui_add_texture(a.w, a.h, pixels.data());
                logf("menu", "title EXIT row (%s): art %dx%d, ink %d..%d x %d..%d", language.c_str(), a.w, a.h, a.x0,
                     a.x1, a.y0, a.y1);
            }
        }
        if (a.texture) {
            const float sx = width * (53.5f / 512.f) / 223.f, sy = display.y * (10.5f / 384.f) / 42.f;
            const float y0 = at.y + (float(a.y0) - 7.f - ((float(a.y0 + a.y1) * 0.5f) - 28.f)) * sy;
            draw->AddImage(
                a.texture, ImVec2(at.x, y0), ImVec2(at.x + float(a.x1 - a.x0) * sx, y0 + float(a.y1 - a.y0) * sy),
                ImVec2(float(a.x0) / a.w, float(a.y0) / a.h), ImVec2(float(a.x1) / a.w, float(a.y1) / a.h), colour);
            return;
        }
    }
    const float capHeight = display.y * 0.028f * (34.4f / 42.f);
    const float px = capHeight / kMgsCap;
    const float baselineOffset = (std::round(s_font->Ascent) / kFontPx - kMgsCap) * px;
    drawText(draw, s_font, px, ImVec2(at.x, at.y - baselineOffset), colour, "EXIT");
}

// <the program's folder>/<dir>/<n>-<name>.png (the plain picture: no other dot in its name)
std::filesystem::path numberedArt(const char* dirName, int n) {
    const char* base = SDL_GetBasePath();
    std::error_code ec;
    // (the side art is optional art: next to the program in older installs, else Data/arte/bezels)
    const std::filesystem::path dir =
        !strcmp(dirName, "bezels") ? artDir("bezels") : u8path(std::string(base ? base : "") + dirName);
    if (dir.empty()) return {};
    const std::string prefix = std::to_string(n) + "-";
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        const std::u8string f8 = e.path().filename().u8string();
        const std::string f(f8.begin(), f8.end());
        if (f.size() > prefix.size() + 4 && f.compare(0, prefix.size(), prefix) == 0 &&
            f.compare(f.size() - 4, 4, ".png") == 0 && f.find('.') == f.size() - 4)
            return e.path();
    }
    return {};
}

bool bezelLoad(int n) {
    BezelTex& b = s_bezel[n];
    static uint32_t artGen = artGeneration();
    if (artGen != artGeneration()) {  // (the optional art just came: the side art missing before is looked for again)
        artGen = artGeneration();
        for (BezelTex& t : s_bezel)
            if (!t.id) t.tried = false;
    }
    if (b.tried) return b.id != 0;
    b.tried = true;
    const std::filesystem::path file = numberedArt("bezels", n);
    if (file.empty()) {
        logf("menu", "side art %d: no bezels/%d-*.png", n, n);
        return false;
    }
    std::vector<unsigned char> rgba;
    if (!readPng(file, rgba, b.w, b.h)) return false;
    b.id = aurora_imgui_add_texture(uint32_t(b.w), uint32_t(b.h), rgba.data());
    // its animation, if it has one: the same size, over it
    std::filesystem::path stem = file;
    stem.replace_extension();
    for (int kind = 1; kind <= 2 && !b.fx; kind++) {
        std::filesystem::path fx = stem;
        fx += kind == 1 ? ".meter.png" : ".pulse.png";
        std::error_code ec;
        int fw = 0, fh = 0;
        std::vector<unsigned char> px;
        if (!std::filesystem::is_regular_file(fx, ec) || !readPng(fx, px, fw, fh) || fw != b.w || fh != b.h) continue;
        if (kind == 1)
            for (int half = 0; half < 2; half++) {  // the bars: runs of rows with a solid pixel in this half
                int start = -1;
                for (int y = 0; y <= fh; y++) {
                    bool ink = false;
                    if (y < fh)
                        for (int x = half * fw / 2; x < (half + 1) * fw / 2 && !ink; x++)
                            ink = px[(size_t(y) * size_t(fw) + size_t(x)) * 4 + 3] > 200;
                    if (ink && start < 0) start = y;
                    if (!ink && start >= 0) {
                        b.bands[half].push_back({start, y});
                        start = -1;
                    }
                }
                std::reverse(b.bands[half].begin(), b.bands[half].end());  // (the lowest first)
            }
        b.fx = aurora_imgui_add_texture(uint32_t(fw), uint32_t(fh), px.data());
        b.fxKind = kind;
    }
    logf("menu", "side art %d: %dx%d%s", n, b.w, b.h,
         b.fxKind == 1   ? " (animated: the Codec's bars)"
         : b.fxKind == 2 ? " (animated: the alert's glow)"
                         : "");
    return b.id != 0;
}

// smooth noise in 0..1 (the Codec's level)
float hash01(uint32_t i, uint32_t seed) {
    uint32_t h = i * 0x9E3779B1u ^ seed * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return float(h & 0xFFFFFFu) / 16777215.f;
}
float valueNoise(float x, uint32_t seed) {
    const float f = std::floor(x), u = x - f, k = u * u * (3.f - 2.f * u);
    const uint32_t i = uint32_t(int32_t(f));
    const float a = hash01(i, seed), b = hash01(i + 1u, seed);
    return a + (b - a) * k;
}

// the art of theme n in the sides of a screen-shaped rectangle (lo..hi: the whole screen, or a preview)
void bezelPaint(ImDrawList* dl, int n, ImVec2 lo, ImVec2 hi, float tSec) {
    if (n <= 0 || n >= kBezelCount || !bezelLoad(n)) return;
    const BezelTex& b = s_bezel[n];
    const float W = hi.x - lo.x, H = hi.y - lo.y;
    const float picW = H * 4.f / 3.f, side = (W - picW) * 0.5f;
    if (side < 4.f) return;
    const float halfAspect = float(b.w) * 0.5f / float(b.h), sideAspect = side / H;
    float uw = 0.5f, v0 = 0.f, v1 = 1.f;
    if (sideAspect < halfAspect) uw = 0.5f * sideAspect / halfAspect;  // (narrower: the outer edge cut)
    else {
        const float vh = halfAspect / sideAspect;  // (wider: above and below cut)
        v0 = 0.5f - vh * 0.5f;
        v1 = 0.5f + vh * 0.5f;
    }
    const float u0[2] = {0.5f - uw, 0.5f}, u1[2] = {0.5f, 0.5f + uw}, x0[2] = {lo.x, hi.x - side},
                x1[2] = {lo.x + side, hi.x};
    for (int k = 0; k < 2; k++)
        dl->AddImage(b.id, ImVec2(x0[k], lo.y), ImVec2(x1[k], hi.y), ImVec2(u0[k], v0), ImVec2(u1[k], v1));
    if (!b.fx) return;
    if (b.fxKind == 2) {  // the alert: the glow comes quickly and fades slowly, again and again
        const float p = std::fmod(tSec, 1.6f) / 1.6f;
        float e;
        if (p < 0.2f) {
            const float q = p / 0.2f;
            e = q * q * (3.f - 2.f * q);
        } else e = std::pow(1.f - (p - 0.2f) / 0.8f, 2.2f);
        const ImU32 c = IM_COL32(255, 255, 255, int(255.f * (0.12f + 0.88f * e)));
        for (int k = 0; k < 2; k++)
            dl->AddImage(b.fx, ImVec2(x0[k], lo.y), ImVec2(x1[k], hi.y), ImVec2(u0[k], v0), ImVec2(u1[k], v1), c);
        return;
    }
    // the Codec: each side's level wanders like a voice (two speeds of smooth noise), its bars lit from the
    // bottom up to it, the top one partly
    for (int k = 0; k < 2; k++) {
        const auto& bands = b.bands[k];
        if (bands.empty()) continue;
        const uint32_t seed = 7u + 31u * uint32_t(k);
        const float level = std::clamp(
            0.08f + 0.52f * valueNoise(tSec * 0.85f, seed) + 0.42f * valueNoise(tSec * 3.6f, seed + 11u), 0.f, 1.f);
        const float lit = level * float(bands.size()), pad = 11.f;  // (pad: the bar's glow, in the gap)
        for (size_t i = 0; i < bands.size(); i++) {
            const float f = std::clamp(lit - float(i), 0.f, 1.f);
            if (f <= 0.f) break;
            const float vb0 = std::max(v0, (float(bands[i].first) - pad) / float(b.h)),
                        vb1 = std::min(v1, (float(bands[i].second) + pad) / float(b.h));
            if (vb1 <= vb0) continue;
            const float y0 = lo.y + (vb0 - v0) / (v1 - v0) * H, y1 = lo.y + (vb1 - v0) / (v1 - v0) * H;
            dl->AddImage(b.fx, ImVec2(x0[k], y0), ImVec2(x1[k], y1), ImVec2(u0[k], vb0), ImVec2(u1[k], vb1),
                         IM_COL32(255, 255, 255, int(255.f * f)));
        }
    }
}

// each frame (menuDraw, before the menu): the art in the sides of a 4:3 picture
void bezelDraw(const settings::Settings& s, ImVec2 disp) {
    if (s.bezel <= 0 || s.bezel >= kBezelCount || s.aspect != settings::Aspect::R4_3 || s_launcher) return;
    if ((disp.x - disp.y * 4.f / 3.f) * 0.5f < 16.f) return;
    bezelPaint(ImGui::GetBackgroundDrawList(), s.bezel, ImVec2(0.f, 0.f), disp, float(SDL_GetTicks()) / 1000.f);
}

// a small 16:9 screen with the theme's art, left of the row's value
void bezelPreview(int n) {
    if (n <= 0) return;  // (s_valueA/B: this row's value, just drawn)
    const float h = s_valueB.y - s_valueA.y, w = h * 16.f / 9.f;
    const ImVec2 lo(s_valueA.x - w - 12.f * s_ui, s_valueA.y), hi(s_valueA.x - 12.f * s_ui, s_valueB.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(lo, hi, IM_COL32(0, 0, 0, 255));
    bezelPaint(dl, n, lo, hi, float(SDL_GetTicks()) / 1000.f);
    const float picW = h * 4.f / 3.f, side = (w - picW) * 0.5f;
    dl->AddRectFilled(ImVec2(lo.x + side, lo.y), ImVec2(hi.x - side, hi.y), IM_COL32(40, 58, 62, 255));
    dl->AddRect(lo, hi, s_secret ? IM_COL32(255, 80, 80, 140) : alpha(kAmber, 140), 0.f, 0, 1.f);
}

void bezelRow(settings::Settings& s) {
    const char* text = lang::t("Side art (4:3)");
    const bool sel = rowBegin(
        text, lang::t("Art in the black sides of the 4:3 picture: Shadow Moses at night or in the snow, PSX, the "
                      "Codec and the alert (both animated), and the covers and posters of Metal Gear Solid and The "
                      "Twin Snakes, split in the middle. Only with the 4:3 aspect ratio. Off: black sides, as the "
                      "GameCube."));
    const int cur = std::clamp(s.bezel, 0, kBezelCount - 1);
    const int next =
        choiceStep(cur, kBezelCount, selector(text, kBezelNames[cur], cur > 0, cur < kBezelCount - 1, sel), sel);
    bezelPreview(next);
    if (next != cur) {
        s.bezel = next;
        s_changed = true;
    }
}

}  // namespace menu_impl
}  // namespace rt::gfx
