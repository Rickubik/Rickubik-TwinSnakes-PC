// The game module: mouse look, camera leases, widescreen views and the first-person view.
#include "../../config/addresses.h"
#include "guest_peek.h"

#include <utility>
#include "hle_game_internal.h"
#include "camera.h"
#include "camera_native.h"
#include "crawl_camera.h"
#include "own_view.h"
#include "stair_flights.h"
#include "cover.h"
#include "dev_saves.h"
#include "vr/vr.h"

namespace rt {
int cinematicPace();  // (hle_game.cpp) 2 or 4 while the scene library plays a part at x2 or x4, else 1

// --- raw mouse look --------------------------------------------------------------------
// input.cpp kbmApply, setting mouse_raw: the mouse's turn, in the game's view units (4096 a turn;
// right lowers the yaw and up lowers the pitch, as the stick does), put straight into the
// first-person view - no stick, so no top speed and no easing in. The view's update (FirstPersonView,
// every frame) moves its pitch (FirstPersonPitch) and copies its yaw from Snake's facing (the view
// object + 0x62; writing FirstPersonYaw itself was undone at once) - or, when 7F29011C(0, 8), turns a
// yaw of its own; after each update the hook notes which, and the view object. The turn goes in at
// the start of the next frame (the game's pad update, PADClampCircle): the game works out its targets
// from the angles before the view's update, and a write just before that update moved the pitch at
// most 38 a frame; at the retrace, where the input is polled, a write could fall between the game
// reading an angle and writing it back. Measured in the hangar elevator: the pitch moves by exactly
// the turn and stops at the game's range; Snake's facing moves by 88% of each frame's turn (50 a
// frame gave 44, 100 gave 88: the game's own smoothing of his turn, not a cap), the view with it.
// The game's own range for the pitch (the stick held up / down in the hangar elevator:
// -800 up, +640 down; back to 0 when the view ends). The yaw runs free (-11,134 after 5 s of turning:
// the game takes it modulo a turn), so it wraps as a halfword, as the game's own turning does.
constexpr int kPitchUp = -800, kPitchDown = 640;
constexpr u32 kViewFacing = 0x62;
static float s_turnYaw = 0.f, s_turnPitch = 0.f;
static u32 s_viewObj = 0;  // the first-person view's object, from its last update
static bool s_viewYawIsFacing = true;  // its yaw copied Snake's facing in that update
void firstPersonTurn(float yaw, float pitch) {
    s_turnYaw += yaw;
    s_turnPitch += pitch;
}

static void applyFirstPersonTurn() {
    if (s_turnYaw == 0.f && s_turnPitch == 0.f) return;
    static const u32 yawAddr = gameSym("FirstPersonYaw"), pitchAddr = gameSym("FirstPersonPitch");
    const u32 obj = s_viewObj;
    if (!yawAddr || !pitchAddr || !isMem1(obj) || !isMem1(obj + 0x100) || !firstPersonAim()) {
        s_turnYaw = s_turnPitch = 0.f;
        return;
    }
    const int dy = int(s_turnYaw), dp = int(s_turnPitch);  // (whole units; the rest waits)
    s_turnYaw -= float(dy);
    s_turnPitch -= float(dp);
    const u32 yaw = s_viewYawIsFacing ? obj + kViewFacing : yawAddr;
    if (dy) wr16(yaw, u16(int(s16(rd16(yaw))) + dy));
    if (dp) wr16(pitchAddr, u16(s16(std::clamp(int(s16(rd16(pitchAddr))) + dp, kPitchUp, kPitchDown))));
}

// raw mouse look needs FirstPersonView hooked in the translated code (hooks.txt): without it the mouse steers
// the stick, as before (input.cpp, menu.cpp hide the row)
bool rawMouseLookAvailable() {
    static const bool on = [] {
        const u32 a = gameSym("FirstPersonView");
        return a && lookupOrig(a) && !(rt::envGet("MGSTT_RAW_LOOK") && atoi(rt::envGet("MGSTT_RAW_LOOK")) == 0);
    }();
    return on;
}

void hle_FirstPersonView(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("FirstPersonView"));
    if (!orig) fatal("hle_FirstPersonView: FirstPersonView is not hooked at its symbols.txt address");
    static const u32 yawAddr = gameSym("FirstPersonYaw");
    const u32 obj = c.r[3];
    orig(c);
    if (!yawAddr || !isMem1(obj) || !isMem1(obj + 0x100)) return;
    s_viewObj = obj;
    const bool facing = rd16(yawAddr) == rd16(obj + kViewFacing);
    if (facing != s_viewYawIsFacing) {
        s_viewYawIsFacing = facing;
        static int lines = 0;
        if (lines++ < 10)
            logf("input", "first-person view: its yaw %s (raw mouse look turns that)",
                 facing ? "follows Snake's facing" : "is its own");
    }
}

// --- Run on diagonals ------------------------------------------------------------
// The game clamps each controller's sticks to circles (the SDK's PADClampCircle: the main stick to
// 56 past a dead zone of 15) and its pad update (7F3CAA00) turns them into a PS2 pad's readings:
// 255 per 56, and a "pressure" for each direction. Snake runs only when one direction reads near
// full - the engine is MGS2's, made for a PS2 stick that reaches its corners - so a full push to a
// diagonal (39, 39: 177 each) walks: 1,600 units a second against 3,900 straight, measured with
// the keyboard and a scripted pad (a known bug of the original; speedrunners use the D-pad). With
// the setting each main stick goes from the circle to a square after the clamp: the same direction,
// its larger axis as far out as the push is (a full push: 56 on it, 255 for its direction).
void hle_PADClampCircle(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("PADClampCircle"));
    if (!orig) fatal("hle_PADClampCircle: PADClampCircle is not hooked at its symbols.txt address");
    applyFirstPersonTurn();  // (raw mouse look, above: at the start of the frame)
    const u32 status = c.r[3];
    orig(c);
    if (!settings::get().diagonalRun || !status) return;
    static const u32 region = gameSym("PadClampRegion");
    const int radius = region ? int(rd8(region + 8)) : 56;
    for (u32 i = 0; i < 4; i++) {
        const u32 p = status + i * 12;  // PADStatus: buttons, stick x / y, C-stick x / y, triggers, A / B, err
        if (rd8(p + 10) != 0) continue;  // no controller there (the clamp leaves those alone too)
        const int x = s8(rd8(p + 2)), y = s8(rd8(p + 3));
        const int big = std::max(std::abs(x), std::abs(y));
        if (x == 0 || y == 0) continue;
        const float k = std::sqrt(float(x * x + y * y)) / float(big);
        const int nx = std::clamp(int(std::lround(float(x) * k)), -radius, radius);
        const int ny = std::clamp(int(std::lround(float(y) * k)), -radius, radius);
        wr8(p + 2, u8(s8(nx)));
        wr8(p + 3, u8(s8(ny)));
        static bool told = false;
        if (!told) {
            told = true;
            logf("input", "run on diagonals: the stick's %d, %d reaches the game as %d, %d (a square, as a PS2 stick)",
                 x, y, nx, ny);
        }
    }
}

// --- Psycho Mantis reads the memory card ---------------------------------------------------------
// As his fight begins, his actor (0x710 bytes) has the game scan both memory card slots (7F31C3B4
// starts it: 7F31C158 probes and mounts, 7F31C0A8 counts this game's files, 7F31BFB4 the files of
// four other games - Super Smash Bros. Melee, Super Mario Sunshine, The Wind Waker and Eternal
// Darkness, game codes GAL / GMS / GZL / GED in any region, table 7F489CF0). The results land at the
// actor + 0x6F8: [0] a card is there, [1] saves of this game, [2] how many files, [3..6] the four
// games' file counts. MantisReadCard (7F04E08C; r3 his actor, r4 0 at its first call) is what he
// says about them: no card is a line of its own, and each game found is another; then the saves
// the game has counted (the record + 0x15E, the rank's figure): more than 8 is another line than 8
// or fewer. Settings mantis_card / mantis_saves (GAME > GAMEPLAY): the scan's results as chosen,
// written before his first read; the save count as chosen only while his reading runs (the rank
// keeps the real one).
static const char* const kMantisGames[] = {"Super Smash Bros. Melee", "Super Mario Sunshine", "The Wind Waker",
                                           "Eternal Darkness"};
