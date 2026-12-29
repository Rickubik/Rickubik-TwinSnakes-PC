// The game module: cover on a button with the camera mod's cameras (CONTROLS > Cover with the mod's cameras).
//
// The game puts Snake flat against a wall by itself: pushed squarely into it for a few frames, standing (6) or running
// (6 to 12), or at any angle crouching. Its fixed views go with that. Behind the camera mod's free camera it takes him
// out of the player's hands: he turns round and stops in the middle of a run along a wall. So with one of the mod's
// cameras he goes against it when asked (LB / L1, Left Ctrl on the keyboard: the Controls page) and stays there with the
// stick let go, until asked again or walked away from it. The game's own cameras keep the game's own way at all times,
// and so does the setting's AUTOMATIC. The wall itself is as before: he stops at it and slides along it.
//
// How the game does it (European addresses). Every frame, before the function of Snake's state (his work +0xA44) runs,
// SnakeWallProbe (7F3C4880) works out from the stick and from what touches him (+0xDB: how many walls) the wall he is
// pushed into: the way into it (+0x3F0, 4096 a turn, -1 none), the wall itself (+0x3EC), its kind (+0x3F8: 0x400 not one to go
// against) and +0x3FC: 0 squarely, 2 or 3 to a side of that (or a trigger held: the peek), -1 none. The standing, running
// and crouched states read that word to go to the wall's own (SnakeWall, SnakeWallLow and the steps along it: one after
// the other in the code, up to SnakeWallEnd); those read it to step to the side (2, 3) and to leave (-1 for 4 frames: the
// stick let go, or pulled away). So, right after the probe:
//  - no cover asked for: -1, as of a wall that is not one to go against, and running squarely into it that kind too (the
//    run goes on on the spot; a wall of the other kinds would turn him along it);
//  - asked for: the probe again with the stick into the wall that touches him, and the game's own way in (SnakeStateSet)
//    if it says 0. What the game refuses stays refused: no wall at hand, one not for it, the first person view, a weapon
//    raised, someone held;
//  - in cover: the stick let go is held into the wall; to a side, as far round as alongside the wall, he steps along it;
//    pulled away from it for a few frames, or the button again, he leaves it the game's own way.
// Where a place of the stage holds him against a wall (a ledge: the mark 47BFE3 among the places he is in, +0x134) all of
// it is left to the game. MGSTT_COVER_LOG=1: a line each time one of those values changes near a wall.
#include "camera.h"
#include "cover.h"

#include "hle_game_internal.h"
#include "camera_cones.h"
#include "field_aids.h"
#include "posture.h"
#include "weapon_wheel.h"
#include "savestate.h"

#include <SDL3/SDL_gamepad.h>

#include <bit>

