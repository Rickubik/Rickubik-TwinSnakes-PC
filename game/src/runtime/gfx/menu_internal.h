#pragma once
// The settings menu's parts: what menu.cpp and the parts' .cpp files share. What one part keeps to
// itself stays in it.
#include "gx_bridge.h"
#include "lang.h"
#include "mgs_menu_glyphs.h"
#include "loading_scene.h"
#include "codec_hud.h"
#include "../realtime_codec.h"
#include "../hw/ax_dsp.h"  // the PSX menu sounds (ps1-menu-se)
#include <aurora/imgui.h>  // (the side art textures)
#include "png_file.h"

#include <png.h>
#include <SDL3/SDL_audio.h>
#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <thread>
#include "../../common/disc_image.h"  // the game's Options letters (the menu font)

#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_joystick.h>
#include <SDL3/SDL_locale.h>
#include <SDL3/SDL_misc.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_touch.h>
#include <SDL3/SDL_video.h>
#include <aurora/aurora.h>
#include <aurora/gfx.h>
#include <aurora/input.hpp>
#include <aurora/pad.hpp>
#include <dolphin/gx/GXAurora.h>
#include <dolphin/vi.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <SDL3/SDL_filesystem.h>

#include <algorithm>
#include <atomic>
#include <climits>
#include <iterator>
#include <type_traits>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <filesystem>
#include <future>
#include <mutex>
#include <string>
#include <vector>

#include "../hotkeys.h"
#include "../audio.h"
#include "../camera.h"
#include "../file_mods.h"
#include "../mods.h"
#include "../achievements.h"
#include "../cpu_speed.h"
#include "../discord_presence.h"
#include "../stage_area.h"
#include "../update.h"
#include "../gyro.h"
#include "../runtime.h"
#include "../savestate.h"
#include "../title_exit.h"
#include "../cheat_list.h"
#include "../settings.h"

namespace rt::gfx {
namespace menu_impl {}  // namespace menu_impl
using namespace menu_impl;
}  // namespace rt::gfx

namespace rt::gfx {
void shortcutIcons(const std::wstring& ico);  // (shortcut_icons.cpp)
int installRunHidden(const std::wstring& cmd);  // (installer_win.cpp)
int discMedia();               // (intro4k.cpp, the disc change's media)
bool discChangePreview();      // (intro4k.cpp, the menu's PREVIEW of the disc change)
bool discPreviewActive();
void discPreviewStop();
}  // namespace rt::gfx

namespace rt::input {
int cameraButton();  // (input.cpp, the camera mod's switch - camera-button.ini)
int cameraKey();
void setCameraButton(int button, int key);
}  // namespace rt::input

namespace rt::gfx {
void setDiscMedia(int m);
std::wstring installSystemDir();
void installStart(const std::wstring& exe, const std::wstring& dir, const wchar_t* args = nullptr);
}  // namespace rt::gfx