void hle_MantisReadCard(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("MantisReadCard"));
    if (!orig) fatal("hle_MantisReadCard: MantisReadCard is not hooked at its symbols.txt address");
    const settings::Settings& s = settings::get();
    const u32 res = c.r[3] + 0x6F8;
    // (the actor starts this only once the scan has finished, 7F04D610: these writes are the last)
    static u32 s_logged = 0;  // the actor last logged: one set of lines per fight
    const bool log = c.r[4] == 0 && c.r[3] != s_logged;
    if (c.r[4] == 0 && isMem1(c.r[3]) && isMem1(res + 7)) {
        if (log)
            logf("game",
                 "Psycho Mantis reads the memory card: %s; saves of this game %u (%u files); Melee %u, Sunshine %u, "
                 "Wind Waker %u, Eternal Darkness %u files",
                 rd8(res) ? "a card" : "no card", rd8(res + 1), rd8(res + 2), rd8(res + 3), rd8(res + 4), rd8(res + 5),
                 rd8(res + 6));
        if (s.mantisCard == settings::kMantisCardCount - 2) {
            wr8(res, 0);
            if (log) logf("game", "  as set: no memory card");
        } else if (s.mantisCard >= 0) {
            wr8(res, 1);
            for (int g = 0; g < 4; g++) wr8(res + 3 + g, s.mantisCard == 4 || s.mantisCard == g ? 1 : 0);
            if (log)
                logf("game", "  as set: a save of %s", s.mantisCard == 4 ? "all four" : kMantisGames[s.mantisCard]);
        }
    }
    const u32 rec = s.mantisSaves >= 0 ? statusRecord() : 0;
    const u32 real = rec ? rd16(rec + kSaves) : 0;
    if (rec) {
        const u32 shown = s.mantisSaves ? 20 : 3;
        if (log) logf("game", "  saves he counts: %u as set (the game's own %u)", shown, real);
        wr16(rec + kSaves, shown);
    }
    if (log) s_logged = c.r[3];
    orig(c);
    if (rec) wr16(rec + kSaves, real);
}

