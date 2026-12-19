// The settings menu: the program icon and the subtitles, graphics, display, audio and cheats pages.
#include "menu_internal.h"

// --- the program icon (requirements review) ---------------------------------------------
// icons/<n>-<name>.png next to the program: the window's and the taskbar's icon (SDL_SetWindowIcon),
// and icons/<n>-<name>.ico on the shortcuts to this program (shortcut_icons.cpp). The exes' own icons
// are built in and do not change.
namespace rt::gfx {
namespace menu_impl {

const char* const kIconNames[] = {"PC PORT",
                                  "DOUBLE HELIX",
                                  "SNAKE (SHINKAWA)",
                                  "VOL. 1",
                                  "RADAR",
                                  "DIVER",
                                  "METAL GEAR SOLID (1998)",
                                  "SHADOW MOSES",
                                  "MASTER COLLECTION",
                                  "SAGA (ROUND)",
                                  "SAGA (SQUARE)",
                                  "ALERT"};
constexpr int kIconCount = int(sizeof kIconNames / sizeof kIconNames[0]);
ImTextureID s_iconTex[kIconCount + 1] = {};
bool s_iconTried[kIconCount + 1] = {};

ImTextureID iconTexture(int n) {
    if (n < 1 || n > kIconCount) return 0;
    if (!s_iconTried[n]) {
        s_iconTried[n] = true;
        std::vector<unsigned char> rgba;
        int w = 0, h = 0;
        if (const std::filesystem::path f = numberedArt("icons", n); !f.empty() && readPng(f, rgba, w, h))
            s_iconTex[n] = aurora_imgui_add_texture(uint32_t(w), uint32_t(h), rgba.data());
    }
    return s_iconTex[n];
}

void iconApply(int n, bool shortcuts) {
    const std::filesystem::path png = numberedArt("icons", n);
    std::vector<unsigned char> rgba;
    int w = 0, h = 0;
    if (png.empty() || !readPng(png, rgba, w, h)) {
        logf("menu", "icon %d: no icons/%d-*.png", n, n);
        return;
    }
    if (SDL_Window* win = aurora_get_window())
        if (SDL_Surface* sf = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, rgba.data(), w * 4)) {
            SDL_SetWindowIcon(win, sf);
            SDL_DestroySurface(sf);
        }
    if (shortcuts) {
        std::filesystem::path ico = png;
        ico.replace_extension(".ico");
        std::error_code ec;
        if (std::filesystem::is_regular_file(ico, ec)) std::thread([w = ico.wstring()] { shortcutIcons(w); }).detach();
    }
    const std::u8string f8 = png.filename().u8string();
    logf("menu", "icon %d: %s%s", n, std::string(f8.begin(), f8.end()).c_str(),
         shortcuts ? " (the shortcuts too)" : "");
}

// ("PC Port é o ícone primário") the
// list without 2 (DOUBLE HELIX) and 5 (RADAR); the files keep their numbers, so a saved choice stays what it was
// (a saved 2 or 5 is PC Port: settings.cpp).
constexpr int kIconShown[] = {1, 3, 4, 6, 7, 8, 9, 10, 11, 12};
constexpr int kIconShownCount = int(sizeof kIconShown / sizeof kIconShown[0]);
void iconRow(settings::Settings& s) {
    const char* text = lang::t("Program icon");
    const bool sel = rowBegin(
        text, lang::t("The icon of the window, the taskbar and the shortcuts to the game (the Desktop's and the "
                      "Start menu's)."));
    int cur = 0;
    for (int i = 0; i < kIconShownCount; i++)
        if (kIconShown[i] == s.icon) cur = i;
    const int next =
        choiceStep(cur, kIconShownCount,
                   selector(text, kIconNames[kIconShown[cur] - 1], cur > 0, cur < kIconShownCount - 1, sel), sel);
    {  // (the preview, left of the value: s_valueA/B, just drawn)
        const float h = s_valueB.y - s_valueA.y;
        if (ImTextureID tex = iconTexture(kIconShown[next]))
            ImGui::GetWindowDrawList()->AddImage(tex, ImVec2(s_valueA.x - h - 12.f * s_ui, s_valueA.y),
                                                 ImVec2(s_valueA.x - 12.f * s_ui, s_valueB.y));
    }
    if (next != cur || kIconShown[cur] != s.icon) {
        s.icon = kIconShown[next];
        s_changed = true;
        iconApply(s.icon, true);
    }
}

void pageSubtitles(settings::Settings& s) {
    if (toggleRow(
            lang::t("Show subtitles"), s.subtitlesVisible,
            lang::t(
                "Show the game's subtitles in the active language: cutscenes, Codec calls and the live Codec. Off: no "
                "subtitles anywhere.")))
        s_changed = true;
    if (percentRow(lang::t("Subtitle size"), s.subtitleScale, lang::t("Adjust the size of the subtitle text."), 75, 150,
                   25))
        s_changed = true;
    {
        const char* label = lang::t("Subtitle colour");
        const bool selected = rowBegin(label, lang::t("Choose the subtitle text colour."));
        const char* colour = lang::t(s.subtitleColour == 0 ? "White" : "Soft yellow");
        const int next =
            choiceStep(s.subtitleColour, 2,
                       selector(label, colour, s.subtitleColour != 0, s.subtitleColour == 0, selected), selected);
        if (next != s.subtitleColour) {
            s.subtitleColour = next;
            s_changed = true;
        }
    }
    if (percentRow(lang::t("Subtitle box opacity"), s.subtitleBoxOpacity,
                   lang::t("Adjust the darkness behind subtitle text."), 0, 100, 10))
        s_changed = true;
    // HD rendering remains available with either subtitle colour.
    {
        static const char* const kSubs[] = {"NATIVE", "HD (BETA)"};
        const char* text = lang::t("Subtitles");
        const bool sel =
            rowBegin(text, lang::t("HD: each subtitle line is redrawn four times sharper, with smooth letter "
                                   "edges, the game's own text and layout kept. Native: the game's own lines as "
                                   "the GameCube drew them."));
        const int cur = std::clamp(s.subtitles, 0, 1);
        const int next = choiceStep(cur, 2, selector(text, kSubs[cur], cur > 0, cur < 1, sel), sel);
        if (next != cur) {
            s.subtitles = next;
            s_changed = true;
        }
    }
    {
        static const char* const kCodec[] = {"ORIGINAL", "CENTERED", "CENTERED, LARGER"};
        const char* text = lang::t("Codec screen");
        const bool sel = rowBegin(
            text,
            lang::t(
                "Centered: the Codec's faces and frequency sit in the middle of the screen, the subtitles under them. "
                "Larger: the same, a little bigger. A choice the call asks for shows the whole original screen."));
        const int cur = std::clamp(s.codecCenter, 0, 2);
        const int next = choiceStep(cur, 3, selector(text, lang::t(kCodec[cur]), cur > 0, cur < 2, sel), sel);
        if (next != cur) {
            s.codecCenter = next;
            s_changed = true;
        }
    }
    // the Codec HUD preview: the secret menu's BETA only (it was here twice)
}

void pageGraphics(settings::Settings& s) {
    // the fog in PICTURE (it sat alone above the
    // preset); HD textures only here (MODS had it again as Custom textures), Prefetch textures in PERFORMANCE
    presetRow(s);
    heading(lang::t("PICTURE"));
    if (enumRow(
            lang::t("Internal resolution"), s.resolution, settings::resolutionName,
            lang::t(
                "What the game renders at. Window size follows the window; 4K renders 2160 lines whatever the window size.")))
        s_changed = s_display = true;
    {
        // MSAA: Aurora sets it up when it starts (WebGPU has 1 or 4 samples only). 8x (BETA):
        // 4x MSAA on a picture with twice the pixels, scaled down (applyDisplaySettings)
        static const int startMsaa = s.msaa;  // (what this session runs with)
        // 2x: no MSAA, the picture with twice the pixels scaled down (2 samples
        // a screen pixel, as 8x's supersampling); right away, no restart
        const bool sel =
            rowBegin(lang::t("Anti-aliasing"),
                     lang::t("Smooths the edges of 3D objects. 2x: the picture drawn with twice the pixels and scaled "
                             "down (2 samples per screen pixel, no MSAA; right away). 4x: 4x MSAA. 8x (BETA): 4x MSAA "
                             "on a picture with twice the pixels (8 samples; much heavier). 4x and 8x take effect at "
                             "the next start."));
        static const int kMsaa[] = {1, 2, 4, 8};
        static const char* const kNames[] = {"OFF", "2x", "4x MSAA", "8x MSAA (BETA)"};
        int cur = s.msaa >= 8 ? 3 : s.msaa >= 4 ? 2 : s.msaa >= 2 ? 1 : 0;
        std::string text = lang::t(kNames[cur]);
        if ((startMsaa >= 4) != (s.msaa >= 4)) text += lang::t(" (NEXT START)");
        const int next = choiceStep(cur, 4, selector("msaa", text.c_str(), cur > 0, cur < 3, sel), sel);
        if (next != cur) {
            s.msaa = kMsaa[next];
            s_changed = s_display = true;
        }
    }
    {
        static const int kLevels[] = {1, 2, 4, 8, 16};
        static const char* const kNames[] = {"OFF", "2x", "4x", "8x", "16x"};
        const bool sel = rowBegin(
            lang::t("Anisotropic filtering"),
            lang::t("Keeps textures sharp at steep angles (floors, walls and corridors running away from the camera). "
                    "Off: only where the game asks for it."));
        int cur = 0;
        while (cur < 4 && kLevels[cur] < s.anisotropy) cur++;
        const int next = choiceStep(cur, 5, selector("aniso", kNames[cur], cur > 0, cur < 4, sel), sel);
        if (next != cur) {
            s.anisotropy = kLevels[next];
            s_changed = s_display = true;
        }
    }
    // light and shadows: screen-space ambient occlusion (gx_bridge.cpp aoBeforeDraw)
    {
        static const char* const kShadows[] = {"OFF", "SOFT", "STRONG"};
        const char* text = lang::t("Light and shadows (BETA)");
        const bool sel =
            rowBegin(text, lang::t("Soft shadows where things meet: in corners, under crates and vehicles, around "
                                   "Snake and the guards, worked out from the picture's depth every frame "
                                   "(Direct3D 12 and Vulkan). Off: the "
                                   "game's own lighting."));
        const int cur = std::clamp(s.shadows, 0, 2);
        const int next = choiceStep(cur, 3, selector(text, kShadows[cur], cur > 0, cur < 2, sel), sel);
        if (next != cur) {
            s.shadows = next;
            s_changed = true;
        }
    }
    // the heliport's night sky (gx_bridge.cpp skyAfterDraw)
    if (toggleRow(lang::t("Night sky"), s.darkSky,
                  lang::t("At the heliport the green-grey sky and haze become a dark night sky with clouds, turning "
                          "with the camera, and what is far off fades into the night. Off: the game's own.")))
        s_changed = true;
    if (percentRow(lang::t("Fog"), s.fogStrength, lang::t("Adjust the strength of the game's fog."))) s_changed = true;
    // the HD texture pack - the one place for it (MODS no longer repeats it); its help says how many
    {
        static std::string help;
        help = lang::t(
            "The HD texture pack: the game's textures redrawn in high resolution (4K), the texts in the "
            "language chosen. Off: the GameCube's own textures.");
        if (s.customTextures && mods::loadedTextureCount())
            help += " (" + std::to_string(mods::loadedTextureCount()) +
                    lang::t(" replacement textures loaded (Dolphin's format).") + ")";
        if (toggleRow(lang::t("HD textures"), s.customTextures, help.c_str())) { hdTexturesChanged(s); }
    }
    heading(lang::t("PERFORMANCE"));
    // the graphics API Dawn renders with (gx_bridge.cpp: Aurora's desiredBackend), at the next start
    {
        static const char* const kApis[] = {"AUTOMATIC", "DIRECT3D 12", "VULKAN"};
        const char* text = lang::t("Graphics API");
        const bool sel =
            rowBegin(text, lang::t("What the picture is drawn with: Direct3D 12 or Vulkan (automatic: Direct3D 12 on "
                                   "Windows). Try the other one if the game shows glitches or stutters with your "
                                   "graphics card. Takes effect the next time MGSTT starts."));
        const int cur = std::clamp(s.backend, 0, 2);
        const int next = choiceStep(cur, 3, selector(text, kApis[cur], cur > 0, cur < 2, sel), sel);
        if (next != cur) {
            s.backend = next;
            s_changed = true;
        }
    }
    if (fpsRow(
            lang::t("Frame rate"), s.fps,
            lang::t(
                "60: play and cutscenes at 60 pictures a second. Game native: the game's own rate everywhere (the cutscenes as on the disc), lighter for the computer. The game's speed is the same either way.")))
        s_changed = s_display = true;
    if (toggleRow(
            lang::t("V-Sync"), s.vsync,
            lang::t("On: each frame waits for the display's refresh. Off: each frame is shown as soon as it is ready, "
                    "without tearing where the system allows it. The game keeps its own speed either way. If the frame "
                    "rate drops in fullscreen, try the other setting (and the graphics driver's own V-Sync on \"Use "
                    "the 3D application setting\").")))
        s_changed = s_display = true;
    if (cpuspeed::available()) {  // (SteamOS)
        const std::string help =
            lang::t(
                "SteamOS keeps the CPU near its base clock unless a game asks for more; a Steam Deck then runs "
                "busy places at 30 fps. On: the CPU at full speed while the game runs, as it was when the game "
                "quits. Uses more battery. Now: ") +
            cpuspeed::statusText() + ".";
        if (toggleRow(lang::t("Full CPU speed"), s.fullCpuSpeed, help.c_str())) {
            cpuspeed::apply(s.fullCpuSpeed);
            s_changed = true;
        }
    }
}

void pageDisplay(settings::Settings& s) {
    heading(lang::t("SCREEN"));
    {
        bool full = settings::fullscreenNow();  // (the launcher's Big Picture: fullscreen for the session)
        if (toggleRow(lang::t("Fullscreen"), full, lang::t("Also F11 or Alt+Enter."))) {
            s.fullscreen = full;
            s.fullscreenSession = false;
            s_changed = s_display = true;
        }
    }
    if (aspectRow(
            lang::t("Aspect ratio"), s.aspect,
            lang::t("Widescreen widens the 3D view and fills the screen in cutscenes. At most 48:9 (three screens "
                    "side by side): a wider window gets bars at the sides.")))
        s_changed = s_display = true;
    bezelRow(s);
    iconRow(s);
    if (toggleRow(
            lang::t("Remove letterbox"), s.noLetterbox,
            lang::t("Cutscenes and the game's event cameras fill the screen: the black bars above and below are left "
                    "out and the whole picture shows (the game draws it all behind them). Subtitles then sit over the "
                    "picture.")))
        s_changed = true;
    if (toggleRow(
            lang::t("Center cutscenes"), s.centerCutscenes,
            lang::t(
                "Cutscenes sit in the middle of the screen, between black bars of the same height, their subtitles in "
                "the lower bar. Off: the game's own framing, the picture high with the subtitles below it.")))
        s_changed = true;
    if (toggleRow(lang::t("HUD at screen edges"), s.hudEdges,
                  lang::t("Widescreen: the radar and other HUD pieces sit at the edges of the screen.")))
        s_changed = true;
    if (toggleRow(lang::t("Fill menu backgrounds"), s.tileMenus,
                  lang::t("Widescreen: the menus' panel backgrounds repeat into the sides of the screen.")))
        s_changed = true;
    if (percentRow(
            lang::t("CRT gamma correction"), s.crtGamma,
            lang::t(
                "Gamma and colors closer to how the game looked on a CRT TV (component video into a calibrated "
                "Sony PVM, as MGSHDFix does for the Master Collection). 100% is that filter, 0% is off, more is stronger."),
            0, 200, 5)) {
        AuroraSetColorCorrection(float(s.crtGamma) / 100.f);  // (live while the bar moves)
        s_changed = true;
    }
    if (toggleRow(
            lang::t("Dither pattern"), s.gameDither,
            lang::t(
                "The game blends a dither pattern over the picture, made for the GameCube's 640x480. At higher "
                "resolutions it shows as a grid over smooth gradients. Off, like Dolphin's \"Disable Dithering\" code.")))
        s_changed = true;
    if (toggleRow(
            lang::t("Show frame rate"), s.showFps,
            lang::t(
                "Our port's counter: frames per second, and under them each frame's time in milliseconds, in a corner "
                "of the picture.")))
        s_changed = true;
    if (s.showFps) {  // its corner
        static const char* const kCorners[] = {"TOP RIGHT", "TOP LEFT"};
        const char* text = lang::t("Frame rate corner");
        const bool sel = rowBegin(
            text, lang::t("Where the frame rate counter sits: the top right corner (our port's) or the top left."));
        const int cur = std::clamp(s.fpsCorner, 0, 1);
        const int next = choiceStep(cur, 2, selector(text, kCorners[cur], cur > 0, cur < 1, sel), sel);
        if (next != cur) {
            s.fpsCorner = next;
            s_changed = true;
        }
    }
}

const char* speakersLabel(settings::Speakers sp) {
    switch (sp) {
    case settings::Speakers::Stereo: return "Stereo";
    case settings::Speakers::Surround51: return "5.1 surround";
    case settings::Speakers::Surround71: return "7.1 surround";
    default: {
        const int n = audio::outputChannels();
        return n == 8   ? lang::t("Automatic (7.1)")
               : n == 6 ? lang::t("Automatic (5.1)")
                        : lang::t("Automatic (stereo)");
    }
    }
}

// our own mods (the folders our package puts in the mods folder): a name for each, and a
// row in the page where it belongs (shown only when the folder is there); file mods apply at the
// next start of the game
struct OurMod {
    const char* folder;
    const char* label;
};
constexpr OurMod kOurMods[] = {
    {"camera", "Camera mod"},
    {"ps1-soundtrack", "Classic OST mod"},
    {"ps1-ninja-voices", "PSX Ninja voices"},
    {"ps1-game-over", "PSX Game Over music"},
    {"ps1-menu-music", "PSX menu music"},
    {"ps1-title-start", "PSX title START sound"},
    {"ps1-menu-se", "PSX menu sounds"},
    {"ps1-title", "PSX title screen"},
    {"intro-4k", "Intro Remake"},
    {"ps1-codec-naomi", "PSX Codec voice: Naomi"},
    {"ps1-codec-mei-ling", "PSX Codec voice: Mei Ling"},
    {"ps1-codec-naomi-mei-ling", "PSX Codec voices: Naomi and Mei Ling"},
    {"lang-pt-br", "Brazilian Portuguese translation"},
    {"voice-es", "PSX Spanish dub"},  // (its folder name showed)
    {"disc-change", "Disc change animation"},
};
bool sameName(const std::string& a, const char* b) {
    if (a.size() != strlen(b)) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}
const char* ourModLabel(const std::string& folder) {
    for (const OurMod& m : kOurMods)
        if (sameName(folder, m.folder)) return m.label;
    return nullptr;
}
// the mod's on / off (-1: no such folder)
int ourModState(const char* folder) {
    for (const auto& m : filemods::list())
        if (sameName(m.name, folder)) return m.on ? 1 : 0;
    return -1;
}
void ourModRow(const char* folder, const char* label, const char* help) {
    const int on = ourModState(folder);
    if (on < 0) return;
    bool v = on == 1;
    const std::string h = std::string(help) + lang::t(" Switching it takes effect the next time the game starts.");
    if (toggleRow(label, v, h.c_str())) filemods::setOn(folder, v);
}

void pageAudio(settings::Settings& s) {
    heading(lang::t("VOLUME"));
    if (percentRow(lang::t("Master volume"), s.volume,
                   lang::t("Everything the game plays. Music, speech and effects have their own levels below.")))
        s_changed = true;
    // (effects, music and speech, each with its volume, under the master: ax_dsp.cpp
    // audioKindGain, by what the voice's ARAM was read from - hw.cpp, file_mods.cpp lastReadAudioKind)
    if (percentRow(lang::t("Music volume"), s.volumeMusic,
                   lang::t("The soundtrack, in play and in the menus. Under the master volume.")))
        s_changed = true;
    if (percentRow(lang::t("Speech volume"), s.volumeVoice,
                   lang::t("Codec calls, cutscenes and the voices heard in play. Under the master volume.")))
        s_changed = true;
    if (percentRow(
            lang::t("Effects volume"), s.volumeEffects,
            lang::t(
                "Shots, steps, alerts, the menus' sounds: everything that is not music or speech. Under the master volume.")))
        s_changed = true;
    // up to 200 %, heard as it moves
    {
        void achSoundPlay(int kind);  // (below)
        const int before = s.volumeAchievements;
        if (percentRow(lang::t("Achievements volume"), s.volumeAchievements,
                       lang::t("The achievement toast's sound, up to 200 %. Under the master volume."), 0, 200, 10)) {
            s_changed = true;
            if (s.volumeAchievements != before) achSoundPlay(s.raSound);
        }
    }
    heading(lang::t("OUTPUT"));
    if (enumRow(
            lang::t("Speakers"), s.speakers, speakersLabel,
            lang::t("Stereo plays the game's Pro Logic II surround matrix-encoded, for a receiver's decoder. 5.1 and "
                    "7.1 play it on speakers of their own (the game's sound setting must be STEREO, not MONO)."))) {
        s_changed = true;
        audio::setSpeakers(int(s.speakers));
    }
    if (toggleRow(lang::t("Sound in background"), s.backgroundAudio,
                  lang::t("Keep playing sound while another window has the focus. Off: silent until you come back.")))
        s_changed = true;
    // the dub: the game's own English (every disc carries the same English voices, the
    // Japanese one too), or, with the language a dub mod is for (mods folder voice-<code> with files
    // for this disc: voice-es, the PlayStation game's Spanish dub, Europe's disc 1), that mod's
    {
        heading(lang::t("VOICES"));
        // (the PSX Spanish dub chosen here, whatever the menu's language) a dub mod with files for
        // this region's disc: voice-es
        const std::string code = "es";
        bool dub = false;
        for (const auto& m : filemods::list()) {
            std::string n = m.name;
            for (char& c : n) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (n == "voice-" + code && m.files) dub = true;
        }
        if (!dub) {
            infoRow(
                lang::t("Voice language"), lang::t("ENGLISH (THE GAME'S OWN)"),
                lang::t(
                    "The Twin Snakes was dubbed in English only: the American, European and Japanese discs carry the "
                    "same English voices, with subtitles in the language chosen. With the language set to Spanish "
                    "(Europe's disc), the PlayStation game's Spanish dub can be chosen here instead (a mod)."),
                kText);
        } else {
            static const char* const kDubs[] = {"ORIGINAL (ENGLISH)", "SPANISH (PSX)"};
            const char* text = lang::t("Voice language");
            const bool sel =
                rowBegin(text, lang::t("Original: the game's own English voices (the vanilla game). Spanish: the "
                                       "PlayStation Metal Gear Solid's Spanish dub on the Codec, in the cutscenes "
                                       "and in the videos of disc 1, matched line by line to The Twin Snakes (mod "
                                       "by jefazo2k5; lines the remake changed too much stay in English). Takes "
                                       "effect the next time the game "
                                       "starts."));
            const int cur = s.voiceLanguage == code ? 1 : 0;
            const int next = choiceStep(cur, 2, selector(text, kDubs[cur], cur > 0, cur < 1, sel), sel);
            if (next != cur) {
                s.voiceLanguage = next ? code : std::string();
                s_changed = true;
                filemods::setOn("voice-" + code, next != 0);  // (its folder on too - it was off in mods_off)
                filemods::refresh();  // (before the game starts: the dub's mod on / off at once)
                logf("menu", "voice language: %s", next ? code.c_str() : "the game's own");
            }
        }
    }
    // back in AUDIO
    psxSoundRows();
}

// the PSX game's sounds: AUDIO > PSX SOUNDS (out of MODS again)
void psxSoundRows() {
    bool any = false;
    for (const char* f : {"ps1-soundtrack", "ps1-game-over", "ps1-menu-music", "ps1-title-start", "ps1-menu-se"})
        any |= ourModState(f) >= 0;
    if (!any) return;
    heading(lang::t("PSX SOUNDS"));
    ourModRow(
        "ps1-soundtrack", lang::t("Classic OST mod"),
        lang::t(
            "Classic OST mod v1.4 by AfroJackX: the soundtrack of the original Metal Gear Solid (PlayStation) in "
            "place of The Twin Snakes' own, area by area, Caution, Evasion, the bosses and the Briefing included. Where "
            "the original had no music (the Canyon), the remake's track stays. Some tracks play in other places than on "
            "the PlayStation, because The Twin Snakes reuses its songs (the Tank Hangar theme in the Nuke Building). Off: "
            "The Twin Snakes' own soundtrack. Takes effect the next time the game starts."));
    ourModRow("ps1-game-over", lang::t("PSX Game Over music"),
              lang::t("The PlayStation game's Game Over music and sound."));
    ourModRow("ps1-menu-music", lang::t("PSX menu music"), lang::t("The PlayStation game's music in the title menu."));
    ourModRow("ps1-title-start", lang::t("PSX title START sound"),
              lang::t("The PlayStation game's gunshot when START is pressed on the title screen."));
    ourModRow(
        "ps1-menu-se", lang::t("PSX menu sounds"),
        lang::t("The PlayStation game's cursor and back sounds in the title menus, and its alert and gunshot in the "
                "quit dialog."));
}

// the PSX English voice mods are BETA (requirements review): only in the secret menu
void betaVoiceRows(settings::Settings& s) {
    ourModRow(
        "ps1-ninja-voices", lang::t("PSX Ninja voices (BETA)"),
        lang::t("The Cyborg Ninja's voice from the PlayStation game, in his fights and on the Codec, with the text in "
                "the language chosen."));
    // the Codec voices (Naomi, Mei Ling): in development, locked off like the katana (filemods::locked)
    infoRow(
        lang::t("PSX Codec voices (BETA)"), lang::t("IN DEVELOPMENT"),
        lang::t(
            "Naomi's and Mei Ling's voices from the PlayStation game on the Codec: they are being finished and will "
            "be switched on here."),
        kAlert);
    (void)s;
}

// The game's own life, O2 and ammo kept at their most while in play (hle_game.cpp cheatsTick).
void pageCheats(settings::Settings& s) {
    heading(lang::t("CHEATS"));
    if (toggleRow(
            lang::t("Pass the torture"), s.passTorture,
            lang::t("Ocelot's torture: Snake's life stays full, so he holds out to the end of each round without a "
                    "button pressed (do not submit). It keeps his life full in every scene and fight while on.")))
        s_changed = true;
    if (toggleRow(lang::t("Infinite O2"), s.infiniteO2, lang::t("The O2 gauge stays full underwater and in gas.")))
        s_changed = true;
    if (toggleRow(lang::t("Infinite grip"), s.infiniteGrip,
                  lang::t("Hanging from a ledge or a railing, Snake's grip never runs out.")))
        s_changed = true;
    if (toggleRow(lang::t("No reload"), s.noReload, lang::t("The magazine of the weapon in hand stays full.")))
        s_changed = true;
    if (toggleRow(
            lang::t("Max grip level"), s.maxGrip,
            lang::t("Snake's grip is at its highest level (as after all the pull-ups): he hangs on the longest.")))
        s_changed = true;
    if (toggleRow(lang::t("Radar in alert mode"), s.radarAlert,
                  lang::t("The radar keeps showing the map during an alert, evasion and caution. The alert itself runs "
                          "as usual (the enemies, the music, the alert count). A jammed radar stays jammed.")))
        s_changed = true;
    // Dolphin's codes for this game, built in (cheat_list.h; hle_game.cpp cheatsTick)
    const auto bitRow = [](const char* label, auto& bits, size_t i, const char* help) {
        using T = std::remove_reference_t<decltype(bits)>;
        bool on = (bits >> i) & 1;
        if (toggleRow(label, on, help)) {
            bits = on ? T(bits | (T(1) << i)) : T(bits & ~(T(1) << i));
            s_changed = true;
        }
    };
    const auto allRow = [](const char* label, auto& bits, size_t n, const char* help) {
        using T = std::remove_reference_t<decltype(bits)>;
        const T all = n >= sizeof(T) * 8 ? T(~T(0)) : T((T(1) << n) - 1);
        const bool full = (bits & all) == all;
        if (buttonRow(label, full ? lang::t("ALL OFF") : lang::t("ALL ON"), help)) {
            bits = full ? T(0) : all;
            s_changed = true;
        }
    };
    char help[320];
    heading(lang::t("WEAPONS"));
    // A weapon the story gives later can start its fight early and leave the game stuck: the PSG1
    // before Meryl is shot starts Sniper Wolf's fight at once, and the passage stays shut until she
    // is beaten. Turning on the PSG1, the PSG1-T or every weapon takes
    // a second press, with the warning shown under the row meanwhile; moving off the row cancels.
    {
        static int s_softlockArmed = -1;  // the row waiting for its second press: a weapon's index, or -2 Every weapon
        static const char* const kSoftlockWarning =
            "THIS CAN LEAVE THE GAME STUCK. A weapon the story has not given Snake yet can start its fight early: "
            "with the PSG1, Sniper Wolf's fight starts at once and the passage stays shut until she is beaten. "
            "Press again to accept.";
        const auto warnLine = [] {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.42f, 0.42f, 1.f));
            ImGui::TextWrapped("%s", kSoftlockWarning);
            ImGui::PopStyleColor();
            // (the row at the list's bottom edge: the list scrolls so the whole warning shows)
            if (ImGui::GetItemRectMax().y > ImGui::GetWindowPos().y + ImGui::GetWindowHeight())
                ImGui::SetScrollHereY(1.f);
        };
        using T = decltype(s.cheatWeapons);
        constexpr size_t n = std::size(cheats::kWeapons);
        const T all = n >= sizeof(T) * 8 ? T(~T(0)) : T((T(1) << n) - 1);
        T risky = 0;  // the PSG1 and the PSG1-T
        for (size_t i = 0; i < n; i++)
            if (!strcmp(cheats::kWeapons[i].key, "psg1") || !strcmp(cheats::kWeapons[i].key, "psg1t"))
                risky |= T(T(1) << i);
        {
            const bool full = (s.cheatWeapons & all) == all, armed = s_softlockArmed == -2;
            const int row = s_row;
            if (buttonRow(
                    lang::t("Every weapon"),
                    full    ? lang::t("ALL OFF")
                    : armed ? lang::t("PRESS AGAIN: OK")
                            : lang::t("ALL ON"),
                    armed
                        ? kSoftlockWarning
                        : lang::t("Turns every weapon below on or off. A weapon the story has not given Snake yet can "
                                  "start a fight early and leave the game stuck: with the PSG1, Sniper Wolf's fight "
                                  "starts at once."),
                    armed ? kAmber : kText)) {
                if (full || armed || !(all & ~s.cheatWeapons & risky)) {
                    if (!full && armed) logf("menu", "cheats: every weapon on (the softlock warning accepted)");
                    s.cheatWeapons = full ? T(0) : all;
                    s_changed = true;
                    s_softlockArmed = -1;
                } else {
                    s_softlockArmed = -2;
                }
            }
            if (s_softlockArmed == -2 && s_rowSel[s_section] != row) s_softlockArmed = -1;
            if (s_softlockArmed == -2) warnLine();
        }
        for (size_t i = 0; i < n; i++) {
            const auto& g = cheats::kWeapons[i];
            snprintf(
                help, sizeof help,
                lang::t("Snake gets this weapon, its ammo kept at the most it holds (%d). Turning this off leaves it "
                        "with him. Before the story gives it, it can start a fight early and leave the game stuck."),
                g.amount);
            if (!(risky >> i & 1) || (s.cheatWeapons >> i & 1)) {
                bitRow(g.label, s.cheatWeapons, i, help);
                continue;
            }
            const int row = s_row;
            const bool armed = s_softlockArmed == int(i);
            bool on = false;
            if (toggleRow(g.label, on, armed ? kSoftlockWarning : help)) {
                if (armed) {
                    s.cheatWeapons = T(s.cheatWeapons | (T(1) << i));
                    s_changed = true;
                    s_softlockArmed = -1;
                    logf("menu", "cheats: %s on (the softlock warning accepted)", g.label);
                } else {
                    s_softlockArmed = int(i);
                }
            }
            if (s_softlockArmed == int(i) && s_rowSel[s_section] != row) s_softlockArmed = -1;
            if (s_softlockArmed == int(i)) warnLine();
        }
    }
    heading(lang::t("ITEMS"));
    allRow(lang::t("Every item"), s.cheatItems, std::size(cheats::kItems),
           lang::t("Turns every item below on or off."));
    for (size_t i = 0; i < std::size(cheats::kItems); i++) {
        const auto& g = cheats::kItems[i];
        if (g.amount > 1 && g.slot == 18)
            snprintf(help, sizeof help, "%s", lang::t("Snake gets a level 99 keycard: every locked door opens."));
        else if (g.amount > 1)
            snprintf(help, sizeof help, lang::t("Snake gets %d of these and never runs out."), g.amount);
        else snprintf(help, sizeof help, "%s", lang::t("Snake gets this item. Turning this off leaves it with him."));
        bitRow(g.label, s.cheatItems, i, help);
    }
    {
        const bool sel = rowBegin(lang::t("PAL key"),
                                  lang::t("The card key that changes with the temperature: held in the form chosen "
                                          "here (warm yellow, cold blue, hot red), or none. As the game has it: no "
                                          "change."));
        static const char* const kNames[] = {"AS THE GAME HAS IT", "NONE", "WARM (YELLOW)", "COLD (BLUE)", "HOT (RED)"};
        const int cur = std::clamp(s.palKey, -1, 3) + 1;
        const int next = choiceStep(cur, 5, selector("palkey", kNames[cur], cur > 0, cur < 4, sel), sel);
        if (next != cur) {
            s.palKey = next - 1;
            s_changed = true;
        }
    }
    heading(lang::t("RANK"));
    if (toggleRow(lang::t("Low total game time"), s.rankLowTime,
                  lang::t("The play time the game counts for its end-of-game rank (and shows on saves) stays at a few "
                          "seconds.")))
        s_changed = true;
    if (toggleRow(lang::t("Saved 0 times"), s.rankNoSaves, lang::t("The rank's count of saves stays at 0.")))
        s_changed = true;
    if (toggleRow(lang::t("Continued 0 times"), s.rankNoContinues,
                  lang::t("The rank's count of continues stays at 0.")))
        s_changed = true;
    if (toggleRow(lang::t("999 kills"), s.rank999Kills, lang::t("The rank's count of enemies killed is 999.")))
        s_changed = true;
    if (toggleRow(lang::t("0 rations used"), s.rankNoRations, lang::t("The rank's count of rations used stays at 0.")))
        s_changed = true;
    // the footnote that sent players to import codes from Dolphin on the MODS page is left out:
    // that page has no such import any more, and there is no Dolphin import on the settings
}

}  // namespace menu_impl
}  // namespace rt::gfx