namespace rt::gfx::menu_impl {
// the menu colours: the game's cyan Options
// screen - pale cyan text, a brighter cyan for what is selected, a deep teal panel
constexpr ImU32 kGold = IM_COL32(214, 240, 242, 255);   // primary: titles, the selected row's text
constexpr ImU32 kAmber = IM_COL32(135, 226, 235, 255);  // selection: the marker, arrows, underline, ON
constexpr ImU32 kHolo = IM_COL32(100, 204, 211, 255);   // secondary cyan (descriptions, the top rule)
constexpr ImU32 kAlert = IM_COL32(235, 205, 120, 255);  // status (in amber: NOT SAVED, RESTART NEEDED)
constexpr ImU32 kText = IM_COL32(177, 231, 239, 255);
constexpr ImU32 kDim = IM_COL32(110, 150, 155, 255);
constexpr ImU32 kPanelTop = IM_COL32(3, 12, 16, 236);
constexpr ImU32 kPanelBottom = IM_COL32(3, 12, 16, 236);
constexpr ImU32 kFrame = IM_COL32(6, 22, 28, 235);
constexpr ImU32 kLine = IM_COL32(110, 165, 172, 102);  // the panel's frame and rules
constexpr ImU32 kSelText = IM_COL32(232, 248, 250, 255);
ImU32 alpha(ImU32 c, int a);
ImVec4 vec(ImU32 c, float a = -1.f);
extern ImFont* s_font;
extern ImFont* s_fontBig;
constexpr float kFontPx = 34.f, kBigPx = 72.f;
constexpr float kMgsCap = 0.62f;  // the game's capitals' height / the font's size (mgsGlyphsAdd)
void caseViewerOpen();  // (case_viewer.cpp: the game case in 3D)
bool reportPossible();  // (menu_page_game.cpp: the problem report, where the launcher is)
void reportStart();
void applyStyle();
void drawText(ImDrawList* dl, ImFont* font, float px, ImVec2 at, ImU32 col, const char* text, float tracking = 0.f,
              ImU32 glow = 0);
float textWidth(ImFont* font, float px, const char* text, float tracking = 0.f);
std::vector<std::string> wrapText(const std::string& text, float px, float room, float tracking = 0.f);
void panel(ImDrawList* dl, ImVec2 a, ImVec2 b, float cut, ImU32 top, ImU32 bottom, ImU32 edge, float thick);
void brackets(ImDrawList* dl, ImVec2 a, ImVec2 b, float len, ImU32 col, float thick);
void radarBackdrop(ImDrawList* dl, ImVec2 size, float t);
extern bool s_open;
extern std::atomic<bool> s_coverNativeOptions;
extern bool s_secret;
extern bool s_resumeAsked;
extern int s_mgsCapTop;
extern int s_mgsBase;
extern int s_footSel;
extern bool s_focus;
extern bool s_launcher;
extern bool s_launch;
extern u64 s_fpsFrames;
extern u64 s_fpsTb;
extern float s_fps;
extern int s_previewFrame;
bool automatedRun();
bool padTest();
// GAME first: start / reset, the discs, updates, quit - the top of DISPLAY
// before - and the gameplay settings (the GAMEPLAY tab before). DISPLAY keeps the screen and
// performance. MGSTT_MENU_SECTION: GAME 0, DISPLAY 1, AUDIO 2, CONTROLS 3, CHEATS 4, ACHIEVEMENTS 5, MODS 6.
// the tabs first, in its order (GRAPHICS, DISPLAY, SOUND, SUBTITLES, CONTROLS,
// MODS), then this port's GAME and ACHIEVEMENTS. The CHEATS page is reached by the Konami code
// at PRESS START and has no tab. MGSTT_MENU_SECTION selects one of the visible pages in automated runs.
enum Section { Graphics, Display, Audio, Subtitles, Controls, Mods, Game, Achievements, Cheats, SectionAll };
constexpr int SectionCount = Cheats;  // the tabs
const char* const kSectionNames[SectionAll] = {"GRAPHICS", "DISPLAY", "SOUND",        "LANGUAGE", "CONTROLS",
                                               "MODS",     "GAME",    "ACHIEVEMENTS", "SECRET"};
extern int s_section;
extern int s_rowSel[SectionAll];
extern int s_rowCount[SectionAll];
// The menu reads controllers itself: every gamepad SDL has open (Aurora opens each one as it
// connects). ImGui's SDL backend lists gamepads once and refreshes the list only on connection
// events, which Aurora's input router keeps from it, so a controller that showed up after
// startup (Steam Input's virtual pad, a wireless pad waking up) never reached the menu.
enum Nav {
    NavUp,
    NavDown,
    NavLeft,
    NavRight,
    NavAccept,
    NavBack,
    NavClear,
    NavPrevTab,
    NavNextTab,
    NavStart,
    NavCount
};
struct NavKey {
    bool held = false;
    double next = 0.0;  // directions: when the held press repeats
};
extern NavKey s_navKey[NavCount];
extern bool s_nav[NavCount];
extern bool s_padPress[NavCount];
extern bool s_navFresh;
extern bool s_usingPad;
extern SDL_GamepadType s_padType;
extern bool s_padPsPressed;
const char* padName(const char* xbox, const char* ps);
std::string padButtonLabel(int b);  // (below: padName's)
const char* padBackName(bool upper = true);
const char* padStartName();
std::string padButtonLabel(int b);
extern bool s_navFirst[NavCount];
void pollNav(bool enabled);
bool acceptHeld();
struct ControlRow {
    const char* name;
    aurora::binding::ControlId control, second;  // second: the analog half of L/R
    int sign;                                    // stick directions: +1 / -1 (0: a button)
};
std::vector<ControlRow> controlRows();
extern bool s_padDevice;
aurora::pad::ProfileTarget profileTarget();
SDL_Gamepad* targetGamepad();
std::string bindingText(const ControlRow& row);
void clearRow(const ControlRow& row);
extern int s_captureRow;
extern int s_pendingCapture;
extern u64 s_navBackTb;
void startCapture(int row);
void finishCapture(const std::vector<ControlRow>& rows);
extern int s_kbmCaptureRow;
extern int s_kbmPending;
void startKbmCapture(int action);
bool finishKbmCapture();
extern int s_padCaptureRow;
extern int s_padPending;
void startPadCapture(int action);
bool finishPadCapture();
extern int s_pendingHotkey;
extern bool s_hotkeyWasCapturing;
void cancelCapture();
bool rebindingNow();
void resetControls();
void drawInputOverlay(float ui);  // input_overlay.cpp
extern float s_ui;
float touchUiBoost(ImVec2 disp);
extern float s_valueX;
struct RowInput {
    int dx = 0;       // left -1 / right +1 (repeating while held)
    int dxFirst = 0;  // the same, new presses only
    bool accept = false, clear = false;
};
extern RowInput s_in;
extern int s_row;
extern bool s_scrollToSel;
extern const char* s_help;
extern float s_rowTallH;
void bodyFont(float px);
bool labelTooLong(const char* text);
bool rowBegin(const char* text, const char* help);
void valueFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, bool sel, bool hot);
float valueWidth();
extern ImVec2 s_valueA;
extern ImVec2 s_valueB;
bool toggleRow(const char* text, bool& v, const char* help = nullptr);
void lockedRow(const char* text, const char* value, const char* help);  // a value that another setting holds
int selector(const char* id, const char* text, bool canPrev, bool canNext, bool sel);
int choiceStep(int cur, int n, int clickStep, bool sel);
template <typename E>
bool enumRow(const char* text, E& value, const char* (*name)(E), const char* help = nullptr) {
    const bool sel = rowBegin(text, help);
    const int n = int(E::Count), cur = int(value);
    const int next = choiceStep(cur, n, selector(text, name(value), cur > 0, cur < n - 1, sel), sel);
    if (next == cur) return false;
    value = E(next);
    return true;
}
void infoRow(const char* text, const std::string& value, const char* help, ImU32 col);  // (below)
bool aspectRow(const char* text, settings::Aspect& value, const char* help);
bool fpsRow(const char* text, int& fps, const char* help);
const char* stickCurveLabel(settings::StickCurve c);
void stickMeter(bool mainStick);
void triggerMeter();
bool hdrDisplay();  // the display the window is on shows HDR now
bool percentRow(const char* text, int& v, const char* help, int lo = 0, int hi = 100, int step = 5);
bool gyroSpeedRow(const char* text, int& v, const char* help);
bool buttonRow(const char* text, const char* caption, const char* help, ImU32 captionCol = kText);
void heading(const char* text);
extern bool s_changed;
extern bool s_display;
extern float s_touchScroll;
extern bool s_confirmQuit;
extern bool s_confirmReset;
extern bool s_confirmLauncher;
bool confirmRow(const char* text, const char* caption, const char* again, bool& armed, const char* help);
// (the game disc's page and the browser come further down)
bool discReady();
bool discSecondFound();
void discPageOpen();
void pageDisc();
bool discPageShown();
bool discBrowserShown();
std::string discRowText();
void pageBrowse(settings::Settings& s);
void infoRow(const char* text, const std::string& value, const char* help, ImU32 col);  // (below)
void openUrl(const std::string& url);
void updatePoll();
void ourModRow(const char* folder, const char* label, const char* help);  // (below)
void setOpen(bool open);  // (below)
void pageGame(settings::Settings& s);
bool scenePageShown();
void pageScenes(settings::Settings& s);
void playRows(settings::Settings& s);
void cinemaModRows();
void pageCheats(settings::Settings& s);  // (below)
void raAccountRows(settings::Settings& s);  // (below: the retroachievements.org account)
void gameAchievementRows(settings::Settings& s, const ra::Status& st);  // (below)
void raMoreRows(settings::Settings& s, const ra::Status& st);  // (below)
void psxVoiceRows(settings::Settings& s, bool dub);  // (below)
void psxSoundRows();  // (below)
// the secret menu's page (the Konami code at PRESS START): the famous codes first,
// the BETA content, save states, the debug overlay, then every cheat
void settingsSaveNow(settings::Settings& s);
void secretSaveNow(settings::Settings& s);
bool menuStepBack();
enum class SecretPage { Main, Account, Saves, CheatsPage, Tests };
extern SecretPage s_secretPage;
extern int s_secretBackRow;
void secretSelect(SecretPage page, int backRow = 0);
void pageSecret(settings::Settings& s);
void secretBar(float t);
// The presets, the GRAPHICS page's first row (menu_presets.cpp says what each one sets). Any of those settings changed by hand:
// CUSTOM. The language, the volumes and the controls are the player's in all of them.
extern const char* const kPresetNames[6];
void modsPlayRows(settings::Settings& s);  // menu_mod_previews.cpp
int ourModState(const char* folder);  // (below)
std::filesystem::path u8path(const std::string& s);
bool sameName(const std::string& a, const char* b);
void applyPreset(settings::Settings& s, int p, bool early = false);
void presetOnce(settings::Settings& s, int p, bool early);  // the launcher's choice (-1: CUSTOM, the player's own again)
void presetRow(settings::Settings& s);
void presetMigrate(settings::Settings& s);  // once at startup, after the file mods are known
void hdTexturesChanged(settings::Settings& s);
// The bezels and more: art in the black sides of a 4:3 picture, in the game and
// its videos. bezels/<n>-<name>.png next to the program: both sides in one picture (left half, right
// half), each half scaled to fill its side (cut at the outer edge, or above and below). Two are
// animated by a second picture over them (requirements review): <n>-<name>.meter.png, the Codec's signal
// bars lit from the bottom up to a level that rises and falls like a voice, and <n>-<name>.pulse.png,
// the alert's "!" glowing red and fading, over and over.
const char* const kBezelNames[] = {"OFF",
                                   "SHADOW MOSES (NIGHT)",
                                   "SHADOW MOSES (SNOW)",
                                   "PSX",
                                   "CODEC",
                                   "ALERT",
                                   "METAL GEAR SOLID (GREEN)",
                                   "METAL GEAR SOLID (1998)",
                                   "TWIN SNAKES (FOG)",
                                   "TWIN SNAKES (SHINKAWA)",
                                   "GAMECUBE COVER",
                                   "TWIN SNAKES (RED FACE)",
                                   "SNAKE & LIQUID",
                                   "TWIN SNAKES (SKETCH)",
                                   "TWIN SNAKES (RED)"};
