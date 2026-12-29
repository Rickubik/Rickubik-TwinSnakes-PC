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
// (the dubs and the translations follow the language; the VR Missions are there whatever the preset)
bool presetMod(const std::string& name) {
    return !isVoiceMod(name) && !(name.size() > 5 && name.compare(0, 5, "lang-") == 0) &&
           !sameName(name, "vr-missions");
}

// A preset sets the settings listed here and no other. The player's stay: the language of the text, the controls, the
// volumes, V-Sync, the window, the camera's feel, which character has which voice, and the VR Missions' mod.
template <class F>
void eachOwned(F f) {
    using S = settings::Settings;
    f(&S::resolution), f(&S::upscaler), f(&S::frameGen), f(&S::msaa), f(&S::anisotropy), f(&S::aspect);
    f(&S::noLetterbox), f(&S::centerCutscenes), f(&S::codecCenter), f(&S::hudEdges), f(&S::tileMenus), f(&S::bezel);
    f(&S::customTextures), f(&S::prefetchTextures), f(&S::gameDither), f(&S::crtGamma), f(&S::shadows), f(&S::darkSky);
    f(&S::fogStrength), f(&S::crawlShade), f(&S::enemySight), f(&S::subtitles), f(&S::fps), f(&S::fastDisc);
    f(&S::gameFov), f(&S::cameraFov), f(&S::sceneFov), f(&S::pliskinFace), f(&S::skin1998), f(&S::codecFaces);
    f(&S::posture), f(&S::dpad), f(&S::weaponWheel);
    f(&S::codecHud), f(&S::devSaves), f(&S::skipLogos), f(&S::exaggeratedScenes), f(&S::voiceLanguage),
        f(&S::ps1Effects);
}
// Every preset leaves these off, and none switches one on. Switched on by hand over NEXT GEN or PSX HD they do not make it
// CUSTOM; over the original game's they do.
template <class F>
void eachCheat(F f) {
    using S = settings::Settings;
    f(&S::invincible), f(&S::passTorture), f(&S::infiniteAmmo), f(&S::infiniteO2), f(&S::infiniteGrip), f(&S::noReload);
    f(&S::stealthSuit), f(&S::bandana), f(&S::maxGrip), f(&S::radarAlert), f(&S::rankLowTime), f(&S::rankNoSaves);
    f(&S::rankNoContinues), f(&S::rank999Kills), f(&S::rankNoRations), f(&S::palKey), f(&S::cheatItems),
        f(&S::cheatWeapons);
}

const char* const kPresetNames[6] = {"CUSTOM", "ORIGINAL GAMECUBE", "NEXT GEN", "MIX", "PSX HD", "VANILLA HD"};

// The settings as they are with the preset on
//   1 ORIGINAL GAMECUBE  the game as the GameCube shows it, 480 lines at its own frame rate
//   5 VANILLA HD         the same game - menus, boot, light, sky, Codec and sound - in 4K, widescreen and at 60
//   4 PSX HD             1998 over again, in HD: 4:3 with side art, the game's own camera and Codec, the 1998 suit, the
//                        PlayStation's voices, music and effects and its scenes where their packs are in
//   2 NEXT GEN           PSX HD's sound, suit and scenes with the camera mod, the real-time Codec, a wider view, 16:9
//   3 MIX                (MGSTT_PRESET_MIX) next gen's picture in 4:3 with the remake's soundtrack
settings::Settings presetOf(settings::Settings s, int p) {
    using settings::Aspect;
    using settings::Resolution;
    if (p == 3) {
        s.resolution = Resolution::X4K;
        s.msaa = 4;
        s.anisotropy = 16;
        s.aspect = Aspect::R4_3;
        s.noLetterbox = false;
        s.subtitles = 1;
        s.shadows = 0;
        s.darkSky = true;
        s.customTextures = s.prefetchTextures = true;
        s.gameDither = false;
        s.fastDisc = true;
        s.hudEdges = s.tileMenus = false;
        if (s.bezel <= 0) s.bezel = 1;
        return s;
    }
    const bool original = p == 1, next = p == 2, psx = p == 4, remade = next || psx;
    s.resolution = original ? Resolution::X1 : Resolution::X4K;
    s.msaa = original ? 1 : psx ? 8 : 4;
    s.anisotropy = original ? 1 : 16;
    s.aspect = original || psx ? Aspect::R4_3 : Aspect::R16_9;
    s.noLetterbox = s.hudEdges = s.tileMenus = !original;
    s.subtitles = original ? 0 : 1;
    s.customTextures = !original;
    s.prefetchTextures = true;
    s.gameDither = original;
    s.fps = original ? 30 : 60;
    s.fastDisc = !original;
    if (original) s.upscaler = 0, s.frameGen = false;
    s.shadows = remade ? 2 : 0;
    s.darkSky = remade;
    s.crtGamma = remade ? 100 : 0;
    s.bezel = !psx ? 0 : s.bezel > 0 ? s.bezel : 7;
    s.crawlShade = true;  // (the game's own vent ring)
    s.pliskinFace = false;
    s.skin1998 = remade;
    s.exaggeratedScenes = remade ? 2 : 0;
    s.codecHud = next;
    s.posture = s.dpad = next;  // (the crouch, the D-pad and the wheel of the games after this one)
    s.weaponWheel = next;
    s.gameFov = s.cameraFov = next ? 110 : 100;
    s.sceneFov = 100;
    s.ps1Effects = remade;
    if (s.voiceLanguage != "es")
        s.voiceLanguage = remade ? "en-psx" : "en";  // (the Spanish dub is the player's language)
    if (!next) {
        s.centerCutscenes = s.devSaves = s.skipLogos = false;
        s.codecCenter = s.enemySight = 0;
        s.fogStrength = 100;
    }
    if (!remade) {
        const settings::Settings none;
        s.codecFaces = 0;
        eachCheat([&](auto m) { s.*m = none.*m; });
    }
    if (settings::handheld()) {  // its own screen's lines, the memory it shares and a steady 60
        s.prefetchTextures = false;
        s.shadows = 0;
        s.msaa = std::min(s.msaa, 4);
        if (!original) s.resolution = Resolution::Window;
        if (s.aspect == Aspect::R16_9) s.aspect = Aspect::Window;
    }
    return s;
}
// the mods of the mods folder a preset switches; those it leaves alone are not asked about
bool presetLeaves(const std::string& name, int p) {
    return !presetMod(name) || ((p == 2 || p == 4) && isBetaMod(name));
}
bool presetModOn(const std::string& name, int p) {
    return p == 3 ? mixModOn(name) : p == 2 || (p == 4 && !sameName(name, "camera"));
}