// --- the game's own camera where it must have the picture --------------------------------------------------------------
// In a duct or a gap under something, on stairs, in a scene of the game's and while Snake is not the player's the game's own
// camera stands in for the mod's (camera_native.h says when; cameraWordTick), and the camera button waits (input.cpp). Its
// crawl view is one the mod's free camera does not know; on stairs the stick was read against that camera, and a push along
// the steps landed against the wall beside them. MGSTT_CAM_NATIVE=<bits>: which of the reasons count (15: all; for tests).
// MGSTT_CAM_NATIVE_LOG=1: twice a second, what is read of him.
static CameraNative s_native;
static std::atomic<u32> s_nativeWhy{0};
static bool s_cameraLoaded = false;
// Crawling in third person: the player's camera has the passages too while there is room for it (crawl_camera.h). The game
// asks each frame he lies whether he is where it goes to his eyes, and is told he is not
static CrawlCamera s_crawl;
static bool s_crawls = false;
static u32 s_zoneAt = 0;  // the retrace it last was so (+ 1)
void hle_CrawlZone(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("CrawlZone"));
    if (!orig) fatal("hle_CrawlZone: CrawlZone is not hooked at its symbols.txt address");
    orig(c);
    if (!c.r[3]) return;
    s_zoneAt = viRetraceCount() + 1;
    if (s_crawls) c.r[3] = 0;
}
void cameraStateLoaded() { s_cameraLoaded = true; }
unsigned cameraNativeWhy() { return s_nativeWhy.load(); }
static float rdf32(u32 addr) {
    const u32 v = rd32(addr);
    float f;
    memcpy(&f, &v, 4);
    return f;
}
int cameraLevelNow() {
    static const u32 manager = gameSym("CameraManager");
    const u32 cams = manager ? rd32(manager) : 0, cam = isMem1(cams) ? rd32(cams + 0x20 + 0x8CC) : 0;
    return isMem1(cam) || isVm(cam) ? s32(rd32(cam + 0x98)) : -1;
}
// guest_peek.h
bool guestPeek(u32 a, void* to, u32 bytes) {
    for (u8* out = static_cast<u8*>(to); bytes;) {
        const u32 n = std::min(bytes, 0x1000u - (a & 0xFFFu));
        const u8* from = isMem1(a) && isMem1(a + n - 1) ? g_base + a : isVm(a) ? vmPeek(a, false) : nullptr;
        if (!from) return false;
        memcpy(out, from, n);
        out += n, a += n, bytes -= n;
    }
    return true;
}
// by his hands from an edge, once he has hold of it: his state's function is one of those
static bool hangsFromEdge() {
    static const u32 slot = gameSym("PlayerSlot"), first = gameSym("SnakeHangs"), end = gameSym("SnakeHangsEnd");
    constexpr u32 kState = 0xA44;
    const u32 him = slot ? rd32(slot) : 0;
    if (!isMem1(him) || !isMem1(him + kState)) return false;
    const u32 state = rd32(him + kState);
    return state >= first && state < end;
}
// off a ledge, into the water or out of it: his state's function is one of the three
static bool passesOver() {
    static const u32 slot = gameSym("PlayerSlot"), drops = gameSym("SnakeDrops"), in = gameSym("SnakeIntoWater"),
                     out = gameSym("SnakeOutOfWater");
    constexpr u32 kState = 0xA44;
    const u32 him = slot ? rd32(slot) : 0;
    if (!isMem1(him) || !isMem1(him + kState)) return false;
    const u32 state = rd32(him + kState);
    return state && (state == drops || state == in || state == out);
}
static CameraNative::In nativeSigns() {
    static const u32 slot = gameSym("PlayerSlot"), status = gameSym("ViewMode");
    CameraNative::In i;
    const u32 ctl = slot && status && s_inPlay ? rd32(slot - 4) : 0;
    if (!isMem1(ctl) || !isMem1(ctl + 0xD0)) return i;
    i.play = true;
    i.status = rd32(status);
    i.level = cameraLevelNow();
    i.touches = rd32(ctl + 0xC4), i.floor = rd32(ctl + 0xB8), i.room = rdf32(ctl + 0x94) - rdf32(ctl + 0x90);
    i.x = rdf32(ctl), i.y = rdf32(ctl + 4), i.z = rdf32(ctl + 8), i.ground = rdf32(ctl + 0x90);
    static const u32 list = gameSym("MapList");
    if (CameraNative::onSteps(i)) {  // (looked up again only as he moves on)
        static Spot was;
        static u32 group = 0;
        static bool steps = false;
        const Spot at{i.x, i.ground, i.z};
        const u32 map = list ? rd32(list) : 0;
        if (map != group || std::hypot(at.x - was.x, at.y - was.y, at.z - was.z) > 100.f) {
            was = at, group = map;
            steps = list && fewSteps(guestPeek, list, ~0u, at, CameraNative::kReach);
        }
        i.steps = steps;
    }
    if (s_native.offStairs(i)) {
        static Spot was, left;
        static u32 rooms = 0;
        static bool landing = false;
        const Spot at{i.x, i.ground, i.z}, from{s_native.lastX(), s_native.lastGround(), s_native.lastZ()};
        const u32 in = rd32(ctl + 0xA4);
        const auto apart = [](Spot a, Spot b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); };
        if (in != rooms || apart(at, was) > 100.f || apart(from, left) > 1.f) {
            was = at, left = from, rooms = in;
            landing = list && otherFlightNear(guestPeek, list, rooms, at, from, CameraNative::kReach);
        }
        i.landing = landing;
    }
    return i;
}
static void nativeCameraTick(bool loaded) {
    static const u32 mask = rt::envGet("MGSTT_CAM_NATIVE") ? u32(atoi(rt::envGet("MGSTT_CAM_NATIVE"))) : 31u;
    if (loaded) s_native.forget();
    else if (codecOpen()) return;  // (a call over the whole screen: what was before it is after it)
    CameraNative::In signs = nativeSigns();
    const bool zone = s_zoneAt && viRetraceCount() + 1 - s_zoneAt < 4, low = signs.play && CameraNative::low(signs);
    if (loaded || !signs.play) s_crawl.forget();
    s_crawls = s_crawl.update({settings::get().crawlCamera && cameraPicked() != kCameraGame && !cameraFpLocked(), zone,
                               low, cameraRoomBehind()});
    signs.crawls = s_crawls;
    signs.hangs = signs.play && hangsFromEdge();
    signs.passes = signs.play && passesOver();
    signs.sight = signs.play && CameraNative::atSight(signs.status) && firstPersonAim();
    cameraCrawls(s_crawls && (zone || low), signs.ground, low ? signs.room : CameraNative::kLow);
    const u32 why = s_native.update(signs) & mask, was = s_nativeWhy.exchange(why);
    cameraHangs(s_native.hangs());
    static const bool every = envFlag("MGSTT_CAM_NATIVE_LOG");
    if (every && signs.play && viRetraceCount() % 30 == 0)
        logf(
            "camera",
            "signs: why %u at %.0f %.0f %.0f floor %.0f (%08X) room %.0f touches %u level %d status %08X landing %d steps %d passes %d",
            why, signs.x, signs.y, signs.z, signs.ground, signs.floor, signs.room, signs.touches, signs.level,
            signs.status, signs.landing, signs.steps, signs.passes);
    if (why == was) return;
    static const struct {
        u32 bit;
        const char* name;
    } kNames[] = {{CameraNative::kPassage, "duct"},
                  {CameraNative::kStairs, "stairs"},
                  {CameraNative::kScene, "scene"},
                  {CameraNative::kTaken, "taken"},
                  {CameraNative::kSight, "sight"}};
    for (const auto& n : kNames)
        if ((why ^ was) & n.bit)
            logf("camera", "%s camera: %s (the player's: %s), vi=%u", n.name,
                 why & n.bit ? "the game's own camera"
                 : why       ? "over, but not all"
                             : "over, the player's camera back",
                 cameraPickName(cameraPicked()), viRetraceCount());
}
// every retrace, before the controllers are read (hw.cpp): the stick is turned for the camera that has the picture from then on
void cameraRetrace() {
    if (!input::cameraModOn()) return;
    const bool loaded = std::exchange(s_cameraLoaded, false);
    static u32 loadedAt = 0;
    if (loaded) loadedAt = viRetraceCount();
    if (s_inPlay) {  // (a state loaded has its own camera with it, in whatever area)
        static std::string area;
        if (const std::string now = currentStage(); now != area && !now.empty()) {
            area = now;
            if (!loadedAt || viRetraceCount() - loadedAt > 60) cameraNewArea();
        }
    }
    nativeCameraTick(loaded);
    {  // The mod leaves the picture to a camera of the game's that looks at a place more than 6 m away from him: its measure of a
        // scene. The area's own may do that in a wide room (5 m in the blast furnace), and the one of a fight looks halfway to
        // the enemy (16 m to the tank): the player's camera would come and go for no reason he can see. What is a scene the game
        // says itself (above), so for the area's own camera the limit is 25 m, and for one below the scenes' levels 100.
        constexpr u32 kFarLimit = addr::kCameraModFar, kSixMetres = 0x4C095440u /* 6000 squared */,
                      kWide = 0x4E1502F9u /* 25000 squared */, kFight = 0x501502F9u /* 100000 squared */;
        const int level = cameraLevelNow();
        const u32 now = rd32(kFarLimit), want = level >= 6 ? kWide : level >= 2 ? kFight : kSixMetres;
        if ((now == kSixMetres || now == kWide || now == kFight) && now != want) wr32(kFarLimit, want);
        // And in the holding cells (area05a) it gives the picture to the game's when a wall leaves it less than a quarter of its
        // distance: to and fro with every few steps there. The walls are seen to here (camera_style.cpp keepInRoom).
        constexpr u32 kCellShare = addr::kCameraModCells, kQuarter = 0x3E800000u;
        if (rd32(kCellShare) == kQuarter) wr32(kCellShare, 0);
        // And under a ceiling too low to stand up under, unless the player's camera stays there
        constexpr u32 kLowRoom = addr::kCameraModLow, kStandsUp = 0x44898000u /* 1100 */, kNever = 0x41200000u /* 10 */;
        const u32 lowNow = rd32(kLowRoom), lowWant = s_crawls ? kNever : kStandsUp;
        if ((lowNow == kStandsUp || lowNow == kNever) && lowNow != lowWant) wr32(kLowRoom, lowWant);
        // And while an action of the game's own goes on. Hanging from an edge is one, and so are a step off a ledge and the way
        // into the water and out of it, with the player's camera all the same: the test is made to find none (an instruction of the mod's program, which runs in the interpreter, code_patch.h)
        constexpr u32 kTakenTest = addr::kCameraModTaken, kAsks = 0x754B4000u /* andis. r11, r10, 0x4000 */,
                      kFindsNone = 0x754B0000u;
        const u32 testNow = rd32(kTakenTest), testWant = s_native.hangs() || s_native.passes() ? kFindsNone : kAsks;
        if ((testNow == kAsks || testNow == kFindsNone) && testNow != testWant) wr32(kTakenTest, testWant);
    }
    cameraWordTick(s_nativeWhy.load() != 0, loaded);
    cameraStyleTick();
}

bool input::ductCameraHeld() { return s_nativeWhy.load() != 0; }  // (declared with the camera mod's, runtime.h)

// the game's cadence divisor (0 = 60 a second, 2 = 30) and its game time in every region: PAL
// 0x805995E4/D8 (module bss + 0x4F464/58); USA, Japan and Korea 0x8059BA68/5C (their WAIT_LEASE reads it at
// 7F3B77C0/7F3B7968)
const u32 kDivisor = gameSym("CadenceDivisor"), kCadenceTime = gameSym("CadenceTime");