constexpr int kBezelCount = int(sizeof kBezelNames / sizeof kBezelNames[0]);
bool caseWebOpen();
bool caseWebActive();
void caseWebFrame();
float caseWebThemeGain(float dt);  // (case_web.cpp, used by menu.cpp caseMusicFrame)
float caseWebVeil(float* spin);     // (case_web.cpp, the veil under the page while it comes and goes)
}  // namespace rt::gfx::menu_impl

namespace rt::gfx::menu_impl::caseview {
bool load(const std::string& box);
struct Xf {
    float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
};
float ease(float t);
std::vector<Xf> world(float lid, float tray);
void measure();
}  // namespace rt::gfx::menu_impl::caseview

namespace rt::gfx::menu_impl {
void caseViewerOpen();
bool caseViewerActive();
// (menu_page_game.cpp) the next draw of GAME selects the optional art row (Back + Start with the art missing)
extern bool s_artFocus;
void caseViewerDraw();
// the FOX HOUND mark as a white mask (its luminance as alpha), loaded once: the settings' watermark and the pause menu's
ImTextureID foxhoundTexture(int& w, int& h);
void drawSettingsWatermark(ImDrawList* draw, ImVec2 a, ImVec2 b);
ImTextureID foxhoundTexture(int& w, int& h);
bool titleExitQuadImpl(int labelAlpha, const std::vector<unsigned char>*& pixels, int& w, int& h, float quad[4],
                       float uv[4], float& alpha);
void drawTitleExit(ImDrawList* draw, ImVec2 window, settings::Aspect aspect);
std::filesystem::path numberedArt(const char* dirName, int n);
void bezelPaint(ImDrawList* dl, int n, ImVec2 lo, ImVec2 hi, float tSec);
void bezelDraw(const settings::Settings& s, ImVec2 disp);
void bezelRow(settings::Settings& s);
void iconApply(int n, bool shortcuts);
void pageSubtitles(settings::Settings& s);
void pageGraphics(settings::Settings& s);
void pageDisplay(settings::Settings& s);
bool sameName(const std::string& a, const char* b);
const char* ourModLabel(const std::string& folder);
int ourModState(const char* folder);
void ourModRow(const char* folder, const char* label, const char* help);
void pageAudio(settings::Settings& s);
void psxSoundRows();
void infoRow(const char* text, const std::string& value, const char* help, ImU32 col);  // (below)
void pageCheats(settings::Settings& s);
extern bool s_textEditing;
bool textRow(const char* text, std::string& value, bool password, const char* help);
void infoRow(const char* text, const std::string& value, const char* help, ImU32 col = kText);
extern std::string s_raUser;
extern std::string s_raPassword;
extern bool s_confirmLogout;
extern int s_raDolphin;
void raMoreRows(settings::Settings& s, const ra::Status& st);  // (below)
void achSoundsPreload();  // (below)
void achSoundPlay(int kind);
extern int s_achResetStep;
extern std::string s_achResetMessage;
extern bool s_achList;
void pageAchievements(settings::Settings& s);
void raMoreRows(settings::Settings& s, const ra::Status& st);
void raAccountRows(settings::Settings& s);
void gameAchievementRows(settings::Settings& s, const ra::Status& st);
extern bool s_dolphinStale;
extern bool s_confirmSave;
extern std::string s_modsStatus;
std::string gigabytes(uint64_t b);
std::string fitText(const std::string& text, float w);
std::vector<std::string> linesOf(const std::string& text);  // split at its line ends
void progressBar(float f, ImU32 color);  // across the page, f of it done
// The MODS page's folder browser: a pack can stay where it was unpacked (~/Downloads, an SD card)
// instead of going into MGSTT's own folder. It is part of the menu, driven like every page: a
// system file dialog or file manager does not show in the Steam Deck's Game Mode.
// A opens a folder (or picks "Use this folder"), X / Backspace goes up, B / Esc goes back.
struct BrowseEntry {
    std::string name, path;
    bool pack = false;  // named GGSEA4 / GGS, or holding such a folder
    // the disc browser's image files: The Twin Snakes (USA) or not, and what it is / why not
    bool file = false, ok = false;
    int disc = -1;  // (ok: 0 disc 1, 1 disc 2)
    std::string help{};
};
// what the browser picks: a texture pack folder (MODS) or a game disc image (DISPLAY's disc page)
enum class BrowseMode { Textures, Disc };
extern BrowseMode s_browseMode;
extern int s_browseDisc;
extern int s_browseSection;
extern bool s_browsing;
extern std::string s_browseDir;
extern std::string s_browseParent;
extern std::vector<BrowseEntry> s_browseList;
extern std::vector<BrowseEntry> s_browsePlaces;
extern std::string s_browseNote;
extern std::string s_browseError;
extern bool s_browseLeft;
std::filesystem::path u8path(const std::string& s);
std::string u8str(const std::filesystem::path& p);
void browseOpen(const std::string& dir);
void browseBegin(BrowseMode mode, int section, std::string start);
void browseClose();
bool folderRow(const char* text, const char* tag, const char* help, ImU32 tagCol = kText);
void browseChoose(settings::Settings& s);
extern std::string s_discPath;
extern std::string s_discWhat;
extern std::string s_discProblem;
extern std::string s_discNote;
extern std::string s_discError;
extern std::string s_discEdit;
extern bool s_discPage;
bool discReady();
// disc 2 as it stands, looked for again when disc 1 or the choice changes
struct DiscSecond {
    std::string key, path, what, note;  // note: why the one chosen before is not used
};
const DiscSecond& discSecond();
bool discSecondFound();
std::string discFolder(int slot);
void discPageOpen();
void discPageClose();
bool discPick(const std::string& path, int slot);
extern bool s_dialogOpen;
extern bool s_dialogDone;
extern bool s_dialogFailed;
extern int s_dialogDisc;
void discDialogOpen(int slot);
void discDialogPoll();
void discCard(int slot);
void pageDisc();
bool discPageShown();
bool discBrowserShown();
extern bool s_install;
// menu_content.cpp: the extra content (Linux, the Steam Deck, Android)
bool contentPageShown();
void contentPageOpen();
void contentPageClose();
void contentOfferOnce();  // the first start (or MGSTT_CONTENT_TEST): the page opens by itself
void pageContent();
// menu_page_game.cpp: GAME > CINEMATICS > Choose the scenes, a page of its own
bool scenePageShown();
void scenePageClose();
void pageScenes(settings::Settings& s);
void playRows(settings::Settings& s);  // (menu_installer.cpp) rows of GAME's, by the MODS page they came from
void cinemaModRows();
void pageInstall(settings::Settings& s);
std::string discRowText();
void discSet(const std::string& path, const std::string& note);
bool menuStepBack();
void pageBrowse(settings::Settings& s);
void modsPoll();
void pageMods(settings::Settings& s);
void setOpen(bool open);  // (below)
void pageControls();
void switchSection(int i);
extern bool s_backDown;
extern bool s_backChord;
extern std::string s_toast;
extern u64 s_toastTb;
extern double s_toastSecs;
void tabBar();
extern std::atomic<bool> s_exitWanted;
extern bool s_pause;
extern bool s_fromPause;
extern int s_pauseConfirm;
void alertPreload();  // (below)
void secretSoundsPreload();  // (below: the secret menu's music and the TV switching off, read while the code is typed)
struct KonamiSequence {
    unsigned matched = 0;