namespace rt {
namespace {

// his work
constexpr u32 kAt = 0x40, kGoes = 0x50, kFacing = 0x62, kTouching = 0xDB, kPlaces = 0x134,
              kFar = 0x3EC /* the wall itself: 0 none */, kInto = 0x3F0, kKind = 0x3F8, kSquare = 0x3FC, kPush = 0x404,
              kState = 0xA44, kAction = 0xA58, kCount = 0xA70, kPad = 0xACC, kPadWas = 0xB50;
// his control (the word before his slot): the map he is on
constexpr u32 kControlMap = 0xA4;
// the pad's record it points at: the buttons held (the directions as buttons 0xF000), the stick's way (-1 let go)
constexpr u32 kPadHeld = 4, kPadWay = 0x10, kPadDirections = 0xF000;
constexpr u32 kNotForCover = 0x400;  // a wall's kind
constexpr u32 kLedge = 0x0047BFE3;
// his status (two words before his slot): flat against a wall, the first person view, the crawl view; held by the stage
constexpr u32 kStatusHi = 0x4C, kStatusLo = 0x48, kAgainst = 0x40, kViews = 3, kBusy = 0x4004;
constexpr int kAlong =
    0x370;  // the game's own reach round the way into the wall is 0x380 (79 degrees), for the steps along it;
// the wall's own angle comes a unit more or less from frame to frame
constexpr int kAway = 0x4C0;  // past this he is walking away from it (107 degrees)
constexpr int kAwayFrames = 5, kLostFrames = 12, kAskFrames = 12, kSettled = 24;
constexpr int kTurned = 0x40;  // (6 degrees)
constexpr float kReach = 475.f,
                kHalf = 200.f;  // from his middle to past the wall he is flat against (225); to each side
constexpr float kLeft = 60.f,
                kNudge = 6.f;  // no farther than that from where he last touched a wall; a frame's step back to it
constexpr u32 kFirm = 0x40;  // a push of the stick that is meant (0xFF: all the way)

std::atomic<u32> s_asks{0};
std::atomic<bool> s_used{false};

struct Cover {
    u32 asks = 0;  // the presses seen
    int ask = 0;  // frames the last one is still good for (pressed a moment before the wall)
    bool held = false;  // against a wall because asked
    bool leaving = false;
    int into = 0;  // the way into that wall
    int away = 0, lost = 0;  // frames pulled away from it; with nothing touching him
    int still = 0;  // and with the stick let go: the game has had the time to draw him to it
    int pushing = 0;  // frames he has been pushed into a wall he could go against
    int near = -1;  // the way into the wall he last touched, and where he was
    float nearX = 0, nearZ = 0;
};
Cover s;

int turnBetween(int a, int b) { return ((a - b + 0x800) & 0xFFF) - 0x800; }
float rdf(u32 a) { return std::bit_cast<float>(rd32(a)); }
void wrf(u32 a, float v) { wr32(a, std::bit_cast<u32>(v)); }

u32 guest(Ctx& c, GuestFn fn, u32 a, u32 b = 0) {
    const Ctx saved = c;
    c.r[1] = (c.r[1] - 0x400u) & ~0xFu;
    c.r[3] = a, c.r[4] = b;
    c.lr = 0;
    fn(c);
    const u32 r = c.r[3];
    c = saved;
    return r;
}

struct Game {
    GuestFn between = lookupFn(gameSym("WallBetween")), probe = lookupFn(gameSym("SnakeWallProbe")),
            go = lookupFn(gameSym("SnakeStateSet")), runEnds = lookupFn(gameSym("SnakeRunEnds"));
    u32 slot = gameSym("PlayerSlot"), stand = gameSym("SnakeStand"), run = gameSym("SnakeRun"),
        crouch = gameSym("SnakeCrouch"), wall = gameSym("SnakeWall"), wallLow = gameSym("SnakeWallLow"),
        wallEnd = gameSym("SnakeWallEnd");
    bool whole = between && probe && go && runEnds && slot && stand && run && crouch && wall && wallLow && wallEnd;
};
const Game& game() {
    static const Game g;
    return g;
}

// the probe with the stick turned that way; what it finds is in his work
void probe(Ctx& c, u32 me, u32 pad, int way) {
    const u16 was = rd16(pad + kPadWay);
    wr16(pad + kPadWay, u16(way & 0xFFF));
    guest(c, game().probe, me);
    wr16(pad + kPadWay, was);
}

// is there still a wall that way, before his middle or either shoulder (the game's own question of a wall between two points)
bool wallThere(Ctx& c, u32 me, int into) {
    const u32 control = rd32(game().slot - 4), map = isMem1(control) ? rd32(control + kControlMap) : 0;
    if (!map) return false;
    const float a = float(into) * 6.2831853f / 4096, x = std::sin(a), z = std::cos(a);
    for (const float side : {0.f, kHalf, -kHalf}) {
        const Ctx saved = c;
        c.r[1] = (c.r[1] - 0x800u) & ~0xFu;
        const u32 from = c.r[1] + 0x400, to = from + 0x10;
        const float fx = rdf(me + kAt) + z * side, fz = rdf(me + kAt + 8) - x * side;
        wrf(from, fx), wr32(from + 4, rd32(me + kAt + 4)), wrf(from + 8, fz), wrf(from + 12, 1);
        wrf(to, fx + x * kReach), wr32(to + 4, rd32(me + kAt + 4)), wrf(to + 8, fz + z * kReach), wrf(to + 12, 1);
        c.r[3] = map, c.r[4] = from, c.r[5] = to;
        c.lr = 0;
        game().between(c);
        const bool wall = c.r[3] != 0;
        c = saved;
        if (wall) return true;
    }
    return false;
}

bool onLedge(u32 me) {
    const u32 n = std::min<u32>(rd16(me + kPlaces), 32);
    for (u32 i = 0; i < n; i++)
        if ((rd32(me + kPlaces + 4 + 4 * i) & 0x00FFFFFF) == kLedge) return true;
    return false;
}

void say(const char* what, u32 me) {
    static int lines = 0;
    if (lines++ < 200) logf("cover", "%s (wall %X, facing %X)", what, rd32(me + kInto), rd16(me + kFacing) & 0xFFF);
}

// the Cover button as it is called on what is being played with
std::string buttonName() {
    if (gfx::touchShown()) return {};  // (it is on the screen, with its name)
    if (input::kbmPromptsInUse()) {
        const auto keys = input::kbmInputs(settings::KbmCover);
        return keys.empty() ? std::string() : input::kbmInputLabel(keys[0]);
    }
    const auto buttons = input::padButtons(settings::PadCover);
    if (buttons.empty()) return {};
    const bool ps = input::port1PlayStation();
    switch (buttons[0]) {
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return ps ? "L1" : "LB";
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return ps ? "R1" : "RB";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "L3";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "R3";
    case input::kPadLeftTrigger: return ps ? "L2" : "LT";
    case input::kPadRightTrigger: return ps ? "R2" : "RT";
    }
    std::string n = input::padInputName(buttons[0]);
    for (char& ch : n) ch = char(toupper(static_cast<unsigned char>(ch)));
    return n;
}

// the first times he is pushed into a wall where the game would have turned him: the button's name, until it is used
u64 s_hintAt = 0;
void hint() {
    static int said = 0;
    static u64 last = 0;
    const u64 now = SDL_GetTicks();
    if (s_used.load() || said >= 3 || (said && now - last < 15000)) return;
    const std::string button = buttonName();
    if (button.empty()) return;
    char text[128];
    snprintf(text, sizeof text, lang::t("%s: COVER"), button.c_str());
    gfx::toast(text, 2.0);
    said++, last = s_hintAt = now;
    logf("cover", "prompt: %s", text);
}

void leave(u32 me, const char* why) {
    s.held = false, s.leaving = true;
    say(why, me);
}

void trace(u32 me, u32 pad, u32 lo) {
    static const bool on = envFlag("MGSTT_COVER_LOG");
    if (!on) return;
    static u32 last[7] = {};
    const u32 v[7] = {rd32(me + kState),
                      rd32(me + kSquare),
                      rd32(me + kInto),
                      rd16(pad + kPadWay) | u32(rd8(me + kTouching)) << 16,
                      rd32(me + kAction),
                      lo & 0x43,
                      u32(s.held) | u32(s.leaving) << 1 | u32(coverOnButton()) << 2};
    if (!memcmp(v, last, sizeof v)) return;
    memcpy(last, v, sizeof v);
    logf(
        "cover",
        "state %08X square %d into %d way %d push %d touching %d far %08X kind %X action %08X status %X held %d leaving %d "
        "button %d at %d %d facing %d count %u",
        v[0], int(v[1]), int(v[2]), int(s16(rd16(pad + kPadWay))), int(rd32(me + kPush)), int(rd8(me + kTouching)),
        rd32(me + kFar), rd32(me + kKind), v[4], v[5], int(s.held), int(s.leaving), int(coverOnButton()),
        int(std::bit_cast<float>(rd32(me + 0x40))), int(std::bit_cast<float>(rd32(me + 0x48))),
        rd16(me + kFacing) & 0xFFF, rd32(me + kCount));
}

}  // namespace

void coverPress() { s_asks++; }

void coverHintGone() {
    if (s_hintAt && SDL_GetTicks() - s_hintAt < 2000) gfx::toast("");
    s_hintAt = 0;
}

void coverSaveState(state::Writer& w) {
    w.section("COVR");
    w.pod(s);
}
void coverLoadState(state::Reader& r) {
    r.section("COVR");
    r.pod(s);
    s.asks = s_asks.load();  // (a press of before is not one of now)
    postureForget();
    wheel::forget();
}

bool coverOnButton() {
    return settings::get().modCover == 0 && input::cameraModOn() && (input::cameraModActive() || cameraModLent());
}

bool snakeInCover() {
    const u32 slot = game().slot;
    return slot && (rd32(slot - kStatusLo) & kAgainst);
}

namespace {
void tick(Ctx& c, u32 me) {
    const Game& g = game();
    const u32 asks = s_asks.load();
    const bool asked = asks != s.asks;
    s.asks = asks;
    if (!g.whole || !isMem1(me) || rd32(g.slot) != me) return;
    const u32 pad = rd32(me + kPad);
    if (!isMem1(pad) && !isVm(pad)) return;  // (the game module's own data)
    const u32 hi = rd32(g.slot - kStatusHi), lo = rd32(g.slot - kStatusLo), fn = rd32(me + kState);
    const bool against = lo & kAgainst;
    if (!s_inPlay || codecShown() || !coverOnButton()) {  // the game's own way
        s = {.asks = asks};
        trace(me, pad, lo);
        return;
    }
    const bool walls = fn >= g.wall && fn < g.wallEnd;
    if (s.held && !against && !walls) s.held = false, say("out of cover (the game's own way out)", me);
    if (!against) s.leaving = false;
    if (onLedge(me)) {
        trace(me, pad, lo);
        return;
    }
    if (asked) {
        s_used = true;
        if (s.held || against) leave(me, "the button: out of cover");
        else s.ask = kAskFrames;
    }
    const int way = s16(rd16(pad + kPadWay));

    if (s.held && walls) {
        int want = s.into;  // the stick let go: held into the wall
        if (way >= 0) {
            const int off = turnBetween(way, s.into);
            if (std::abs(off) > kAway) {
                if (rd32(me + kPush) > kFirm && ++s.away >= kAwayFrames) leave(me, "walked away from the wall");
            } else {
                s.away = 0;
                want = std::abs(off) > kAlong ? s.into + (off > 0 ? kAlong : -kAlong) : -1;
            }
        } else {
            s.away = 0;
        }
        if (s.held && want != -1) probe(c, me, pad, want);
        if (s.held) {
            const u32 square = rd32(me + kSquare);
            const int into = int(rd32(me + kInto));
            s.lost = rd8(me + kTouching) || wallThere(c, me, s.into) ? 0 : s.lost + 1;
            if (way >= 0 && square != ~0u) s.into = into & 0xFFF, s.still = 0;
            else if (into == -1 || std::abs(turnBetween(into, s.into)) > kTurned) s.still = kSettled;
            else if (s.still < kSettled) s.still++;
            if (s.lost > kLostFrames) leave(me, "no wall any more");
            // The game draws him to the wall and keeps him flush with it, which at the end of a wall, or on a column's
            // corner, takes him round it. Once he is there, or as the wall begins to turn, he stays as he is
            else if (s.still >= kSettled && (square == 0 || square == ~0u))
                wr32(me + kInto, u32(s.into)), wr32(me + kFar, 0), wr32(me + kSquare, 0);
        }
        // (the first person view from the wall ends his cover when the stick's direction changes, as in the game; the
        // directions it goes by are the ones as the view began)
        if (s.held && !(lo & kViews)) wr32(me + kPadWas, rd32(pad + kPadHeld) & kPadDirections);
    }

    if (!s.held && against && s.leaving) {
        wr32(me + kSquare, ~0u);
        if (walls) wr32(me + kCount, std::max(rd32(me + kCount), 3u));  // (the game's wait before he leaves it)
    }

    if (!s.held && !against) {
        const bool square = rd32(me + kSquare) == 0;
        if (const int into = int(rd32(me + kInto)); into != -1)
            s.near = into & 0xFFF, s.nearX = rdf(me + kAt), s.nearZ = rdf(me + kAt + 8);
        const bool free = fn == g.stand || fn == g.run || fn == g.crouch;
        if (s.ask > 0) {
            s.ask--;
            if (free && !(lo & kViews) && !(hi & kBusy) && !rd32(me + kAction) && rd8(me + kTouching)) {
                probe(c, me, pad, way >= 0 ? way : rd16(me + kFacing));
                const int into = int(rd32(me + kInto));
                if (into != -1) probe(c, me, pad, into);
                if (into != -1 && rd32(me + kSquare) != ~0u) {
                    s.ask = 0, s.held = true, s.away = s.lost = s.still = 0, s.into = into & 0xFFF;
                    wr32(me + kPadWas, rd32(pad + kPadHeld) & kPadDirections);
                    guest(c, g.go, me, fn == g.crouch ? g.wallLow : g.wall);
                    if (fn == g.run) guest(c, g.runEnds, me);
                    say(fn == g.crouch ? "the button: into cover, crouched" : "the button: into cover", me);
                    trace(me, pad, lo);
                    return;
                }
            } else if (free && way < 0 && s.near >= 0 && !rd8(me + kTouching) &&
                       std::hypot(rdf(me + kAt) - s.nearX, rdf(me + kAt + 8) - s.nearZ) < kLeft) {
                // (standing or crouching beside it he comes a hair away from the wall he was pushed into: back to it)
                const float a = float(s.near) * 6.2831853f / 4096;
                wrf(me + kGoes, rdf(me + kGoes) + kNudge * std::sin(a));
                wrf(me + kGoes + 8, rdf(me + kGoes + 8) + kNudge * std::cos(a));
            }
            if (!s.ask)
                logf("cover", "the button: no cover here (touching %d, kind %X, state %08X, action %08X, status %X:%X)",
                     rd8(me + kTouching), rd32(me + kKind), fn, rd32(me + kAction), hi, lo);
        }
        s.pushing = square && way >= 0 && (fn == g.stand || fn == g.run) ? s.pushing + 1 : 0;
        if (s.pushing == 12) hint();
        if (square && fn == g.run) wr32(me + kKind, rd32(me + kKind) | kNotForCover);
        wr32(me + kSquare, ~0u);
    }
    trace(me, pad, lo);
}
}  // namespace

void coverTick(Ctx& c, u32 me) {
    tick(c, me);
    postureTick(c, me);  // (after it: what cover leaves of the wall he is pushed into is what he walks crouched by)
    wheel::frame(c, me);
    cameraConesTick(c, me);
    fieldAidsTick(c, me);
}

}  // namespace rt