// (gfx/gx_commands.cpp) At x2 and x4 one picture in how many is drawn, so the screen has the 60 a second of x1: with
// the disc's cutscene divisor (2: a picture every other retrace) half of them are not made in the first place.
int cinematicDrawOneIn() {
    const int k = cinematicPace();
    return k > 1 && peekGuest32(kDivisor) == 2 ? k / 2 : k;
}
// the demo stream player's object (PAL 7F251EFC, the others 7F197B28) and its catch-up lead (PAL: clock >= pts + 6,
// its packets are 6 ticks apart; the others 7F1979E4: clock >= pts + 5)
const u32 kStreamPlayer = gameSym("DemoStreamPlayer");
#if defined(MGSTT_REGION_PAL)
constexpr u32 kStreamLead = 6;
#else
constexpr u32 kStreamLead = 5;
#endif
// set while gameStateTick has lifted the cutscene divisor (MGSTT_CUT60_LIFT)
bool s_cut60Lifted = false;
// set by gameStateTick while a European cutscene runs on every retrace by the game's own divisor (below)
bool s_cut60EveryRetrace = false;
u64 s_cut60Holds = 0, s_cut60Passes = 0;
// The demo stream player at 60 a second (hooks.txt places the call at its decode loop's entry: USA 7F197958,
// Japan/Korea 7F197AB0, Europe 7F251D2C): true = decode no packet this call, the shown one's time (owner +0x25E8 -> -8)
// is still ahead of the clock (+0x25D8) less the game's own catch-up lead. Only while lifted: at 30 a second the game
// decodes as it always did (and in Europe a 60-frame route has its own hold, cut60HoldFrame).
bool cut60HoldLift(u32 owner) {
    if (!(s_cut60Lifted || s_cut60EveryRetrace) || !isMem1(owner) || !isMem1(owner + 0x2610)) return false;
    const u32 head = rd32(owner + 0x25E8u);
    if (!isMem1(head - 8)) return false;
    const s32 pts = s32(rd32(head - 8)), clock = s32(rd32(owner + 0x25D8u));
    const bool hold = clock < pts + s32(kStreamLead);
    (hold ? s_cut60Holds : s_cut60Passes)++;
    return hold;
}
void cut60PreIntroOriginal(bool preIntro);  // (file_mods.cpp)
// Maintain the demo's timer cadence at 60 FPS. Each
// call of the stream player zeroes its catch-up count (Europe 805A3230, USA/Japan/Korea 80573508) and adds 1 for each
// packet decoded to catch up; the demo's timer actors (Europe 7F2539C8, USA 7F1995xx) take count + 1 off what is
// left each tick - the packets decoded. At 30 a call always decodes. Lifted, a call the hold above lets go without a
// packet still took 1 off: 60 a second against 50 packets, the timers 1.2x fast. The pre-intro's demo (277 s at 30)
// ended at 237 s: its divisor actor died there (7F33F194), the sonar's views and the swim's light with
// it - found by dumping MEM1 at the same stream clocks at 30 and at 60 (MGSTT_CLOCK_MEMDUMP): the timer
// at +0x30 fell 1668 per 10000 clock at 30 and 2000 at 60, 2000/1668 = 360/300. hooks.txt
// calls this where a hold ends the loop: the count loses the packet that was not decoded. MGSTT_CUT60_TIMERFIX=0: as before.
u64 s_cut60Stops = 0;
void cut60HoldStop(u32 catchUp) {
    static const bool fix = !rt::envGet("MGSTT_CUT60_TIMERFIX") || atoi(rt::envGet("MGSTT_CUT60_TIMERFIX")) != 0;
    if (!fix || !isMem1(catchUp)) return;
    wr32(catchUp, rd32(catchUp) - 1u);
    s_cut60Stops++;
}
// The stealth camouflage coming on or going off (USA 7F1B4724, Japan/Korea 7F1B487C, Europe 7F26EAF0): while the body
// fades the game slides what is seen through it, 10 units down (or up) per call, and leaves it where it stands when the
// fade ends. The fade follows the packets decoded, the slide only the calls: at 60 a second it took twice the steps and
// stopped at -330 units in place of about -165, so Otacon standing close showed the last line of the picture from the
// neck down. Lifted, a call moves it by half.
void cut60CamoSlide(u32 actor) {
    constexpr u32 kPos = 128, kUp = 132;
    constexpr s32 kHalfStep = 5;
    bool twice = s_cut60Lifted;
#if defined(MGSTT_REGION_PAL)
    twice = twice || cut60RouteActive();
#endif
    if (!twice) return;
    const s32 pos = s32(rd32(actor + kPos));
    wr32(actor + kPos, u32(rd32(actor + kUp) ? pos - kHalfStep : pos + kHalfStep));
}
// Maintain the game tick counters at the original logical rate when rendering at 60 FPS.
// Two runs of the pre-intro, at 30 and lifted to 60, their MEM1 dumped at the same stream clocks (MGSTT_CLOCK_MEMDUMP):
// the game time (+delta) moved 2000 per 10000 clock in both, but a few words moved
// exactly 1000 at 30 and 2000 at 60 - counters of ticks, which the script's effects time themselves by (the sonar's
// overlays, the light shafts, the swim's warp: half as long and out of step at 60, the end dark). While lifted, each
// of them keeps half of what the game adds (the rest carried): the game reads them moving as at 30, the pictures at 60.
// MGSTT_TICKHALF=<hex addr>[,...]: the list (0: none).
void cut60TickHalf(bool on) {
    // (the test: halving the six tick counters of Europe - 8020D0EC,8020D0F0,8056669C,805666F4,8056EC50,81083918 -
    // changed nothing: they are not what the effects run on; off unless named here)
    static const char* kDefault = "";
    struct Word {
        u32 addr, seen;
        u32 carry;
        bool valid;
    };
    static std::vector<Word> words = [] {
        std::vector<Word> v;
        const char* s = rt::envGet("MGSTT_TICKHALF") ? rt::envGet("MGSTT_TICKHALF") : kDefault;
        while (s && *s) {
            char* e;
            const u32 a = u32(strtoul(s, &e, 16));
            if (e == s) break;
            if (a) v.push_back({a, 0, 0, false});
            s = *e ? e + 1 : e;
        }
        if (!v.empty()) logf("cadence", "tick counters halved while lifted: %u words", u32(v.size()));
        return v;
    }();
    static bool was = false;
    if (on != was) {
        was = on;
        for (Word& w : words) w.valid = false;
        logf("cadence", "tick counters halved %s", on ? "on" : "off");
    }
    if (!on) return;
    for (Word& w : words) {
        if (!isMem1(w.addr)) continue;
        const u32 cur = rd32(w.addr);
        const u32 r = cur - w.seen;
        if (!w.valid || r > 64) {  // (the first look, or the game set it: follow)
            w.seen = cur, w.carry = 0, w.valid = true;
            continue;
        }
        const u32 total = r + w.carry, keep = total / 2;
        w.carry = total - 2 * keep;
        w.seen += keep;
        if (w.seen != cur) wr32(w.addr, w.seen);
    }
}
namespace {
// cutscenes at 60 a second in every region and language, on by default (MGSTT_CUT60_LIFT=0: off). While the demo stream player plays on its clock - its object (kStreamPlayer) bound to a stream
// node (+0x25EC) with its 300 Hz clock (+0x25D8) moving - the divisor the game sets in cutscenes (2: 30 a second)
// is lifted to 0 (60), and the player's decode loop waits for its clock (cut60HoldLift above): at
// 30 a second it never had to (it only catches up), so lifted without the wait it ran its packets 1.2x ahead of the
// voice (the picture 6 s ahead after 30 s). With it pts stays within a packet of the clock (JP
// demo01a: 59.9 pictures a second, the scene ending at the same second as at 30).
// The streams are 6 ticks apart (50 poses a second), so one picture in six repeats its pose. Europe's 60-frame
// routes (the streams re-timed to 5 ticks, 60 poses, with their own pacing and hold) go first: no lift while
// one plays (cut60RouteActive). =2: lifted for the whole cutscene, without the stream test (the first test: the
// intro's titles ran twice as fast). =3: only the MGSTT_CUT60_LOG lines.
// A Codec call between two parts of a cutscene (issue 16: the one after Snake takes his mask off): the scene's divisor, 2,
// stayed for it, and the Codec's screens count pictures - its bars, its faces and its words went at half their speed. A
// call in play has 0; it has 0 here too while the radio holds the game, and the scene gets its 2 back for its next part.
// At a frame rate of 30 it is left as it is. MGSTT_CUT60_CALL=0: as before.
void callInSceneLift() {
    static const bool off = rt::envGet("MGSTT_CUT60_CALL") && atoi(rt::envGet("MGSTT_CUT60_CALL")) == 0;
    static const u32 pauses = gameSym("PauseMask");
    constexpr u32 kRadio = 1;
    static bool lifted = false;
    const bool call = !off && s_inScene && pauses && (peekGuest32(pauses) & kRadio) && settings::get().fps != 30 &&
                      cinematicPace() == 1 && !s_cut60Lifted;
    const u32 div = peekGuest32(kDivisor);
    if (call && div == 2) {
        wr32(kDivisor, 0);
        if (!lifted) logf("cadence", "a call in the cutscene: divisor 2 -> 0, as in play");
        lifted = true;
    } else if (!call && lifted) {
        if (div == 0 && s_inScene) wr32(kDivisor, 2);
        logf("cadence", "the call in the cutscene is over: divisor back to 2");
        lifted = false;
    }
}
void cut60Lift() {
    if (static const int cut60Lift = rt::envGet("MGSTT_CUT60_LIFT") ? atoi(rt::envGet("MGSTT_CUT60_LIFT")) : 1;
        cut60Lift) {
        static bool lifted = false;
        static u32 lastClock = 0, still = 0;
        const u32 owner = peekGuest32(kStreamPlayer);
        // MGSTT_CLOCK_MEMDUMP=<clock>[,<clock>...]: MEM1 (24 MB) -> build/memclk_<clock>.bin the
        // first tick the stream player's 300 Hz clock reaches each one - the same moments of a cutscene at 30 and at 60,
        // to find what counts pictures instead of time (a counter of ticks moves twice as far at 60 between two clocks)
        if (static const char* md = rt::envGet("MGSTT_CLOCK_MEMDUMP");
            md && *md && isMem1(owner) && isMem1(owner + 0x2610)) {
            static std::vector<u32> marks = [] {
                std::vector<u32> v;
                for (const char* s = rt::envGet("MGSTT_CLOCK_MEMDUMP"); *s;) {
                    char* e;
                    v.push_back(u32(strtoul(s, &e, 10)));
                    s = *e ? e + 1 : e;
                }
                return v;
            }();
            const u32 clk = peekGuest32(owner + 0x25D8u);
            for (u32& m : marks) {
                if (m && s32(clk) >= s32(m) && s32(clk) < s32(m) + 300) {
                    if (const u8* mem = physPtr(0, 0x01800000u)) {
                        char name[64];
                        snprintf(name, sizeof name, "build/memclk_%u.bin", m);
                        if (FILE* f = fopen(name, "wb")) {
                            fwrite(mem, 1, 0x01800000u, f);
                            fclose(f);
                            logf("dump", "%s at clock %u (divisor %u, game time %u, retrace %u)", name, clk,
                                 peekGuest32(kDivisor), peekGuest32(kCadenceTime), viRetraceCount());
                        }
                    }
                    m = 0;
                }
            }
        }
        bool playing = false;
        if (isMem1(owner) && isMem1(owner + 0x2610)) {
            const u32 node = peekGuest32(owner + 0x25ECu), clock = peekGuest32(owner + 0x25D8u);
            still = clock != lastClock ? 0 : still + 1;
            lastClock = clock;
            playing = node && s32(clock) > 0 && still < 4;
        }
        // MGSTT_CUT60_LOG=1: the player's clock and the shown packet's time (owner +0x25E8 -> -8) twice a second
        if (static const bool cutLog = envFlag("MGSTT_CUT60_LOG");
            cutLog && isMem1(owner) && viRetraceCount() % 30 == 0) {
            const u32 head = peekGuest32(owner + 0x25E8u);
            logf("cut60", "clock %u pts %d divisor %u node %08X state %u", peekGuest32(owner + 0x25D8u),
                 isMem1(head) ? s32(peekGuest32(head - 8)) : -1, peekGuest32(kDivisor), peekGuest32(owner + 0x25ECu),
                 peekGuest32(owner + 0x25F8u));
        }
#if defined(MGSTT_REGION_PAL)
        const bool overlayLease = cut60RouteActive();  // (a 60-frame route plays: it leads)
#else
        constexpr bool overlayLease = false;
#endif
        // Frame rate 30 (settings fps): the cutscenes as on the disc, never lifted
        // the
        // pre-intro (demo50a) is not lifted either: at 60 its last shots - the swim up to the lit surface, its
        // distortion, the rock - stay dark (lifted; at 30, not: right).
        // MGSTT_PREINTRO_LIFT=1: lifted as before.
        // the cause found - the demo's timers (cut60HoldStop): the pre-intro lifted like every cutscene.
        // MGSTT_PREINTRO_LIFT=0: at 30.
        static const bool preIntroLift =
            !rt::envGet("MGSTT_PREINTRO_LIFT") || atoi(rt::envGet("MGSTT_PREINTRO_LIFT")) != 0;
        // lifted again up to the sonar: a shot a
        // second, are the same picture for picture at 30 and at 60 until the cut to the green sonar view (stream clock
        // ~56550, 300 a second: 188 s in); from there at 60 its 2D overlays (the scope frame, the scan lines) and the
        // later shots' effects run on frame counts and break (half as long, out of step: the dark swim). So 60 a
        // second until the clock passes MGSTT_PREINTRO60_UNTIL, 30 from there to the end. But lifted for any part of it the
        // later shots still break (back to 30 at 56300; at 45000, 187 s - the swim end dark
        // all the same): something of the script counts the lifted pictures. So by default not lifted at all (0: the
        // whole pre-intro at 30, right); MGSTT_PREINTRO_LIFT=1: all of it at 60 (broken).
        static const u32 preIntroUntil =
            rt::envGet("MGSTT_PREINTRO60_UNTIL") ? u32(atoi(rt::envGet("MGSTT_PREINTRO60_UNTIL"))) : 0u;
        const bool preIntro = !preIntroLift && currentStage() == "demo50a" &&
                              !(isMem1(owner) && peekGuest32(owner + 0x25D8u) < preIntroUntil);
        // At the scene library's x2 and x4 the disc's 30 a second already are 60 and 120 on the screen: not lifted (half the
        // work, so the speed holds; and 4 retraces without the sound's clock are nothing at 240 a second - `playing` came and
        // went 600 times in a part).
        const bool want = s_inScene && !overlayLease && !preIntro && settings::get().fps != 30 &&
                          cinematicPace() == 1 && (cut60Lift == 2 || (cut60Lift == 1 && playing));  // (=3: the log)
        const u32 div = peekGuest32(kDivisor);
        if (want && div == 2) {
            if (!lifted)
                logf("cadence", "cutscene divisor 2 lifted to 0 (MGSTT_CUT60_LIFT=%d; stream player %08X)", cut60Lift,
                     owner);
            wr32(kDivisor, 0);
            lifted = s_cut60Lifted = true;
        } else if (!want && lifted) {
            if (div == 0) wr32(kDivisor, 2);
            logf("cadence",
                 "cutscene divisor back to 2 (%s; %llu calls held, %llu decoded; %llu timer steps given back)",
                 overlayLease          ? "the CG60 overlay's lease"
                 : cinematicPace() > 1 ? "x2 or x4"
                                       : "the stream player stopped",
                 (unsigned long long)s_cut60Holds, (unsigned long long)s_cut60Passes, (unsigned long long)s_cut60Stops);
            lifted = s_cut60Lifted = false;
        }
#if defined(MGSTT_REGION_PAL)
        // The scenes the game itself runs on every retrace (divisor 0 or 1: Otacon's, until the script sets 2) decode a
        // packet a call, 50 a second on the disc's 50 Hz. At 60 Hz that is 60: the picture ran 1.2 times as fast as the
        // voices, 8 s ahead after 40, then stood still until they caught up. They wait for the clock like the lifted ones.
        const bool everyRetrace = s_inScene && playing && !overlayLease && !lifted && div <= 1 && viRate() > 55.0;
        if (everyRetrace != s_cut60EveryRetrace) {
            s_cut60EveryRetrace = everyRetrace;
            logf("cadence", "cutscene on every retrace (divisor %u): its packets %s", div,
                 everyRetrace ? "wait for the sound's clock" : "let go");
        }
#endif
        cut60TickHalf(lifted && currentStage() == "demo50a");
    }
}

// Widescreen HUD at the screen edges (the setting): in play and in cutscenes. Aurora moves 2D
// pieces that sit clearly at one side of the 4:3 frame (the life bar, the radar; the intro's
// scanner: its scale and readouts, its frame bars stretched to join them) out to that edge of
// the wide one; title screens and menus keep their 4:3 layout, and so do all-2D screens such
// as the codec (menu.cpp hudFrameEnd).
void hudAtTheEdges() {
    {
        const std::string a = stageName("StageSlotA"), b = stageName("StageSlotB");
        const std::string& cur = a.empty() ? b : a;
        {
            std::lock_guard lk(s_stageMutex);
            s_stageNow = cur;
        }
        const char* kind = stageKind(cur);
        s_inPlay = !strcmp(kind, "in play");
        s_inScene = !strcmp(kind, "cutscene");
        s_sceneCalls = s_inScene && (cur == "demo02a" || cur == "demo05a");
        if (s_inPlay) gfx::codecForgetKept();
        s_inTitle = !strcmp(kind, "title and menus");
        // The stealth camouflage is taken off when a cutscene comes: the scenes were never staged with
        // Snake see-through, and he goes back to play without it. The record keeps the item in hand at
        // +0x12A as the item's number + 1 (0: none; Snake's actor tests 9, the camouflage's slot 8).
        // MGSTT_SCENE_STEALTH_OFF=0: left on.
        {
            static const bool keep =
                rt::envGet("MGSTT_SCENE_STEALTH_OFF") && atoi(rt::envGet("MGSTT_SCENE_STEALTH_OFF")) == 0;
            constexpr u32 kItemInHand = 0x12A;
            constexpr u16 kStealthInHand = 9;
            if (!keep && (s_inScene || !strncmp(cur.c_str(), "demo", 4))) {
                const u32 rec = statusRecord();
                if (rec && rd16(rec + kItemInHand) == kStealthInHand) {
                    wr16(rec + kItemInHand, 0);
                    logf("state", "stealth camouflage taken off for the cutscene (%s)", cur.c_str());
                }
            }
        }
        // (tests) MGSTT_TEST_ALERT=<s>: from <s> seconds into play the alert level is held at 2048 - the
        // guards' alert, with every soldier the area sends, for frame-time measurements (AlertManager: an
        // edition that names it).
        if (static const char* alertAt = rt::envGet("MGSTT_TEST_ALERT"); alertAt && *alertAt) {
            static const u32 mgr = gameSym("AlertManager");
            static int playTicks = 0;
            playTicks = s_inPlay ? playTicks + 1 : 0;
            if (mgr && playTicks >= 4 * atoi(alertAt) && s32(rd32(mgr + 0x20)) < 1024) {
                wr32(mgr + 0x20, 2048);
                logf("state", "test alert raised (%s)", cur.c_str());
            }
        }
        gfx::setHudAnchoring(settings::get().hudEdges && (s_inPlay || vr::inPlay() || !strcmp(kind, "cutscene")));
        // (the briefing's PLAY bars with holes) on the briefing stage the test pattern's
        // columns stretch with the wide screen, as the frame does. MGSTT_BRIEF_COLUMNS=0: as before
        {
            static const bool columnsOff =
                rt::envGet("MGSTT_BRIEF_COLUMNS") && atoi(rt::envGet("MGSTT_BRIEF_COLUMNS")) == 0;
            static bool last = false;
            const bool on = !columnsOff && cur == "area99a";
            if (on != last) ::AuroraSetStretchColumns(last = on);
            gfx::setTapeClean(settings::get().briefingClean && cur == "area99a");
        }
        gameOptionsTick();  // (the player's game options over a save's)
        // (tests) MGSTT_CADENCE_LOG=1: the game's cadence divisor (PAL: module bss + 0x4F464; 0 =
        // 60 a second, 2 = 30) and its game time (bss + 0x4F458) four times a second
        // (tests) MGSTT_CUT60_TEST=1: the divisor lifted to 0 in cutscenes (does the cutscene follow its clock or the frames?)
        static const bool cut60 = envFlag("MGSTT_CUT60_TEST");
        if (cut60) {
            static bool warned = false;
            if (!warned) {
                warned = true;
                logf("cadence", "global divisor refused; native owner/packet lease required");
            }
        }
        static const bool cadLog = envFlag("MGSTT_CADENCE_LOG");
        if (cadLog) {
            static u32 lastG = 0, lastVi = 0;
            const u32 g = peekGuest32(kCadenceTime), vi = viRetraceCount();
            if (vi - lastVi >= 15) {
                logf("cadence", "%s: divisor %u, game time +%u in %u retraces", cur.c_str(), peekGuest32(kDivisor),
                     g - lastG, vi - lastVi);
                lastG = g, lastVi = vi;
            }
        }
        stagearea::setCurrent(cur);  // the debug overlay's stage line
        presence::update(s_inPlay || vr::inPlay() ? presence::Scene::Playing
                         : s_inScene              ? presence::Scene::Cutscene
                         : s_inTitle              ? presence::Scene::Title
                                                  : presence::Scene::Starting,
                         cur, s_inPlay && codecOpen());
    }
}
}  // namespace