    bool press(char token) {
        static constexpr char code[] = "uuddlrlrba";
        if (token == code[matched]) {
            // the game's "!" read from
            // the disc while the code is typed, so it sounds the moment the last key lands
            alertPreload();
            secretSoundsPreload();
            if (++matched != sizeof(code) - 1) return false;
            matched = 0;
            return true;
        }
        // Three consecutive Up presses can still begin with the last two.
        matched = token == 'u' ? (matched == 2 ? 2 : 1) : 0;
        return false;
    }
};
extern KonamiSequence s_konamiKeys;
struct KonamiPad {
    KonamiSequence code;
    unsigned held = 0;
    bool seen = false;
};
extern std::map<SDL_JoystickID, KonamiPad> s_konamiPads;
extern bool s_codecAsked;
extern bool s_mapAsked;
extern double s_mapTransitionAt;
extern bool s_unsaved;
extern settings::Settings s_snap;
extern int s_footConfirm;
extern int s_prompt;
extern u64 s_savedAt;
bool footerMode();
void settingsSnapshot();
bool restartBound();
void secretSaveNow(settings::Settings& s);
void settingsSaveNow(settings::Settings& s);
void settingsDefaults(settings::Settings& s);
bool settingsMayLeave(bool closeAll);
bool promptAnswer(settings::Settings& s);
const char* footerHelp();
void alertPlay();  // (below)
void alertPlay();
void alertPreload();
bool psxSePlay(int which);
void menuNavSounds(bool confirm = true);
void theaterPage(float t);     // (menu_theater.cpp) the DEMO THEATER's cards, the game held behind them
void theaterOverlay(float t);  // what goes over one of its parts
void secretOpen();
float capTop(float px);
float oldWidth(float h, const char* text);
void oldText(ImDrawList* dl, float k, ImVec2 o, float x, float y, float h, const char* text, ImU32 col,
             float fit = 1.f);
bool drawPause(settings::Settings& s, float t);
void secretIntro(float now);
void secretOutro(float now, float t0);
// the project's own MP3s (bin\sons,
// menu_music.cpp): the Plant sneaking theme while the secret menu is up (after the "!"), looped; the game's own music
// held down meanwhile (axMusicDuck: it keeps playing silently, so whatever was set comes back as it was); leaving, the
// music stops, the TV switches off (its sound with the outro) and the game's music comes back after the black.
// MGSTT_SECRET_MUSIC=0: none of it.
bool mp3Decode(const std::string& path, std::vector<int16_t>& pcm, int& rate, int& channels);  // (menu_music.cpp)
void secretSoundsPreload();
void caseMusicFrame(bool active, float dt);
void secretAudioFrame(bool secretNow, bool closed, float now);
void achSoundsPreload();
void achSoundPlay(int kind);
extern std::atomic<bool> s_exitOpen;
extern int s_exitSel;
bool drawExit();
bool drawMenu(settings::Settings& s, float t);
void menuNavScript();
void bindSelfTest();
void padBindSelfTest();
void padSelfTest();
void setOpen(bool open);
}  // namespace rt::gfx::menu_impl

namespace rt::gfx {
bool menuOpen();
extern std::atomic<bool> s_wantSettings;
extern std::atomic<const char*> s_wantPage;  // the page of it, by its name (a literal), or null
void toast(const std::string& text, double seconds);
void applyDisplaySettings();
}  // namespace rt::gfx

namespace rt::gfx::menu_impl {
std::wstring widen(const std::string& s);
void shot(const char* dir);
bool caseWebOpen();
bool caseWebActive();
void caseWebFrame();
float caseWebVeil(float* spin);
float caseWebThemeGain(float dt);
bool mp3Decode(const std::string& path, std::vector<int16_t>& pcm, int& rate, int& channels);
}  // namespace rt::gfx::menu_impl
