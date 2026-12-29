#include "settings.h"

#if defined(_WIN32)
#include <windows.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "cheat_list.h"
#include "handheld.h"
#include "mods.h"
#include "os.h"
#include "runtime.h"
#include "settings_table.h"

namespace rt::settings {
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
#if !defined(__ANDROID__)
// What the maker wrote in it (handheld.h)
bool namedHandheld() {
#if defined(_WIN32)
    const auto said = [](const char* what) {
        char t[256] = {};
        DWORD n = sizeof t - 1;
        const bool ok = RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\BIOS", what, RRF_RT_REG_SZ,
                                     nullptr, t, &n) == ERROR_SUCCESS;
        return std::string(ok ? t : "");
    };
    return knownHandheld(said("SystemManufacturer"), said("SystemProductName"), said("SystemFamily"));
#elif defined(__linux__)
    const auto said = [](const char* what) {
        std::string t;
        std::ifstream f(std::string("/sys/devices/virtual/dmi/id/") + what);
        std::getline(f, t);
        return t;
    };
    return knownHandheld(said("sys_vendor"), said("product_name"), said("product_family"));
#else
    return false;
#endif
}
#endif

Settings* s_into = &s_settings;  // where a line of a settings file goes (readFrom)
void set(const std::string& key, const std::string& value) {
    switch (take(*s_into, key, value)) {
    case Taken::Yes: break;
    case Taken::NotAValue:
        logf("config", "%s: '%s' is not one of its values; it stays as it was", key.c_str(), value.c_str());
        break;
    case Taken::NoSuchKey: logf("config", "unknown setting '%s'", key.c_str()); break;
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
            if (!perfDefaultsSeen() && !steamDeck() && !automated) {  // (tests keep theirs)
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
            logf(
                "config",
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
        "textures_folder=%s button_layout=%s keyboard_layout=%s lower_weapon=%s mouse_speed=%d mouse_raw=%d aim_mouse=%d kbm_own=%d pad_own=%d trigger_quick=%d button_prompts=%s stick_deadzone=%d stick_sensitivity=%d stick_curve=%s cstick_deadzone=%d cstick_sensitivity=%d invert_x=%d invert_y=%d diagonal_run=%d gyro=%s gyro_button=%s gyro_speed=%d/%d gyro_invert_y=%d touch_controls=%d touch_size=%d touch_opacity=%d touch_layout=%s state_slot=%d achievements=%d ra_account=%s ra_notifications=%d ra_encore=%d",
        s.discPath.empty() ? "-" : s.discPath.c_str(), s.disc2Path.empty() ? "-" : s.disc2Path.c_str(), s.launcher,
        s.checkUpdates, s.discordPresence, s.fullscreen, resolutionName(s.resolution), s.msaa, s.anisotropy,
        aspectName(s.aspect), s.fps, s.ubershaders, s.precompileShaders, s.fullCpuSpeed, s.hudEdges, s.tileMenus,
        s.gameDither, s.crtGamma, s.showFps, s.vsync, s.pauseInMenu, s.volume, s.backgroundAudio,
        speakersName(s.speakers), s.noLetterbox, s.crawlShade, s.startDisc, s.controllerPort,
        kMantisCardNames[std::clamp(s.mantisCard, -1, kMantisCardCount - 2) + 1],
        kMantisSavesNames[std::clamp(s.mantisSaves, -1, 1) + 1], s.skipLogos, s.exaggeratedScenes, s.fastDisc,
        s.invincible, s.passTorture, s.infiniteAmmo, s.infiniteO2, s.infiniteGrip, s.noReload, s.stealthSuit, s.bandana,
        s.customTextures, s.prefetchTextures, s.texturesFolder.empty() ? "-" : s.texturesFolder.c_str(),
        s.buttonLayout ? "gamecube" : "mgs2", keyboardLayoutName(s.keyboardLayout), lowerWeaponName(s.lowerWeapon),
        s.mouseSpeed, s.mouseRaw, s.aimMouse, ownKeys, ownButtons, s.triggerQuick, buttonPromptsName(s.buttonPrompts),
        s.stickDeadzone, s.stickSensitivity, stickCurveName(s.stickCurve), s.cStickDeadzone, s.cStickSensitivity,
        s.invertX, s.invertY, s.diagonalRun, gyroModeName(s.gyroMode), s.gyroButton.c_str(), s.gyroSpeedX, s.gyroSpeedY,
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
    const std::string items = cheatItemNames(s.cheatItems), weapons = cheatWeaponNames(s.cheatWeapons);
    return std::string(b) + " cheat_items=" + (items.empty() ? "-" : items) +
           " cheat_weapons=" + (weapons.empty() ? "-" : weapons) + c +
           " mods_off=" + (s.modsOff.empty() ? "-" : s.modsOff) +
           " language=" + (s.language.empty() ? "-" : s.language) + " backend=" + std::to_string(s.backend) +
           " preset=" + std::to_string(s.preset) + " codec_live=" + std::to_string(int(s.codecHud)) +
           " codec_auto_answer=" + std::to_string(int(s.codecAutoAnswer));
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
    static const bool is = steamDeck() || namedHandheld();
    return is;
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
// The file is written beside the old one and takes its place whole: a full disk or a crash leaves the old settings
bool saveTo(const std::string& path, const Settings& s) {
    if (path.empty()) return false;
    const std::string part = path + ".part", text = fileText(s);
    const auto name = [](const std::string& p) { return std::filesystem::path(std::u8string(p.begin(), p.end())); };
    FILE* f = fopen(part.c_str(), "w");
    bool ok = f && fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = ok && fflush(f) == 0 && os::syncFile(f);
    if (f) ok = fclose(f) == 0 && ok;
    ok = ok && os::replaceFile(name(part), name(path));
    if (!ok) {
        logf("config", "cannot write %s", path.c_str());
        remove(part.c_str());
    }
    return ok;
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