void gameStateTick() {
    static std::string last;
    static u32 n = 0;
    bootSkipTick();
    {  // every tick: the CG60 demo's pick comes ~0.36 s after the stage shows
        const std::string a = stageName("StageSlotA"), b = stageName("StageSlotB");
        const std::string& st = a.empty() ? b : a;
        // Mount before the title actor performs its initial card probe.
        if (st == "n_title" && devSavesOn()) {
            cardDevLoadView();
            cardDevKeepView();
        }
        // Preserve briefing (area99a) playback: with the CG60 demo.dat
        // its security tape stopped at 01:20 and the plain room played at 60 (English,
        // the disc's demo.dat, keeps the tape as the original does). MGSTT_BRIEF_CG60=1: the CG60 there
        static const bool briefCg60 = rt::envGet("MGSTT_BRIEF_CG60") && atoi(rt::envGet("MGSTT_BRIEF_CG60")) != 0;
        cut60PreIntroOriginal(st == "demo50a" || (!briefCg60 && st == "area99a"));
        // the GameCube keeps the EFB from one frame to the
        // next (no copy of the pre-intro clears it): its underwater shots draw the water once and then only the
        // particles and the warp over it. Aurora cleared every frame - black with the water in one corner. Kept on
        // demo50a only (recording.cpp; MGSTT_EFB_KEEP=1 everywhere, =0 never)
        {
            static bool keep = false;
            if ((st == "demo50a") != keep) {
                keep = !keep;
                ::AuroraSetEfbKeep(keep);
                logf("gfx", "EFB kept between frames %s (%s)", keep ? "on" : "off", st.c_str());
            }
        }
    }
    cutTrimTick();  // (the remake's over-the-top moments, cut: cut_trim.cpp)
    sceneLibTick();  // (the scene library: scene_library.cpp)
    filemods::voicesTick();  // (the PSX voices: the lines in play follow the switches)
    cheatsTick();
    hudWordsTick();  // (the HUD's words in the language)
    textLangTick();  // (issue 4: codec and cutscene text in the language on the American disc)
    gfx::bootRemakeTick();  // (the PSX boot by itself where the disc has no boot movie)
    guardsTick();  // (guards.cpp: the enemy settings and their diagnosis)
    {  // gyro aiming and Invert Y: in first-person view only (firstPersonAim, below)
        static bool was = false;
        static int lines = 0;
        const bool fp = firstPersonAim();
        gyro::setFirstPerson(fp);
        if (fp != was && lines < 60) {
            lines++;
            logf("state", "first-person view %s%s", fp ? "on" : "off", lines == 60 ? " (no more of these lines)" : "");
        }
        was = fp;
    }
    // (diagnosis) MGSTT_SNAKE_TRACE=1: Snake's actor (its first 0x900 bytes) and the camera
    // mod's mode word, 30 times a second in play - to find his place and the "against the wall" state (tower stairs)
    if (static const bool trace = envFlag("MGSTT_SNAKE_TRACE"); trace && s_inPlay && n % 2 == 0) {
        static const u32 ap = gameSym("SnakeActorPtr");
        const u32 actor = ap ? rd32(ap) : 0;
        if (isMem1(actor) && isMem1(actor + 0x900)) {
            for (u32 part = 0; part < 3; part++) {  // (three lines: a log line holds about 4 KB)
                std::string hex;
                hex.reserve(0x300 * 2 + 8);
                char b[12];
                for (u32 o = part * 0x300; o < part * 0x300 + 0x300; o += 4) {
                    snprintf(b, sizeof b, "%08X", rd32(actor + o));
                    hex += b;
                }
                logf("snake", "trace %08X mode %u part %u %s", actor, rd32(addr::kCameraModMode), part, hex.c_str());
            }
        }
    }
    cut60Lift();
    callInSceneLift();
    // Frame rate 30: in play the game's own
    // divisor goes 0 -> 2, as its cadence-control actor does in heavy scenes: the game waits two retraces a frame and
    // moves by its time delta (+0x4F454), so it plays at its speed at 30 a second. Only 0 is changed (the codec's 1 and
    // the game's own 2 are left); back to 0 when 60 is chosen again in play or the title comes. Cutscenes: not lifted
    // (above). 60: as before.
    {
        static bool forced = false;
        static const bool divisor30 = rt::envGet("MGSTT_FPS30_DIVISOR") && atoi(rt::envGet("MGSTT_FPS30_DIVISOR")) != 0;
        const bool want30 = divisor30 && settings::get().fps == 30 && s_inPlay;
        const u32 div = peekGuest32(kDivisor);
        if (want30 && div == 0) {
            if (!forced) logf("cadence", "frame rate 30: the game's divisor 0 -> 2 in play");
            wr32(kDivisor, 2);
            forced = true;
        } else if (!want30 && forced) {
            if (div == 2 && (s_inPlay || s_inTitle)) wr32(kDivisor, 0);
            logf("cadence", "frame rate 30 let go (%s)",
                 s_inPlay    ? "60 chosen"
                 : s_inTitle ? "the title"
                             : "a cutscene");
            forced = false;
        }
    }
    if (++n % 15) return;  // (four times a second is enough)
    codecOpen();  // (its "codec closed" line)
    hudAtTheEdges();
    const std::string now = areaText();
    if (now == last) return;
    last = now;
    logf("state", "%s", now.c_str());
}

