#include "settings.h"

#include "cheat_list.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <string_view>

#include "characters.h"
#include "mods.h"
#include "runtime.h"
#include "scene_remake.h"

namespace rt::settings {
int g_applyPresetOnce = 0;  // (see set: apply_preset)

bool languageValid(const std::string& l) {
    for (const char* k : kLanguages)
        if (l == k) return true;
    return false;
}

int languageIpl() {
    const std::string& l = get().language;
    return l == "de" ? 1 : l == "fr" ? 2 : (l == "es" || l == "pt-br") ? 3 : l == "it" ? 4 : 0;
}

std::string languageNow() {
    const std::string& l = get().language;
    if (!l.empty()) return l;
#if defined(MGSTT_REGION_JAPAN) && defined(MGSTT_REGION_KOREAN)
    return "ko";
#elif defined(MGSTT_REGION_JAPAN)
    return "ja";
#else
    return "en";
#endif
}

namespace {

Settings s_settings;
std::string s_path;  // empty: do not persist (automated runs)
const char* const kHotkeyNames[HkCount] = {"save_state",    "load_state",      "next_slot",
                                           "previous_slot", "toggle_textures", "log_marker"};

bool parseBool(const std::string& v) { return v == "1" || v == "true" || v == "on" || v == "yes"; }

int dpadDoes(const std::string& v, int otherwise) {
    for (int i = 0; i < kDpadDoesCount; i++)
        if (v == kDpadDoes[i]) return i;
    return otherwise;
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
std::string namesOf(unsigned long long bits, const cheats::Give (&list)[N]) {
    std::string s;
    for (size_t i = 0; i < N; i++)
        if (bits >> i & 1) s += (s.empty() ? "" : ",") + std::string(list[i].key);
    return s;
}


// A Steam Deck. Steam sets SteamDeck=1 for what it starts (Game Mode, or a Steam shortcut in
// Desktop Mode), but not for a start from the desktop (Dolphin, a terminal): such a first
// start got the desktop defaults (4:3 in a window). The DMI names say it either
// way: Valve's Jupiter (LCD) and Galileo (OLED).
bool steamDeck() {
    if (const char* deck = rt::envGet("SteamDeck"); deck && !strcmp(deck, "1")) return true;
#if defined(__linux__) && !defined(__ANDROID__)
    std::string product;
    std::ifstream("/sys/devices/virtual/dmi/id/product_name") >> product;
    return product == "Jupiter" || product == "Galileo";  // (LCD, OLED)
#else
    return false;
#endif
}

bool s_perfDefaultsSeen = false;  // perf_defaults in settings.ini
// apply_preset=N from the launcher: the menu applies the whole preset once (applyPreset:
// vanilla rest, mods, bezel...) instead of only the 9 keys the launcher writes; never saved back (one shot)
Settings* s_into = &s_settings;  // where a line of a settings file goes (readFrom)
void set(const std::string& key, const std::string& value) {
    Settings& s = *s_into;
    const int n = atoi(value.c_str());
    if (key == "launcher") s.launcher = parseBool(value);
    else if (key == "content_offered") s.contentOffered = parseBool(value);
    else if (key == "disc_path") s.discPath = value;
    else if (key == "save_sync") s.saveSync = parseBool(value);
    else if (key == "save_sync_folder") s.saveSyncFolder = value;
    else if (key == "character") s.character = std::clamp(n, 0, characters::kCount - 1);
    else if (key == "disc2_path") s.disc2Path = value;
    else if (key == "fullscreen") s.fullscreen = parseBool(value);
    else if (key == "hdr") s.hdr = parseBool(value);
    else if (key == "hdr_paper_white") s.hdrPaperWhite = std::clamp(n, 80, 500);
    else if (key == "hdr_peak") s.hdrPeak = n <= 0 ? 0 : std::clamp(n, 400, 4000);
    else if (key == "hdr_highlights") s.hdrHighlights = std::clamp(n, 0, 100);
    else if (key == "upscaler") s.upscaler = std::clamp(n, 0, 4);
    else if (key == "upscaler_sharpness") s.upscalerSharpness = std::clamp(n, 0, 100);
    else if (key == "frame_generation") s.frameGen = parseBool(value);
    else if (key == "resolution") {
        if (n >= 0 && n < int(Resolution::Count)) s.resolution = Resolution(n);
    } else if (key == "msaa")
        s.msaa = n >= 8   ? 8
                 : n >= 4 ? 4
                 : n >= 2 ? 2
                          : 1;  // (2 = 2x supersampling, no MSAA)  // (8 = 4x MSAA + 2x supersampling, BETA)
    else if (key == "anisotropy") s.anisotropy = n >= 16 ? 16 : n >= 8 ? 8 : n >= 4 ? 4 : n >= 2 ? 2 : 1;
    else if (key == "aspect") {
        if (n >= 0 && n < int(Aspect::Count)) s.aspect = Aspect(n);
    } else if (key == "fps") {
        for (int f : kFpsChoices)
            if (f == n) s.fps = n;
    } else if (key == "show_fps") s.showFps = parseBool(value);
    else if (key == "fps_corner") s.fpsCorner = std::clamp(n, 0, 1);
    else if (key == "input_overlay") s.inputOverlay = std::clamp(n, 0, 2);
    else if (key == "input_overlay_size") s.inputOverlaySize = std::clamp(n, 0, 2);
    else if (key == "vsync") s.vsync = parseBool(value);
    else if (key == "pause_in_menu") s.pauseInMenu = parseBool(value);
    else if (key == "ubershaders") s.ubershaders = parseBool(value);
    else if (key == "perf_defaults" || key == "perf_defaults_c68") s_perfDefaultsSeen = true;
    else if (key == "precompile_shaders") s.precompileShaders = parseBool(value);
    else if (key == "full_cpu_speed") s.fullCpuSpeed = parseBool(value);
    else if (key == "hud_edges") s.hudEdges = parseBool(value);
    else if (key == "no_letterbox") s.noLetterbox = value == "2" || value == "fill" || parseBool(value);
    else if (key == "center_cutscenes") s.centerCutscenes = parseBool(value);
    else if (key == "codec_center") s.codecCenter = std::clamp(n, 0, 2);
    else if (key == "crawl_shade") s.crawlShade = parseBool(value);
    else if (key == "dark_sky") s.darkSky = parseBool(value);
    else if (key == "shadows") s.shadows = std::clamp(n, 0, 2);
    else if (key == "preset") s.preset = std::clamp(n, 0, 5);  // (4 = PSX HD, 5 = VANILLA HD)
    else if (key == "apply_preset") g_applyPresetOnce = value == "custom" ? -1 : std::clamp(n, 0, 5);
    else if (key == "bezel") s.bezel = std::clamp(n, 0, 63);
    else if (key == "icon")
        s.icon = (n == 2 || n == 5) ? 1 : std::clamp(n, 1, 64);  // (helix and radar gone -> PC Port)
    else if (key == "face_pliskin") s.pliskinFace = parseBool(value);
    else if (key == "codec_faces") s.codecFaces = std::clamp(n, 0, 1);
    else if (key == "camera_style") s.cameraStyle = std::clamp(n, 0, 3);
    else if (key == "camera_aim") s.cameraAim = parseBool(value);
    else if (key == "famas_shoulder_aim") s.famasShoulderAim = parseBool(value);
    else if (key == "camera_shoulder") s.cameraShoulder = std::clamp(n, 0, 1);
    else if (key == "camera_fov") s.cameraFov = std::clamp(n, 70, 130);
    else if (key == "game_fov") s.gameFov = std::clamp(n, 80, 130);
    else if (key == "scene_fov") s.sceneFov = std::clamp(n, 80, 130);
    else if (key == "camera_distance") s.cameraDistance = std::clamp(n, 50, 200);
    else if (key == "camera_height") s.cameraHeight = std::clamp(n, -100, 100);
    else if (key == "camera_sensitivity") s.cameraSensitivity = std::clamp(n, 25, 300);
    else if (key == "camera_smoothing") s.cameraSmoothing = std::clamp(n, 0, 100);
    else if (key == "camera_collision") s.cameraCollision = parseBool(value);
    else if (key == "mod_cover") s.modCover = value == "auto" ? 1 : 0;
    else if (key == "posture") s.posture = value == "modern" ? 1 : 0;
    else if (key == "vr_background") s.vrBackground = std::clamp(n, 0, 7);
    else if (key == "camera_cones") s.cameraCones = parseBool(value);
    else if (key == "detect_mark") s.detectMark = parseBool(value);
    else if (key == "vr_all_open") s.vrAllOpen = parseBool(value);
    else if (key == "dpad") s.dpad = value == "shortcuts" ? 1 : 0;
    else if (key == "dpad_up") s.dpadUp = dpadDoes(value, s.dpadUp);
    else if (key == "dpad_up_shoulder") s.dpadUpShoulder = dpadDoes(value, s.dpadUpShoulder);
    else if (key == "dpad_down") s.dpadDown = dpadDoes(value, s.dpadDown);
    else if (key == "dpad_left") s.dpadLeft = dpadDoes(value, s.dpadLeft);
    else if (key == "dpad_right") s.dpadRight = dpadDoes(value, s.dpadRight);
    else if (key == "codec_switch") s.codecSwitch = value == "dpad" ? 1 : value == "none" ? 2 : 0;
    else if (key == "weapon_wheel") s.weaponWheel = parseBool(value);
    else if (key == "wheel_order") s.wheelOrder = value;
    else if (key == "enemy_sight") s.enemySight = std::clamp(n, 0, 2);
    else if (key == "snake_1998") s.skin1998 = parseBool(value);
    // the live Codec is IN DEVELOPMENT: a saved codec_hud=1 no longer switches it on (MGSTT_CODEC_HUD_DEV=1: development)
    else if (key == "codec_hud")
        s.codecHud = s.codecHud || (parseBool(value) && rt::envGet("MGSTT_CODEC_HUD_DEV") &&
                                    *rt::envGet("MGSTT_CODEC_HUD_DEV") == '1');
    // GAME > GAMEPLAY's choice, under a key of its own: the old codec_hud=1 of earlier profiles never switches it on
    else if (key == "codec_live") s.codecHud = parseBool(value);
    else if (key == "codec_live_mission_native") return;  // (no longer an option: the mission's calls are live with it)
    // (the Game Over without its effect and the PS1 voices half the time) the same rule: always the
    // PlayStation calls (with the effect in front). The old key (50) is left unread; death_call_mix2 is the share now.
    else if (key == "death_call_mix2") s.deathCallMix = std::clamp(n, 0, 100);
    else if (key == "dev_saves") s.devSaves = parseBool(value);
    else if (key == "save_states") s.saveStates = parseBool(value);
    else if (key == "menu_flashes") s.menuFlashes = parseBool(value);
    else if (key == "debug_mode") s.debugMode = parseBool(value);
    else if (key == "subtitles") s.subtitles = std::clamp(n, 0, 1);
    else if (key == "subtitles_visible") s.subtitlesVisible = parseBool(value);
    else if (key == "subtitle_scale") s.subtitleScale = 25 * ((std::clamp(n, 75, 150) + 12) / 25);
    else if (key == "subtitle_colour") s.subtitleColour = std::clamp(n, 0, 1);
    else if (key == "subtitle_box_opacity") s.subtitleBoxOpacity = std::clamp(n, 0, 100);
    else if (key == "fog_strength") s.fogStrength = std::clamp(n, 0, 100);
    else if (key == "backend") s.backend = std::clamp(n, 0, 2);
    else if (key == "controller_port") s.controllerPort = std::clamp(n, 1, 4);  // (MGSTT_SET; never written)
    else if (key == "start_disc") s.startDisc = n == 2 ? 2 : 1;
    else if (key == "mantis_card") {
        for (int i = 0; i < kMantisCardCount; i++)
            if (value == kMantisCardNames[i]) s.mantisCard = i - 1;
    } else if (key == "mantis_saves") {
        for (int i = 0; i < 3; i++)
            if (value == kMantisSavesNames[i]) s.mantisSaves = i - 1;
    } else if (key == "button_layout") s.buttonLayout = value == "gamecube" ? 1 : 0;
    else if (key == "lower_weapon") s.lowerWeapon = value == "off" ? 0 : value == "r3" ? 2 : value == "both" ? 3 : 1;
    else if (key == "keyboard_layout") s.keyboardLayout = value == "gamecube" ? 2 : value == "mc_a" ? 1 : 0;
    else if (key == "mouse_speed") s.mouseSpeed = std::clamp(n, 25, 400);
    else if (key == "mouse_raw") s.mouseRaw = parseBool(value);
    else if (key == "aim_mouse") s.aimMouse = parseBool(value);
    else if (key.rfind("pad_", 0) == 0) {
        for (int i = 0; i < kPadActionCount; i++)
            if (key.compare(4, std::string::npos, kPadActionKeys[i]) == 0) s.padBinds[size_t(i)] = value;
    } else if (key.rfind("kbm_", 0) == 0) {
        for (int i = 0; i < kKbmActionCount; i++)
            if (key.compare(4, std::string::npos, kKbmActionKeys[i]) == 0) s.kbmBinds[size_t(i)] = value;
    } else if (key == "trigger_quick") s.triggerQuick = parseBool(value);
    else if (key == "tile_menus") s.tileMenus = parseBool(value);
    else if (key == "game_dither") s.gameDither = parseBool(value);
    else if (key == "crt_gamma") s.crtGamma = std::clamp(n, 0, 200);
    else if (key == "color_correction") s.crtGamma = parseBool(value) ? 100 : 0;  // (its first form: on / off)
    else if (key == "volume") s.volume = n < 0 ? 0 : n > 100 ? 100 : n;
    else if (key == "volume_music") s.volumeMusic = std::clamp(n, 0, 100);
    else if (key == "volume_voice") s.volumeVoice = std::clamp(n, 0, 100);
    else if (key == "volume_effects") s.volumeEffects = std::clamp(n, 0, 100);
    else if (key == "volume_achievements") s.volumeAchievements = std::clamp(n, 0, 200);
    else if (key == "background_audio") s.backgroundAudio = parseBool(value);
    else if (key == "check_updates") s.checkUpdates = parseBool(value);
    else if (key == "discord_presence") s.discordPresence = parseBool(value);
    else if (key == "speakers") {
        for (int i = 0; i < int(Speakers::Count); i++)
            if (value == speakersName(Speakers(i))) s.speakers = Speakers(i);
    } else if (key == "skip_logos") s.skipLogos = parseBool(value);
    else if (key == "exaggerated_scenes") s.exaggeratedScenes = std::clamp(atoi(value.c_str()), 0, 3);
    else if (key == "scene_modes") {  // "<scene>:<0, 1 or 2>|...": a scene that is not in it is as the remake made it
        static_assert(std::size(decltype(s.sceneModes){}) == kSceneChoices);
        for (int i = 0; i < kSceneChoices; i++) {
            const std::string name = std::string("|") + kSceneList[i].key + ":";
            const size_t at = ("|" + value).find(name);
            const char mode = at == std::string::npos ? '0' : ("|" + value + "0")[at + name.size()];
            s.sceneModes[i] = mode == '1' || mode == '2' ? mode - '0' : 0;
        }
    }
    else if (key == "fast_disc") s.fastDisc = parseBool(value);
    else if (key == "skip_cutscenes") {
    }  // (retired: the game skips its own cutscenes on Start)
    else if (key == "invincible")
        s.invincible = parseBool(value);
    else if (key == "pass_torture") s.passTorture = parseBool(value);
    else if (key == "infinite_ammo") s.infiniteAmmo = parseBool(value);
    else if (key == "infinite_o2") s.infiniteO2 = parseBool(value);
    else if (key == "infinite_grip") s.infiniteGrip = parseBool(value);
    else if (key == "no_reload") s.noReload = parseBool(value);
    else if (key == "stealth_suit") s.stealthSuit = parseBool(value);
    else if (key == "bandana") s.bandana = parseBool(value);
    else if (key == "cheat_items") s.cheatItems = parseNames(value, cheats::kItems);
    else if (key == "cheat_weapons") s.cheatWeapons = unsigned(parseNames(value, cheats::kWeapons));
    else if (key == "pal_key") {
        for (int i = 0; i < 5; i++)
            if (value == cheats::kPalKeyNames[i]) s.palKey = i - 1;
    } else if (key == "max_grip") s.maxGrip = parseBool(value);
    else if (key == "radar_alert") s.radarAlert = parseBool(value);
    else if (key == "rank_low_time") s.rankLowTime = parseBool(value);
    else if (key == "rank_no_saves") s.rankNoSaves = parseBool(value);
    else if (key == "rank_no_continues") s.rankNoContinues = parseBool(value);
    else if (key == "rank_999_kills") s.rank999Kills = parseBool(value);
    else if (key == "rank_no_rations") s.rankNoRations = parseBool(value);
    else if (key == "achievements") s.achievements = parseBool(value);
    else if (key == "ra_user") s.raUser = value;
    else if (key == "ra_token") s.raToken = value;
    else if (key == "ra_notifications") s.raNotifications = parseBool(value);
    else if (key == "ra_encore") s.raEncore = parseBool(value);
    else if (key == "ra_toast_pos") s.raToastPos = std::clamp(n, 0, 4);
    else if (key == "ra_sound") s.raSound = std::clamp(n, 0, 4);
    else if (key == "ra_toast_mask") s.raToastMask = std::clamp(n, 0, 31);
    else if (key == "custom_textures") s.customTextures = parseBool(value);
    else if (key == "prefetch_textures") s.prefetchTextures = parseBool(value);
    else if (key == "textures_folder") s.texturesFolder = value;
    else if (key == "mods_off") s.modsOff = value;
    else if (key == "language") s.language = languageValid(value) ? value : std::string();
    else if (key == "voice_language")
        s.voiceLanguage =
            value.size() <= 8 && value.find_first_not_of("abcdefghijklmnopqrstuvwxyz-") == std::string::npos
                ? value
                : std::string();
    else if (key == "ps1_voices")
        s.ps1Voices =
            value.size() <= 400 && value.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_|") == std::string::npos
                ? value
                : std::string();
    else if (key == "ps1_effects") s.ps1Effects = parseBool(value);
    else if (key == "button_prompts") {
        for (int i = 0; i < int(ButtonPrompts::Count); i++)
            if (value == buttonPromptsName(ButtonPrompts(i))) s.buttonPrompts = ButtonPrompts(i);
    } else if (key == "stick_deadzone") s.stickDeadzone = std::clamp(n, 0, 50);
    else if (key == "stick_sensitivity") s.stickSensitivity = std::clamp(n, 25, 200);
    else if (key == "cstick_deadzone") s.cStickDeadzone = std::clamp(n, 0, 50);
    else if (key == "cstick_sensitivity") s.cStickSensitivity = std::clamp(n, 25, 200);
    else if (key == "stick_curve") {
        for (int i = 0; i < int(StickCurve::Count); i++)
            if (value == stickCurveName(StickCurve(i))) s.stickCurve = StickCurve(i);
    } else if (key == "xbox_buttons")  // (before button_prompts: on = Xbox or, now, PlayStation)
        s.buttonPrompts = parseBool(value) ? ButtonPrompts::Auto : ButtonPrompts::GameCube;
    else if (key == "gyro") {
        if (n >= 0 && n < int(GyroMode::Count)) s.gyroMode = GyroMode(n);
    } else if (key == "gyro_button") s.gyroButton = value;
    else if (key == "bumper_clicks") {
    }  // (the triggers' clicks on LB / RB: removed, they stay on the triggers)
    else if (key == "gyro_speed_x")
        s.gyroSpeedX = std::clamp(n, kGyroSpeedMin, kGyroSpeedMax);
    else if (key == "gyro_speed_y") s.gyroSpeedY = std::clamp(n, kGyroSpeedMin, kGyroSpeedMax);
    else if (key == "gyro_invert_y") s.gyroInvertY = parseBool(value);
    else if (key == "lightbar") s.lightbar = parseBool(value);
    else if (key == "autosave") s.autosave = parseBool(value);
    else if (key == "touch_controls") s.touchControls = parseBool(value);
    else if (key == "touch_size") s.touchSize = std::clamp(n, 60, 160);
    else if (key == "touch_opacity") s.touchOpacity = std::clamp(n, 20, 100);
    else if (key == "touch_halves") s.touchHalves = parseBool(value);
    else if (key == "touch_layout") s.touchLayout = value;
    else if (key == "invert_y") s.invertY = parseBool(value);
    else if (key == "diagonal_run") s.diagonalRun = parseBool(value);
    else if (key == "state_slot") s.stateSlot = n < 1 ? 1 : n > 8 ? 8 : n;
    else {
        for (int a = 0; a < HkCount; a++) {
            const std::string base = std::string("hotkey_") + kHotkeyNames[a];
            if (key == base + "_pad") return void(s.hotkeyPad[a] = value);
            if (key == base + "_keys") return void(s.hotkeyKeys[a] = value);
        }
        logf("config", "unknown setting '%s'", key.c_str());
    }
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\n' || s.back() == '\t')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) i++;
    return s.substr(i);
}

void parseLine(const std::string& line) {
    const std::string l = trim(line);
    if (l.empty() || l[0] == '#' || l[0] == ';' || l[0] == '[') return;
    const size_t eq = l.find('=');
    if (eq == std::string::npos) return;
    set(trim(l.substr(0, eq)), trim(l.substr(eq + 1)));
}

}  // namespace

Settings& get() { return s_settings; }

void load() {
    const bool automated = envFlag("MGSTT_BACKGROUND") || envFlag("MGSTT_HEADLESS") || rt::envGet("MGSTT_INPUT");
    if (automated) {
        s_settings.fastDisc = false;  // input scripts are timed for the drive's speed
        s_settings.ubershaders = false;  // (their tests and shader cache were made without)
    }
    if (const std::string note = mods::userDirNote(); !note.empty()) logf("config", "%s", note.c_str());
    if (!automated) {
        if (const std::string dir = mods::userDir(); !dir.empty()) s_path = dir + "settings.ini";
    } else if (const char* f = rt::envGet("MGSTT_SETTINGS_FILE")) {
        s_path = f;  // (a test of what a restart keeps: automated runs read and write no settings otherwise)
    }
    if (!s_path.empty()) {
        if (FILE* f = fopen(s_path.c_str(), "r")) {
            char buf[4096];  // (textures_folder holds a path)
            while (fgets(buf, sizeof buf, f)) parseLine(buf);
            fclose(f);
            // (shader prep, ubershaders and texture prefetch always on, recomp style) a
            // settings.ini without them gets them on once; the secret menu can still turn them off
            if (!s_perfDefaultsSeen && !steamDeck() && !automated) {  // (tests keep theirs)
                s_settings.precompileShaders = s_settings.ubershaders = s_settings.prefetchTextures = true;
                logf("config", "shader prep, ubershaders and texture prefetch on (the defaults)");
            }
            logf("config", "settings from %s", s_path.c_str());
        } else if (steamDeck()) {
            // the first start on a Steam Deck: fullscreen, the picture as wide as its 16:10
            // screen, and texture packs read from the SSD when used rather than all prefetched:
            // the Deck's 16 GB are shared with the GPU, which keeps up to 4 GB of replacement
            // textures itself, and prefetching a 6 GB pack made the process hold ~7 GiB
            // more (on the PC) - most of the memory Steam and the system leave. DDS packs load on
            // Aurora's workers in time anyway.
            s_settings.fullscreen = true;
            s_settings.aspect = Aspect::Window;
            s_settings.prefetchTextures = false;
            s_settings.shadows = 0;  // (the GPU's room goes to a steady 60)
            s_settings.ubershaders = false;  // (a faster start: they take long to compile there)
            logf("config",
                 "first start on a Steam Deck: fullscreen, aspect of the screen, no texture prefetch, no ubershaders, no added shadows");
        } else {
        }
    }
    // MGSTT_SET="fps=120;aspect=1": overrides, e.g. for test runs
    if (const char* o = rt::envGet("MGSTT_SET")) {
        std::string all = o;
        size_t start = 0;
        while (start <= all.size()) {
            const size_t end = all.find(';', start);
            parseLine(all.substr(start, end == std::string::npos ? std::string::npos : end - start));
            if (end == std::string::npos) break;
            start = end + 1;
        }
    }
    // nobody chosen character by character: the game's own voices, by their name
    if (s_settings.voiceLanguage.empty() && s_settings.ps1Voices.empty()) s_settings.voiceLanguage = "en";
    // the launcher's Big Picture mode (a TV, a controller): fullscreen for this session, the
    // player's own window setting kept
    logf("config", "settings: %s", summary().c_str());
}

// every setting on one line, for the session log
std::string summary() {
    const Settings& s = s_settings;
    int ownKeys = 0;
    for (const auto& k : s.kbmBinds) ownKeys += k.empty() ? 0 : 1;
    int ownButtons = 0;
    for (const auto& k : s.padBinds) ownButtons += k.empty() ? 0 : 1;
    char b[4096];
    snprintf(
        b, sizeof b,
        "disc_path=%s disc2_path=%s launcher=%d check_updates=%d discord_presence=%d fullscreen=%d resolution=%s msaa=%d anisotropy=%d aspect=%s fps=%d ubershaders=%d precompile_shaders=%d full_cpu_speed=%d hud_edges=%d tile_menus=%d game_dither=%d crt_gamma=%d "
        "show_fps=%d vsync=%d pause_in_menu=%d volume=%d background_audio=%d speakers=%s no_letterbox=%d crawl_shade=%d start_disc=%d controller_port=%d mantis_card=%s mantis_saves=%s skip_logos=%d exaggerated_scenes=%d fast_disc=%d invincible=%d pass_torture=%d "
        "infinite_ammo=%d infinite_o2=%d infinite_grip=%d no_reload=%d stealth_suit=%d bandana=%d custom_textures=%d prefetch_textures=%d "
        "textures_folder=%s button_layout=%s keyboard_layout=%s lower_weapon=%s mouse_speed=%d mouse_raw=%d aim_mouse=%d kbm_own=%d pad_own=%d trigger_quick=%d button_prompts=%s stick_deadzone=%d stick_sensitivity=%d stick_curve=%s cstick_deadzone=%d cstick_sensitivity=%d invert_y=%d diagonal_run=%d gyro=%s gyro_button=%s gyro_speed=%d/%d gyro_invert_y=%d touch_controls=%d touch_size=%d touch_opacity=%d touch_layout=%s state_slot=%d achievements=%d ra_account=%s ra_notifications=%d ra_encore=%d",
        s.discPath.empty() ? "-" : s.discPath.c_str(), s.disc2Path.empty() ? "-" : s.disc2Path.c_str(), s.launcher,
        s.checkUpdates, s.discordPresence, s.fullscreen, resolutionName(s.resolution), s.msaa, s.anisotropy,
        aspectName(s.aspect), s.fps, s.ubershaders, s.precompileShaders, s.fullCpuSpeed, s.hudEdges, s.tileMenus,
        s.gameDither, s.crtGamma, s.showFps, s.vsync, s.pauseInMenu, s.volume, s.backgroundAudio,
        speakersName(s.speakers), s.noLetterbox, s.crawlShade, s.startDisc, s.controllerPort,
        kMantisCardNames[std::clamp(s.mantisCard, -1, kMantisCardCount - 2) + 1],
        kMantisSavesNames[std::clamp(s.mantisSaves, -1, 1) + 1], s.skipLogos, s.exaggeratedScenes, s.fastDisc, s.invincible, s.passTorture,
        s.infiniteAmmo, s.infiniteO2, s.infiniteGrip, s.noReload, s.stealthSuit, s.bandana, s.customTextures,
        s.prefetchTextures, s.texturesFolder.empty() ? "-" : s.texturesFolder.c_str(),
        s.buttonLayout ? "gamecube" : "mgs2", keyboardLayoutName(s.keyboardLayout), lowerWeaponName(s.lowerWeapon),
        s.mouseSpeed, s.mouseRaw, s.aimMouse, ownKeys, ownButtons, s.triggerQuick, buttonPromptsName(s.buttonPrompts),
        s.stickDeadzone, s.stickSensitivity, stickCurveName(s.stickCurve), s.cStickDeadzone, s.cStickSensitivity,
        s.invertY, s.diagonalRun, gyroModeName(s.gyroMode), s.gyroButton.c_str(), s.gyroSpeedX, s.gyroSpeedY,
        s.gyroInvertY, s.touchControls, s.touchSize, s.touchOpacity, s.touchLayout.empty() ? "default" : "arranged",
        s.stateSlot, s.achievements, s.raUser.empty() ? "-" : "set",  // (no account name: players attach the log)
        s.raNotifications, s.raEncore);
    // Dolphin's codes, built in
    char c[256];
    snprintf(c, sizeof c,
             " pal_key=%s max_grip=%d radar_alert=%d rank_low_time=%d rank_no_saves=%d rank_no_continues=%d "
             "rank_999_kills=%d rank_no_rations=%d",
             cheats::kPalKeyNames[std::clamp(s.palKey, -1, 3) + 1], s.maxGrip, s.radarAlert, s.rankLowTime,
             s.rankNoSaves, s.rankNoContinues, s.rank999Kills, s.rankNoRations);
    const std::string items = namesOf(s.cheatItems, cheats::kItems),
                      weapons = namesOf(s.cheatWeapons, cheats::kWeapons);
    return std::string(b) + " cheat_items=" + (items.empty() ? "-" : items) +
           " cheat_weapons=" + (weapons.empty() ? "-" : weapons) + c +
           " mods_off=" + (s.modsOff.empty() ? "-" : s.modsOff) +
           " language=" + (s.language.empty() ? "-" : s.language) + " backend=" + std::to_string(s.backend) +
           " preset=" + std::to_string(s.preset) + " codec_live=" + std::to_string(int(s.codecHud));
}

bool save() {
    logf("config", "settings changed: %s", summary().c_str());
    return saveTo(s_path);
}

// the settings into another file (the installer: the installed copy's settings.ini)
bool saveTo(const std::string& path) { return saveTo(path, s_settings); }
const std::string& filePath() { return s_path; }
bool handheld() {
#if defined(__ANDROID__)
    return true;
#else
    return steamDeck();
#endif
}
bool readFrom(const std::string& path, Settings& s) {
    FILE* f = path.empty() ? nullptr : fopen(path.c_str(), "r");
    if (!f) return false;
    s_into = &s;
    char buf[4096];
    while (fgets(buf, sizeof buf, f)) parseLine(buf);
    s_into = &s_settings;
    fclose(f);
    return true;
}
bool saveTo(const std::string& path, const Settings& s) {
    if (path.empty()) return false;
    FILE* f = fopen(path.c_str(), "w");
    if (!f) {
        logf("config", "cannot write %s", path.c_str());
        return false;
    }
    fprintf(f, "# MGSTT settings (also editable in game: F1 or the controller's Back/Select button)\n");
    fprintf(f, "# your Twin Snakes disc 1 image (chosen in the launcher); empty: one next to MGSTT, else it asks\n");
    fprintf(f, "disc_path=%s\n", s.discPath.c_str());
    fprintf(f, "# the memory card kept the same on several computers, through a folder one of your own programs syncs\n");
    fprintf(f, "save_sync=%d\n", s.saveSync);
    fprintf(f, "save_sync_folder=%s\n", s.saveSyncFolder.c_str());
    fprintf(f, "# who is played in Snake's place: 0 Snake, 1 Snake in the tuxedo, 2 Meryl, 3 Gray Fox, 4 Sniper Wolf, 5 Ocelot,\n");
    fprintf(f, "# 6 Liquid, 7 Mantis, 8 Raven, 9 a Genome soldier\n");
    fprintf(f, "character=%d\n", s.character);
    fprintf(f, "# your disc 2 image (chosen in the launcher; any folder); empty: the one next to disc 1\n");
    fprintf(f, "disc2_path=%s\n", s.disc2Path.c_str());
    fprintf(f, "# the launcher (these settings before the game starts); 0: straight into the game\n");
    fprintf(f, "launcher=%d\n", s.launcher);
    fprintf(f, "content_offered=%d\n", s.contentOffered);
    fprintf(f, "fullscreen=%d\n", s.fullscreen);
    fprintf(f, "# 0 window size, 1 480p, 2 960p, 3 1440p, 4 2160p (4K)\n");
    fprintf(f, "resolution=%d\n", int(s.resolution));
    fprintf(f, "# AMD FSR 1.0, the game drawn smaller and enlarged: 0 off, 1 ultra quality, 2 quality, 3 balanced, 4 performance\n");
    fprintf(f, "upscaler=%d\n", s.upscaler);
    fprintf(f, "upscaler_sharpness=%d\n", s.upscalerSharpness);
    fprintf(f, "# frame generation (BETA): a picture between each two of the game's, with V-Sync on a display of 100 Hz or more\n");
    fprintf(f, "frame_generation=%d\n", s.frameGen);
    fprintf(f, "# HDR, on a display in HDR mode: white and peak in nits (peak 0: the display's), highlights in percent\n");
    fprintf(f, "hdr=%d\n", s.hdr);
    fprintf(f, "hdr_paper_white=%d\n", s.hdrPaperWhite);
    fprintf(f, "hdr_peak=%d\n", s.hdrPeak);
    fprintf(f, "hdr_highlights=%d\n", s.hdrHighlights);
    fprintf(f, "# multisample anti-aliasing: 1 off, 4 (4x); from the next start\n");
    fprintf(f, "msaa=%d\n", s.msaa);
    fprintf(f, "# anisotropic filtering forced on: 1 off (the game's own), 2, 4, 8, 16\n");
    fprintf(f, "anisotropy=%d\n", s.anisotropy);
    fprintf(f, "# 0 4:3, 1 16:9, 2 16:10, 3 21:9, 4 32:9, 6 48:9 (three screens), 5 match the window (at most 48:9)\n");
    fprintf(f, "aspect=%d\n", int(s.aspect));
    fprintf(f, "fps=%d\n", s.fps);
    fprintf(f, "show_fps=%d\n", s.showFps);
    fprintf(f, "fps_corner=%d\n", s.fpsCorner);
    fprintf(f, "# the buttons being pressed, over the picture: 0 off, 1 at the top, 2 at the bottom; size 0 to 2\n");
    fprintf(f, "input_overlay=%d\n", s.inputOverlay);
    fprintf(f, "input_overlay_size=%d\n", s.inputOverlaySize);
    fprintf(f, "# V-Sync: frames wait for the display's refresh (0: shown as soon as they are ready)\n");
    fprintf(f, "vsync=%d\n", s.vsync);
    fprintf(f, "# the game holds still while this menu is open in play\n");
    fprintf(f, "pause_in_menu=%d\n", s.pauseInMenu);
    fprintf(f, "# a generic shader draws objects whose own shader is still compiling (no pop-in)\n");
    fprintf(f, "ubershaders=%d\n", s.ubershaders);
    fprintf(f, "perf_defaults=1\n");
    fprintf(
        f,
        "# every shader this PC has seen compiled before the game starts (0: start at once, shaders compile in play)\n");
    fprintf(f, "precompile_shaders=%d\n", s.precompileShaders);
    fprintf(f, "# SteamOS: the CPU at full speed while the game runs (the governor \"performance\")\n");
    fprintf(f, "full_cpu_speed=%d\n", s.fullCpuSpeed);
    fprintf(f, "hud_edges=%d\n", s.hudEdges);
    fprintf(f, "# cutscenes and event cameras without the black bars above and below (1)\n");
    fprintf(
        f,
        "# cutscenes' black bars: 0 kept, 1 left out (the whole picture), 2 fill the widescreen (zoomed, the sides opened up)\n");
    fprintf(f, "no_letterbox=%d\n", s.noLetterbox);
    fprintf(f, "# cutscenes centered between bars of equal height (their subtitles hidden); 0: the game's framing\n");
    fprintf(f, "center_cutscenes=%d\n", s.centerCutscenes);
    fprintf(f, "# the Codec's screen: 0 the game's, 1 its panel centered without the text box, 2 the same larger\n");
    fprintf(f, "codec_center=%d\n", s.codecCenter);
    fprintf(f, "# the dark ring of the crawl view (first person in a duct or under a wall); 0: left out\n");
    fprintf(f, "crawl_shade=%d\n", s.crawlShade);
    fprintf(f, "dark_sky=%d\n", s.darkSky);
    fprintf(f, "shadows=%d\n", s.shadows);
    fprintf(
        f,
        "# (MGSTT) the GRAPHICS preset: 0 custom, 1 original GameCube, 2 next gen, 3 mix, 4 PSX HD, 5 Vanilla HD; 4:3 side art 0 off, 1-14; the program icon 1-12 (icons/)\n");
    fprintf(f, "preset=%d\n", s.preset);
    fprintf(f, "bezel=%d\n", s.bezel);
    fprintf(f, "icon=%d\n", s.icon);
    fprintf(f, "face_pliskin=%d\n", s.pliskinFace);
    fprintf(f, "# the Codec's faces: 0 the game's, 1 CODEC 4K (the originals upscaled)\n");
    fprintf(f, "codec_faces=%d\n", s.codecFaces);
    fprintf(
        f,
        "# the camera mod's camera: style 0 classic, 1 dynamic third person, 2 over the shoulder, 3 first person;\n");
    fprintf(f,
            "# aim over the shoulder with the weapon raised; shoulder 0 right, 1 left; field of view, distance and\n");
    fprintf(f, "# right stick speed in percent; height -100..100; smoothing 0..100; collision keeps it out of walls\n");
    fprintf(f, "camera_style=%d\n", s.cameraStyle);
    fprintf(f, "camera_aim=%d\n", s.cameraAim);
    fprintf(f, "famas_shoulder_aim=%d\n", s.famasShoulderAim);
    fprintf(f, "camera_shoulder=%d\n", s.cameraShoulder);
    fprintf(f, "camera_fov=%d\n", s.cameraFov);
    fprintf(f, "game_fov=%d\n", s.gameFov);
    fprintf(f, "scene_fov=%d\n", s.sceneFov);
    fprintf(f, "camera_distance=%d\n", s.cameraDistance);
    fprintf(f, "camera_height=%d\n", s.cameraHeight);
    fprintf(f, "camera_sensitivity=%d\n", s.cameraSensitivity);
    fprintf(f, "camera_smoothing=%d\n", s.cameraSmoothing);
    fprintf(f, "camera_collision=%d\n", s.cameraCollision);
    fprintf(f, "# flat against a wall with the camera mod's cameras: manual (the Cover button) or auto (pushed into it)\n");
    fprintf(f, "mod_cover=%s\n", s.modCover ? "auto" : "manual");
    fprintf(f, "posture=%s\n", s.posture ? "modern" : "classic");
    fprintf(f, "# a mark towards the guard who is noticing Snake, white, then red (0 off)\ndetect_mark=%d\n", s.detectMark);
    fprintf(f, "# what the security cameras see, in red on the floor\ncamera_cones=%d\n", s.cameraCones);
    fprintf(f, "# VR Missions: the backdrop (0 as on the disc, 1-6 the port's own, 7 all in turn), and all open from the start\n");
    fprintf(f, "vr_background=%d\nvr_all_open=%d\n", s.vrBackground, s.vrAllOpen);
    fprintf(f, "dpad=%s\n", s.dpad ? "shortcuts" : "walk");
    fprintf(f, "dpad_up=%s\ndpad_up_shoulder=%s\n", kDpadDoes[s.dpadUp], kDpadDoes[s.dpadUpShoulder]);
    fprintf(f, "dpad_down=%s\ndpad_left=%s\ndpad_right=%s\n", kDpadDoes[s.dpadDown], kDpadDoes[s.dpadLeft], kDpadDoes[s.dpadRight]);
    fprintf(f, "codec_switch=%s\n", s.codecSwitch == 1 ? "dpad" : s.codecSwitch == 2 ? "none" : "sticks");
    fprintf(f, "weapon_wheel=%d\n", s.weaponWheel);
    fprintf(f, "wheel_order=%s\n", s.wheelOrder.c_str());
    fprintf(f, "# the guards' sight: 0 the game's, 1 adaptive (farther with the camera mod on), 2 sharp\n");
    fprintf(f, "enemy_sight=%d\n", s.enemySight);
    fprintf(f,
            "# Snake's 1998 suit (our edit of the 1998 Homage texture pack: the suit only, his hair and face kept)\n");
    fprintf(f, "snake_1998=%d\n", s.skin1998);
    fprintf(f, "# the Codec: 0 the game's own screen, 1 live, while the game goes on (L3 + R3 or F8: the other for a call)\n");
    fprintf(f, "codec_live=%d\n", s.codecHud);
    fprintf(
        f,
        "# with the PlayStation Game Over mod: the share of deaths whose codec call is its recording, in percent (the rest\n"
        "# the game's own; 100: always the mod's)\n");
    fprintf(f, "death_call_mix2=%d\n", s.deathCallMix);
    fprintf(f, "dev_saves=%d\n", s.devSaves);
    fprintf(f, "save_states=%d\n", s.saveStates);
    fprintf(f, "# the menus' quick flashes (EXIT's red pulse, the one as the VR Missions open); 0: a steady light\n");
    fprintf(f, "menu_flashes=%d\n", s.menuFlashes);
    fprintf(f, "debug_mode=%d\n", s.debugMode);
    fprintf(f, "subtitles=%d\n", s.subtitles);
    fprintf(f, "subtitles_visible=%d\n", s.subtitlesVisible);
    fprintf(f, "subtitle_scale=%d\n", s.subtitleScale);
    fprintf(f, "subtitle_colour=%d\n", s.subtitleColour);
    fprintf(f, "subtitle_box_opacity=%d\n", s.subtitleBoxOpacity);
    fprintf(f, "fog_strength=%d\n", s.fogStrength);
    fprintf(f, "backend=%d\n", s.backend);
    fprintf(
        f,
        "# what Psycho Mantis finds on the memory card: card (as it is), melee, sunshine, windwaker, eternaldarkness, all, none\n");
    fprintf(f, "mantis_card=%s\n", kMantisCardNames[std::clamp(s.mantisCard, -1, kMantisCardCount - 2) + 1]);
    fprintf(f, "# the saves he counts: game (as played), few (8 or fewer), many (more than 8)\n");
    fprintf(f, "mantis_saves=%s\n", kMantisSavesNames[std::clamp(s.mantisSaves, -1, 1) + 1]);
    fprintf(f, "# a controller's buttons: mgs2 (as in Metal Gear Solid 2, Master Collection) or gamecube (as bound)\n");
    fprintf(f, "button_layout=%s\n", s.buttonLayout ? "gamecube" : "mgs2");
    fprintf(
        f,
        "# the keyboard and mouse: mc_b / mc_a (Metal Gear Solid 2 Master Collection's layout B / A) or gamecube (as bound)\n");
    fprintf(f, "keyboard_layout=%s\n", keyboardLayoutName(s.keyboardLayout));
    fprintf(f, "# first-person mouse look speed, percent\n");
    fprintf(f, "mouse_speed=%d\n", s.mouseSpeed);
    fprintf(f, "# 1: the mouse turns the first-person view directly (no top speed); 0: through the game's stick\n");
    fprintf(f, "mouse_raw=%d\n", s.mouseRaw);
    fprintf(f, "# the right mouse button aims and the left click fires (punches without aiming), as in MGS V\n");
    fprintf(f, "aim_mouse=%d\n", s.aimMouse);
    fprintf(f,
            "# keyboard and mouse: your own keys for the Master Collection layouts' actions (empty: the layout's;\n");
    fprintf(f, "# SDL's key names, Mouse Left / Right / Middle / X1 / X2, two with a comma, none for nothing)\n");
    for (int i = 0; i < kKbmActionCount; i++)
        fprintf(f, "kbm_%s=%s\n", kKbmActionKeys[i], s.kbmBinds[size_t(i)].c_str());
    fprintf(f, "# controller: your own buttons for the MGS2 layout's actions (empty: the layout's; SDL's button\n");
    fprintf(
        f,
        "# names - a b x y as south east west north, leftshoulder, back, start, dpup, ... - two with a comma, none)\n");
    for (int i = 0; i < kPadActionCount; i++)
        fprintf(f, "pad_%s=%s\n", kPadActionKeys[i], s.padBinds[size_t(i)].c_str());
    fprintf(
        f,
        "# 1: a short pull of a trigger quick-changes the item / weapon, a held one opens the window (its click is not passed on in play); 0: a full pull clicks, as on the GameCube\n");
    fprintf(f, "trigger_quick=%d\n", s.triggerQuick);
    fprintf(
        f,
        "# a drawn weapon put down without firing by a stick click (the Master Collection's L3): off, l3, r3, both\n");
    fprintf(f, "lower_weapon=%s\n", lowerWeaponName(s.lowerWeapon));
    fprintf(f, "tile_menus=%d\n", s.tileMenus);
    fprintf(f, "# the game's own dither pattern (made for 640x480: a grid at higher resolutions)\n");
    fprintf(f, "game_dither=%d\n", s.gameDither);
    fprintf(
        f,
        "# CRT gamma correction, percent: gamma and colors closer to a CRT TV's; 100 the full filter, 0 off, up to 200\n");
    fprintf(f, "crt_gamma=%d\n", s.crtGamma);
    fprintf(f, "# master volume 0..100\n");
    fprintf(f, "volume=%d\n", s.volume);
    fprintf(f, "# under the master, 0..100: the music, the speech (calls, cutscenes, voices in play), the effects\n");
    fprintf(f, "volume_music=%d\nvolume_voice=%d\nvolume_effects=%d\n", s.volumeMusic, s.volumeVoice, s.volumeEffects);
    fprintf(f, "volume_achievements=%d\n", s.volumeAchievements);
    fprintf(f, "background_audio=%d\n", s.backgroundAudio);
    fprintf(f, "# ask GitHub for a newer release at start (the menu offers to install it)\n");
    fprintf(f, "check_updates=%d\n", s.checkUpdates);
    fprintf(f, "# Discord Rich Presence: your Discord profile shows where Snake is (the Discord app on this PC)\n");
    fprintf(f, "discord_presence=%d\n", s.discordPresence);
    fprintf(f, "# the disc the game starts from: 1 or 2 (2 when its image is found)\n");
    fprintf(f, "start_disc=%d\n", s.startDisc);
    fprintf(f, "# auto (the system's speaker setup), stereo (Pro Logic II matrix-encoded), 5.1 or 7.1\n");
    fprintf(f, "speakers=%s\n", speakersName(s.speakers));
    fprintf(f, "# start on the title screen (the logos and the intro movie skipped)\n");
    fprintf(f, "skip_logos=%d\n", s.skipLogos);
    fprintf(f, "# the remake's over-the-top cutscene moments: 0 as made, 1 cut (played through unseen), 2 with the PlayStation\n"
               "# game's direction (the scenes-1998 pack), 3 each scene as scene_modes has it (<scene>:<0, 1 or 2>|...)\n");
    fprintf(f, "exaggerated_scenes=%d\n", s.exaggeratedScenes);
    std::string modes;
    for (int i = 0; i < kSceneChoices; i++)
        if (s.sceneModes[i])
            modes += (modes.empty() ? "" : "|") + std::string(kSceneList[i].key) + ":" + std::to_string(s.sceneModes[i]);
    fprintf(f, "scene_modes=%s\n", modes.c_str());
    fprintf(f, "# disc reads at SSD speed rather than the GameCube drive's 3 MB/s (shorter loading)\n");
    fprintf(f, "fast_disc=%d\n", s.fastDisc);
    fprintf(f, "# cheats: Snake's life kept full, every weapon's ammo kept at its most, the O2 gauge kept full\n");
    fprintf(f, "invincible=%d\n", s.invincible);
    fprintf(f, "# Ocelot's torture: Snake's life kept full in cutscene and event stages too (he holds out)\n");
    fprintf(f, "pass_torture=%d\n", s.passTorture);
    fprintf(f, "infinite_ammo=%d\n", s.infiniteAmmo);
    fprintf(f, "infinite_o2=%d\n", s.infiniteO2);
    fprintf(f,
            "# grip time that does not run down, magazines that stay full, the stealth suit and the bandana given\n");
    fprintf(f, "infinite_grip=%d\n", s.infiniteGrip);
    fprintf(f, "no_reload=%d\n", s.noReload);
    fprintf(f, "stealth_suit=%d\n", s.stealthSuit);
    fprintf(f, "bandana=%d\n", s.bandana);
    fprintf(f, "# Dolphin's codes for this game, built in: items and weapons given (comma-separated keys:\n");
    fprintf(f, "# items %s;\n", namesOf(~0ull, cheats::kItems).c_str());
    fprintf(f, "# weapons %s)\n", namesOf(~0ull, cheats::kWeapons).c_str());
    fprintf(f, "cheat_items=%s\n", namesOf(s.cheatItems, cheats::kItems).c_str());
    fprintf(f, "cheat_weapons=%s\n", namesOf(s.cheatWeapons, cheats::kWeapons).c_str());
    fprintf(f, "# the PAL key's form held: game (as the game has it), none, warm, cold or hot\n");
    fprintf(f, "pal_key=%s\n", cheats::kPalKeyNames[std::clamp(s.palKey, -1, 3) + 1]);
    fprintf(f, "# the grip level at its most; the radar's map shown during alerts too\n");
    fprintf(f, "max_grip=%d\n", s.maxGrip);
    fprintf(f, "radar_alert=%d\n", s.radarAlert);
    fprintf(f,
            "# the end-of-game rank's figures: a low total time, no saves, no continues, 999 kills, no rations used\n");
    fprintf(f, "rank_low_time=%d\n", s.rankLowTime);
    fprintf(f, "rank_no_saves=%d\n", s.rankNoSaves);
    fprintf(f, "rank_no_continues=%d\n", s.rankNoContinues);
    fprintf(f, "rank_999_kills=%d\n", s.rank999Kills);
    fprintf(f, "rank_no_rations=%d\n", s.rankNoRations);
    fprintf(f, "# texture packs in the textures folder next to this file (Dolphin's format)\n");
    fprintf(f, "custom_textures=%d\n", s.customTextures);
    fprintf(f, "# texture packs loaded into memory before the game starts (up to half the RAM)\n");
    fprintf(f, "prefetch_textures=%d\n", s.prefetchTextures);
    fprintf(
        f,
        "# another folder whose texture packs load too (the folder holding GGSEA4, or GGSEA4 itself); empty: none\n");
    fprintf(f, "textures_folder=%s\n", s.texturesFolder.c_str());
    fprintf(f, "# file mods (the folders in the mods folder next to this file) switched off, | between names\n");
    fprintf(f, "mods_off=%s\n", s.modsOff.c_str());
    fprintf(
        f, "# language: empty the disc's own; en fr de it es pt-br (Europe), ja, ko - the game's text and the menus\n");
    fprintf(f, "language=%s\n", s.language.c_str());
    fprintf(f, "# voices: en the game's own English; en-psx the PlayStation game's English; es its Spanish dub; empty: each character's, below\n");
    fprintf(f, "voice_language=%s\n", s.voiceLanguage.c_str());
    fprintf(f, "# with voice_language empty: the characters who have the PlayStation game's voice, | between them (naomi|ninja)\n");
    fprintf(f, "ps1_voices=%s\n", s.ps1Voices.c_str());
    fprintf(f, "# the PlayStation game's sound effects in place of The Twin Snakes' (voices and music have their own)\n");
    fprintf(f, "ps1_effects=%d\n", s.ps1Effects);
    fprintf(
        f,
        "# on-screen button prompts: auto (PlayStation symbols for a PlayStation controller, else Xbox), xbox, playstation, gamecube\n");
    fprintf(f, "button_prompts=%s\n", buttonPromptsName(s.buttonPrompts));
    fprintf(
        f,
        "# controller sticks: a round deadzone in %% of the travel (0-50, both sticks), the control stick's sensitivity in %% (25-200)\n");
    fprintf(f, "stick_deadzone=%d\n", s.stickDeadzone);
    fprintf(f, "stick_sensitivity=%d\n", s.stickSensitivity);
    fprintf(f, "# the C-stick (the controller's right stick): deadzone 0..50, sensitivity 25..200\n");
    fprintf(f, "cstick_deadzone=%d\n", s.cStickDeadzone);
    fprintf(f, "cstick_sensitivity=%d\n", s.cStickSensitivity);
    fprintf(f, "# how turning follows the control stick: smooth, linear or gamecube (the game's own curve)\n");
    fprintf(f, "stick_curve=%s\n", stickCurveName(s.stickCurve));
    fprintf(f, "# first-person view: stick up looks down, down looks up (1)\n");
    fprintf(f, "invert_y=%d\n", s.invertY);
    fprintf(f, "# a full push of the control stick runs at a diagonal too (0: walks there, as on a GameCube)\n");
    fprintf(f, "diagonal_run=%d\n", s.diagonalRun);
    fprintf(
        f,
        "# gyro aiming in first-person view: 0 off, 1 always, 2 while the button is held, 3 the button toggles it, 4 off while held\n");
    fprintf(f, "gyro=%d\n", int(s.gyroMode));
    fprintf(
        f,
        "# SDL gamepad button name: misc3 / misc4 the Steam Deck's left / right stick touch, paddle1-4 R4 L4 R5 L5\n");
    fprintf(f, "gyro_button=%s\n", s.gyroButton.c_str());
    fprintf(f, "# percent (%d-%d): turning (left / right) and pitch (up / down)\n", kGyroSpeedMin, kGyroSpeedMax);
    fprintf(f, "gyro_speed_x=%d\n", s.gyroSpeedX);
    fprintf(f, "gyro_speed_y=%d\n", s.gyroSpeedY);
    fprintf(f, "gyro_invert_y=%d\n", s.gyroInvertY);
    fprintf(f,
            "# a DualShock 4 / DualSense light bar in the colour of the game's state (alert red...); 0: plain blue\n");
    fprintf(f, "lightbar=%d\n", s.lightbar);
    fprintf(f, "# a save state on entering each area (quiet, 3 s in), into the autosave slots 9-11\n");
    fprintf(f, "autosave=%d\n", s.autosave);
    fprintf(
        f,
        "# on-screen touch controls (phones, tablets): shown after a touch; size percent (60-160), opacity percent (20-100)\n");
    fprintf(f, "touch_controls=%d\n", s.touchControls);
    fprintf(f, "touch_size=%d\n", s.touchSize);
    fprintf(f, "touch_opacity=%d\n", s.touchOpacity);
    fprintf(
        f,
        "# a touch on no button: the left half the stick, the right half the C-stick (each where the thumb lands)\n");
    fprintf(f, "touch_halves=%d\n", s.touchHalves);
    fprintf(
        f,
        "# where each control was moved (Arrange controls): <control>=<x>,<y>,<scale>[,hidden], ';' between; empty: the default\n");
    fprintf(f, "touch_layout=%s\n", s.touchLayout.c_str());
    fprintf(f, "# RetroAchievements (softcore): the account and its login token (not the password)\n");
    fprintf(f, "achievements=%d\n", s.achievements);
    fprintf(f, "ra_user=%s\n", s.raUser.c_str());
    fprintf(f, "ra_token=%s\n", s.raToken.c_str());
    fprintf(f, "ra_notifications=%d\n", s.raNotifications);
    fprintf(f, "ra_encore=%d\n", s.raEncore);
    fprintf(f, "ra_toast_pos=%d\n", s.raToastPos);
    fprintf(f, "ra_sound=%d\n", s.raSound);
    fprintf(f, "ra_toast_mask=%d\n", s.raToastMask);
    fprintf(
        f,
        "# save states: the slot (1-8) and the hotkeys, buttons or keys held together (SDL names, \" + \" between)\n");
    fprintf(f, "state_slot=%d\n", s.stateSlot);
    for (int a = 0; a < HkCount; a++) {
        fprintf(f, "hotkey_%s_pad=%s\n", kHotkeyNames[a], s.hotkeyPad[a].c_str());
        fprintf(f, "hotkey_%s_keys=%s\n", kHotkeyNames[a], s.hotkeyKeys[a].c_str());
    }
    return fclose(f) == 0;
}

const char* hotkeyDefault(int action, bool pad) {
    static const Settings d;
    if (action < 0 || action >= HkCount) return "";
    return pad ? d.hotkeyPad[action].c_str() : d.hotkeyKeys[action].c_str();
}

const char* resolutionName(Resolution r) {
    switch (r) {
    case Resolution::Window: return "Window size";
    case Resolution::X1: return "480p (native)";
    case Resolution::X2: return "960p (2x)";
    case Resolution::X3: return "1440p (3x)";
    case Resolution::X4K: return "2160p (4K)";
    default: return "?";
    }
}

const char* aspectName(Aspect a) {
    switch (a) {
    case Aspect::R4_3: return "4:3 (original)";
    case Aspect::R16_9: return "16:9 widescreen";
    case Aspect::R16_10: return "16:10";
    case Aspect::R21_9: return "21:9 ultrawide";
    case Aspect::R32_9: return "32:9 super ultrawide";
    case Aspect::R48_9: return "48:9 triple screen";
    case Aspect::Window: return "Match window";
    default: return "?";
    }
}

const char* lowerWeaponName(int which) {
    static const char* const kNames[] = {"off", "l3", "r3", "both"};
    return kNames[std::clamp(which, 0, 3)];
}
const char* keyboardLayoutName(int layout) { return layout == 2 ? "gamecube" : layout == 1 ? "mc_a" : "mc_b"; }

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

const char* gyroModeName(GyroMode m) {
    switch (m) {
    case GyroMode::Off: return "Off";
    case GyroMode::Always: return "Always on";
    case GyroMode::Held: return "While held";
    case GyroMode::Toggle: return "Button toggles";
    case GyroMode::Paused: return "Off while held";
    default: return "?";
    }
}

float upscalerRatio(int mode) {
    constexpr float kRatios[] = {1.f, 1.3f, 1.5f, 1.7f, 2.f};
    return kRatios[std::clamp(mode, 0, 4)];
}
float resolutionScale(Resolution r) {
    switch (r) {
    case Resolution::X1: return 1.f;
    case Resolution::X2: return 2.f;
    case Resolution::X3: return 3.f;
    case Resolution::X4K: return 4.5f;  // 480 * 4.5 = 2160 lines
    default: return 0.f;
    }
}

float aspectValue(Aspect a) {
    switch (a) {
    case Aspect::R16_9: return 16.f / 9.f;
    case Aspect::R16_10: return 16.f / 10.f;
    case Aspect::R21_9: return 64.f / 27.f;  // 2560x1080 / 3440x1440 / 5120x2160 class panels
    case Aspect::R32_9: return 32.f / 9.f;  // 5120x1440 / 7680x2160
    case Aspect::R48_9: return 48.f / 9.f;  // three 16:9 screens: 5760x1080 / 7680x1440
    case Aspect::Window: return -1.f;
    default: return 4.f / 3.f;  // the game's own aspect, pillarboxed in a wider window
    }
}

}  // namespace rt::settings
