// The game module: crouching and lying down as the games after this one have it (CONTROLS > Crouch and lie down, MODERN).
//
// The game's own: its X crouches him and stands him up again; crouched, the stick lays him down and he crawls; lying, the
// button gets him to his feet. MODERN: a tap crouches, and from there the stick walks him crouched, the button held lies him
// down and he crawls; lying, a tap brings him up to a crouch and the button held to his feet (posture_button.h).
//
// All of it goes through the game's own states, which look before they let him: here they only get to see other words of the
// pad, for that frame, than the controller's. The functions of his states (his work +0xA44), from standing on in the code:
//   SnakeStand, SnakeRun, the roll, SnakeCrouch, SnakeLies (going down), prone, crawling, crawling round, getting up (to his
//   feet), rising (to a crouch: what the game has for a place too short to lie in)
//  - crouched to lying: the way he faces as the stick's way and a direction held. The game asks whether there is room, turns
//    him if there is only the other way, and lays him down; where he may not he stays crouched
//  - crouched to standing: the button, pressed
//  - lying to a crouch: the game's answer to the button, room over him and all, is the state of getting up; it has not begun
//    when it is changed here for the one of rising. On to his feet from there as from any crouch
//  - walking: crouched, the game's state goes on without a direction held (his weapon and all the rest as before) and the
//    motion is the walk he has under the cardboard box, turned where the stick points: the motion is what moves him, against
//    walls and down stairs as any other. Squarely into a wall for a moment (where cover is the game's own way), with a weapon
//    raised, in the first person view, in the box or held by the stage the stick is the game's again
// Under something low he goes only lying down, as in the game's own: crouched his middle is lower than where such a wall
// begins, and the game, which never walks him so, would let him through. Whatever hangs near him at the height he stands
// at stops him, and he goes along it as along a wall (crouch_walls.h).
// A roll is the game's: the button while he runs, and held to its end he stays down as he always did.
// MGSTT_POSTURE_LOG=1: a line each time his state, motion or posture changes; and, ten times a second, how near he is to what
// stops him, all round, at three heights - for the lab to see him go into something.
#include "posture.h"