// --- widescreen: the game's own views at the display aspect --------------------------------
// The aspect the frame is rendered at (menu.cpp sets it every frame: the setting's or the
// window's, 4:3 for the original).
double s_gameAspect = 4.0 / 3.0;
void setGameAspect(double aspect) { s_gameAspect = aspect > 0.5 ? aspect : 4.0 / 3.0; }

// MakeProjection(out matrix r3, zoom f1, horizontal scale f2, vertical scale f3, center offset
// f4 / f5, depth range f6 / f7 and f8 / one on the stack) builds a view's projection as a
// uniform zoom times the projection proper. Every 3D view the game sets up comes through it
// (ViewSetup at stage load; the dock: m00 2.0, m11 2.667), always at exactly 4:3: the
// horizontal scale is 0.75 of the vertical one. Aurora widened those on the GPU, but the game
// still culled for 4:3 - objects at the sides of a wide picture could go missing.
// In widescreen the horizontal scale (and its center offset) shrinks by 4:3 over the display
// aspect: the game projects and culls for the wide view itself, and Aurora is told this aspect
// is already widened (noteWidenedAspect) so it shows the projection as it is.
void hle_MakeProjection(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("MakeProjection"));
    if (!orig) fatal("hle_MakeProjection: MakeProjection is not hooked at its symbols.txt address");
    const double a = s_gameAspect;
    // Field of view (settings game_fov in play, scene_fov in cutscenes; percent, 100 = the game's own and the
    // default): the view's two scales shrink together, so more is wider about the same center, its
    // proportions kept (the widening below then applies to it as to the game's). The 2D HUD, menus and the
    // letterbox are not projected here. Not with the camera mod booted: its camera has its own Field of view.
    // MGSTT_FOV_LOG=1: each call (where from, the stage, its zoom and scales)
    {
        const bool scene = s_inScene || !strncmp(currentStage().c_str(), "demo", 4);
        const int fov = scene ? settings::get().sceneFov : settings::get().gameFov;
        static const bool fovLog = rt::envGet("MGSTT_FOV_LOG") && *rt::envGet("MGSTT_FOV_LOG") == '1';
        static int fovLines = 0;
        if (fovLog && c.f[1] != 0.0 && fovLines++ < 200)
            logf("wide", "MakeProjection from %08X, stage %s%s: zoom %.4f scale %.4f, %.4f offset %.4f, %.4f", c.lr,
                 currentStage().c_str(), scene ? " (cutscene)" : "", c.f[1], c.f[2], c.f[3], c.f[4], c.f[5]);
        // (only the screen's views: centered, no offset - the ones with offsets of 2048 project textures, lights)
        if (fov != 100 && c.f[2] > 0.0 && c.f[3] > 0.0 && c.f[4] == 0.0 && c.f[5] == 0.0 && !input::cameraModOn()) {
            const double k = 100.0 / double(std::clamp(fov, 80, 130));
            c.f[2] *= k, c.f[3] *= k;
            static int lines = 0;
            if (lines++ < 12)
                logf("wide", "field of view %d%% (%s, stage %s, from %08X): scales x %.4f", fov,
                     scene ? "cutscene" : "play", currentStage().c_str(), c.lr, k);
        }
    }
    const double sx = c.f[2], sy = c.f[3];
    if (a > 4.0 / 3.0 + 0.01 && sx > 0.0 && sy > 0.0 && std::fabs(sx / sy - 0.75) < 0.005) {
        // 16:9 and wider: the 4:3 view widened to the display's aspect. Narrower widescreen (16:10):
        // 16:9's view across and more of it up and down, as native widescreen games do
        // (widened only by the aspect, 16:10 showed less at the sides than 16:9).
        const double wide = 16.0 / 9.0;
        const double kx = (4.0 / 3.0) / std::max(a, wide), ky = std::min(a / wide, 1.0);
        c.f[2] = sx * kx;
        c.f[4] *= kx;
        c.f[3] = sy * ky;
        c.f[5] *= ky;
        gfx::noteWidenedAspect(float(a));
        static int logged = 0;
        if (logged++ < 6)
            logf("wide", "view projection for %.4f (from %08X): horizontal scale %.4f -> %.4f, vertical %.4f -> %.4f",
                 a, c.lr, sx, c.f[2], sy, c.f[3]);
    }
    orig(c);
}

