// Player settings: settings.ini in the user folder (mods::userDir), edited in the in-game menu (F1 or the
// controller's Back/Select button, see gfx/menu.cpp). Automated runs (MGSTT_BACKGROUND,
// MGSTT_HEADLESS, MGSTT_INPUT) neither read nor write the file; MGSTT_SET="key=value;..." overrides
// any setting for them (and for the player's own runs).
#pragma once
#include <array>
#include <string>

namespace rt::settings {

enum class Resolution : int { Window = 0, X1, X2, X3, X4K, Count };  // internal (EFB) resolution
// settings.ini keeps the numbers of the old list: 0 4:3, 1 16:9, 2 16:10, 3 21:9, 4 (was 32:9:
// 32:9 again), 5 match the window, 6 48:9 (added later: the menu lists it before Match window)
enum class Aspect : int { R4_3 = 0, R16_9, R16_10, R21_9, R32_9, Window, R48_9, Count };  // (stored as these numbers)
// gyro aiming (gyro.cpp): when the controller's gyro steers. Held / Paused / Toggle use gyroButton.
enum class GyroMode : int { Off = 0, Always, Held, Toggle, Paused, Count };

// The widest aspect the game is rendered at: 48:9 (three 16:9 screens side by side: 5760x1080,
// 7680x1440). A wider window gets a 48:9 frame with bars at the sides. (The SDK VM library
// here has a fixed backing store for all of its virtual memory, so a wider view only swaps more.)
inline constexpr float kMaxAspect = 48.f / 9.f;

// The game's button prompts (gfx/button_icons.cpp): Auto shows PlayStation symbols while port 1's
// controller is a PlayStation one and Xbox buttons otherwise; Xbox / PlayStation always those;
// GameCube the game's own. settings.ini: button_prompts=auto|xbox|playstation|gamecube (the
// older xbox_buttons=1/0 reads as auto / gamecube).
enum class ButtonPrompts : int { Auto = 0, Xbox, PlayStation, GameCube, Count };

// How the view's turn rate in first person follows the control stick (input.cpp mainStickToGame):
// GameCube passes the stick to the game as it is (its own response: in proportion up to 80% of the
// stick, then full speed), Linear spreads that over the whole stick, Smooth grows with the
// deflection to the power 1.5. settings.ini: stick_curve=smooth|linear|gamecube
enum class StickCurve : int { Smooth = 0, Linear, GameCube, Count };

// Sound output (audio.cpp): Auto follows the default device's channels (the system's speaker
// setup); 5.1 / 7.1 play the game's Pro Logic II surround on speakers of their own, stereo plays
// it matrix-encoded (a receiver's Pro Logic II decoder unfolds it). settings.ini:
// speakers=auto|stereo|5.1|7.1
enum class Speakers : int { Auto = 0, Stereo, Surround51, Surround71, Count };

// settings.ini's names for mantis_card (-1 first) and mantis_saves (-1 first)
// The keyboard's actions in the Master Collection layouts (input.cpp kbmApply): each plays the player's
// own key or mouse button (settings kbm_<name>; "" = the layout's, "none" = nothing)
enum KbmId : int {
    KbmUp,
    KbmDown,
    KbmLeft,
    KbmRight,
    KbmWalk,
    KbmCrawl,
    KbmPunch,
    KbmUse,
    KbmWeapon,
    KbmFirst,
    KbmItems,
    KbmWeapons,
    KbmPause,
    KbmCodec,
    KbmLower,
    KbmCamUp,
    KbmCamDown,
    KbmCamLeft,
    KbmCamRight,
    KbmCover,
    KbmWheel,
    kKbmActionCount
};
inline constexpr const char* kKbmActionKeys[kKbmActionCount] = {
    "up",     "down",      "left",         "right",       "walk",         "crawl", "punch",
    "action", "weapon",    "first_person", "items",       "weapons",      "pause", "codec",
    "lower",  "corner_up", "corner_down",  "corner_left", "corner_right", "cover", "wheel"};
// The controller's actions in the MGS2 layout (input.cpp mgs2Layout): each plays the player's
// own buttons (settings pad_<name>: SDL's gamepad button names, two with a comma; "" = the layout's,
// "none" = nothing; the triggers are "lefttrigger" and "righttrigger"). Items and weapons left at ""
// follow the controller's own L / R bindings (the triggers, unless the player moved them). In menus
// the face buttons confirm and cancel by position.
enum PadId : int {
    PadWeapon,
    PadPunch,
    PadCrawl,
    PadAction,
    PadFirst,
    PadAimMove,
    PadPause,
    PadCodec,
    PadAim,
    PadItems,
    PadWeapons,
    PadCover,
    PadWheel,
    kPadActionCount
};
inline constexpr const char* kPadActionKeys[kPadActionCount] = {"weapon",   "punch", "crawl", "action", "first_person",
                                                                "aim_move", "pause", "codec", "aim",    "items",
                                                                "weapons",  "cover", "wheel"};
// what a direction of the D-pad does in play (DpadKeys::Does)
inline constexpr const char* kDpadDoes[] = {"none", "items", "weapons", "codec", "camera", "shoulder", "cover", "map"};
inline constexpr int kDpadDoesCount = 8;
inline constexpr const char* kMantisCardNames[] = {"card", "melee", "sunshine", "windwaker", "eternaldarkness",
                                                   "all",  "none"};
inline constexpr int kMantisCardCount = 7;
inline constexpr const char* kMantisSavesNames[] = {"game", "few", "many"};

// The languages the setting takes (see Settings::language)
inline constexpr const char* kLanguages[] = {"en", "fr", "de", "it", "es", "pt-br", "ja", "ko"};
bool languageValid(const std::string& l);
// Europe's console language for the setting (SRAM 0x12: 0 English, 1 German, 2 French, 3 Spanish, 4 Italian)
int languageIpl();
// the language in effect: the setting, else the disc's own
std::string languageNow();

struct Settings {
    // start: the launcher (the settings menu before the game boots, gfx/menu.cpp) or straight
    // into the game. Off: the game opens straight away and is set up in its own menu
    // (the pause menu's SETTINGS); the launcher is the separate shortcut's (--launcher), on the same
    // settings.ini. --launcher / MGSTT_LAUNCHER=1 show it anyway.
#if defined(_WIN32)
    bool launcher = false;
#else
    bool launcher = true;  // (no separate launcher there: this one is the game's own, with the extra content)
#endif
    bool contentOffered = false;  // the extra content page opened by itself once (menu_content.cpp)
    // At start, ask GitHub whether a newer release is out (update.cpp); the menu offers it.
#if defined(__linux__) && !defined(__ANDROID__)
    bool checkUpdates = true;  // (an AppImage updates itself; other copies never ask)
#else
    bool checkUpdates = false;
#endif
    // Discord Rich Presence (discord_presence.cpp): the player's Discord profile shows the area
    // Snake is in, through the Discord app on this computer. Off: nothing goes to Discord.
    bool discordPresence = true;
    // Disc 1's image chosen in the launcher (its disc page): used at every start unless --disc
    // gives another; empty or unusable: found next to the program, else asked for.
    std::string discPath;
    // The memory card kept the same on several computers through a folder the player chose (save_sync.h); off until then
    bool saveSync = false;
    std::string saveSyncFolder;
    // Who is played in Snake's place (characters.h Who): from the next start of the game
    int character = 0;
    // Disc 2's image chosen on the launcher's disc page (any folder). Empty or unusable: the one next
    // to disc 1, else one in the usual folders (main.cpp discFindSecondFor).
    std::string disc2Path;
    // display
    bool fullscreen = false;
    // Fullscreen for this session only, not saved: started from the launcher's Big Picture mode
    // (MGSTTLAUNCHER_MODE=bigpicture) with the setting off. F11 or the menu's Fullscreen row ends it
    // (and saves the player's choice). fullscreenNow is what the window does.
    bool fullscreenSession = false;
    Resolution resolution = Resolution::Window;
    // AMD FSR 1.0: the game drawn smaller than the window and enlarged. 0 off; 1 ultra quality, 2 quality, 3 balanced,
    // 4 performance (upscalerRatio). The resolution above does not count then
    int upscaler = 0;
    int upscalerSharpness = 80;  // 0 to 100
    // Frame generation (BETA, Aurora's webgpu/framegen): a picture between each two of the game's. Works only with
    // V-Sync on a display of at least 1.9x the game's rate (applyDisplaySettings); off by itself otherwise
    bool frameGen = false;
    // HDR output, on a display in HDR mode: white in nits, the peak in nits (0 the display's own) and how far the
    // brightest parts of the game's picture go to it, in percent
    bool hdr = false;
    int hdrPaperWhite = 200, hdrPeak = 0, hdrHighlights = 40;
    Aspect aspect = Aspect::R4_3;
    bool hudEdges = true;  // widescreen: the flight HUD at the screen edges
    // A controller's buttons (input.cpp): 0 as in Metal Gear Solid 2 (Master Collection) - in play A
    // crouches, X uses the weapon, Menu pauses, View opens the codec; menus A confirm, B cancel - read
    // by position on any controller; 1 the GameCube buttons as bound (the Controls page's rows)
    int buttonLayout = 0;
    // The keyboard and mouse (input.cpp kbm): 0 Metal Gear Solid 2's Master Collection layout B (keyboard
    // and mouse: the weapon on the left click, first person on the wheel click or C, the view with the
    // mouse), 1 its layout A (keyboard; the mouse looks in first person), 2 the GameCube buttons as bound
    // (the Controls page's keyboard rows). mouseSpeed: first-person mouse look, percent of the default.
    int keyboardLayout = 0;
    // lowering a drawn weapon without firing (the game: Y pressed with A held, A let go first): a
    // controller's stick click does it, as the Master Collection's L3 - 0 off, 1 L3, 2 R3, 3 either
    int lowerWeapon = 1;
    int mouseSpeed = 100;  // 25..400
    // Raw mouse look: the mouse turns the first-person view directly (hle_game.cpp), straight
    // into the game's view angles, with no top speed. Off: through the game's stick (at most ~200
    // degrees a second, a faster move caught up over the next frames).
    bool mouseRaw = true;
    bool tileMenus = true;  // widescreen: menu backgrounds continue into the sides
    // The game's own dither: a screen-space texture blended over every frame, sized for 640x480;
    // above that it shows as a coarse grid. Off like Dolphin's "Disable Dithering" code.
    bool gameDither = false;
    // CRT gamma correction when presenting, percent: 100 the full filter (MGSHDFix's for the Master
    // Collection: component video into a calibrated Sony PVM), 0 off, up to 200 stronger
    int crtGamma = 100;
    int fps = 60;  // 30 or 60: the game's frame rate (its cadence divisor; the retrace is 60)
    bool showFps = false;
    int fpsCorner = 0;  // the frame rate counter: 0 top right (our port's), 1 top left
    int inputOverlay = 0;  // the buttons being pressed (gfx/input_overlay.cpp): 0 off, 1 at the top, 2 at the bottom
    int inputOverlaySize = 1;  // 0 small, 1 normal, 2 large
    // The game holds still while the port's menu is open in play (gx_bridge.cpp
    // pauseWhileMenuOpen): no time passes for it, as on the console's own pause
    bool pauseInMenu = true;
    // V-Sync: each frame waits for the display's refresh (Aurora's Fifo present mode). Off (the
    // default): frames go out as soon as they are ready (Mailbox: no tearing where the system has
    // it, else Immediate); the game paces itself on the emulated retrace either way
    bool vsync = false;
    // Multisample anti-aliasing: 1 (off) or 4 samples (WebGPU allows no other count); Aurora sets
    // it up when it starts, so a change applies from the next start
    int msaa = 1;
    // Anisotropic filtering forced on mipmapped, filtered textures: 1 (off: the game's own), 2, 4,
    // 8 or 16 (Aurora patch 0030; applies at once)
    int anisotropy = 1;
    // While a shader compiles, a generic one (Aurora's ubershader) draws the object instead of it
    // being skipped (Dolphin's hybrid ubershaders). Without it a shader never seen before on this
    // PC skips its objects for a few frames: flicker all through a first playthrough.
    // On by default (since 1.2): its pipelines take ~20 s to compile once (8 workers here), then
    // load from the cache in under a second. Off on a Steam Deck's first start (slower to compile
    // there) and in automated runs (their shader cache stays as it was).
    bool ubershaders = true;
    // Every shader in the cache compiled before the game starts ("PREPARING SHADERS",
    // gx_bridge.cpp precompileShaders). Off: the game starts at once and they compile while it
    // runs (objects whose shader is not ready yet are skipped for a few frames: pop-in).
    bool precompileShaders = true;
    // SteamOS: the CPU governor "performance" while the game runs, the one found at start again
    // when it quits (cpu_speed.cpp; a Steam Deck otherwise held the game at 30 fps at 2.4 GHz)
    bool fullCpuSpeed = true;
    // audio
    int volume = 100;  // master volume, 0..100 (output gain (volume/100)^2)
    // under the master: music, speech, effects, 0..100 each (gain (v/100)^2; ax_dsp.cpp)
    int volumeMusic = 100, volumeVoice = 100, volumeEffects = 100;
    int volumeAchievements = 100;  // the achievement sound, 0-200 %
    bool backgroundAudio = true;  // keep playing while the window is in the background
    Speakers speakers = Speakers::Auto;
    // game
    // The black bars of cutscenes and event cameras (setting no_letterbox): 0 kept, 1 left out (the whole
    // picture behind them shows), 2 fill - in widescreen the band between them zoomed to the screen's
    // height, the sides opening up (what the bars hid stays hidden); at 4:3 the bars stay
    bool briefingClean = false;  // the mission briefing without its tape's lines and bars (gfx/tape_look.h)
    bool noLetterbox = false;  // the black bars of cutscenes and event cameras left out (the whole 4:3 picture)
    // Cutscenes centered (setting center_cutscenes): the picture between the bars moved down to the screen's
    // middle, both bars the same height; their subtitles are not shown (the lower bar that held them is smaller).
    // Off: the game's framing, the picture high and the subtitles below it
    bool centerCutscenes = false;
    // The game's Codec screen (setting codec_center): 0 as the game draws it, 1 its panel (faces and frequency) in
    // the screen's middle without the text box, 2 the same a quarter larger (gfx/gx_stream.cpp codecCenterClip)
    int codecCenter = 0;
    // The crawl view's dark ring (first person in a duct or a gap under a wall; hle_ShadeRingDraw):
    // shown as the game draws it (a soft gradient toward the screen's edges), or left out
    bool crawlShade = true;
    int subtitles = 1;  // 1 HD (gfx/subtitles_hd.cpp), 0 the game's own
    bool darkSky = true;  // the heliport's night sky (gx_bridge.cpp sky)
    int shadows = 1;  // light and shadows: 0 off, 1 soft, 2 strong (gx_bridge.cpp ambient occlusion)
    int preset = 0;  // the GRAPHICS preset shown: 0 custom, 1 original GameCube, 2 next gen (menu.cpp applyPreset)
    int bezel = 0;  // 4:3 side art: 0 off, 1.. the themes (menu.cpp bezelDraw)
    int icon = 1;  // the program icon: icons/<n>-*.png / .ico (menu.cpp iconApply)
    int deathCallMix = 100;  // (100: always) a death call mod's share of the deaths, in percent (100: always)
    bool codecHud = false;  // the live Codec: calls while the game goes on (realtime_codec.cpp)
    bool skin1998 = false;  // Snake's 1998 suit: our edit of the 1998 Homage pack (the suit only)
    bool pliskinFace = false;  // the Solid Pliskin face texture mod over every pack (mods.cpp loadTexMods)
    int codecFaces = 0;  // the Codec's faces: 0 the game's, 1 CODEC 4K (upscaled)
    // The camera mod's free camera, reshaped (camera_style.cpp): its style (0 classic, 1 dynamic third person, 2 over
    // the shoulder, 3 first person), aiming over the shoulder with the weapon raised, the shoulder (0 right, 1 left),
    // the field of view, distance and height, the right stick's speed, the smoothing and keeping out of walls
    int cameraStyle = 0;
    bool cameraAim = true;
    // the FAMAS with the camera mod's camera (input.cpp, camera_style.cpp): the aim button over the shoulder (walking,
    // the shots where the camera looks) in place of the first person view
    bool famasShoulderAim = true;
    int cameraShoulder = 0;
    int cameraFov = 100;  // percent: 70..130
    // The game's own camera's field of view (hle_controls.cpp hle_MakeProjection), percent, 100 = the game's (off):
    // in play and in cutscenes apart; more is wider. Not with the camera mod's camera (cameraFov is its own)
    int gameFov = 100;  // 80..130
    int sceneFov = 100;  // 80..130
    int cameraDistance = 100;  // percent: 50..200
    int cameraHeight = 0;  // -100..100 (a tenth of a step each)
    int cameraSensitivity = 100;  // percent: 25..300
    int cameraSmoothing = 50;  // 0..100
    bool cameraCollision = true;
    bool crawlCamera =
        false;  // the camera mod's camera kept in ducts and under things where it has room (crawl_camera.h)
    // cover with the camera mod's cameras (cover.cpp): 0 on its button (LB / L1, Left Ctrl), 1 the game's own way (pushed
    // into the wall), as with the game's own cameras always
    int modCover = 0;
    // crouching and lying down (posture.cpp): 0 the game's own way, 1 modern (a tap crouches, held he lies down, the stick
    // walks him crouched)
    int posture = 0;
    // VR Missions: what lives behind the selection screen and around the rooms (0 as on the disc, then the port's own, the
    // last: all in turn; vr_select.cpp), and every mission open from the start
    int vrBackground = 0;
    bool vrAllOpen = false;
    // The D-pad in play, in the MGS2 layout (dpad_keys.h, input.cpp dpadDecide): 0 the game's own, it walks Snake; 1 each
    // direction is a shortcut, one of kDpadDoes - up has two, with the camera over his shoulder and with any other
    int dpad = 0;
    int dpadUp = 0, dpadUpShoulder = 5, dpadDown = 3, dpadLeft = 1, dpadRight = 2;
    // What switches a Codec call between the game's screen and the live one: 0 L3 + R3, 1 the D-pad down, 2 no button
    // (F8 on the keyboard with any of them)
    int codecSwitch = 0;
    bool codecAutoAnswer = false;  // the calls Snake gets are answered for the player (codec_answer.cpp)
    // The weapon wheel (weapon_wheel.cpp): on the D-pad's weapons held, its own button (pad_wheel) and key (kbm_wheel); and
    // the weapons' order round it (their numbers in the game's record, "" the game's own order)
    bool weaponWheel = false;
    std::string wheelOrder;
    bool cameraCones = false;  // what the security cameras see, on the floor (camera_cones.cpp)
    // how strongly those, a claymore's area and a throw's way are painted (percent), and in which colour (field_colours.h:
    // red, yellow, green, blue, white), each on its own
    int cameraConesOpacity = 30, claymoreGuideOpacity = 30, throwGuideOpacity = 30;
    int cameraConesColour = 0, claymoreGuideColour = 1, throwGuideColour = 4;
    // (pickups.cpp) with the camera mod's cameras: what lies there to be taken shown higher, its own light rising and
    // falling, and without its turning round
    bool modernPickups = false, pickupPulse = false, staticPickups = false;
    // (field_aids.cpp) where a grenade held ready would go; where a claymore in hand would lie, and it and those he has
    // laid be set off; and, with the camera mod's cameras, his own outline where something hides him
    bool throwGuide = false, claymoreGuide = false, snakeOutline = false;
    bool detectMark = false;  // MGSV's mark: from where a guard is noticing Snake (gfx/detect_mark.cpp)
    int enemySight = 0;  // the guards' sight (guards.cpp): 0 the game's, 1 adaptive (with the camera mod on), 2 sharp
    bool devSaves = false;  // exclusive read-only DEV fixtures in title Load Game
    bool autosave = false;  // (roadmap 10) a save state on entering each area, quiet, into slots 9-11
    bool saveStates = false;  // save states on (GAME > SAVES AND STATES, or their hotkey pressed twice)
    bool menuFlashes =
        true;  // the menus' quick flashes (EXIT's red pulse, the one as the VR Missions open); off: steady light
    bool debugMode = false;  // the debug overlay (the secret menu): frame times, the stage, the renderer
    int backend = 0;  // the graphics API: 0 automatic, 1 Direct3D 12, 2 Vulkan (next start)
    bool skipLogos = false;  // boot straight to the title screen (past the logos and the intro)
    // The remake's over-the-top cutscene moments: 0 as the remake made them, 1 cut (cut_trim.cpp: those stretches run
    // unseen and silent at the skip's speed, the game's own code playing them through), 2 with the PlayStation game's
    // direction (scene_remake.h: the scenes its pack has), 3 each scene as sceneModes has it (kept while another is on)
    int exaggeratedScenes = 0;
    int sceneModes[12] = {};  // by scene_remake.h's list: 0, 1 or 2, as above
    // The GameCube port the player's controller (and keyboard) is plugged into, 1-4: Psycho Mantis
    // reads the mind of a player on port 1 (the game's own hint: move it to port 2). Not saved: every
    // start is on port 1.
    int controllerPort = 1;
    // The disc the game starts from (main.cpp): 1, or 2 when its image is found (else disc 1). Either
    // way the game asks for the other disc when it needs it and the port puts it in by itself.
    int startDisc = 1;
    // The keyboard and mouse: each action's own inputs (KbmId; names as SDL calls the keys, "Mouse
    // Left/Right/Middle/X1/X2"; "" the layout's), and aiming with the right mouse button (left click
    // fires, punches without it)
    std::array<std::string, kKbmActionCount> kbmBinds{};
    // The controller's buttons for the MGS2 layout's actions (PadId; SDL's button names, "" the layout's)
    std::array<std::string, kPadActionCount> padBinds{};
    bool aimMouse = false;
    // What Psycho Mantis finds on the memory card (hle_MantisReadCard): -1 the card as it is, 0-3
    // a save of Super Smash Bros. Melee / Super Mario Sunshine / The Wind Waker / Eternal Darkness,
    // 4 all four, 5 no memory card at all
    int mantisCard = -1;
    // The saves he counts (the game's own count, the rank's): -1 as played, 0 few (8 or fewer), 1 many
    int mantisSaves = -1;
    // Disc reads at 200 MB/s instead of the drive's 3 MB/s (Dolphin's "Speed up Disc Transfer
    // Rate"): a large stage load reads tens of MiB, seconds of it waiting on the drive.
    // Automated runs default to the drive's speed (their input scripts are timed for it).
    bool fastDisc = true;
    // cheats (hle_game.cpp cheatsTick: applied every retrace while in play)
    bool invincible = false;  // Snake's life kept full
    bool passTorture = false;  // his life kept full in cutscene and event stages too (Ocelot's torture)
    bool infiniteAmmo = false;  // every weapon Snake has kept at its most ammo
    bool infiniteO2 = false;  // the O2 gauge kept full (underwater, gas)
    bool infiniteGrip = false;  // hanging from a ledge: the grip time does not run down
    bool noReload = false;  // the magazine in hand stays full
    bool stealthSuit = false;  // the stealth suit given (the game's reward for finishing it)
    bool bandana = false;  // the bandana given (likewise)
    // Dolphin's codes for this game, built in (cheat_list.h): bit i = cheats::kItems[i] / kWeapons[i]
    unsigned long long cheatItems = 0;  // items given and kept at their count
    unsigned cheatWeapons = 0;  // weapons given, their ammo kept at the most
    int palKey = -1;  // the PAL key's form held: -1 the game's own, 0 none, 1 warm, 2 cold, 3 hot
    bool maxGrip = false;  // the grip level at its most (the pull-ups' 300)
    bool radarAlert =
        false;  // the radar's map during alerts too (hle_RadarUpdate; Dolphin's "keep radar in alert mode")
    // the end-of-game rank's figures: total time, saves, continues, kills, rations used
    bool rankLowTime = false, rankNoSaves = false, rankNoContinues = false, rank999Kills = false, rankNoRations = false;
    // RetroAchievements (achievements.cpp): softcore only. The account's name and its login token
    // (from logging in with the password in the menu, or Dolphin's RetroAchievements.ini); the
    // password itself is never stored.
    bool achievements = false;
    std::string raUser, raToken;
    bool raNotifications = true;  // pop-ups for unlocks, leaderboards, the game's progress
    int raToastPos =
        0;  // the unlock toast: 0 the corner across from the FPS counter, 1 top left, 2 top right, 3 bottom left, 4 bottom right
    int raSound = 1;  // its sound: 0 none, 1 PS3, 2 Xbox, 3 Steam, 4 Switch
    int raToastMask =
        31;  // the toasts shown, a bit each: 1 progress at the start, 2 unlocks, 4 leaderboards, 8 set complete, 16 connection
    bool raEncore = false;  // achievements already unlocked can trigger (and pop up) again
    // mods
    bool customTextures = true;  // texture packs in the textures folder (Dolphin's format; mods.cpp)
    bool prefetchTextures = true;  // the packs loaded into memory up front (on by default)
    // A folder anywhere (picked in the MODS page's folder browser) whose texture packs load too,
    // besides MGSTT's own textures folder: e.g. a pack unpacked in ~/Downloads. Empty: none.
    std::string texturesFolder;
    // file mods (folders in user/mods, file_mods.cpp) switched off in the menu, '|' between names;
    // every other folder there is on
    std::string modsOff;
    // The language: "" the disc's own (USA and Europe English, Japan Japanese, the Korean
    // patch Korean); en fr de it es and pt-br on Europe (the console language the game starts in;
    // pt-br is the Spanish slot with the lang-pt-br file mod over it), ja, ko. File mods named
    // lang-<code> are on only while their language is chosen; the port's menus follow it too.
    std::string language;
    // the voices: "en" the game's own (English: every disc, the Japanese one too), "en-psx" the PlayStation game's
    // English ones for everybody (mods folder ps1-voices, voice_pack.h), "" each character's as ps1Voices has it; else a
    // dub mod's code (mods folder voice-<code>, e.g. voice-es: the PlayStation game's Spanish dub)
    std::string voiceLanguage;
    // the characters with the PlayStation game's voice while voiceLanguage is "", '|' between their keys (naomi|ninja)
    std::string ps1Voices;
    bool ps1Effects = false;  // the PlayStation game's sound effects, everywhere (audio_source.h)
    // controls
    ButtonPrompts buttonPrompts = ButtonPrompts::Auto;  // the game's on-screen button prompts (gfx/button_icons.cpp)
    // Controller sticks (input.cpp shapeStick): a round deadzone in % of the stick's travel that
    // the output rescales from (both sticks), and the control stick's sensitivity in % (output =
    // input x sensitivity, clamped: above 100 full deflection comes sooner, below it never does)
    int stickDeadzone = 15;  // 0..50 (the control stick; the C-stick has its own)
    int cStickDeadzone = 15;  // 0..50
    int cStickSensitivity = 100;  // 25..200
    int stickSensitivity = 100;  // 25..200
    StickCurve stickCurve = StickCurve::GameCube;  // the game's own response
    // First-person view (Z / RB held): stick up looks down and down looks up. Not in the crawl view, where up crawls ahead (input.cpp poll).
    bool invertY = false;
    bool invertX = false;  // the same view: stick right looks left and left looks right
    // A full push of the control stick runs in every direction (hle_game.cpp hle_PADClampCircle).
    // The game clamps the stick to a circle, and its engine (MGS2's, made for a PS2 stick that
    // reaches its corners) runs only when one direction reads near full: at a diagonal the circle
    // gives 177 of 255 on each and Snake walks - a known bug of the original (speedrunners
    // use the D-pad). On: each main stick goes from the circle to a square after the clamp, in the
    // same direction. Off: as on a GameCube.
    bool diagonalRun = true;
    // Quick change on trigger taps (input.cpp poll): in play the triggers' click (the
    // GameCube L / R button) does not reach the game, only the pull. The game quick-changes the item /
    // weapon on a short pull without the click and opens the window when the pull is held; the click
    // opens the window at once, so a full or digital trigger could never quick-change. Off: as the
    // GameCube controller (a full pull clicks).
    bool triggerQuick = true;
    // Gyro aiming (gyro.cpp): turning and tilting the controller (the Steam Deck itself, a
    // DualSense, a Switch Pro Controller) turns the view in first person, on top of the stick. The
    // button is an SDL gamepad button name (misc3 is the Deck's left stick touch; "touch" a finger
    // on a touchpad); on a controller without it the gyro uses the first of misc3, touch and
    // leftstick it has. Sensitivities are percent (100: the view turns as far as the controller).
    GyroMode gyroMode = GyroMode::Off;
    std::string gyroButton = "misc3";
    int gyroSpeedX = 100, gyroSpeedY = 100;
    bool gyroInvertY = false;
    // The light bar of a DualShock 4 / DualSense (any controller with an RGB light, input.cpp applyLightbar): the
    // colour of the game's state - sneaking teal, caution yellow, evasion orange, alert a red pulse, a Codec call
    // green, Snake down a dim red; off: a plain blue
    bool lightbar = true;
    // on-screen touch controls (gfx/touch.cpp; phones and tablets): shown after a touch; size and
    // opacity in percent; the arranged layout ("" = the default): "<control>=<x>,<y>,<scale>[,hidden]"
    // for each control the player moved, ';' between - x / y as fractions of the screen's width / height
    bool touchControls = true;
    int touchSize = 100, touchOpacity = 100;  // 60..160, 20..100
    // A touch on no button: the left half of the screen the control stick, the right half the C-stick
    // (the corner view), each centered where the thumb lands; off: the stick near its place
    bool touchHalves = true;
    std::string touchLayout;
    // save states (savestate.cpp): the slot the hotkeys use, and the hotkeys (hotkeys.cpp), each a
    // combination held together: controller buttons by SDL name, keys by SDL key name, " + "
    // between them; empty = none
    int stateSlot = 1;
    std::string hotkeyPad[6] = {"back + rightshoulder", "back + leftshoulder", "back + dpright",
                                "back + dpleft",        "back + dpup",         "back + dpdown"};
    std::string hotkeyKeys[6] = {"F5", "F8", "F7", "F6", "F9", "F10"};
    bool subtitlesVisible = true;
    int subtitleScale = 100;
    int subtitleColour = 1;
    int subtitleBoxOpacity = 50;
    int fogStrength = 100;
    bool operator==(const Settings&) const = default;
};
// hotkey actions (the index into hotkeyPad / hotkeyKeys)
// (HkToggleTextures: texture packs hidden / shown at once, mods.cpp toggleTexturesShown)
// (HkLogMarker: a numbered marker line in the session log, for bug reports: "marker 3 is where it went wrong")
enum HotkeyAction : int {
    HkSaveState = 0,
    HkLoadState,
    HkNextSlot,
    HkPrevSlot,
    HkToggleTextures,
    HkLogMarker,
    HkCount
};
const char* hotkeyDefault(int action, bool pad);

Settings& get();
extern int g_applyPresetOnce;  // the launcher's apply_preset=N, one shot (menuDraw); -1: apply_preset=custom
void load();  // once at startup, before anything reads the settings
bool save();  // after a change in the menu (no-op for automated runs); false: the file could not be written
bool saveTo(const std::string& path);  // into another file (the installer: the installed copy's)
bool saveTo(const std::string& path, const Settings& s);
bool readFrom(const std::string& path, Settings& s);  // a settings file over s; the settings in use are not touched
const std::string& filePath();  // settings.ini's own ("": an automated run without one)
bool handheld();  // a Steam Deck, another handheld computer (handheld.h) or a phone
inline bool fullscreenNow() { return get().fullscreen || get().fullscreenSession; }
std::string summary();  // every setting on one line (the session log)

const char* resolutionName(Resolution r);
const char* aspectName(Aspect a);
const char* buttonPromptsName(ButtonPrompts p);  // as settings.ini writes it
const char* keyboardLayoutName(int layout);  // as settings.ini writes it (mc_b, mc_a, gamecube)
const char* lowerWeaponName(int which);  // as settings.ini writes it (off, l3, r3, both)
const char* gyroModeName(GyroMode m);
const char* speakersName(Speakers s);  // as settings.ini writes it
const char* stickCurveName(StickCurve c);  // as settings.ini writes it
inline constexpr int kGyroSpeedMin = 10, kGyroSpeedMax = 400;
float upscalerRatio(int mode);  // the window's size over the game's (1 off)
float resolutionScale(Resolution r);  // Aurora frame buffer scale; 0 = the window's own size
float aspectValue(Aspect a);  // width / height (4:3 = the game's own); -1 = the window's
// 30 or 60: the game's own cadence (its
// divisor: hle_game.cpp gameStateTick), the retrace stays at 60 either way (appliedFps below)
inline constexpr int kFpsChoices[] = {30, 60};
// The Twin Snakes advances its logic once per frame it draws, paced by the retrace: above 60 Hz
// it ran too fast and uneven (the dock at a 120 setting: 94-99 frames a second, half of them
// half drawn). Until a high frame rate mode is found for it, the retrace stays at 60 whatever the setting says (the setting is kept).
inline constexpr bool kGameHighFps = false;
inline int appliedFps(int fps) { return kGameHighFps ? fps : 60; }

}  // namespace rt::settings