#include "crouch_walls.h"
#include "guest_rays.h"
#include "posture_button.h"
#include "vr/vr.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace rt {
namespace {

// his work
constexpr u32 kAt = 0x40, kFacing = 0x62, kTurnTo = 0x6A,
              kSettling = 0x78 /* his height, on its way down as he crouches */, kBody = 0x1D0, kWay = 0x400,
              kPush = 0x404, kMotions = 0x408 /* of what he has in hand: a table */, kSquare = 0x3FC, kMotion = 0x528,
              kState = 0xA44, kFrames = 0xA48, kAction = 0xA58, kLying = 0xA74 /* (crouched) 1: turning to lie down */,
              kPad = 0xACC;
constexpr u32 kPadHeld = 4, kPadPressed = 8, kPadDirections = 0xF000, kOneDirection = 0x1000, kButton = 0x40;
// his status, two words before his slot (cover.cpp)
constexpr u32 kStatusHi = 0x4C, kStatusLo = 0x48, kFirstPerson = 1, kHeldByStage = 4, kInBox = 0x4000;
constexpr float kSettled = 500;  // (SnakeCrouch does nothing before his height is under that)
// his motions' first layer: its flags, clock and speed
constexpr u32 kLayers = kBody + 4, kLayerFlags = 24, kLayerSpeed = 52, kOver = 4;
constexpr s32 kWalk = 57;  // the walk under the cardboard box
constexpr u32 kIdle = 24;  // (in the table) crouched, still
constexpr u32 kWant = 120;  // frames a posture asked for is waited for
constexpr int kStops = 12;  // frames after he stops in which his last step can still move him
constexpr int kPushes =
    8;  // frames squarely into a wall before the game takes him against it (its own way, AUTOMATIC cover)

// The states by what is between them in the code, the same in the four editions
constexpr u32 kRoll = 0x117C, kLies = 0x2260, kProne = 0x26B4, kCrawl = 0x2C30, kCrawlRound = 0x31CC, kGetsUp = 0x370C,
              kRises = 0x39DC;  // from SnakeStand
constexpr u32 kAnim = 0x7BC;  // before SnakeStateSet: (his work, motion, from, frames to blend)

struct Game {
    u32 slot = gameSym("PlayerSlot"), stand = gameSym("SnakeStand"), run = gameSym("SnakeRun"),
        crouch = gameSym("SnakeCrouch"), set = gameSym("SnakeStateSet"), wall = gameSym("SnakeWall");
    GuestFn anim = set ? lookupFn(set - kAnim) : nullptr;
    bool whole = slot && stand && run && set && anim && crouch == stand + 0x1E8C && wall == stand + 0x3C74;
};
const Game& game() {
    static const Game g;
    return g;
}

struct Now {
    PostureButton button;
    PostureButton::Posture want = PostureButton::kOther;
    u32 wanted = 0;  // frames it is still waited for
    bool fromDown = false;  // the button's press found him lying
    bool rose = false;  // he came to this crouch from lying
    int pushes = 0;  // frames he has been walking squarely into a wall
    float near = 0;  // walking crouched: how near the nearest wall was, no more than he may be of one (0: not asked)
    int still = 0;  // frames since he stopped: his last step goes on for a few
};
Now s;

float rdf(u32 a) { return std::bit_cast<float>(rd32(a)); }
void wrf(u32 a, float v) { wr32(a, std::bit_cast<u32>(v)); }
int turnBetween(int a, int b) { return ((a - b + 0x800) & 0xFFF) - 0x800; }

void anim(Ctx& c, u32 me, s32 motion, u32 blend) {
    const Ctx saved = c;
    c.r[1] = (c.r[1] - 0x400u) & ~0xFu;
    c.r[3] = me, c.r[4] = u32(motion), c.r[5] = 0, c.r[6] = blend;
    c.lr = 0;
    game().anim(c);
    c = saved;
}
u32 layer(u32 me) {
    const u32 play = rd32(me + kLayers), first = isMem1(play) ? rd32(play + 4) : 0;
    return isMem1(first) ? first : 0;
}
s32 idleMotion(u32 me) {
    const u32 t = rd32(me + kMotions);
    return isMem1(t) || isVm(t) ? s16(rd16(t + kIdle)) : -1;
}

void trace(u32 me, u32 fn, bool walks, int low = 0) {  // low: 1 along something that hangs, 2 stopped by it
    static const bool on = envFlag("MGSTT_POSTURE_LOG");
    if (!on) return;
    static u32 last[5] = {};
    static int before = 0;
    if (low || !walks) before = low;
    const u32 v[5] = {fn, rd32(me + kMotion), u32(walks), u32(s.want), u32(before)};
    if (!memcmp(v, last, sizeof v)) return;
    memcpy(last, v, sizeof v);
    const u32 at = fn - game().stand;
    const char* name = fn == game().stand                  ? "standing"
                       : fn == game().run                  ? "running"
                       : fn == game().crouch               ? "crouched"
                       : at == kRoll                       ? "roll"
                       : at == kLies                       ? "going down"
                       : at == kProne                      ? "lying"
                       : at == kCrawl || at == kCrawlRound ? "crawling"
                       : at == kGetsUp                     ? "getting up"
                       : at == kRises                      ? "rising"
                                                           : "other";
    if (low)
        logf("posture", "%s something low at %.0f %.0f %.0f", low == 2 ? "stopped by" : "along", rdf(me + kAt),
             rdf(me + kAt + 4), rdf(me + kAt + 8));
    logf("posture", "%s%s (%08X) motion %d want %d height %.0f at %.0f %.0f %.0f vi=%u", name, walks ? ", walking" : "",
         fn, s32(v[1]), int(s.want), rdf(me + kSettling), rdf(me + 0x40), rdf(me + 0x44), rdf(me + 0x48),
         viRetraceCount());
}

s32 walkMotion() {
    static const s32 m = rt::envGet("MGSTT_POSTURE_WALK") ? atoi(rt::envGet("MGSTT_POSTURE_WALK")) : kWalk;
    return m;
}

// What would stop him if he stood, all round, where his chest and his head would be then (crouch_walls.h)
constexpr float kUnder = 275 /* the floor is that much lower than his place less his height */;
constexpr float kRays[CrouchWalls::kHeights] = {600, 850, 1100};
CrouchWalls wallsRound(const Ctx& c, u32 me) {
    CrouchWalls w;
    const u32 control = rd32(game().slot - 4);  // (the word before his slot)
    if (!GuestRays::surfaces() || !isMem1(control)) return w;
    const float floor = rdf(me + kAt + 4) - rdf(me + kSettling) - kUnder;
    GuestRays q(c);
    for (int k = 0; k < CrouchWalls::kWays; k++) {
        const float a = float(k) * 6.2831853f / CrouchWalls::kWays, x = std::sin(a) * CrouchWalls::kLook,
                    z = std::cos(a) * CrouchWalls::kLook;
        for (const float y : kRays) {
            const float from[3] = {rdf(me + kAt), floor + y, rdf(me + kAt + 8)},
                        to[3] = {from[0] + x, from[1], from[2] + z};
            // (what stops him, not only what hides him: a rail, glass or a pipe is seen past)
            if (!q.stops(control, from, to) || q.kind() != GuestRays::kWalls) continue;
            float at[3], n[3];
            q.met(at), q.faces(n);
            w.met(at[0] - from[0], at[2] - from[2], n[0], n[2]);
        }
    }
    return w;
}
// (the log) how far from his middle the nearest thing that stops him is, all round, and where: at a knee, at the height he has
// crouched and at his chest
void traceWalls(const Ctx& c, u32 me) {
    static const bool on = envFlag("MGSTT_POSTURE_LOG");
    static u32 last = 0;
    const u32 control = rd32(game().slot - 4), vi = viRetraceCount();
    if (!on || !GuestRays::surfaces() || !isMem1(control) || vi - last < 6) return;
    last = vi;
    GuestRays q(c);
    const float floor = rdf(me + kAt + 4) - rdf(me + kSettling) - kUnder;
    float nearest[3] = {900, 900, 900};
    int way[3] = {-1, -1, -1};
    constexpr float kHeights[3] = {260, 539, 900};
    for (int h = 0; h < 3; h++)
        for (int k = 0; k < 32; k++) {
            const float a = float(k) * 6.2831853f / 32,
                        from[3] = {rdf(me + kAt), floor + kHeights[h], rdf(me + kAt + 8)},
                        to[3] = {from[0] + std::sin(a) * 900, from[1], from[2] + std::cos(a) * 900};
            float at[3];
            if (!q.stops(control, from, to)) continue;
            q.met(at);
            if (const float far = std::hypot(at[0] - from[0], at[2] - from[2]); far < nearest[h])
                nearest[h] = far, way[h] = k * 128;
        }
    logf("posture", "walls %.0f (%d) %.0f (%d) %.0f (%d) at %.0f %.0f %.0f", nearest[0], way[0], nearest[1], way[1],
         nearest[2], way[2], rdf(me + kAt), rdf(me + kAt + 4), rdf(me + kAt + 8));
}
// The stick walks him crouched: true, and the game is not to see its directions. It is the way he faces that he is carried,
// and not the way he is turning to: while that one is shut he turns where he is
bool walk(Ctx& c, u32 me, int way, const CrouchWalls& walls) {
    const s32 motion = walkMotion();
    static const float fast = rt::envGet("MGSTT_POSTURE_PACE") ? float(atof(rt::envGet("MGSTT_POSTURE_PACE"))) : 1.15f;
    const int off = turnBetween(way, rd16(me + kFacing) & 0xFFF),
              by = std::clamp(off, -CrouchWalls::kTurn, CrouchWalls::kTurn);
    const u16 to = u16((rd16(me + kFacing) + by) & 0xFFF);
    wr16(me + kFacing, to), wr16(me + kTurnTo, to);
    const u32 l = layer(me);
    if (s32(rd32(me + kMotion)) != motion) anim(c, me, motion, 8);
    else if (l && (rd32(l + kLayerFlags) & kOver)) anim(c, me, motion, 0);
    const float pace = walls.open(to) ? 0.6f + 0.4f * std::clamp(float(rd32(me + kPush)) / 180.f, 0.f, 1.f) : 0.f;
    if (const u32 at = layer(me)) wrf(at + kLayerSpeed, 5 * fast * pace);
    return true;
}

// The walls round him as he walks, or has just stopped, after what his last step had no right to is taken back
CrouchWalls wallsKept(const Ctx& c, u32 me) {
    CrouchWalls walls = wallsRound(c, me);
    if (float x, z; s.near > 0 && walls.back(s.near, x, z)) {
        wrf(me + kAt, rdf(me + kAt) + x), wrf(me + kAt + 8, rdf(me + kAt + 8) + z);
        walls = wallsRound(c, me);
    }
    s.near = std::min(walls.nearest(), CrouchWalls::kKeep);
    return walls;
}

}  // namespace