// How much of a YUYV picture is not black, in thousandths (every eighth pixel of every fourth line)
static u32 pictureLit(u32 addr, u32 w, u32 h) {
    const u8* p = w && h ? physPtr(addr, w * h * 2) : nullptr;
    if (!p) return 1000;
    u32 lit = 0, all = 0;
    for (u32 y = 0; y < h; y += 4)
        for (u32 x = 0; x < w; x += 8, ++all) lit += p[(y * w + x) * 2] > 24;  // (black is 16)
    return lit * 1000 / all;
}

void hle_XfbToTexture(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("XfbToTexture"));
    if (!orig) fatal("hle_XfbToTexture: XfbToTexture is not hooked at its symbols.txt address");
    const u32 caller = c.lr;
    const u32 rmode = rd32(gameSym("XfbRenderModePtr"));
    const u32 w = rmode ? rd16(rmode + 4) : 0, xfbHeight = rmode ? rd16(rmode + 8) : 0;
    const bool black = rd32(gameSym("XfbToTextureBlack")) != 0;
    const u32 dest = c.r[4], textureHeight = rmode ? rd16(rmode + 6) : 0;
    // (the codec went black, and froze, back in the original view after a live call) live, the codec copies its
    // background from the picture every frame - the running game; back in its own view the world is no longer drawn
    // and each copy took the codec's own screen, darker every frame. A call that has been live keeps the last picture
    // of the game as its background. MGSTT_CODEC_KEEP_BACKGROUND=0: copied as before
    static const bool keepBg =
        !rt::envGet("MGSTT_CODEC_KEEP_BACKGROUND") || atoi(rt::envGet("MGSTT_CODEC_KEEP_BACKGROUND")) != 0;
    if (keepBg && s_codec && (realtimeCodecBackgroundKept() || realtimeCodecOverPicture())) {
        s_codecAt = viRetraceCount();
        return;
    }
    if (!black) gfx::readXfbToRam(c.r[3], w, xfbHeight);
    const u32 lit = black || s_codec ? 0 : pictureLit(c.r[3], w, xfbHeight);
    if (!s_codec && s_inScene && caller == gameSym("CodecSnapshotLR") && realtimeCodecEnabled() && lit < 30 &&
        gfx::codecUseKept())
        logf("codec", "live: the scene was skipped: the call goes over the picture it was left at");
    orig(c);  // Convert YUYV to tiled RGB565 in guest RAM.
    gfx::codecSnapshotWritten(dest, w, textureHeight, black);
    if (s_inPlay || (callStage() && (s_codec || caller == gameSym("CodecSnapshotLR")))) {
        if (!s_codec) {
            logf("state", "codec open");
            coverHintGone();
            realtimeCodecOpened(caller, dest, black, lit);
        }
        s_codec = true;
        s_codecAt = viRetraceCount();
    }
}

