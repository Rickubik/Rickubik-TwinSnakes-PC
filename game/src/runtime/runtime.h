// Runtime internals shared by the host side (not used by generated code).
#pragma once
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "ctx.h"

namespace rt {

// --- logging --------------------------------------------------------------------------
void logf(const char* tag, const char* fmt, ...);
[[noreturn]] void fatal(const char* fmt, ...);
[[noreturn]] void quit(int code);  // terminate now (no DLL teardown)
const char* symName(u32 addr);  // nearest known name or nullptr
std::string describeAddr(u32 addr);
// The environment, through one gate (common/environment.h): a player's keys always; any other MGSTT_ key
// only with MGSTT_DEV=1 (test and diagnostic runs). Names outside MGSTT_ (APPDATA, ...) pass.
const char* envGet(const char* name);
bool envFlag(const char* name);  // envGet's value set and not "0"
// A test run's disposable memory card: MGSTT_TEST_CARD names it (with MGSTT_DEV=1)
bool isTestCard(const std::string& path);
std::string traceRing(int n);  // recent guest function entries (MGSTT_TRACE)
void printTraceRing(FILE* f, int n);
void debugInit();  // MGSTT_LOGFN, MGSTT_WATCH
void dumpThreads();  // guest OSThread list (debugging)
u32 peekGuest32(u32 a);  // a guest word without faulting (VM pages not mapped read as 0)
std::string guestBacktrace();  // threads.cpp: the running guest thread's call chain (fatal errors)
void printHostStack(FILE* f, int skip);  // main.cpp: the host call stack, symbolized (fatal errors)

// --- memory ---------------------------------------------------------------------------
constexpr u32 kMem1Size = 0x01800000;
constexpr u32 kVmBase = 0x7E000000, kVmSize = 0x02000000;
constexpr u32 kLockedCache = 0xE0000000, kLockedCacheSize = 0x4000;
// The port's own guest memory, past the end of MEM1 in the BAT window (no game code addresses
// it): enlarged copies of tables the game sizes for its 4:3 view (hle_game.cpp, port tables).
// Committed at start and saved in states.
constexpr u32 kPortArena = 0x8F000000, kPortArenaSize = 0x180000;  // (from +0x80000: the VR Missions, vr/vr_guest.h)
// The game's heap extension: 8 MiB of RAM right after MEM1 (physical 0x01800000-0x01FFFFFF,
// cached 0x81800000 and uncached 0xC1800000, mapped with MEM1 like a 32 MiB console), which the
// game is never told about (0x80000028 says 24 MiB) and only gets for an allocation its full
// heap would fail (hle_game.cpp, heap extension). Inside 32 MiB so every device register that
// holds a physical address reaches it (texture bases keep 20-21 bits of address >> 5).
constexpr u32 kMem1Ext = 0x00800000, kMem1Mapped = kMem1Size + kMem1Ext;
bool memInit();
// MEM1 or its extension (guest RAM at g_base + a)
inline bool isMem1(u32 a) {
    return (a >= 0x80000000u && a < 0x80000000u + kMem1Mapped) || (a >= 0xC0000000u && a < 0xC0000000u + kMem1Mapped);
}
// Physical address (as DMA engines see it) -> host pointer into MEM1, or nullptr.
u8* physPtr(u32 phys, u32 len);

// --- VM region (vm.cpp) ---------------------------------------------------------------
void vmFlushAll();
void vmSetSdr1(u32 v);
void vmAramReport();  // MGSTT_VM_SLOTS: the game's ARAM swap slots
// a VM address's host byte without running the game's pager (null: the page is not in memory);
// store: as a store (sets the page's R/C bits so the pager keeps the change)
u8* vmPeek(u32 a, bool store);

// --- guest functions ------------------------------------------------------------------
GuestFn lookupFn(u32 addr);
GuestFn lookupOrig(u32 addr);  // translated body of a hooked function
void tableInit();
void interpret(Ctx& c, u32 addr);  // interp.cpp: code with no recompiled function
void interpretFunction(Ctx& c, u32 addr);  // interp.cpp: a function, quietly (code_patch.cpp, codes)
void profilerStart();  // profiler.cpp: MGSTT_PROFILE=<seconds> (call on the guest's host thread)
// profiler.cpp, always on: stall reports (no frame for 250 ms: where the game thread is) and a
// perf line every 30 s. diagStart on the guest's host thread; diagFramePresented per frame.
void diagStart();
void diagFramePresented(u32 draws, u64 presentTb);  // presentTb: time in aurora_end_frame
void diagPause(bool paused);  // the game paused (gfx pauseLoop): no stall reports, the perf window starts over after
// gx_bridge.cpp: the game thread's time waiting for Aurora's render thread (syncs, a free frame slot)
extern u64 g_auroraWaitTb;
extern u64 g_idleTb;  // time the guest's host thread waited for the next event (idleWait)

// --- time and events ------------------------------------------------------------------
constexpr u64 kBusClock = 162000000, kCpuClock = 486000000, kTbClock = kBusClock / 4;
u64 tbNow();                       // guest time base (40.5 MHz)
void schedule(int id, u64 atTb);   // (re)arm event id at time base value
void unschedule(int id);
void eventsInit();
void runDueEvents();               // on the guest thread: fire every due event
void wakeGuest();                  // from any host thread: make the guest poll
enum Event : int {
    EV_VI = 0,
    EV_DEC,
    EV_DI,
    EV_AI,
    EV_ARAM,
    EV_DSP,
    EV_SI,
    EV_EXI0,
    EV_EXI1,
    EV_EXI2,
    EV_DICOVER,  // hw.cpp: the drive's lid opening and closing for a disc change
    EV_COUNT
};
void decWrite(u32 v);
u32 decRead();

// --- interrupts -----------------------------------------------------------------------
// PI interrupt sources (INTSR bits)
enum : u32 {
    PI_ERROR = 1 << 0,
    PI_RSW = 1 << 1,
    PI_DI = 1 << 2,
    PI_SI = 1 << 3,
    PI_EXI = 1 << 4,
    PI_AI = 1 << 5,
    PI_DSP = 1 << 6,
    PI_MEM = 1 << 7,
    PI_VI = 1 << 8,
    PI_PE_TOKEN = 1 << 9,
    PI_PE_FINISH = 1 << 10,
    PI_CP = 1 << 11,
    PI_DEBUG = 1 << 12,
    PI_HSP = 1 << 13,
};
void piSetIrq(u32 bits, bool on);
bool piPending();
bool decPending();
void decAck();

// --- threads (threads.cpp) ------------------------------------------------------------
void threadsInit(Ctx*& bootCtx);
Ctx& curCtx();
void deliverException(Ctx& c, u32 exc, u32 pc);
void deliverExceptionTo(Ctx& c, u32 exc, u32 pc, u32 handlerFn, u32 arg);  // threads.cpp: to that handler(context, arg)

// --- devices --------------------------------------------------------------------------
bool discOpen(const std::string& path);
bool discRead(u64 off, void* dst, u32 len);
// main.cpp: whether an image is the disc MGSTT needs (Twin Snakes, USA, GGSEA4 revision 0):
// "" if so, else why not in a sentence; *what: what it is ("Metal Gear Solid: The Twin Snakes (GGSEA4),
// RVZ image, 1.4 GiB") when it could be read; *number: 0 / 1 for disc 1 / disc 2 of that release (disc 2
// is a "problem" here: the game starts from disc 1), -1 for anything else
std::string discProblem(const std::string& path, std::string* what = nullptr, int* number = nullptr);
std::string discFileAt(u64 off);  // "path+0xoffset" of the disc file containing off (debugging)
// main.cpp: main.dol / a file of the disc in the drive, as stored (code_patch.cpp: the game's code)
bool discReadDolData(std::string& out, std::string& err);
bool discReadFileData(const std::string& path, std::string& out, std::string& err);
// main.cpp: the two discs. The game starts from disc 1 and asks for disc 2 later; the port finds
// disc 2 next to disc 1 and changes it without the player (hw.cpp diWantDisc).
int discNumber();  // the disc in the drive (0 = disc 1, 1 = disc 2)
std::string discPath(int number);  // that disc's image, "" if not known
bool discInsert(int number);  // that disc into the drive (false: no image for it)
std::string discSecondProblem(const std::string& path);  // "" if the image is disc 2, else why not
// the other disc of the set next to the image at path (number 0 = disc 1): the same name with the
// digit changed, else any image of that disc in the folder; "" if none
std::string discFindPartner(const std::string& path, int number);
bool discSetSecond(const std::string& path);  // disc 2 as the player chose it (launcher)
// disc 2 for this disc 1: the one chosen (setting disc2_path, any folder), else next to disc 1, else
// in the usual folders; "" if none. *note: why the one chosen before cannot be used.
std::string discFindSecondFor(const std::string& first, std::string* note = nullptr);
void diWantDisc(int number);  // hw.cpp: the game asked for this disc (hle_game.cpp, DVDChangeDiskAsync)
void diDiscChosen();  // hw.cpp: disc 2 chosen while the game waits for it: change it now
void hwInit();
void viFrameHook();  // called once per guest frame (XFB handoff)
u32 viFlipCount();  // hw.cpp: times the VI was pointed at another frame buffer (flips)
u32 viFrontBuffer();  // hw.cpp: the frame buffer the VI scans out now (top field), 0 if none yet
void viSetRate(int fps);  // hw.cpp: retrace rate (60 = 59.94 Hz NTSC, or 90/120/144)
double viRate();  // current retrace rate in Hz
u32 viRetraceCount();  // retraces so far
u32 viXfbLines();  // lines the VI scans out (304 for letterboxed cinematics, 450 in game)
void setAudioSpeed(double speed, bool mute);  // hw.cpp: AI (audio) clock speed-up, output muted
bool soundUnheard();  // hw.cpp: in such a run
void setDvdBoost(double boost);  // hw.cpp: disc reads that much faster
void gameStateTick();  // hle_game.cpp: every retrace: [state] lines when the area changes
std::string gameStateText();  // hle_game.cpp: what the game is doing, for the log (marker lines): "" while unknown
extern std::atomic<u32> g_optUiVi,
    g_optUiRow;  // hle_game.cpp: the Options screen's retrace (bit 31 set) and cursor row
bool optionsSubRowHidden();  // hle_game.cpp: the Options screen's SUBTITLES row left out (MGSTT_OPT_SUB_ROW=1: kept)
bool rawMouseLookAvailable();  // hle_game.cpp: the game's first-person view hooked (raw mouse look)
u32 gameSym(const char* name);  // hle_game.cpp: an address from config/<id>/symbols.txt, 0 if not identified
bool cinematicSkip();  // hle_game.cpp: a cinematic is being skipped
unsigned saveLoadingPhase();  // file confirmation, native mission log, stage transition
bool gameInPlay();  // hle_game.cpp: a stage the player plays (area*), not a menu or cutscene
int weaponInHand();  // hle_options.cpp: the weapon's slot (cheat_list.h), 0 none or out of play
int gameAlertPhase();  // hle_game.cpp: 0 sneaking, 1 alert, 2 evasion, 3 caution
int snakeLifeNow();  // hle_game.cpp: Snake's life in the record (1 out of play)
bool realtimeCodecVoicePaused();
bool realtimeCodecHidden();  // realtime_codec.cpp: the live call frozen by an alert or an evasion, off the screen
u32 realtimeCodecToggleCount();  // realtime_codec.cpp: the views switched so far (F8 / L3+R3)              // realtime_codec.cpp: the live call waits (an alert)
std::string currentStage();  // hle_game.cpp: the stage now ("area02a"; "" before the first)
bool nightArea();  // hle_game.cpp: the heliport in Snake's story (its night)
bool cardTitleLoadActive();
bool cardGameSaveActive();  // hle_memory_card.cpp: the card screen in play (Mei Ling's save), modes 1/2
bool titleEndHeld(u32 actor);  // the title's end held while the save's diary is open
void titleHeldTick(const Ctx& c, u32 obj);  // its scene animated while held (from its draw)
void titleEndNow(const Ctx& c, u32 actor);  // cpu.cpp: that end done (the scheduler's own)
bool cardGlassReturning();  // the glass LOAD left with B: the title's snakes kept until its menu is back
void cardGlassReturnEnd();  // the root menu is lit again: the title draws as its own
bool cardGlassProbe();
bool nextGenSaveMenu();
bool modernList(bool save);  // of LOAD GAME, or the one Snake saves by: the modern one
void modernListSet(std::string& list, bool save, bool on);
void nextGenSaveMenuSet(std::string& list, bool on);
bool saveMenuSnakes();
bool saveMenuSnakesOwn();
void saveMenuSnakesSet(std::string& list, bool on);
float cardDevRowX(unsigned row);
float cardDevRowY(unsigned row);
unsigned cardDevSelected();
unsigned cardTitleHuePhase();
unsigned cardDevRows();  // DEV row mask for the current title load page
float cardDevRowPart(unsigned row);  // how much of that row shows, 0..1 (its DEV mark goes with it)
int cardDevLoadView();  // install a transient title-only view, returns number of dev files
void cardDevKeepView();
void cardDevLeaveView();
bool cardListShown();  // hle_game.cpp: the memory card's save list is up
bool cardGlassShown();  // the list or the question over it: its glass is there
// (the ready-page hold) while the save list is set up as ten a page, its
// pictures are not presented (the screen keeps the one before) and A is not the game's; two more after it is ready
bool cardDuplicateAvailable();
bool cardDuplicatePrompt();
bool cardDeleteAvailable();  // ready title LOAD, personal card only
int cardDeletePrompt();  // 0 closed, 1 NO, 2 YES, 3 error
int cardDeleteRow();  // selected native row, zero-based
void cardDeleteRequest(int action);  // 1 open, 2 change choice, 3 accept, 4 cancel
bool cardPageHeld();  // hle_game.cpp: A held back from the game (the input side)
bool cardHoldPicture();  // hle_game.cpp: this complete picture stays unpresented (gx_bridge.cpp)
bool codecOpen();  // hle_game.cpp: the codec is on screen (in play)
bool codecShown();  // hle_game.cpp: codecOpen's flag, only read (no closing check)
bool gameInTitle();  // hle_game.cpp: the title stage (the title screen and its menus)
bool titleMenuUp();  // hle_game.cpp: the main menu actor exists (idle or animating)
bool titleScreenUp();  // hle_game.cpp: the title actor is up (any state)
unsigned titleExitFlags();  // hle_game.cpp: whether and how to show the sixth main-menu row
void titleExitPad(u16& buttons, s8& stickY);  // controller input for that row, before the game sees it
bool titleExitRowOn();  // hle_game.cpp: that row at all (off by default; MGSTT_TITLE_EXIT=1 back)
bool firstPersonAim();  // hle_game.cpp: in play, the view is Snake's own (not the crawl view)
// hle_game.cpp: turn the first-person view by this much at the game's next pad update (view units, 4096
// a turn; positive yaw turns left, positive pitch looks down): raw mouse look
void firstPersonTurn(float yaw, float pitch);
bool gamePaused();  // hle_game.cpp: the pause screen is up (HudWindowFlags 0x40000)
bool snakeAgainstWall();  // hle_game.cpp: in play, Snake is up against a wall (his actor's +0x220)
// camera_style.cpp: the camera mod's camera reshaped (styles, aiming over the shoulder, field of view, distance, height,
// the right stick's speed, smoothing, walls): every retrace; the pad's weapon button and shoulder switch every poll
void cameraStyleTick();
void guardsTick();  // guards.cpp: every retrace in play
std::vector<u32> guardBrains();  // guards.cpp: the guards' brains in the actor lists
void cameraStylePad(bool weaponHeld, bool shoulderClick);
// input.cpp, every poll: the FAMAS aimed over the shoulder (the aim button held), with the camera mod's camera on and
// not in its first person style, and the setting famas_shoulder_aim (cameraStyleFamasAimOk)
bool cameraStyleFamasAimOk();
void cameraStyleFamasAim(bool on);
bool cameraCycleStep();  // camera_style.cpp: the camera button's next camera (true: switch the mod's on / off)
bool cameraFpLockToggle();  // camera_style.cpp: the first person lock on / off (true: switch the mod's on / off)
bool cameraFpLocked();
void cameraFpUnlock(const char* why);
// hle_game.cpp: in play, the item window is open (-1, at the left), the weapon window (1, right), 0 neither;
// *opening: that window is still opening (the usual HUD drawn with it)
int hudWindowSide(bool* opening = nullptr);
void setGameAspect(double aspect);  // hle_game.cpp: the game's camera aspect (widescreen)
// hw.cpp: a display copy to dest lands at this line of the VI's (front or back) frame buffer
bool viLocateCopy(u32 dest, u32 strideBytes, u32& line, u32& lines);
// hw.cpp: memory card images (the save importer, dolphin_import.cpp)
std::string cardImagePath(int slot);  // the image file of slot A
bool cardCurrentImage(int slot, std::vector<u8>& out);  // the inserted card (false: none yet)
bool cardDuplicateConfirmed(const std::vector<u8>& expected, std::string& error);
bool cardDeleteConfirmed(const std::vector<u8>& expected, std::string& error);
void cardDetach(int slot);  // the file was replaced: keep the game's later writes in memory only
void cardFlushNow();  // card writes not yet in the image file go there now (before quitting)
// save_sync.h: what its last pass did, in the menu's English (empty: none yet)
std::string cardSyncStatus();
u32 cardCommandCount();  // memory card commands the game has sent so far (any slot)
// main.cpp: start a new instance with the same arguments, then quit. The new instance goes
// straight into the game, or to the launcher with toLauncher (MGSTT_LAUNCHER=1/0 in its environment).
void restartGame(bool toLauncher = false, bool toTitle = false);
// threads.cpp: what reaches the system through Java (Android's events, vibration) runs on the thread's own stack, not
// on a guest thread's, where Java refuses to run. Elsewhere: called as it is.
#if defined(__ANDROID__)
void onSystemStack(const std::function<void()>& call);
#else
template <class Call>
void onSystemStack(Call&& call) {
    call();
}
#endif
void resetGame(bool toLauncher = false, bool toTitle = false);
bool bootToTitle();  // hle_game.cpp: this run began from the pause menu's "back to the main menu" (MGSTT_BOOT_TO_TITLE=1)
void setRestartProgram(
    const std::string&
        path);  // main.cpp: restarts start this program instead (an update)  // main.cpp: the menu's reset (card writes flushed, then restartGame)
// main.cpp: the window was closed or the menu's quit chosen: a save state being written and the
// memory card's last writes reach their files, then the process ends
[[noreturn]] void quitToDesktop();

// hle_game.cpp: the game's own passcode unlocks (two flag words of its progress block, kept in
// its save), for the menu's cheats page
namespace unlocks {
enum Item : int {
    AllMissions,
    TechUpgrades,
    AceMode,
    ArtGallery,
    MusicHall,
    Documentary,
    Commentary,
    Credits,
    BlackWhite,
    Count
};
const char* name(int item);
const char* help(int item);
int state(int item);  // 1 on, 0 off, -1 not known yet (the game has not run a frame)
void set(int item, bool on);  // applied at the game's next frame
}  // namespace unlocks

namespace gfx {
bool menuOpen();  // gfx/menu.cpp: the settings menu has the controls (the game sees idle pads)
void menuOpenSettings(const char* page = nullptr);  // (a page's name as in kSectionNames, a literal)
bool menuCoversNativeOptions();  // the PC settings panel owns the native Options UI layer
bool menuRequestExit();  // the window closed: the exit dialog (false: quit at once)
void menuRequestTitleExit();  // the sixth row on the main menu, with the normal confirmation
// gfx/psx_gameover.cpp: the PSX Game Over over the game's (its actor's state and choice; freed)
void psxGameOverUpdate(u32 actor, u32 state, u32 choice);
void psxGameOverFreed(u32 actor);
void psxGameOverDraw();  // menu.cpp, each frame
// gfx/psx_title.cpp: the PSX title screen over the game's (its actor: +0x34, +0x280 the state, +0x48C ticks)
void psxTitleUpdate(u32 actor, u32 initialized, u32 state, u32 phaseTicks);
void psxTitleFreed(u32 actor);
bool psxTitleSeen();
void bootRemakeTick();  // intro4k.cpp: the PSX boot by itself (no boot movie on the disc)
bool bootRemakePlaying();
bool bootRemakeSkipRequest();  // intro4k.cpp: it is on screen (the title waits)
void intro4kPreBoot(void (*frame)());  // intro4k.cpp: the PSX boot before the game starts (no boot movie on the disc)
bool titleAwaitingStart();  // the game is accepting Start on the title screen
bool psxTitleHueOn();  // the PSX title mod on and its actor at the main menu (hle_game.cpp HUE2)  // the title screen's actor has run (intro4k.cpp)
void psxTitleDraw();  // menu.cpp, each frame
// gfx/intro4k.cpp: the boot intro's movie from its 4K remake (a 512x320 I8 texture: the movie's luma)
void intro4kNoteTexture(const u8* data, u32 bytes);  // gx_bridge.cpp
void bootLogoNoteTexture(const u8* data, u32 bytes);  // gx_bridge.cpp: a 512x448 CMPR texture (intro4k.cpp)
u32 discChangeVideoStart();  // hw.cpp: the game asks for the other disc - the animation's length in ms (0: none)
bool discChangeVideoActive();  // input.cpp: the pads are idle for the game meanwhile
void intro4kDraw();  // menu.cpp, each frame  // gfx/menu.cpp: open the full menu at the next frame (the Options screen's PC SETTINGS)
bool launcherShowing();  // gfx/menu.cpp: the launcher is up (the game has not started)
void toast(const std::string& text, double seconds = 2.5);  // gfx/menu.cpp: a short message on screen
std::string codecKeyName();  // gfx/prompt_text.cpp: the button that opens the Codec, by its name
void requestPause();  // gfx/gx_bridge.cpp: hold the whole game until a touch, a button or a key (the touch PAUSE)
// gfx/touch.cpp: on-screen touch controls (other platform): every SDL event, drawn inside a frame,
// merged into port 1's PADStatus (false: not in use)
void touchEvent(const void* sdlEvent);
void touchDraw();
bool touchApply(void* padStatus);
void* menuFontHandle();  // gfx/menu.cpp: the menus' body font (an ImFont*; null before it loads)
bool touchShown();  // gfx/touch.cpp: the on-screen controls are on screen (or being arranged)
bool touchEditing();  // gfx/touch.cpp: Arrange controls is on screen (it takes the touches and the back key)
void touchEditStart();  // gfx/touch.cpp: Arrange controls (the menu closes first)
void touchLayoutReset();  // gfx/touch.cpp: the default layout again
void touchScriptTick();  // gfx/touch.cpp: MGSTT_TOUCH_SCRIPT's fingers (test runs), before each poll
void menuTouchScroll(float dy);  // gfx/menu.cpp: a finger dragged the menu's page this far (points)
void setHudAnchoring(bool on);  // gfx/menu.cpp: widescreen HUD pieces at the screen edges
void setTapeClean(bool on);  // gfx/gx_menus.cpp: the briefing without the marks of its tape
bool frameHadWorld();  // gfx/menu.cpp: the frame last shown drew the 3D scene (not an all-2D screen: the codec)
u32 shadeRingSeenAt();  // gfx/gx_bridge.cpp: the retrace the crawl view's ring last drew (0: never)
void noteWidenedAspect(float aspect);  // gfx/menu.cpp: a projection aspect a camera was widened to
void readXfbToRam(u32 addr, u32 width, u32 height);
void codecKeepPicture();  // the picture on the screen kept for a call that opens over a black one
void codecForgetKept();
bool codecUseKept();
void codecSnapshotWritten(u32 addr, u32 width, u32 height, bool black);
void buttonIconsUpdate();  // gfx/button_icons.cpp: Xbox / PlayStation button prompts per the setting, controller and bindings
void buttonIconsNoteTexture(u32 fmt, u32 w, u32 h, const u8* data, u32 bytes);  // a bound texture (baked prompts)
int buttonPromptStyle();  // gfx/button_icons.cpp: the prompts' buttons: -1 GameCube (the setting), 0 Xbox, 1 PlayStation
// gfx/prompt_text.cpp: the game's "PRESS START + B / + A BUTTON TO EXIT" and "PUSH START + A
// BUTTON" as the MGS2 layout works ("PRESS START BUTTON TO EXIT", "PUSH [View] BUTTON"): a bound
// texture (palette textures: their palette), and the layout, controller or prompt style changed
void promptTextNoteTexture(u32 fmt, u32 w, u32 h, const u8* data, u32 bytes, u32 tlutFmt, const u8* tlut,
                           u32 tlutEntries);
void subtitlesNoteTexture(u32 fmt, u32 w, u32 h, const u8* data, u32 bytes);
void codecFaceNoteTexture(u32 fmt, u32 w, u32 h, const u8* data, u32 bytes);
void codecPanelNoteTexture(u32 fmt, u32 w, u32 h, const u8* data, u32 tlutFmt, const u8* tlut,
                           u32 entries);  // (the strip: 4x)  // gfx/subtitles_hd.cpp: the codec's faces 4x (packs on)
bool subtitlesSubmit(const u8* data, float x, float y, float w, float h, u8 fade);
void subtitlesDraw();
// gfx/menu_labels.cpp: the menus' labels (C8, 14 rows a line) in HD with accents one can read
void menuLabelsNoteTexture(u32 fmt, u32 w, u32 h, const u8* data, u32 bytes, u32 tlutFmt, const u8* tlut,
                           u32 tlutEntries);  // gfx/subtitles_hd.cpp: HD subtitle lines
void promptTextUpdate();
void setMenuTiling(bool on);  // gfx/gx_bridge.cpp: widescreen menu backgrounds tiled into the sides
void setXfbScaleX(float scale);  // gfx/gx_bridge.cpp: the VI's horizontal scaler (hw.cpp, VI HSR)
}  // namespace gfx

namespace input {
void init(bool pads);  // pads: Aurora PAD (after the window exists); false = MGSTT_INPUT script only
void poll();  // once per frame: Aurora pads/keyboard -> SI controller state
void rumble(int chan, u32 cmd);  // SI motor bits: 0 stop, 1 rumble, 2 hard stop
// the MGS2 button layout's View: the codec (the game's Start + A), sent for a moment (gfx/menu.cpp)
void codecPress();
// View is the codec's: in the GameCube layout, which has no button for it, and in the MGS2 one unless the player moved it
bool selectIsCodec();
// the pause screen opened or closed (the game's Start + B), sent for a moment (the touch controls' PAUSE)
void pausePress();
// the MGS2 button layout drives the game: chosen, and port 1 has a controller (as of the last poll)
bool mgs2LayoutInUse();
// a Master Collection keyboard layout is chosen and the keyboard or mouse was used last (prompts)
bool kbmPromptsInUse();
bool padAvailable();  // a connected or scripted pad is available for pad-specific page hints
int kbmLayout();  // the Master Collection keyboard layout: 0 B (keyboard and mouse), 1 A
// the keyboard's actions (settings.h KbmId) for the menu and the prompts: their inputs (scancodes > 0,
// mouse buttons < 0: -1 left, -2 right, -3 middle, -6 / -7 side), names and the player's own binding
const char* kbmActionLabel(int action);
std::vector<int> kbmInputs(int action);
std::string kbmInputLabel(int code);  // for the menu ("SPACE", "LEFT CLICK")
void kbmBind(int action, int code);  // (0: nothing)
void kbmResetBindings();
bool kbmCustomized();
// the controller's actions in the MGS2 layout (settings.h PadId): their buttons (SDL button
// numbers), the buttons bound to any action (a bit per SDL button; 0 in the GameCube layout), whether
// the codec is on View (gfx/menu.cpp's tap of Back), binding one (a button leaves the other actions)
// The analog triggers count as two more buttons: pressed from half the travel, let go below 30%.
inline constexpr int kPadLeftTrigger = 28, kPadRightTrigger = 29, kPadInputCount = 30;
const char* padInputName(int button);  // as stored ("leftshoulder", "lefttrigger")
const char* padActionLabel(int action);
std::vector<int> padButtons(int action);
u32 padActionButtons();
// What the player holds, as of the last poll (gfx/input_overlay.cpp): the controller's buttons and triggers
// (bits as above), the triggers' travel 0..1 and the sticks -1..1 (left x, y, right x, y; up is +) - or, with the
// keyboard and mouse in use, the labels of the keys down that play an action
struct HeldInputs {
    bool pad = false;
    u32 buttons = 0;
    float travel[2] = {};
    float stick[4] = {};
    std::vector<std::string> keys;
};
void heldInputs(HeldInputs& out);
void padBind(int action, int button);  // (-1: nothing)
void padResetBindings();
bool padCustomized();
// Start held on port 1 for the game while on (hle_game.cpp: Skip intro logos skips the intro)
void holdStartForGame(bool on);
int cardPageTake();  // a page asked for in the memory card list since the last call: -1, 1, 0
// the ten-a-page card list takes up / down from the game: a move asked for (-1 up, 1 down, 0)
void cardUdCapture(bool on);
int cardUdTake();
// the camera mod (a mod's main.dol): booted; its camera showing now; switch it (as the pause menu closes)
bool cameraModOn();
bool cameraModActive();
// hle_game.cpp: the crawl view holds the game's own camera (the duct lease); R3 and
// the pause menu's CAMERA row do not switch it then
bool ductCameraHeld();
bool isPlayStation(int sdlGamepadType);  // an SDL_GamepadType of a PS3 / PS4 / PS5 controller
bool port1PlayStation();  // port 1's controller is a PlayStation one (as of the last poll; button prompts)
// the settings' deadzone (round, rescaled) and sensitivity of the control stick or the C-stick; -1..1
void shapeStick(float& x, float& y, bool mainStick);
// The control stick (-1..1, as the controller reports it) as the game gets it: raw PADStatus
// values, which the game's own PADClamp then takes 15 off and limits to 72 (stick menu meter: the
// rate that gives, 0..1 of its maximum, in rateX / rateY).
void mainStickToGame(float x, float y, s8& rawX, s8& rawY, float* rateX = nullptr, float* rateY = nullptr);
// The C-stick likewise (PADClamp: 15 off, at most 59, 31 each on the diagonal); gameX / gameY: the
// fraction of its range the game reads (stick menu meter).
void cStickToGame(float x, float y, s8& rawX, s8& rawY, float* gameX = nullptr, float* gameY = nullptr);
// Port 1's triggers for the menu's trigger meter: how far each is pulled (0..1, from SDL), what
// the game gets (analog 0..255 after the travel curve; the click bit) and where the click sits on
// the travel (0: not on the trigger - the bumpers have it). 1: read; 0: no controller on port 1;
// -1: the input thread has the controllers (a device scan): keep the last reading.
struct TriggerView {
    float travel[2];
    u8 analog[2];
    bool click[2];
    float clickAt[2];
};
int port1Triggers(TriggerView& v);
// The game thread may call SDL's controller API while this is held. Not held: the input thread
// is updating the controllers, maybe a device scan of seconds - use the previous state instead.
class JoystickAccess {
public:
    JoystickAccess();
    ~JoystickAccess();
    JoystickAccess(const JoystickAccess&) = delete;
    JoystickAccess& operator=(const JoystickAccess&) = delete;
    explicit operator bool() const { return m_held; }

private:
    bool m_held = false;
};
}  // namespace input

}  // namespace rt