bool presetMatches(const settings::Settings& s, int p) {
    const settings::Settings t = presetOf(s, p);
    bool same = true;
    eachOwned([&](auto m) { same = same && s.*m == t.*m; });
    eachCheat([&](auto m) { same = same && s.*m == t.*m; });
    if (!same) return false;
    for (const auto& m : filemods::list())
        if (!presetLeaves(m.name, p) && m.on != presetModOn(m.name, p)) return false;
    return p == 3 || (modernList(false) == (p == 2) && modernList(true) == (p == 2) && (p == 2 || saveMenuSnakesOwn()));
}

// what is not read anew at each picture: the textures, the texture mods, the colour, a dub's files
void settingsTaken(settings::Settings& s, const settings::Settings& was) {
    if (const bool dub = s.voiceLanguage == "es"; dub != (was.voiceLanguage == "es"))
        filemods::setOn("voice-es", dub), filemods::refresh();
    if (s.customTextures != was.customTextures) mods::setTexturesEnabled(s.customTextures);
    if (s.skin1998 != was.skin1998 || s.pliskinFace != was.pliskinFace || s.codecFaces != was.codecFaces)
        mods::reloadTexMods();
    AuroraSetColorCorrection(float(s.crtGamma) / 100.f);
    s_changed = s_display = true;
    // (lab) MGSTT_PRESET_DUMP=<folder>: the settings after each change of preset, one file each
    static const char* dump = rt::envGet("MGSTT_PRESET_DUMP");
    static int n = 0;
    if (dump)
        settings::saveTo(std::string(dump) + "/" + std::to_string(n++) + "-" + std::to_string(s.preset) + ".ini", s);
}
// the mods of the folder and the save menus, as asked; the list of those off is the settings' own (filemods::setOn)
template <class F>
void modsTo(settings::Settings& s, F on, bool nextGenMenu, bool snakes) {
    for (const auto& m : filemods::list())
        if (const int want = on(m.name); want >= 0 && m.on != (want == 1)) filemods::setOn(m.name, want == 1);
    if (&s != &settings::get()) s.modsOff = settings::get().modsOff;
    nextGenSaveMenuSet(s.modsOff, nextGenMenu);
    saveMenuSnakesSet(s.modsOff, snakes);
}

// early: before the window and the textures exist (launcherPresetEarly) - the settings and the file mods only
void applyPreset(settings::Settings& s, int p, bool early) {
    const settings::Settings was = s, none;
    s = presetOf(s, p);
    if (p != 3) eachCheat([&](auto m) { s.*m = none.*m; });
    modsTo(
        s, [&](const std::string& name) { return presetLeaves(name, p) ? -1 : int(presetModOn(name, p)); }, p == 2,
        p == 1 || p == 4 || p == 5 || saveMenuSnakesOwn());
    s.preset = p;
    if (early) return;
    settingsTaken(s, was);
    logf("menu", "preset %s applied", kPresetNames[std::clamp(p, 0, 5)]);
}