// DVDChangeDiskAsync(command block r3, disc ID r4, callback r5): the SDK's disc change. The game
// asks for disc 2 this way near the middle of the story (and for disc 1 when a save from it is
// loaded on disc 2); the ID's byte 6 is the disc number it wants. The drive model (hw.cpp) then
// changes the disc by itself: the player never swaps anything.
void hle_DVDChangeDiskAsync(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("DVDChangeDiskAsync"));
    if (!orig) fatal("hle_DVDChangeDiskAsync: DVDChangeDiskAsync is not hooked at its symbols.txt address");
    const u32 id = c.r[4];
    if (id) diWantDisc(int(rd8(id + 6)));  // (before the request: its first command stops the motor)
    orig(c);
}

// --- the crawl view's dark ring -----------------------------------------------------------------
// When Snake crawls into a duct or a gap under a wall, the view goes to first person and the game
// darkens the screen toward its edges: its 2D overlay pass (OverlayDraw, 0x7F2E43A4, a draw
// callback registered at boot and called every frame; it also draws the radar's box and the
// first-person tint and head shadow) then draws a ring of 2 x 32 black quads around the middle of
// the screen with a white 8x8 texture, alpha 160 at the inner edge and 255 at the outer one,
// orthographic in the game's 1/16 pixel units - a soft gradient at 4:3. In widescreen Aurora took
// each quad for a HUD piece of its own: those out at the sides went to the screen's edges and the
// rest stayed, and the ring fell apart into hard black shards with gaps. The pass is bracketed for the bridge
// (gx_bridge.cpp ringKind): the ring's quads go to Aurora as one full-screen layer (screen space:
// stretched to the width as a whole, as the game sizes it to the 4:3 screen), or are dropped with
// the setting crawl_shade off; the rest of the pass is drawn as before.
static void gatherBp(u32 v) {
    wr8(0xCC008000, 0x61);
    wr32(0xCC008000, v);
}
void hle_OverlayDraw(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("OverlayDraw"));
    if (!orig) fatal("hle_OverlayDraw: OverlayDraw is not hooked at its symbols.txt address");
    const bool shown = settings::get().crawlShade;
    static int logged = -1;
    if (logged != int(shown)) {
        logged = int(shown);
        logf("wide", "crawl view's shade ring %s", shown ? "drawn as one layer" : "left out (setting crawl_shade)");
    }
    gatherBp(shown ? 0x7E5C5221 : 0x7E5C5231);
    orig(c);
    gatherBp(shown ? 0x7E5C5220 : 0x7E5C5230);
}

// --- first-person view: Invert Y and gyro aiming -----------------------------------------------
// FirstPersonFlag (bss) is 1 while the view is Snake's own: Z / RB held, and the crawl view (found
// by memory diffs in the holding cells). The look is the stick: up looks up, right turns right,
// pitch and yaw at FirstPersonPitch / FirstPersonYaw. The crawl view is left out - there the stick
// crawls ahead and turns, unless the button is held there too (own_view.h) - by its dark ring: the bridge notes the retrace the ring's bracket last held
// draws (gfx::shadeRingSeenAt; also with the ring left out).
// The pause screen (Start in play): HudWindowFlags has 0x40000 while it is up (0x0004003F; 0x800 in
// play, 0x0100180F with the codec - the cell and the Tower B roof). The first-person flag
// stays set behind it.
bool gamePaused() {
    static const u32 flags = gameSym("HudWindowFlags");
    return (s_inPlay && flags && (rd32(flags) & 0x40000)) || vr::pauseLook().on;
}
bool inHand() { return s_inPlay || vr::running(); }

// Snake up against a wall (the triggers peek around its corner there): his actor's +0x220
// is -1 away from walls and the wall's number (0x800, 0x801) from the moment he walks into one, about
// 0.3 s before the game turns the camera to him flattened against it; +0x218 then points at the wall.
// Found at the cargo dock's first wall (memory diffs walking into it and away, twice).
bool snakeAgainstWall() {
    static const u32 actorPtr = gameSym("SnakeActorPtr");
    if (!inHand() || !actorPtr) return false;
    const u32 actor = rd32(actorPtr);
    if (!isMem1(actor) || !isMem1(actor + 0x224)) return false;
    // (cover on its button, cover.cpp: a wall touched in passing is no cover, and the triggers are the items' there)
    if (coverOnButton() && !snakeInCover()) return false;
    return rd32(actor + 0x220) != 0xFFFFFFFFu;
}

bool firstPersonAim() {
    static const u32 flag = gameSym("FirstPersonFlag"), status = gameSym("ViewMode");
    if (!inHand() || !flag || codecOpen()) return false;
    const u32 ring = gfx::shadeRingSeenAt();
    return ownView(rd32(flag), status ? rd32(status) : 0, ring && viRetraceCount() - ring < 10);
}

// --- the item and weapon windows -----------------------------------------------------------------
// HudWindowFlags (bss): 0x800 while the usual HUD is up (the equipped item's and weapon's boxes),
// 0x200 while the item window is open, 0x100 the weapon window (0x800 then clear); 0x1000 with them
// while the window is still opening (from the press, ~20 retraces; a quick tap ends there), when
// the usual HUD is still drawn. Found by memory diffs in the Tank Hangar. Not the triggers
// themselves: in first-person view L / R lean, with no window open (the HUD went to the other side
// and the far box into the middle).
int hudWindowSide(bool* opening) {
    static const u32 flags = gameSym("HudWindowFlags");
    const u32 f = inHand() && flags ? rd32(flags) : 0x800;
    const int side = (f & 0x800) ? 0 : (f & 0x200) ? -1 : (f & 0x100) ? 1 : 0;
    if (opening) *opening = side != 0 && (f & 0x1000) != 0;
    return side;
}

// The game has no passcode unlocks: the menu lists none (state -1).
namespace unlocks {
const char* name(int) { return ""; }
const char* help(int) { return ""; }
int state(int) { return -1; }
void set(int, bool) {}
}  // namespace unlocks

}  // namespace rt