bool postureModern() { return settings::get().posture == 1; }

void postureForget() { s = {}; }

void postureTick(Ctx& c, u32 me) {
    using P = PostureButton;
    const Game& g = game();
    if (!g.whole || !isMem1(me) || rd32(g.slot) != me) return;
    const u32 pad = rd32(me + kPad);
    if (!isMem1(pad) && !isVm(pad)) return;
    const u32 fn = rd32(me + kState), at = fn - g.stand, held = rd32(pad + kPadHeld), pressed = rd32(pad + kPadPressed);
    u32 hi = rd32(g.slot - kStatusHi);
    const u32 lo = rd32(g.slot - kStatusLo);
    traceWalls(c, me);
    const bool walked = fn == g.crouch && s32(rd32(me + kMotion)) == walkMotion();
    if (!postureModern() || !inHand() || codecOpen()) {
        s = {};
        if (walked) anim(c, me, idleMotion(me), 8);
        trace(me, fn, false);
        return;
    }
    const bool down = at == kProne || at == kCrawl || at == kCrawlRound;
    const P::Posture is = fn == g.stand || fn == g.run ? P::kUp
                          : fn == g.crouch             ? P::kLow
                          : down                       ? P::kDown
                                                       : P::kOther;
    const bool was = s.button.held();
    const auto told = s.button.update(held & kButton, viRetraceCount(), is);
    if ((held & kButton) && !was) s.fromDown = is == P::kDown, s.want = P::kOther;
    if (told.to != P::kOther) s.want = told.to, s.wanted = kWant;
    u32 sees = told.mine ? pressed & ~kButton : pressed;

    // getting up from lying, not begun yet: to a crouch
    if (at == kGetsUp && !rd32(me + kFrames) && s.fromDown) wr32(me + kState, g.stand + kRises);

    const bool settled = fn == g.crouch && rd32(me + kFrames) && rdf(me + kSettling) < kSettled;
    // (risen to a crouch the game holds him so until the stick moves: it only does it where he could not lie down)
    s.rose = at == kRises || (s.rose && fn == g.crouch);
    if (s.rose && settled && (hi & kHeldByStage)) wr32(g.slot - kStatusHi, hi &= ~kHeldByStage);
    const bool free = settled && !(hi & kHeldByStage) && rd32(me + kLying) != 1;
    if (s.want != P::kOther && !--s.wanted) s.want = P::kOther;
    if (s.want == P::kUp) {
        if (settled) sees |= kButton;
        else if (is == P::kUp) s.want = P::kOther;
        else if (is == P::kOther && at != kGetsUp && at != kRises && at != kLies) s.want = P::kOther;
    } else if (s.want == P::kDown) {
        if (down || at == kLies || (is == P::kOther && fn != g.crouch))
            s.want = P::kOther;  // (a roll: the game's, to its end)
    }
    if (sees != pressed) wr32(pad + kPadPressed, sees);

    bool walks = false;
    // (crouched the game takes him against a wall at any angle, as the stick could do nothing else: walking, only squarely)
    const u32 square = rd32(me + kSquare);
    s.pushes = free && square == 0 && (held & kPadDirections) ? s.pushes + 1 : 0;
    if (free && !(lo & kFirstPerson) && !(hi & kInBox) && !rd32(me + kAction) && s.pushes < kPushes) {
        const s32 way = s32(rd32(me + kWay));
        if (s.want == P::kDown) {
            wr32(pad + kPadHeld, held | kOneDirection);
            wr32(me + kWay, rd16(me + kFacing) & 0xFFF), wr32(me + kSquare, ~0u);
        } else if ((held & kPadDirections) && way >= 0 && !(sees & kButton)) {
            const CrouchWalls walls = wallsKept(c, me);
            const int to = walls.past(way & 0xFFF);
            if (to >= 0) walks = walk(c, me, to, walls);
            s.still = 0;
            trace(me, fn, walks, to < 0 ? 2 : to != (way & 0xFFF));
            wr32(pad + kPadHeld, held & ~kPadDirections);
        } else if (s.near > 0 && ++s.still <= kStops) wallsKept(c, me);
        else s.near = 0;
    } else s.near = 0;
    if (walked && !walks && fn == g.crouch && rd32(me + kLying) != 1) {
        // (the step he was in goes on under the one he stands still in, for the frames from one to the other: not into a wall)
        if (const u32 step = layer(me); step && !wallsRound(c, me).open(rd16(me + kFacing) & 0xFFF))
            wrf(step + kLayerSpeed, 0);
        anim(c, me, idleMotion(me), 8);
    }
    trace(me, rd32(me + kState), walks);
}

}  // namespace rt
