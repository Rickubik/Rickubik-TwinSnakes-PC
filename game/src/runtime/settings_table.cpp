// Every key of settings.ini in one table, in the file's order: how it is read, how it is written, and the lines that explain
// it to who opens the file. A new setting is a member of Settings and a row here; tests/settings holds the two together.
#include "settings_table.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <string_view>

#include "characters.h"
#include "cheat_list.h"
#include "field_colours.h"
#include "runtime.h"
#include "scene_remake.h"

namespace rt::settings {
int g_applyPresetOnce = 0;  // (apply_preset=N from the launcher: the menu applies the whole preset once, menuDraw)

// (settings.ini's words for these three)
const char* buttonPromptsName(ButtonPrompts p) {
    switch (p) {
    case ButtonPrompts::Xbox: return "xbox";
    case ButtonPrompts::PlayStation: return "playstation";
    case ButtonPrompts::GameCube: return "gamecube";
    default: return "auto";
    }
}
const char* stickCurveName(StickCurve c) {
    switch (c) {
    case StickCurve::Linear: return "linear";
    case StickCurve::GameCube: return "gamecube";
    default: return "smooth";
    }
}
const char* speakersName(Speakers s) {
    switch (s) {
    case Speakers::Stereo: return "stereo";
    case Speakers::Surround51: return "5.1";
    case Speakers::Surround71: return "7.1";
    default: return "auto";
    }
}

bool languageValid(const std::string& l) {
    return std::any_of(std::begin(kLanguages), std::end(kLanguages), [&](const char* k) { return l == k; });
}

namespace {
bool s_perfDefaultsSeen = false;  // perf_defaults in settings.ini

// --- a value's text -> the member; false: not a value it takes, and the member stays as it is ----
bool isNumber(const std::string& v, int& n) {
    char* end = nullptr;
    const long l = strtol(v.c_str(), &end, 10);
    if (end == v.c_str()) return false;
    n = int(std::clamp(l, -1000000000L, 1000000000L));
    return true;
}
bool isFlag(const std::string& v, bool& on) {
    int n = 0;
    if (v == "1" || v == "true" || v == "on" || v == "yes") return on = true, true;
    if (v == "false" || v == "off" || v == "no" || isNumber(v, n)) return on = false, true;
    return false;
}
template <auto M>
bool readFlag(Settings& s, const std::string& v) {
    return isFlag(v, s.*M);
}
template <auto M, int Low, int High>
bool readNumber(Settings& s, const std::string& v) {
    int n = 0;
    if (!isNumber(v, n)) return false;
    s.*M = std::clamp(n, Low, High);
    return true;
}
template <auto M, int Count>
bool readChoice(Settings& s, const std::string& v) {
    int n = 0;
    if (!isNumber(v, n) || n < 0 || n >= Count) return false;
    s.*M = std::remove_reference_t<decltype(s.*M)>(n);
    return true;
}
// the highest of the steps the number reaches
template <auto M, int First, int... Steps>
bool readSteps(Settings& s, const std::string& v) {
    int n = 0;
    if (!isNumber(v, n)) return false;
    s.*M = First;
    ((n >= Steps ? void(s.*M = Steps) : void()), ...);
    return true;
}
template <auto M, const auto& Words, int First>
bool readWords(Settings& s, const std::string& v) {
    for (int i = 0; i < int(std::size(Words)); i++)
        if (v == Words[i]) return s.*M = i + First, true;
    return false;
}
template <auto M, auto Name, int Count>
bool readNamed(Settings& s, const std::string& v) {
    using E = std::remove_reference_t<decltype(s.*M)>;
    for (int i = 0; i < Count; i++)
        if (v == Name(E(i))) return s.*M = E(i), true;
    return false;
}
template <auto M>
bool readText(Settings& s, const std::string& v) {
    return s.*M = v, true;
}

// --- the member -> its text ----------------------------------------------------------------------
std::string textOf(const std::string& v) { return v; }
template <typename T>
std::string textOf(T v) {
    return std::to_string(int(v));
}
template <auto M>
std::string write(const Settings& s) {
    return textOf(s.*M);
}
template <auto M, const auto& Words, int First>
std::string writeWords(const Settings& s) {
    return Words[std::clamp(s.*M - First, 0, int(std::size(Words)) - 1)];
}
template <auto M, auto Name>
std::string writeNamed(const Settings& s) {
    return Name(s.*M);
}

// --- the ones with rules of their own ------------------------------------------------------------
bool readPeak(Settings& s, const std::string& v) {  // 0: the display's own
    int n = 0;
    if (!isNumber(v, n)) return false;
    s.hdrPeak = n <= 0 ? 0 : std::clamp(n, 400, 4000);
    return true;
}
bool readFps(Settings& s, const std::string& v) {
    int n = 0;
    if (!isNumber(v, n) || std::find(std::begin(kFpsChoices), std::end(kFpsChoices), n) == std::end(kFpsChoices))
        return false;
    s.fps = n;
    return true;
}
bool readPerfDefaults(Settings&, const std::string&) { return s_perfDefaultsSeen = true; }
std::string writeOne(const Settings&) { return "1"; }
bool readLetterbox(Settings& s, const std::string& v) {
    if (v == "2" || v == "fill") return s.noLetterbox = true;
    return isFlag(v, s.noLetterbox);
}
bool readIcon(Settings& s, const std::string& v) {  // (helix and radar gone -> PC Port)
    int n = 0;
    if (!isNumber(v, n)) return false;
    s.icon = n == 2 || n == 5 ? 1 : std::clamp(n, 1, 64);
    return true;
}
bool readSubtitleScale(Settings& s, const std::string& v) {
    int n = 0;
    if (!isNumber(v, n)) return false;
    s.subtitleScale = 25 * ((std::clamp(n, 75, 150) + 12) / 25);
    return true;
}
bool readStartDisc(Settings& s, const std::string& v) {
    int n = 0;
    if (!isNumber(v, n)) return false;
    s.startDisc = n == 2 ? 2 : 1;
    return true;
}
// "<scene>:<0, 1 or 2>|...": a scene that is not in it is as the remake made it
bool readSceneModes(Settings& s, const std::string& v) {
    static_assert(std::size(decltype(s.sceneModes){}) == kSceneChoices);
    for (int i = 0; i < kSceneChoices; i++) {
        const std::string name = std::string("|") + kSceneList[i].key + ":";
        const size_t at = ("|" + v).find(name);
        const char mode = at == std::string::npos ? '0' : ("|" + v + "0")[at + name.size()];
        s.sceneModes[i] = mode == '1' || mode == '2' ? mode - '0' : 0;
    }
    return true;
}
std::string writeSceneModes(const Settings& s) {
    std::string modes;
    for (int i = 0; i < kSceneChoices; i++)
        if (s.sceneModes[i])
            modes +=
                (modes.empty() ? "" : "|") + std::string(kSceneList[i].key) + ":" + std::to_string(s.sceneModes[i]);
    return modes;
}
// cheat_items= / cheat_weapons=: keys from cheat_list.h, comma-separated -> bit i for entry i
template <size_t N>
unsigned long long parseNames(const std::string& v, const cheats::Give (&list)[N]) {
    unsigned long long bits = 0;
    size_t at = 0;
    while (at <= v.size()) {
        size_t end = v.find_first_of(",+", at);  // (+ too: MGSTT_SET lists)
        if (end == std::string::npos) end = v.size();
        const std::string_view name(v.data() + at, end - at);
        for (size_t i = 0; i < N; i++)
            if (name == list[i].key) bits |= 1ull << i;
        at = end + 1;
    }
    return bits;
}
template <size_t N>
std::string joinNames(unsigned long long bits, const cheats::Give (&list)[N]) {
    std::string s;
    for (size_t i = 0; i < N; i++)
        if (bits >> i & 1) s += (s.empty() ? "" : ",") + std::string(list[i].key);
    return s;
}
bool readItems(Settings& s, const std::string& v) { return s.cheatItems = parseNames(v, cheats::kItems), true; }
bool readWeapons(Settings& s, const std::string& v) {
    return s.cheatWeapons = unsigned(parseNames(v, cheats::kWeapons)), true;
}
std::string writeItems(const Settings& s) { return cheatItemNames(s.cheatItems); }
std::string writeWeapons(const Settings& s) { return cheatWeaponNames(s.cheatWeapons); }
bool readLanguage(Settings& s, const std::string& v) { return s.language = languageValid(v) ? v : std::string(), true; }
bool onlyOf(const std::string& v, size_t most, const char* letters) {
    return v.size() <= most && v.find_first_not_of(letters) == std::string::npos;
}
bool readVoiceLanguage(Settings& s, const std::string& v) {
    return s.voiceLanguage = onlyOf(v, 8, "abcdefghijklmnopqrstuvwxyz-") ? v : std::string(), true;
}
bool readPs1Voices(Settings& s, const std::string& v) {
    return s.ps1Voices = onlyOf(v, 400, "abcdefghijklmnopqrstuvwxyz0123456789_|") ? v : std::string(), true;
}

// --- the actions' own keys and buttons: a line for each action ----------------------------------
const char* const kHotkeyNames[HkCount] = {"save_state",    "load_state",      "next_slot",
                                           "previous_slot", "toggle_textures", "log_marker"};
template <typename Binds, size_t N>
std::string bindLines(const char* head, const char* const (&keys)[N], const Binds& binds) {
    std::string t;
    for (size_t i = 0; i < N; i++) t += std::string(head) + keys[i] + "=" + binds[i] + "\n";
    return t;
}
std::string writeKeys(const Settings& s) { return bindLines("kbm_", kKbmActionKeys, s.kbmBinds); }
std::string writeButtons(const Settings& s) { return bindLines("pad_", kPadActionKeys, s.padBinds); }
std::string writeHotkeys(const Settings& s) {
    std::string t;
    for (int a = 0; a < HkCount; a++) {
        t += std::string("hotkey_") + kHotkeyNames[a] + "_pad=" + s.hotkeyPad[a] + "\n";
        t += std::string("hotkey_") + kHotkeyNames[a] + "_keys=" + s.hotkeyKeys[a] + "\n";
    }
    return t;
}
std::string* bindOf(Settings& s, const std::string& key) {
    for (size_t i = 0; i < std::size(kKbmActionKeys); i++)
        if (key == std::string("kbm_") + kKbmActionKeys[i]) return &s.kbmBinds[i];
    for (size_t i = 0; i < std::size(kPadActionKeys); i++)
        if (key == std::string("pad_") + kPadActionKeys[i]) return &s.padBinds[i];
    for (int a = 0; a < HkCount; a++) {
        const std::string base = std::string("hotkey_") + kHotkeyNames[a];
        if (key == base + "_pad") return &s.hotkeyPad[a];
        if (key == base + "_keys") return &s.hotkeyKeys[a];
    }
    return nullptr;
}

constexpr const char* kCoverWords[] = {"manual", "auto"};
constexpr const char* kPostureWords[] = {"classic", "modern"};
constexpr const char* kDpadWords[] = {"walk", "shortcuts"};
constexpr const char* kCodecSwitchWords[] = {"sticks", "dpad", "none"};
constexpr const char* kButtonWords[] = {"mgs2", "gamecube"};
constexpr const char* kKeyboardWords[] = {"mc_b", "mc_a", "gamecube"};
constexpr const char* kLowerWords[] = {"off", "l3", "r3", "both"};

using Read = bool (*)(Settings&, const std::string&);
using Write = std::string (*)(const Settings&);
struct Row {
    const char* key;  // null: write gives whole lines (the actions' keys)
    const char* note;  // the lines before it in the file
    Read read;
    Write write;
};
template <auto M>
constexpr Row flag(const char* key, const char* note) {
    return {key, note, readFlag<M>, write<M>};
}
template <auto M, int Low, int High>
constexpr Row number(const char* key, const char* note) {
    return {key, note, readNumber<M, Low, High>, write<M>};
}
template <auto M, int Count>
constexpr Row choice(const char* key, const char* note) {
    return {key, note, readChoice<M, Count>, write<M>};
}
template <auto M, int... Steps>
constexpr Row steps(const char* key, const char* note) {
    return {key, note, readSteps<M, Steps...>, write<M>};
}
template <auto M, const auto& Words, int First = 0>
constexpr Row words(const char* key, const char* note) {
    return {key, note, readWords<M, Words, First>, writeWords<M, Words, First>};
}
template <auto M, auto Name, int Count>
constexpr Row named(const char* key, const char* note) {
    return {key, note, readNamed<M, Name, Count>, writeNamed<M, Name>};
}
template <auto M>
constexpr Row text(const char* key, const char* note) {
    return {key, note, readText<M>, write<M>};
}

const Row kRows[] = {
    text<&Settings::discPath>(
        "disc_path",
        "# your Twin Snakes disc 1 image (chosen in the launcher); empty: one next to MGSTT, else it asks\n"),
    flag<&Settings::saveSync>(
        "save_sync",
        "# the memory card kept the same on several computers, through a folder one of your own programs syncs\n"),
    text<&Settings::saveSyncFolder>("save_sync_folder", nullptr),
    number<&Settings::character, 0, characters::kCount - 1>(
        "character",
        "# who is played in Snake's place: 0 Snake, 1 Snake in the tuxedo, 2 Meryl, 3 Gray Fox, 4 Sniper Wolf, 5 Ocelot,\n"
        "# 6 Liquid, 7 Mantis, 8 Raven, 9 a Genome soldier\n"),
    text<&Settings::disc2Path>(
        "disc2_path", "# your disc 2 image (chosen in the launcher; any folder); empty: the one next to disc 1\n"),
    flag<&Settings::launcher>("launcher",
                              "# the launcher (these settings before the game starts); 0: straight into the game\n"),
    flag<&Settings::contentOffered>("content_offered", nullptr),
    flag<&Settings::fullscreen>("fullscreen", nullptr),
    choice<&Settings::resolution, int(Resolution::Count)>("resolution",
                                                          "# 0 window size, 1 480p, 2 960p, 3 1440p, 4 2160p (4K)\n"),
    number<&Settings::upscaler, 0, 4>(
        "upscaler",
        "# AMD FSR 1.0, the game drawn smaller and enlarged: 0 off, 1 ultra quality, 2 quality, 3 balanced, 4 performance\n"),
    number<&Settings::upscalerSharpness, 0, 100>("upscaler_sharpness", nullptr),
    flag<&Settings::frameGen>(
        "frame_generation",
        "# frame generation (BETA): a picture between each two of the game's, with V-Sync on a display of 100 Hz or more\n"),
    flag<&Settings::hdr>(
        "hdr",
        "# HDR, on a display in HDR mode: white and peak in nits (peak 0: the display's), highlights in percent\n"),
    number<&Settings::hdrPaperWhite, 80, 500>("hdr_paper_white", nullptr),
    Row{"hdr_peak", nullptr, readPeak, write<&Settings::hdrPeak>},
    number<&Settings::hdrHighlights, 0, 100>("hdr_highlights", nullptr),
    steps<&Settings::msaa, 1, 2, 4, 8>("msaa", "# multisample anti-aliasing: 1 off, 4 (4x); from the next start\n"),
    steps<&Settings::anisotropy, 1, 2, 4, 8, 16>(
        "anisotropy", "# anisotropic filtering forced on: 1 off (the game's own), 2, 4, 8, 16\n"),
    choice<&Settings::aspect, int(Aspect::Count)>(
        "aspect",
        "# 0 4:3, 1 16:9, 2 16:10, 3 21:9, 4 32:9, 6 48:9 (three screens), 5 match the window (at most 48:9)\n"),
    Row{"fps", nullptr, readFps, write<&Settings::fps>},
    flag<&Settings::showFps>("show_fps", nullptr),
    number<&Settings::fpsCorner, 0, 1>("fps_corner", nullptr),
    number<&Settings::inputOverlay, 0, 2>(
        "input_overlay",
        "# the buttons being pressed, over the picture: 0 off, 1 at the top, 2 at the bottom; size 0 to 2\n"),
    number<&Settings::inputOverlaySize, 0, 2>("input_overlay_size", nullptr),
    flag<&Settings::vsync>("vsync",
                           "# V-Sync: frames wait for the display's refresh (0: shown as soon as they are ready)\n"),
    flag<&Settings::pauseInMenu>("pause_in_menu", "# the game holds still while this menu is open in play\n"),
    flag<&Settings::ubershaders>("ubershaders",
                                 "# a generic shader draws objects whose own shader is still compiling (no pop-in)\n"),
    Row{"perf_defaults", nullptr, readPerfDefaults, writeOne},
    flag<&Settings::precompileShaders>(
        "precompile_shaders",
        "# every shader this PC has seen compiled before the game starts (0: start at once, shaders compile in play)\n"),
    flag<&Settings::fullCpuSpeed>(
        "full_cpu_speed", "# SteamOS: the CPU at full speed while the game runs (the governor \"performance\")\n"),
    flag<&Settings::hudEdges>("hud_edges", nullptr),
    Row{"no_letterbox",
        "# cutscenes and event cameras without the black bars above and below (1)\n"
        "# cutscenes' black bars: 0 kept, 1 left out (the whole picture), 2 fill the widescreen (zoomed, the sides opened up)\n",
        readLetterbox, write<&Settings::noLetterbox>},
    flag<&Settings::briefingClean>(
        "briefing_clean",
        "# the mission briefing without what makes it a security camera's tape: the lines, the bands and the black bars (1)\n"),
    flag<&Settings::centerCutscenes>(
        "center_cutscenes",
        "# cutscenes centered between bars of equal height (their subtitles hidden); 0: the game's framing\n"),
    number<&Settings::codecCenter, 0, 2>(
        "codec_center",
        "# the Codec's screen: 0 the game's, 1 its panel centered without the text box, 2 the same larger\n"),
    flag<&Settings::crawlShade>(
        "crawl_shade", "# the dark ring of the crawl view (first person in a duct or under a wall); 0: left out\n"),
    flag<&Settings::darkSky>("dark_sky", nullptr),
    number<&Settings::shadows, 0, 2>("shadows", nullptr),
    number<&Settings::preset, 0, 5>(
        "preset",
        "# (MGSTT) the GRAPHICS preset: 0 custom, 1 original GameCube, 2 next gen, 3 mix, 4 PSX HD, 5 Vanilla HD; 4:3 side art 0 off, 1-14; the program icon 1-12 (icons/)\n"),
    number<&Settings::bezel, 0, 63>("bezel", nullptr),
    Row{"icon", nullptr, readIcon, write<&Settings::icon>},
    flag<&Settings::pliskinFace>("face_pliskin", nullptr),
    number<&Settings::codecFaces, 0, 1>("codec_faces",
                                        "# the Codec's faces: 0 the game's, 1 CODEC 4K (the originals upscaled)\n"),
    number<&Settings::cameraStyle, 0, 3>(
        "camera_style",
        "# the camera mod's camera: style 0 classic, 1 dynamic third person, 2 over the shoulder, 3 first person;\n"
        "# aim over the shoulder with the weapon raised; shoulder 0 right, 1 left; field of view, distance and\n"
        "# right stick speed in percent; height -100..100; smoothing 0..100; collision keeps it out of walls\n"),
    flag<&Settings::cameraAim>("camera_aim", nullptr),
    flag<&Settings::famasShoulderAim>("famas_shoulder_aim", nullptr),
    number<&Settings::cameraShoulder, 0, 1>("camera_shoulder", nullptr),
    number<&Settings::cameraFov, 70, 130>("camera_fov", nullptr),
    number<&Settings::gameFov, 80, 130>("game_fov", nullptr),
    number<&Settings::sceneFov, 80, 130>("scene_fov", nullptr),
    number<&Settings::cameraDistance, 50, 200>("camera_distance", nullptr),
    number<&Settings::cameraHeight, -100, 100>("camera_height", nullptr),
    number<&Settings::cameraSensitivity, 25, 300>("camera_sensitivity", nullptr),
    number<&Settings::cameraSmoothing, 0, 100>("camera_smoothing", nullptr),
    flag<&Settings::cameraCollision>("camera_collision", nullptr),
    flag<&Settings::crawlCamera>("crawl_camera",
                                 "# the camera mod's camera kept in ducts and under things where it has room\n"),
    words<&Settings::modCover, kCoverWords>(
        "mod_cover",
        "# flat against a wall with the camera mod's cameras: manual (the Cover button) or auto (pushed into it)\n"),
    words<&Settings::posture, kPostureWords>("posture", nullptr),
    flag<&Settings::detectMark>("detect_mark",
                                "# a mark towards the guard who is noticing Snake, white, then red (0 off)\n"),
    flag<&Settings::cameraCones>(
        "camera_cones",
        "# what the security cameras see, on the floor; and how strongly (percent) and in which colour it is painted:\n"
        "# red, yellow, green, blue or white. The same for the throw guide and the claymore guide, each on its own\n"),
    number<&Settings::cameraConesOpacity, 0, 100>("camera_cones_opacity", nullptr),
    words<&Settings::cameraConesColour, kFieldColourWords>("camera_cones_colour", nullptr),
    flag<&Settings::modernPickups>(
        "modern_pickups",
        "# with the camera mod's cameras, the items there are to take: shown higher (their place does not change), their own\n"
        "# light rising and falling, and standing still instead of turning round; each on its own\n"),
    flag<&Settings::pickupPulse>("pickup_pulse", nullptr),
    flag<&Settings::staticPickups>("static_pickups", nullptr),
    flag<&Settings::throwGuide>("throw_guide", "# where a grenade held ready would go and come down\n"),
    number<&Settings::throwGuideOpacity, 0, 100>("throw_guide_opacity", nullptr),
    words<&Settings::throwGuideColour, kFieldColourWords>("throw_guide_colour", nullptr),
    flag<&Settings::claymoreGuide>(
        "claymore_guide", "# where a claymore in hand would lie, and where it and those laid would be set off\n"),
    number<&Settings::claymoreGuideOpacity, 0, 100>("claymore_guide_opacity", nullptr),
    words<&Settings::claymoreGuideColour, kFieldColourWords>("claymore_guide_colour", nullptr),
    flag<&Settings::snakeOutline>(
        "snake_outline",
        "# with the camera mod's cameras: Snake's own outline where something stands between him and the camera\n"),
    number<&Settings::vrBackground, 0, 7>(
        "vr_background",
        "# VR Missions: the backdrop (0 as on the disc, 1-6 the port's own, 7 all in turn), and all open from the start\n"),
    flag<&Settings::vrAllOpen>("vr_all_open", nullptr),
    words<&Settings::dpad, kDpadWords>("dpad", nullptr),
    words<&Settings::dpadUp, kDpadDoes>("dpad_up", nullptr),
    words<&Settings::dpadUpShoulder, kDpadDoes>("dpad_up_shoulder", nullptr),
    words<&Settings::dpadDown, kDpadDoes>("dpad_down", nullptr),
    words<&Settings::dpadLeft, kDpadDoes>("dpad_left", nullptr),
    words<&Settings::dpadRight, kDpadDoes>("dpad_right", nullptr),
    words<&Settings::codecSwitch, kCodecSwitchWords>("codec_switch", nullptr),
    flag<&Settings::weaponWheel>("weapon_wheel", nullptr),
    text<&Settings::wheelOrder>("wheel_order", nullptr),
    number<&Settings::enemySight, 0, 2>(
        "enemy_sight", "# the guards' sight: 0 the game's, 1 adaptive (farther with the camera mod on), 2 sharp\n"),
    flag<&Settings::skin1998>(
        "snake_1998",
        "# Snake's 1998 suit (our edit of the 1998 Homage texture pack: the suit only, his hair and face kept)\n"),
    flag<&Settings::codecHud>(
        "codec_live",
        "# the Codec: 0 the game's own screen, 1 live, while the game goes on (L3 + R3 or F8: the other for a call)\n"),
    flag<&Settings::codecAutoAnswer>("codec_auto_answer",
                                     "# the calls Snake gets are answered by themselves (0: Select, View, answers)\n"),
    number<&Settings::deathCallMix, 0, 100>(
        "death_call_mix2",
        "# with the PlayStation Game Over mod: the share of deaths whose codec call is its recording, in percent (the rest\n"
        "# the game's own; 100: always the mod's)\n"),
    flag<&Settings::devSaves>("dev_saves", nullptr),
    flag<&Settings::saveStates>("save_states", nullptr),
    flag<&Settings::menuFlashes>(
        "menu_flashes",
        "# the menus' quick flashes (EXIT's red pulse, the one as the VR Missions open); 0: a steady light\n"),
    flag<&Settings::debugMode>("debug_mode", nullptr),
    number<&Settings::subtitles, 0, 1>("subtitles", nullptr),
    flag<&Settings::subtitlesVisible>("subtitles_visible", nullptr),
    Row{"subtitle_scale", nullptr, readSubtitleScale, write<&Settings::subtitleScale>},
    number<&Settings::subtitleColour, 0, 1>("subtitle_colour", nullptr),
    number<&Settings::subtitleBoxOpacity, 0, 100>("subtitle_box_opacity", nullptr),
    number<&Settings::fogStrength, 0, 100>("fog_strength", nullptr),
    number<&Settings::backend, 0, 2>("backend", nullptr),
    words<&Settings::mantisCard, kMantisCardNames, -1>(
        "mantis_card",
        "# what Psycho Mantis finds on the memory card: card (as it is), melee, sunshine, windwaker, eternaldarkness, all, none\n"),
    words<&Settings::mantisSaves, kMantisSavesNames, -1>(
        "mantis_saves", "# the saves he counts: game (as played), few (8 or fewer), many (more than 8)\n"),
    words<&Settings::buttonLayout, kButtonWords>(
        "button_layout",
        "# a controller's buttons: mgs2 (as in Metal Gear Solid 2, Master Collection) or gamecube (as bound)\n"),
    words<&Settings::keyboardLayout, kKeyboardWords>(
        "keyboard_layout",
        "# the keyboard and mouse: mc_b / mc_a (Metal Gear Solid 2 Master Collection's layout B / A) or gamecube (as bound)\n"),
    number<&Settings::mouseSpeed, 25, 400>("mouse_speed", "# first-person mouse look speed, percent\n"),
    flag<&Settings::mouseRaw>(
        "mouse_raw",
        "# 1: the mouse turns the first-person view directly (no top speed); 0: through the game's stick\n"),
    flag<&Settings::aimMouse>(
        "aim_mouse", "# the right mouse button aims and the left click fires (punches without aiming), as in MGS V\n"),
    Row{nullptr,
        "# keyboard and mouse: your own keys for the Master Collection layouts' actions (empty: the layout's;\n"
        "# SDL's key names, Mouse Left / Right / Middle / X1 / X2, two with a comma, none for nothing)\n",
        nullptr, writeKeys},
    Row{nullptr,
        "# controller: your own buttons for the MGS2 layout's actions (empty: the layout's; SDL's button\n"
        "# names - a b x y as south east west north, leftshoulder, back, start, dpup, ... - two with a comma, none)\n",
        nullptr, writeButtons},
    flag<&Settings::triggerQuick>(
        "trigger_quick",
        "# 1: a short pull of a trigger quick-changes the item / weapon, a held one opens the window (its click is not passed on in play); 0: a full pull clicks, as on the GameCube\n"),
    words<&Settings::lowerWeapon, kLowerWords>(
        "lower_weapon",
        "# a drawn weapon put down without firing by a stick click (the Master Collection's L3): off, l3, r3, both\n"),
    flag<&Settings::tileMenus>("tile_menus", nullptr),
    flag<&Settings::gameDither>("game_dither",
                                "# the game's own dither pattern (made for 640x480: a grid at higher resolutions)\n"),
    number<&Settings::crtGamma, 0, 200>(
        "crt_gamma",
        "# CRT gamma correction, percent: gamma and colors closer to a CRT TV's; 100 the full filter, 0 off, up to 200\n"),
    number<&Settings::volume, 0, 100>("volume", "# master volume 0..100\n"),
    number<&Settings::volumeMusic, 0, 100>(
        "volume_music",
        "# under the master, 0..100: the music, the speech (calls, cutscenes, voices in play), the effects\n"),
    number<&Settings::volumeVoice, 0, 100>("volume_voice", nullptr),
    number<&Settings::volumeEffects, 0, 100>("volume_effects", nullptr),
    number<&Settings::volumeAchievements, 0, 200>("volume_achievements", nullptr),
    flag<&Settings::backgroundAudio>("background_audio", nullptr),
    flag<&Settings::checkUpdates>("check_updates",
                                  "# ask GitHub for a newer release at start (the menu offers to install it)\n"),
    flag<&Settings::discordPresence>(
        "discord_presence",
        "# Discord Rich Presence: your Discord profile shows where Snake is (the Discord app on this PC)\n"),
    Row{"start_disc", "# the disc the game starts from: 1 or 2 (2 when its image is found)\n", readStartDisc,
        write<&Settings::startDisc>},
    named<&Settings::speakers, speakersName, int(Speakers::Count)>(
        "speakers", "# auto (the system's speaker setup), stereo (Pro Logic II matrix-encoded), 5.1 or 7.1\n"),
    flag<&Settings::skipLogos>("skip_logos", "# start on the title screen (the logos and the intro movie skipped)\n"),
    number<&Settings::exaggeratedScenes, 0, 3>(
        "exaggerated_scenes",
        "# the remake's over-the-top cutscene moments: 0 as made, 1 cut (played through unseen), 2 with the PlayStation\n"
        "# game's direction (the scenes-1998 pack), 3 each scene as scene_modes has it (<scene>:<0, 1 or 2>|...)\n"),
    Row{"scene_modes", nullptr, readSceneModes, writeSceneModes},
    flag<&Settings::fastDisc>("fast_disc",
                              "# disc reads at SSD speed rather than the GameCube drive's 3 MB/s (shorter loading)\n"),
    flag<&Settings::invincible>(
        "invincible",
        "# cheats: Snake's life kept full, every weapon's ammo kept at its most, the O2 gauge kept full\n"),
    flag<&Settings::passTorture>(
        "pass_torture", "# Ocelot's torture: Snake's life kept full in cutscene and event stages too (he holds out)\n"),
    flag<&Settings::infiniteAmmo>("infinite_ammo", nullptr),
    flag<&Settings::infiniteO2>("infinite_o2", nullptr),
    flag<&Settings::infiniteGrip>(
        "infinite_grip",
        "# grip time that does not run down, magazines that stay full, the stealth suit and the bandana given\n"),
    flag<&Settings::noReload>("no_reload", nullptr),
    flag<&Settings::stealthSuit>("stealth_suit", nullptr),
    flag<&Settings::bandana>("bandana", nullptr),
    Row{"cheat_items",
        "# Dolphin's codes for this game, built in: items and weapons given (comma-separated keys:\n"
        "# items {items};\n"
        "# weapons {weapons})\n",
        readItems, writeItems},
    Row{"cheat_weapons", nullptr, readWeapons, writeWeapons},
    words<&Settings::palKey, cheats::kPalKeyNames, -1>(
        "pal_key", "# the PAL key's form held: game (as the game has it), none, warm, cold or hot\n"),
    flag<&Settings::maxGrip>("max_grip", "# the grip level at its most; the radar's map shown during alerts too\n"),
    flag<&Settings::radarAlert>("radar_alert", nullptr),
    flag<&Settings::rankLowTime>(
        "rank_low_time",
        "# the end-of-game rank's figures: a low total time, no saves, no continues, 999 kills, no rations used\n"),
    flag<&Settings::rankNoSaves>("rank_no_saves", nullptr),
    flag<&Settings::rankNoContinues>("rank_no_continues", nullptr),
    flag<&Settings::rank999Kills>("rank_999_kills", nullptr),
    flag<&Settings::rankNoRations>("rank_no_rations", nullptr),
    flag<&Settings::customTextures>("custom_textures",
                                    "# texture packs in the textures folder next to this file (Dolphin's format)\n"),
    flag<&Settings::prefetchTextures>(
        "prefetch_textures", "# texture packs loaded into memory before the game starts (up to half the RAM)\n"),
    text<&Settings::texturesFolder>(
        "textures_folder",
        "# another folder whose texture packs load too (the folder holding GGSEA4, or GGSEA4 itself); empty: none\n"),
    text<&Settings::modsOff>(
        "mods_off", "# file mods (the folders in the mods folder next to this file) switched off, | between names\n"),
    Row{"language",
        "# language: empty the disc's own; en fr de it es pt-br (Europe), ja, ko - the game's text and the menus\n",
        readLanguage, write<&Settings::language>},
    Row{"voice_language",
        "# voices: en the game's own English; en-psx the PlayStation game's English; es its Spanish dub; empty: each character's, below\n",
        readVoiceLanguage, write<&Settings::voiceLanguage>},
    Row{"ps1_voices",
        "# with voice_language empty: the characters who have the PlayStation game's voice, | between them (naomi|ninja)\n",
        readPs1Voices, write<&Settings::ps1Voices>},
    flag<&Settings::ps1Effects>(
        "ps1_effects",
        "# the PlayStation game's sound effects in place of The Twin Snakes' (voices and music have their own)\n"),
    named<&Settings::buttonPrompts, buttonPromptsName, int(ButtonPrompts::Count)>(
        "button_prompts",
        "# on-screen button prompts: auto (PlayStation symbols for a PlayStation controller, else Xbox), xbox, playstation, gamecube\n"),
    number<&Settings::stickDeadzone, 0, 50>(
        "stick_deadzone",
        "# controller sticks: a round deadzone in % of the travel (0-50, both sticks), the control stick's sensitivity in % (25-200)\n"),
    number<&Settings::stickSensitivity, 25, 200>("stick_sensitivity", nullptr),
    number<&Settings::cStickDeadzone, 0, 50>(
        "cstick_deadzone", "# the C-stick (the controller's right stick): deadzone 0..50, sensitivity 25..200\n"),
    number<&Settings::cStickSensitivity, 25, 200>("cstick_sensitivity", nullptr),
    named<&Settings::stickCurve, stickCurveName, int(StickCurve::Count)>(
        "stick_curve", "# how turning follows the control stick: smooth, linear or gamecube (the game's own curve)\n"),
    flag<&Settings::invertX>("invert_x", "# first-person view: stick right looks left, left looks right (1)\n"),
    flag<&Settings::invertY>("invert_y", "# first-person view: stick up looks down, down looks up (1)\n"),
    flag<&Settings::diagonalRun>(
        "diagonal_run",
        "# a full push of the control stick runs at a diagonal too (0: walks there, as on a GameCube)\n"),
    choice<&Settings::gyroMode, int(GyroMode::Count)>(
        "gyro",
        "# gyro aiming in first-person view: 0 off, 1 always, 2 while the button is held, 3 the button toggles it, 4 off while held\n"),
    text<&Settings::gyroButton>(
        "gyro_button",
        "# SDL gamepad button name: misc3 / misc4 the Steam Deck's left / right stick touch, paddle1-4 R4 L4 R5 L5\n"),
    number<&Settings::gyroSpeedX, kGyroSpeedMin, kGyroSpeedMax>(
        "gyro_speed_x", "# percent ({gyro}): turning (left / right) and pitch (up / down)\n"),
    number<&Settings::gyroSpeedY, kGyroSpeedMin, kGyroSpeedMax>("gyro_speed_y", nullptr),
    flag<&Settings::gyroInvertY>("gyro_invert_y", nullptr),
    flag<&Settings::lightbar>(
        "lightbar",
        "# a DualShock 4 / DualSense light bar in the colour of the game's state (alert red...); 0: plain blue\n"),
    flag<&Settings::autosave>("autosave",
                              "# a save state on entering each area (quiet, 3 s in), into the autosave slots 9-11\n"),
    flag<&Settings::touchControls>(
        "touch_controls",
        "# on-screen touch controls (phones, tablets): shown after a touch; size percent (60-160), opacity percent (20-100)\n"),
    number<&Settings::touchSize, 60, 160>("touch_size", nullptr),
    number<&Settings::touchOpacity, 20, 100>("touch_opacity", nullptr),
    flag<&Settings::touchHalves>(
        "touch_halves",
        "# a touch on no button: the left half the stick, the right half the C-stick (each where the thumb lands)\n"),
    text<&Settings::touchLayout>(
        "touch_layout",
        "# where each control was moved (Arrange controls): <control>=<x>,<y>,<scale>[,hidden], ';' between; empty: the default\n"),
    flag<&Settings::achievements>(
        "achievements", "# RetroAchievements (softcore): the account and its login token (not the password)\n"),
    text<&Settings::raUser>("ra_user", nullptr),
    text<&Settings::raToken>("ra_token", nullptr),
    flag<&Settings::raNotifications>("ra_notifications", nullptr),
    flag<&Settings::raEncore>("ra_encore", nullptr),
    number<&Settings::raToastPos, 0, 4>("ra_toast_pos", nullptr),
    number<&Settings::raSound, 0, 4>("ra_sound", nullptr),
    number<&Settings::raToastMask, 0, 31>("ra_toast_mask", nullptr),
    number<&Settings::stateSlot, 1, 8>(
        "state_slot",
        "# save states: the slot (1-8) and the hotkeys, buttons or keys held together (SDL names, \" + \" between)\n"),
    Row{nullptr, nullptr, nullptr, writeHotkeys},
};

// keys that are read and never written: older names, one-shot orders, and tests'
bool readOldApplyPreset(Settings&, const std::string& v) {
    int n = 0;
    if (v == "custom") return g_applyPresetOnce = -1, true;
    return isNumber(v, n) && (g_applyPresetOnce = std::clamp(n, 0, 5), true);
}
bool readOldCodecHud(Settings& s, const std::string& v) {  // (MGSTT_CODEC_HUD_DEV=1; codec_live is the player's key)
    const char* dev = rt::envGet("MGSTT_CODEC_HUD_DEV");
    bool on = false;
    if (dev && *dev == '1' && isFlag(v, on) && on) s.codecHud = true;
    return true;
}
bool readOldColorCorrection(Settings& s, const std::string& v) {  // (crt_gamma's first form: on / off)
    bool on = false;
    return isFlag(v, on) && (s.crtGamma = on ? 100 : 0, true);
}
bool readOldXboxButtons(Settings& s, const std::string& v) {  // (before button_prompts: on = Xbox or, now, PlayStation)
    bool on = false;
    return isFlag(v, on) && (s.buttonPrompts = on ? ButtonPrompts::Auto : ButtonPrompts::GameCube, true);
}
bool ignore(Settings&, const std::string&) { return true; }
const struct {
    const char* key;
    Read read;
} kOldKeys[] = {
    {"apply_preset", readOldApplyPreset},
    {"controller_port", readNumber<&Settings::controllerPort, 1, 4>},  // (MGSTT_SET)
    {"perf_defaults_c68", readPerfDefaults},
    {"codec_hud", readOldCodecHud},
    {"color_correction", readOldColorCorrection},
    {"xbox_buttons", readOldXboxButtons},
    {"codec_live_mission_native", ignore},  // (no longer an option: the mission's calls are live with it)
    {"skip_cutscenes", ignore},  // (retired: the game skips its own cutscenes on Start)
    {"bumper_clicks", ignore},  // (the triggers' clicks on LB / RB: removed, they stay on the triggers)
};

void fillIn(std::string& t, const char* name, const std::string& with) {
    if (const size_t at = t.find(name); at != std::string::npos) t.replace(at, std::string_view(name).size(), with);
}
}  // namespace

std::string cheatItemNames(unsigned long long bits) { return joinNames(bits, cheats::kItems); }
std::string cheatWeaponNames(unsigned long long bits) { return joinNames(bits, cheats::kWeapons); }
bool perfDefaultsSeen() { return s_perfDefaultsSeen; }

Taken take(Settings& s, const std::string& key, const std::string& value) {
    for (const Row& r : kRows)
        if (r.key && key == r.key) return r.read(s, value) ? Taken::Yes : Taken::NotAValue;
    for (const auto& r : kOldKeys)
        if (key == r.key) return r.read(s, value) ? Taken::Yes : Taken::NotAValue;
    if (std::string* bind = bindOf(s, key)) return *bind = value, Taken::Yes;
    return Taken::NoSuchKey;
}

std::string fileText(const Settings& s) {
    std::string t = "# MGSTT settings (also editable in game: F1 or the controller's Back/Select button)\n";
    for (const Row& r : kRows) {
        if (r.note) {
            std::string note = r.note;
            fillIn(note, "{items}", cheatItemNames(~0ull));
            fillIn(note, "{weapons}", cheatWeaponNames(~0ull));
            fillIn(note, "{gyro}", std::to_string(kGyroSpeedMin) + "-" + std::to_string(kGyroSpeedMax));
            t += note;
        }
        t += r.key ? std::string(r.key) + "=" + r.write(s) + "\n" : r.write(s);
    }
    return t;
}

std::vector<std::string> fileKeys() {
    std::vector<std::string> keys;
    for (const Row& r : kRows)
        if (r.key) keys.emplace_back(r.key);
    return keys;
}
}  // namespace rt::settings
