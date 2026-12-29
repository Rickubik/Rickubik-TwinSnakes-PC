// VR Missions: who plays them (see vr_core.h). Snake; in the NINJA missions the Ninja, as on the PlayStation.
//
// Everyone in the game with Snake's skeleton can stand in his place: another player is an outfit of Snake's more, his pack
// with the body, the things and the motions of the other one (vr_stage.cpp). The game goes on moving Snake; each motion it
// sets on his body becomes the player's own as it is set. What only the player can do is here.
#include "vr_player.h"

#include <algorithm>
#include <cstring>

namespace rt::vr {
namespace {

constexpr u32 kSword = 0xDEB3A9, kRevolver = 0x938C48;
constexpr u32 kMotionNow = 0x358;  // in Snake's actor: the number of the motion he is in, as the game set it

// --- the motions --------------------------------------------------------------------------
// A motion archive ('aRAM'): +4 joints, +8 how many motions, +C where they start; from +10 a pair each, its place and its
// size. The game makes the places addresses as it loads it (and the size the block's first word), and so it does with a
// place at +10 of each block. What goes with a motion (its sounds) is in another file, by its number: +4 how many, from
// +20 16 bytes each. A player's own motions go in the port's memory, after a copy of Snake's tables
constexpr u32 kMovesAt = kMovesRoom, kMovesEnd = kMovesRoom + kMovesRoomSize;
constexpr u32 kMagic = 0x6152414D, kPlayerEvents = 0x54;

// (the game keeps Snake's in its paged memory: read a word at a time)
bool inGame(u32 a) { return inRam(a) || (a >= kVmBase && a < kVmBase + kVmSize); }
void copyWords(u32 to, u32 from, u32 bytes) {
    for (u32 i = 0; i < bytes; i += 4) wr32(to + i, rd32(from + i));
}
u32 word(const std::vector<u8>& d, size_t at) {
    return at + 4 <= d.size() ? u32(d[at]) << 24 | u32(d[at + 1]) << 16 | u32(d[at + 2]) << 8 | d[at + 3] : 0;
}

// The steps of those that have them, as the game's own motions carry theirs: which of his, at what ticks of it each foot
// comes down, and the kind of step (Snake's own walk and run)
struct Steps {
    int who, own;
    u32 left, right, one, other;
};
constexpr Steps kSteps[] = {{kOcelot, 3, 5, 125, 0x00030310, 0x00020314}, {kOcelot, 4, 5, 125, 0x00030310, 0x00020314}};

// his motion archive is Snake's with the player's after it. False: not yet
bool movesReady() {
    const u32 body = snake(), play = body ? rd32(body + 4) : 0;
    if (!inRam(play)) return false;
    const u32 at = rd32(play);
    if (at == kMovesAt) return now.ownMotions != 0;
    const Moves moves = outfitMoves(now.player);
    if (!moves || moves->empty() || !inGame(at) || rd32(at) != kMagic) return false;
    const u32 had = rd32(at + 8);
    u32 more = 0;
    for (const auto& a : *moves) more += word(a, 0) == kMagic && word(a, 4) == rd32(at + 4) ? word(a, 8) : 0;
    const u32 events = kMovesAt + ((16 + 8 * (had + more) + 31) & ~31u);
    u32 to = events + ((32 + 16 * (had + more) + 31) & ~31u), k = had;
    copyWords(kMovesAt, at, 16 + 8 * had);
    for (const auto& a : *moves) {
        if (word(a, 0) != kMagic || word(a, 4) != rd32(at + 4)) continue;
        const u32 start = word(a, 12), n = word(a, 8);
        if (start >= a.size() || to + a.size() > kMovesEnd)
            return logf("vr", "no room for the player's motions"), false;
        memcpy(hp(to), a.data() + start, a.size() - start);
        for (u32 i = 0; i < n; i++, k++) {
            const u32 block = to + word(a, 16 + 8 * i);
            wr32(kMovesAt + 16 + 8 * k, block), wr32(kMovesAt + 20 + 8 * k, rd32(block));
            wr32(block + 16, rd32(block + 16) + block);
        }
        to = (to + u32(a.size() - start) + 31) & ~31u;
    }
    wr32(kMovesAt + 8, k);
    if (const u32 e = rd32(play + kPlayerEvents); inRam(e) && inGame(rd32(e + 12))) {
        const u32 from = rd32(e + 12), n = std::min(rd32(from + 4), had);
        memset(hp(events), 0, 32 + 16 * size_t(k));
        copyWords(events, from, 32 + 16 * n);
        // the port's own entries: +4 where: how many kinds, two words each; then when and which (400 + it), and FFFF0000
        to = (to + 31) & ~31u;
        for (const Steps& s : kSteps) {
            if (s.who != now.player || had + u32(s.own) >= k) continue;
            u32 at = to;
            for (u32 w : {2u, s.one, 0x000A0000u, s.other, 0x000A0000u, s.left << 16 | 0x400, s.right << 16 | 0x401,
                          0xFFFF0000u})
                wr32(at, w), at += 4;
            wr32(events + 32 + 16 * (had + u32(s.own)) + 4, to);
            to = at;
        }
        wr32(events + 4, k), wr32(e + 12, events);
    }
    wr32(play, kMovesAt);
    now.ownMotions = had;
    logf("vr", "%s: %u motions of his own after Snake's %u, %.1f MB", kOutfitNames[now.player - 1], k - had, had,
         double(to - kMovesAt) / 1e6);
    return true;
}

// A player's own motions in place of Snake's: standing, walking, running, crouching; hurt, on his guard after it, dying
struct Swap {
    int snake, own;
};
constexpr Swap kFox[] = {{0, 0},   {140, 0}, {142, 10}, {143, 2}, {141, 26}, {11, 23},
                         {12, 24}, {23, 1},  {13, 42},  {17, 10}, {18, 2},   {5, 26}};
constexpr Swap kGunslinger[] = {{0, 2}, {140, 2}, {18, 3}, {143, 3}, {11, 9}, {12, 10}, {23, 0}};
constexpr Swap kPsychic[] = {{0, 77},   {140, 77}, {17, 80}, {142, 80}, {18, 80},
                             {143, 80}, {11, 94},  {12, 95}, {23, 77},  {13, 96}};
int ownMotion(int index) {
    const auto in = [&](const auto& table) {
        for (const Swap& s : table)
            if (s.snake == index) return s.own;
        return -1;
    };
    return now.player == kNinja    ? in(kFox)
           : now.player == kOcelot ? in(kGunslinger)
           : now.player == kMantis ? in(kPsychic)
                                   : -1;
}

// --- what he hits ---------------------------------------------------------------------------
// One of the game's targets of the attacking kind, for this frame alone, as its own punches are: whoever it touches loses
// that much life, or is knocked out
constexpr u32 kBlows = kPeopleAt + 0x100, kBlowBytes = 256;  // eight: the target, then what it does (at +C0)
}  // namespace

// (the marks: 1 << 17 is a blast's, which nobody gets up from; 0x800000 a fist's)
void blow(Guest& g, const float* at, const float* half, int life, int faint, const float* force) {
    const u32 t = kBlows + kBlowBytes * (now.blows++ % 8), d = t + 0xC0, v = d + 0x20;
    for (u32 i = 0; i < kBlowBytes; i += 4) wr32(t + i, 0);
    place(half, v), place(force, v + 16);
    wrf(v + 12, 0);
    const u32 none = g.floats({0, 0, 0, 1});
    g.call(A.tgtInit, {t, 0x01000000, 0, 2, v, none});
    g.call(A.tgtMask, {t, 0, life ? 0x10000000u : 0x200u, life ? 1u << 17 : 0x800000u});
    for (u32 i = 0; i < 3; i++) wrf(t + 0x50 + 4 * i, at[i]);
    wr32(t + 8, rd32(A.mapNow));
    g.call(A.tgtHit, {t, d, 3, 255, u32(faint), u32(life), v + 16});
    g.call(A.tgtCall, {t, kHostFnAt + 4, 0});
    g.call(A.tgtAdd, {t});
}
bool blowOf(u32 target) {
    return target >= kBlows && target < kBlows + 8 * kBlowBytes && rd32(target + 0x90) == 0x10000000u;
}

namespace {

// --- the Ninja --------------------------------------------------------------------------------
// As on the PlayStation: circle held, the sword goes round and stops what comes from the front; let go, a cut (on his way: a
// cut as he runs). Square: with the stick, a leap over with the blade out; without, a kick that kills whoever is close.
// Cross: a jump, and a shock where he lands. R1 held: a field around him that takes his own life as it goes
struct Move {
    int motion;
    float pace;  // how much faster than it was made: on the PlayStation a cut takes half a second
    int from, to, again, until;  // when it cuts, by the motion's own clock (two spells of it)
    int over;  // and when he is free again
    u32 sound;
};
constexpr Move kMoves[] = {{},
                           {13, 1.5f, 0, 0, 0, 0, 0, 0},
                           {12, 1.9f, 45, 160, 280, 360, 350, 210},
                           {11, 1.6f, 60, 230, 0, 0, 385, 210},
                           {3, 1.6f, 60, 330, 0, 0, 385, 210},
                           {21, 1.6f, 110, 250, 0, 0, 350, 210},
                           {33, 1.6f, 90, 330, 0, 0, 600, 209},
                           {32, 1, 0, 0, 0, 0, 0, 198}};
constexpr int kDeflects[] = {13, 14, 15};
// The jump, as the PlayStation's: the motion takes him up, 96 a tick of its on, and then he comes down 96 a tick faster
// each tick, on whatever is there (its ticks are two of these frames)
constexpr float kDownPull = 24, kJumpOn = 48;
constexpr int kJumpTop = 330, kJumpDown = 490;  // the motion's clock: he is as high as he goes, he is back on the floor
constexpr u32 kTurnedAway = 211, kBurst = 208;
constexpr u32 kGhostsOn = kPeopleAt + 0x40;  // the game's own: his images left behind as he darts
constexpr float kGrip[3] = {10, -75, 0}, kPoint[3] = {10, -75, -930};

}  // namespace
void actBegin(Guest& g, s32 act) {
    now.act = act, now.actStep = 0;
    now.air = 0, now.airFall = 0;  // (the fall he was lost in, before the mission began again, is not to go on)
    g.call(A.snakeState, {work(), kHostFnAt + 16});
}
void actEnds(Guest* g) {
    now.act = kFree, now.bladeOut = false;
    pace(1);
    if (now.player == kNinja) wr32(kGhostsOn, 0), soundStop(kNinjaSounds, 198);
    if (g) g->call(A.snakeState, {work(), A.snakeStand});
}
bool standsFree() {
    const u32 fn = rd32(work() + kStateFn);
    return fn == A.snakeStand || fn == A.snakeWalk;
}
namespace {

// the blade's way since the last frame, as a box
void bladeCuts(Guest& g) {
    float a[3], b[3], at[3], half[3];
    onBone(kRightHand, kGrip, a), onBone(kRightHand, kPoint, b);
    for (int i = 0; i < 3; i++) {
        float lo = std::min(a[i], b[i]), hi = std::max(a[i], b[i]);
        if (now.bladeOut) lo = std::min(lo, now.bladeTip[i]), hi = std::max(hi, now.bladeTip[i]);
        at[i] = (lo + hi) / 2, half[i] = std::min(700.f, (hi - lo) / 2 + 60);
    }
    std::copy(b, b + 3, now.bladeTip);
    now.bladeOut = true;
    const float way = float(facing()) * kTurn;
    const float force[3] = {std::sin(way) * 120, 20, std::cos(way) * 120};
    blow(g, at, half, 1000, 0, force);
}

// The field: whoever is within 750 of him dies of it, within 1500 he faints; it takes his own life as it goes
void field(Guest& g) {
    const s32 step = now.actStep++;
    if (step % 5 == 4)
        lifeIs(std::max(1, rs16(snake() + kHurt + kHurtLife) - 1));  // (as much of his whole life as there)
    if (step % 2) return;
    float at[3];
    for (u32 i = 0; i < 3; i++) at[i] = rdf(snake() + kSnakePos + 4 * i);
    const float near[3] = {750, 1000, 750}, far[3] = {1500, 1000, 1500}, force[3] = {0, 100, 0};
    blow(g, at, near, 1000, 0, force);
    blow(g, at, far, 0, 5, force);
    if (step % 48 == 0) sound(kNinjaSounds, kBurst, at);
}

void ninjaState(Guest& g, s32 frame) {
    const Move& m = kMoves[now.act];
    wr32(work() + kMay + 4,
         rd32(work() + kMay + 4) | 0x01006300);  // (as the game's own blows do: nothing else is to begin meanwhile)
    float me[3];
    for (u32 i = 0; i < 3; i++) me[i] = rdf(snake() + kSnakePos + 4 * i);
    if (!frame) {
        wr32(work() + kActName, kPunching);
        ownAnim(g, m.motion, m.pace);
        now.bladeOut = false;
        wr32(kGhostsOn, now.act == kRunCut || now.act == kFlip || now.act == kField);
        now.air = 0;
        if (m.sound) sound(kNinjaSounds, m.sound, me, 1, now.act == kField);
        return;
    }
    const float t = clockNow();
    const bool held = now.padHeld & (now.act == kField ? kPadLook : kPadPunch);
    switch (now.act) {
    case kGuard:
        if (!held) return actBegin(g, kCut);
        if (const int way = stickWay(); way >= 0) {  // (he may turn meanwhile)
            const s32 by = ((way - rs16(work() + kTurnNow) + 2048) & 4095) - 2048;
            faceTo((rs16(work() + kTurnNow) + std::clamp(by, -96, 96)) & 4095);
        }
        if (motionOver() || t > 145) ownAnim(g, kDeflects[++now.actStep % 3], m.pace, 4);
        return;
    case kField:
        if (!held || rs16(record() + kLife) <= 1) break;
        if (motionOver()) ownAnim(g, m.motion, m.pace);
        return field(g);
    default: {
        if ((t >= float(m.from) && t <= float(m.to)) || (m.again && t >= float(m.again) && t <= float(m.until))) {
            if (now.act == kKick) {
                const float way = float(facing()) * kTurn;
                const float at[3] = {me[0] + std::sin(way) * 450, me[1], me[2] + std::cos(way) * 450};
                const float half[3] = {380, 500, 380}, force[3] = {std::sin(way) * 200, 60, std::cos(way) * 200};
                blow(g, at, half, 1000, 0, force);
            } else bladeCuts(g);
        } else now.bladeOut = false;
        if (now.act == kJump && !now.actStep) {
            if (now.air < 2 || !(rd32(work() + kControl + kStands) & kOnFloor)) {
                if (now.air && t > kJumpDown - 25) motionAt(kJumpDown - 25);
                return;
            }
            now.actStep = 1, now.air = 0;  // he is down: the shock
            now.airOut = 14;  // (up on something the motion has not come down yet: its height is not his)
            motionAt(float(kJumpDown));
            const float at[3] = {me[0], me[1] - 500, me[2]};
            const float near[3] = {350, 500, 350}, far[3] = {500, 500, 500}, force[3] = {0, 100, 0};
            blow(g, at, near, 1000, 0, force);
            blow(g, at, far, 0, 8, force);
            sound(kNinjaSounds, m.sound + 1, me);
        }
        if (!motionOver() && t < float(m.over)) return;
    }
    }
    actEnds(&g);
}

void ninjaFrame(Guest& g) {
    const u32 box = snake() + kHitBox, hurt = snake() + kHurt;
    // what comes from the front goes no further than the blade
    if ((now.act == kGuard || now.bladeOut) && (rd32(box + 0x9C) & 1)) {
        const float way = float(facing()) * kTurn;
        if (rdf(hurt) * std::sin(way) + rdf(hurt + 8) * std::cos(way) < 0) {
            ws16(hurt + kHurtLife, rs16(hurt + kHurtLife) + rs16(hurt + 0x14));
            ws16(hurt + 0x14, 0), ws16(hurt + 0x16, 0);
            for (u32 i = 0; i < 4; i++) wrf(hurt + 4 * i, i == 3), wr32(box + 0x90 + 4 * i, 0);
            now.stopped++;
            sound(kNinjaSounds, kTurnedAway);
        }
    }
    if (now.powers.wait) now.powers.wait--;
    if (now.powers.drawn && !--now.powers.drawn) upperAnim(g, ~0u);
    if (now.act != kFree || !standsFree()) return;
    const int way = stickWay();
    if ((now.padPressed & kPadPunch) && way >= 0 && rd32(work() + kStateFn) == A.snakeWalk) return actBegin(g, kRunCut);
    if (now.padHeld & kPadPunch) return actBegin(g, kGuard);
    if (now.padPressed & kPadShoot) {
        if (way < 0 && !ninjaMission(mission()) && !enemyNear(1500)) return powersCannon(g);
        if (way >= 0) faceTo(way);
        return actBegin(g, way >= 0 ? kFlip : kKick);
    }
    if (now.padPressed & kPadCrouch) {
        if (way >= 0) faceTo(way);
        return actBegin(g, kJump);
    }
    if ((now.padHeld & kPadLook) && rs16(record() + kLife) > 1) return actBegin(g, kField);
}

}  // namespace

// Snake's turn is about to begin: what is the player's own is taken from the pad's words
void playerPad() {
    now.padHeld = now.padPressed = 0;
    if (now.player == kSnakeHimself || now.phase == Phase::Idle || now.phase == Phase::Wait || !snake()) return;
    // (his empty hands' buttons: with something of the game's in them they are the game's)
    const bool his = ninjaMission(mission()) || powersGo();
    const u32 mine = !his ? 0 : now.player == kOcelot ? u32(kPadShoot) : kPadShoot | kPadPunch | kPadCrouch | kPadLook;
    constexpr u32 kAll = kPadShoot | kPadPunch | kPadCrouch | kPadLook;
    const u32 pad = rd32(work() + kPad);
    if (!inGame(pad)) return;
    const u32 held = rd32(pad + kHeld), pressed = rd32(pad + kPressed);
    if (now.phase == Phase::Run && !paused() && his)
        now.padHeld = held & kAll, now.padPressed = pressed & kAll & ~now.padLast;
    now.padLast = held & kAll;
    if (now.phase == Phase::Run) wr32(pad + kHeld, held & ~mine), wr32(pad + kPressed, pressed & ~mine);
}

void hostPlayerState(Ctx& c) {
    const s32 frame = s32(c.r[4]);
    Guest g(c);
    if (now.act == kFloat || now.act == kLowWalk) powersState(g, frame);
    else if (now.act != kFree) ninjaState(g, frame);
    else g.call(A.snakeState, {work(), A.snakeStand});
}

bool otherPlayer() { return on() && now.player != kSnakeHimself && now.phase != Phase::Idle; }

bool ninjaMission(const Mission* q) { return q && q->group == "NINJA"; }

int playerFor(const Mission* q) {
    if (lab())
        if (const u32 as = labPlayer()) return int(as) - 1;
    return ninjaMission(q) ? kNinja : now.chosen;
}

// the game sets a motion of an object's: (object, layer, motion, ...)
void playerMotion(Ctx& c) {
    static const bool say = lab() && envFlag("MGSTT_VR_MOTIONS");
    if (say && c.r[3] == snake())
        logf("vr", "motion: layer %d, %d, %08X %08X %08X %08X %08X, stack %08X", s32(c.r[4]), s32(c.r[5]), c.r[6],
             c.r[7], c.r[8], c.r[9], c.r[10], rd32(c.r[1] + 8));
    if (now.player == kSnakeHimself || c.r[3] != snake() || s32(c.r[5]) < 0 || c.r[4] || !now.ownMotions) return;
    now.asked = s32(c.r[5]);
    if (now.asked == 11 || now.asked == 12 || now.asked == 13) now.cry = now.asked == 13 ? 2 : 1;
    if (const int own = ownMotion(now.asked); own >= 0) c.r[5] = now.ownMotions + u32(own);
}

// the Ninja's images are made of his body's model, which here has the name of Snake's
void playerModel(Ctx& c) {
    if (now.player == kNinja && c.r[4] == 0xF3A0E7) c.r[4] = 0xF7A622;
}

// Onto what he jumps at. His jump goes 2088 up and is there for a few frames only: pressed to a platform as high as that he
// was let through too late, slid down along it and never got up. With a wall before him and a floor on top of it that he
// can reach, he stays up there, and goes on, until he is over it
constexpr float kClimbMost = 2350, kLedgeNear = 560, kUpOn = 700;
constexpr int kClimbFrames = 44;
int s_climb = 0;  // frames he has been at it, 0 not
float s_ledge = 0;
bool lineMet(Guest& g, const float (&a)[3], const float (&b)[3], u32 what, float* where = nullptr) {
    if (!g.call(A.lineCheck,
                {rd32(A.mapNow), g.floats({a[0], a[1], a[2], 1}), g.floats({b[0], b[1], b[2], 1}), what, 68, 68}))
        return false;
    if (!where) return true;
    const u32 p = g.floats({0, 0, 0, 1});
    g.call(A.linePoint, {p});
    for (u32 i = 0; i < 3; i++) where[i] = a[i] + rdf(p + 4 * i);
    return true;
}
constexpr u32 kWalls = 5, kAll = 15;
bool wallBefore(Guest& g, u32 control, float feet) {
    const float way = float(facing()) * kTurn, x = rdf(control), z = rdf(control + 8);
    return lineMet(g, {x, feet + 80, z}, {x + std::sin(way) * kLedgeNear, feet + 80, z + std::cos(way) * kLedgeNear},
                   kWalls);
}
bool ledge(Guest& g, u32 control, float feet) {
    if (!wallBefore(g, control, feet)) return false;
    const float way = float(facing()) * kTurn, dx = std::sin(way), dz = std::cos(way), x = rdf(control),
                z = rdf(control + 8), high = now.airFrom + kClimbMost + 60;
    for (const float far : {520.f, 700.f, 900.f}) {
        float at[3];
        if (!lineMet(g, {x + dx * far, high, z + dz * far}, {x + dx * far, feet + 40, z + dz * far}, kAll, at) ||
            at[1] > now.airFrom + kClimbMost)
            continue;
        if (lineMet(g, {x, at[1] + 500, z}, {x + dx * far, at[1] + 500, z + dz * far}, kWalls))
            continue;  // (no room to stand there)
        s_ledge = at[1];
        return true;
    }
    return false;
}

// The game is about to move a body and to look for the floor under it: a jump of the player's goes its own way. The
// motion's own height becomes his feet's, for the game to know where he is
void playerControl(Ctx& c, u32 control) {
    if (now.player == kSnakeHimself || !snake() || control != work() + kControl || powersControl(control)) return;
    const float up = rdf(control + kMiddle) - kStandingMiddle, t = clockNow();
    if (now.act != kJump ||
        rd32(work() + kStateFn) != kHostFnAt + 16) {  // hit up there: what is left of the motion's height
        if (now.act == kJump && !now.actStep) now.airOut = 14;
        if (now.airOut && now.airOut-- && up > 150) wrf(control + kMiddle, kStandingMiddle);
        return;
    }
    if (now.actStep) {  // down, and the motion with him: not a step longer than those of the air
        const float x = rdf(control + kPace), z = rdf(control + kPace + 8), far = std::sqrt(x * x + z * z);
        if (far > kJumpOn) wrf(control + kPace, x * kJumpOn / far), wrf(control + kPace + 8, z * kJumpOn / far);
        if (up > 200) wrf(control + kMiddle, kStandingMiddle);
        return;
    }
    float feet = rdf(control + kFeet);
    if (!now.air) {
        if (up <= 0 || t < 60) return;
        now.air = 1, now.airFrom = feet, now.airFall = 0;
        s_climb = 0;
    }
    if (now.air == 1 && t >= kJumpTop) now.air = 2;
    // up on what he jumped at, with his feet on it: there he stays, the rest of the motion's way up would carry him over it
    if ((rd32(control + kStands) & kOnFloor) && feet > now.airFrom + kUpOn && now.airFrom + up < feet + 100)
        now.air = 2, s_climb = 0;
    if (now.air == 1) feet = std::max(feet, now.airFrom + up);
    else if (!s_climb) now.airFall += kDownPull, feet -= now.airFall;
    if (Guest g(c); s_climb || (t > 150 && now.airFall < 200 && ledge(g, control, feet))) {
        if (!s_climb && lab()) logf("vr", "lab: up onto %.0f from %.0f, his feet at %.0f", s_ledge, now.airFrom, feet);
        const bool over = feet > s_ledge && !wallBefore(g, control, feet);
        s_climb++;
        if (over ? s_climb > 14 : s_climb > kClimbFrames)
            s_climb = 0, now.air = 2, now.airFall = 0;  // (over it, or it was not to be)
        else {
            feet = std::max(feet, std::min(feet + 96, s_ledge + 60)), now.airFall = 0;
            if (over && s_climb < 6) s_climb = 6;
        }
    }
    const float way = float(facing()) * kTurn;
    wrf(control + kPace, std::sin(way) * kJumpOn), wrf(control + kPace + 4, 0),
        wrf(control + kPace + 8, std::cos(way) * kJumpOn);
    wrf(control + kFeet, feet), wrf(control + kMiddle, kStandingMiddle);
}

// The player's own actor among the game's: it is made with the stage and goes with it
void hostPlayerAct(Ctx& c) {
    Guest g(c);
    if (movesReady() && !now.playerSet) {  // the motion he is in is set again, now as the player's
        now.playerSet = true;
        wr32(snake() + kMotionNow, ~0u);
    }
    if (rd32(kPropObj) && handShown()) g.call(A.objFrame, {kPropObj});
}
void playerFrame(Guest& g) {
    if (now.player == kSnakeHimself || !snake() || !now.ownMotions || paused()) return;
    if (static const bool say = lab() && envFlag("MGSTT_VR_MOTIONS"); say) {
        static u32 last = 0;
        if (const u32 fn = rd32(work() + kStateFn); fn != last)
            logf("vr", "state: %08X -> %08X, act %d", last, fn, now.act), last = fn;
    }
    if (now.act != kFree && rd32(work() + kStateFn) != kHostFnAt + 16) actEnds(nullptr);  // (hurt, or falling)
    if (now.player == kNinja) ninjaFrame(g);
    else powersFrame(g);
    now.cry = 0;
}
void hostPlayerDie(Ctx& c) {
    Guest g(c);
    if (rd32(kPropObj)) g.call(A.objFree, {kPropObj});
    wr32(kPropObj, 0);
    now.playerActor = 0;
}

void playerStart(Guest& g) {
    now.ownMotions = 0, now.playerSet = false;
    now.act = 0, now.bladeOut = false, now.asked = -1;
    if (const Moves m = outfitMoves(now.player); !m || m->empty()) now.player = kSnakeHimself;
    if (now.player == kSnakeHimself) return;
    const u32 a = g.call(A.actorNew, {6, 0x2000, 256, 0});
    if (!a) return;
    g.call(A.actorSet, {a, kHostFnAt + 8, kHostFnAt + 12});
    now.playerActor = a;
    for (u32 i = 0; i < 48; i += 4) wr32(kPropObj + i, 0);
    if (const u32 thing = now.player == kNinja ? kSword : now.player == kOcelot ? kRevolver : 0) {
        g.call(A.objMake, {kPropObj, thing, 0x12});
        if (rd32(kPropObj)) g.call(A.objJoin, {kPropObj, snake(), kRightHand});
        else logf("vr", "%s: nothing for his hand", kOutfitNames[now.player - 1]);
    }
    if (now.player == kNinja) {
        wr32(kGhostsOn, 0);
        for (u32 late : {4u, 8u}) g.call(A.ghosts, {snake(), late, kGhostsOn, 1});
    }
}

}  // namespace rt::vr