// (the chosen one's words alone: all five made the letters too small to read)
std::string presetHelp(int p) {
    static const char* const kSays[6] = {
        "Your own settings, kept while a preset is on.",
        "The game as the GameCube shows it.",
        "4K, widescreen, a wider view, the 3D camera, the real-time Codec, the 1998 suit and the PlayStation's sound.",
        "",
        "A homage to 1998 in 4K: 4:3 with side art, the game's own camera and Codec, the 1998 suit and the PlayStation's sound.",
        "The game as it was, in 4K, widescreen and 60 FPS.",
    };
    return std::string(lang::t(kSays[p])) + (p ? lang::t(" Some settings take effect at the next start.") : "");
}

// CUSTOM: the player's own settings as they were when a preset was chosen over them. Kept next to settings.ini, so that a
// restart does not lose them; what no preset sets is not read back
struct Custom {
    bool has = false;
    settings::Settings s;
} s_custom;
std::string customPath() {
    const std::string& ini = settings::filePath();
    const size_t dot = ini.rfind('.');
    return dot == std::string::npos ? std::string() : ini.substr(0, dot) + "-custom" + ini.substr(dot);
}
void customKeep(const settings::Settings& s) {
    s_custom.has = true;
    s_custom.s = s;
    settings::Settings own = s;  // (no account or folder in a second file)
    for (std::string* t :
         {&own.raUser, &own.raToken, &own.discPath, &own.disc2Path, &own.saveSyncFolder, &own.texturesFolder})
        t->clear();
    settings::saveTo(customPath(), own);
}
bool customBack(settings::Settings& s, bool early = false) {
    if (!s_custom.has) s_custom.has = settings::readFrom(customPath(), s_custom.s);
    if (!s_custom.has) return false;
    const settings::Settings was = s, own = s_custom.s;
    const auto on = [&](const std::string& name) {
        const std::string list = "|" + own.modsOff + "|";
        return list.find("|" + name + "|") == std::string::npos;
    };
    eachOwned([&](auto m) { s.*m = own.*m; });
    eachCheat([&](auto m) { s.*m = own.*m; });
    modsTo(
        s, [&](const std::string& name) { return presetMod(name) ? int(on(name)) : -1; }, on("mgstt-nextgen-save-menu"),
        on("mgstt-save-menu-snakes"));
    s.preset = 0;
    if (!early) settingsTaken(s, was);
    logf("menu", "preset: custom (the player's settings back)");
    return true;
}
void presetOnce(settings::Settings& s, int p, bool early) {
    if (p > 0) applyPreset(s, p, early);
    else customBack(s, early);
}

// PSX HD up to 2.1.11 switched infinite O2 and grip on: off, for who still has it as it was (with the camera mod, which it
// now leaves out)
void presetMigrate(settings::Settings& s) {
    if (s.preset != 4 || !s.infiniteO2 || !s.infiniteGrip || ourModState("camera") != 1) return;
    s.infiniteO2 = s.infiniteGrip = false;
    settings::save();
    logf("menu", "PSX HD of before: infinite O2 and grip, which it had switched on, are off");
}

void presetRow(settings::Settings& s) {
    static const bool mix = envFlag("MGSTT_PRESET_MIX");
    int shown = 0;
    for (const int p : {1, 5, 2, 4, 3})
        if (!shown && (p != 3 || mix) && presetMatches(s, p)) shown = p;
    if (shown != s.preset) {  // (changed by hand: custom)
        s.preset = shown;
        s_changed = true;
    }
    const char* text = lang::t("Preset");
    const std::string help = presetHelp(shown);
    const bool sel = rowBegin(text, help.c_str());
    static const int kOrderMix[] = {1, 5, 3, 2, 4}, kOrder[] = {1, 5, 2, 4, 0};
    constexpr int kN = 5;
    const int* order = mix ? kOrderMix : kOrder;
    int at = -1;
    for (int i = 0; i < kN; i++)
        if (order[i] == shown) at = i;
    const int click = selector("preset", lang::t(kPresetNames[shown]), at != 0, at != kN - 1, sel);
    int step = click != 0 ? click : sel ? s_in.dx : 0;
    if (sel && s_in.accept) step = 1;
    if (!step) return;
    const int next = at < 0 ? (step > 0 ? kN - 1 : 0) : at + step;
    const int want = order[(next % kN + kN) % kN];
    if (want == shown) return;
    if (want == 0) {
        customBack(s);  // (nothing kept: the preset stays)
        return;
    }
    if (shown == 0) customKeep(s);  // (leaving the player's own)
    applyPreset(s, want);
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
