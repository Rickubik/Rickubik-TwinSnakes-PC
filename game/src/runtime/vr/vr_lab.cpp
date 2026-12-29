// VR Missions, test runs only (MGSTT_DEV=1, MGSTT_VR_LAB=1): a board in the port's guest memory that the program testing the
// game reads and writes (big endian words). It asks for missions, holds the controller as the game's own hardware reads
// it, and shows how the mission goes. Nothing here changes a rule of a mission but `ghost` and the deeds, for a first look at a place
// and at how a mission ends.
#include "vr_player.h"

#include <chrono>
#include <cmath>
#include <thread>

#include "../hw/gx_fifo.h"

namespace rt::vr {
namespace {

// what the tester writes
constexpr u32 kMagic = 0x56524C42;  // 'VRLB'
constexpr u32 kAsk = 0x08, kAskStage = 0x0C, kAskVariant = 0x10, kAsked = 0x14,
              kFlags = 0x18;  // kAsk: a new number, the mission (stage 0: the title)
constexpr u32 kStep = 0x1C, kUntil = 0x20;  // kStep: the game goes up to frame kUntil and waits for the tester there
constexpr u32
    kPlayer = 0x24,
    kMotion =
        0x28;  // who plays, + 1; a motion for his body to take, + 1 (0 once it has); over 16 bits, for that soldier's
constexpr u32 kWhose = 0x3C;  // the camera at kEye: on him, or on that soldier (1 the first)
constexpr u32 kPeek = 0x38, kPeeked = 0x2040;  // an address of the game's paged memory, and 16 words from there
constexpr u32 kEye = 0x2C;  // a camera on him: where from (three floats, from him), when the first word is not 0
constexpr u32 kDo =
    0x2600;  // a number, that number once done, what (Deed), from where, to where (three floats each), weapon (for a place: whose, 0 him, 1 the first soldier), size or reach, life
enum Deed : u32 {
    kShoots = 1,
    kBlows = 2,
    kPuts = 3,
    kSays = 4
};  // (kSays: a command of the game's script language, its bytes at kSaid)
constexpr u32 kSaid = 0x2640;
constexpr u32 kPadOn = 0x40, kPadButtons = 0x44, kPadSticks = 0x48, kPadTriggers = 0x4C;
enum Flag : u32 { kGhost = 1, kNoBrief = 2 };
// what it reads
constexpr u32 kState = 0x80, kTargets = 0x200, kGuards = 0x1000, kProgram = 0x1800, kView = 0x2000, kPowers = 0x2080,
              kTouches = 0x2100;

u32 s_title = 0;

void words(u32 at, std::initializer_list<u32> v) {
    for (u32 x : v) wr32(at, x), at += 4;
}

// The game's own bullet, explosion, or him in a place: for seeing how a mission ends without playing it through
void deeds(Guest& g) {
    const u32 d = kBoardAt + kDo, n = rd32(d);
    if (n == rd32(d + 4) || !snake() || (stageHere() && now.phase != Phase::Run)) return;
    wr32(d + 4, n);
    float from[3], to[3];
    for (u32 i = 0; i < 3; i++) from[i] = rdf(d + 12 + 4 * i), to[i] = rdf(d + 24 + 4 * i);
    const u32 weapon = rd32(d + 36), size = rd32(d + 40), life = rd32(d + 44),
              at = g.floats({from[0], from[1], from[2], 1});
    if (rd32(d + 8) == kShoots) shotFrom(g, from, to, size, life, weapon);
    if (rd32(d + 8) == kBlows)
        targetsBlast(at, size, weapon), g.call(A.blast, {at, 3, size, size, life, 10, weapon, 0});
    if (rd32(d + 8) == kSays) {
        std::string cmd;
        for (u32 i = 0; i < std::min(size, 120u); i++) cmd += char(rd8(kBoardAt + kSaid + i));
        runCommand(g, cmd);
    }
    const u32 man = weapon ? rd32(kBoardAt + kGuards + 4 + 32 * (weapon - 1)) : 0;
    if (rd32(d + 8) == kPuts && (!weapon || inRam(man)))
        g.call(A.controlPut, {weapon ? man + kSoldierPos : work() + kControl, at, 0});
}

}  // namespace

bool lab() {
    static const bool on = envFlag("MGSTT_VR_LAB");
    return on;
}

// MGSTT_VR_LAB_HZ=<retraces a second>: the whole game faster (its clock counts its own frames), without sound
void labRate() {
    static const int hz = rt::envGet("MGSTT_VR_LAB_HZ") ? atoi(rt::envGet("MGSTT_VR_LAB_HZ")) : 0;
    if (hz < 60 || std::fabs(viRate() - hz) < 1) return;
    viSetRate(hz);
    setAudioSpeed(hz / 60., true);
    setDvdBoost(hz / 60.);
}

void labFrame(Guest& g) {
    const u32 b = kBoardAt;
    if (gameInTitle() || stageHere()) labRate();
    if (rd32(b) != kMagic) words(b, {kMagic, 1});
    s_title = gameInTitle() ? s_title + 1 : 0;
    const int here = stageHere();
    const u32 ask = rd32(b + kAsk), r = record(), a = snake();
    // a mission asked for: from the title once it is up, or from another mission in play
    if (ask != rd32(b + kAsked) && (s_title > 90 || (here && a && now.phase != Phase::Wait)) && !rd32(A.stageRequest) &&
        !g.call(A.stageBusy)) {
        if (here) {
            layFree(g, now.layout);
            hold(false);
            now.phase = Phase::Wait;
        }
        if (const u32 stage = rd32(b + kAskStage)) loadMission(g, int(stage), int(rd32(b + kAskVariant)));
        else loadTitle(g);
        wr32(b + kAsked, ask);
    }
    if (const u32 m = rd32(b + kMotion); m && a) {
        const u32 body = m >> 16 ? bodyOf(rd32(b + kGuards + 4 + 32 * ((m >> 16) - 1))) : a;
        if (body) g.callWithStack(A.motionSet, {body, 0, (m & 0xFFFF) - 1, 0, 0, 0xFFFFF, 0}, {});
        wr32(b + kMotion, 0);
    }
    if (r && a) deeds(g);  // (in the story too)
    const u32 flags = rd32(b + kFlags);
    if ((flags & kGhost) && r && here) ws16(rd32(A.items) + 16, 1), ws16(r + kItemNow, 8);  // the stealth suit on
    float p[3] = {};
    snakePos(p);
    words(b + kState, {now.frames,
                       u32(now.phase),
                       u32(now.stage),
                       u32(now.variant),
                       now.timer,
                       u32(now.why),
                       now.lastTime,
                       r ? rd16(r + kAlertPhase) : 0u,
                       u32(now.targets),
                       u32(now.targetsLeft),
                       now.goalOpen,
                       u32(guardsUp()),
                       r ? u32(rs16(r + kLife)) : 0u,
                       r ? u32(rs16(r + kLifeFull)) : 0u,
                       a,
                       fbits(p[0]),
                       fbits(p[1]),
                       fbits(p[2]),
                       a ? u32(rs16(a + kSnakeFacing) & 4095) : 0u,
                       r ? u32(rs16(r + kWeaponNow)) : 0u,
                       r ? u32(rs16(r + kItemNow)) : 0u,
                       rd32(A.pauseMask),
                       now.briefStep,
                       now.endStep,
                       now.menuState,
                       now.page,
                       now.pageRow,
                       u32(here),
                       now.song,
                       now.songHandle,
                       now.wallList,
                       rd32(A.firstPerson),
                       u32(now.seenByBeam),
                       now.runTime,
                       fbits(now.camEye[0]),
                       fbits(now.camEye[1]),
                       fbits(now.camEye[2]),
                       fbits(now.camAt[0]),
                       fbits(now.camAt[1]),
                       fbits(now.camAt[2]),
                       u32(gameInTitle()),
                       now.menuSeen && now.frames - now.menuSeen <= 2 ? now.menuAt : 0u});
    for (int i = 0; i < now.targets; i++) {
        const TargetNow& t = now.target[i];
        words(b + kTargets + 32 * u32(i),
              {fbits(t.at[0]), fbits(t.at[1]), fbits(t.at[2]), u32(t.life), u32(t.up), u32(t.shown), t.prop, 0});
    }
    u32 n = 0;
    eachActor([&](u32 s) {
        if (rd32(s + 4) != A.soldierAct || n >= 32) return;
        words(b + kGuards + 4 + 32 * n++,
              {s, rd32(s + kSoldierPos), rd32(s + kSoldierPos + 4), rd32(s + kSoldierPos + 8), rd32(s + kSoldierState),
               manOf(s) < 0 ? 0u : u32(now.script.man[manOf(s)].life), 0, 0});
    });
    wr32(b + kGuards, n);
    // the mission's program: its goal, the zones' people, then its variables
    const ScriptNow& q = now.script;
    words(b + kProgram,
          {u32(q.goal.made), u32(q.goal.waits), u32(q.goal.count), u32(q.goal.need), u32(q.goal.kind),
           u32(q.goal.stopped), fbits(q.goal.at[0]), fbits(q.goal.at[1]), fbits(q.goal.at[2]), u32(scriptGoalOpen()),
           u32(q.returned), u32(q.held), u32(q.traps), u32(q.clues), u32(q.ticks), fbits(now.lowest)});
    for (u32 i = 0; i < u32(kMaxMen); i++) {
        const auto& m = q.man[i];
        words(b + kProgram + 0x40 + 32 * i,
              {m.name, m.actor,
               u32(m.gone) | u32(m.ask) << 1 | u32(m.out) << 2 | u32(m.hide) << 3 | u32(m.told) << 4 | u32(m.move) << 5,
               u32(m.route), u32(m.look), u32(m.trait), u32(m.wait), m.proc});
    }
    for (u32 i = 0; i < u32(kMaxClues); i++) {
        const auto& c = q.clue[i];
        words(b + kProgram + 0x140 + 32 * i, {c.name, fbits(c.at[0]), fbits(c.at[1]), fbits(c.at[2]),
                                              u32(c.on) | u32(c.done) << 1, u32(c.seen), u32(c.ticks), 0});
    }
    for (u32 i = 0; i < u32(kMaxVars); i++) words(b + kProgram + 0x500 + 8 * i, {q.var[i].id, u32(q.var[i].v)});
    // where the stick's up points, and the first person view's eye and point
    words(b + kView, {u32(now.padTurn), fbits(q.eye[0]), fbits(q.eye[1]), fbits(q.eye[2]), fbits(q.look[0]),
                      fbits(q.look[1]), fbits(q.look[2])});
    const PowersNow& w = now.powers;
    words(b + kPowers,
          {u32(now.player), u32(now.act), now.shots, now.ricochets, u32(w.rounds), u32(w.reload), u32(s32(w.will)),
           w.held, u32(w.heldFor), u32(w.hidden), fbits(w.lift), fbits(w.glide), u32(w.falls), now.stopped});
    if (const u32 at = rd32(b + kPeek); at >= kVmBase && at < kVmBase + kVmSize - 64)
        for (u32 i = 0; i < 64; i += 4) wr32(b + kPeeked + i, rd32(at + i));
    const auto since = std::chrono::steady_clock::now();
    while (rd32(b + kStep) && s32(rd32(b + kUntil) - now.frames) <= 0) {
        std::this_thread::sleep_for(std::chrono::microseconds(200));
        if (std::chrono::steady_clock::now() - since > std::chrono::seconds(60)) wr32(b + kStep, 0);  // (he is gone)
    }
}

// what touched a target: how many so far, then the last 16 (frame, target, by what, kinds, the toucher's middle and half, its flags, the target's)
void labTouched(u32 i, u32 how, u32 by, u32 me) {
    const u32 at = kBoardAt + kTouches, n = rd32(at);
    wr32(at, n + 1);
    const u32 w = at + 16 + 64 * (n % 16);
    words(w, {now.frames, i, how, rd32(me + 0x9C)});
    for (u32 k = 0; k < 3; k++)
        wr32(w + 16 + 4 * k, rd32(by + 0x50 + 4 * k)), wr32(w + 32 + 4 * k, rd32(by + 0x70 + 4 * k));
    words(w + 48, {rd32(by + 4), rd32(me + 4), rd32(me + 0x90), by});
}

bool labCamera(const float* him, float* eye, float* at) {
    if (!lab() || rd32(kBoardAt) != kMagic || !rd32(kBoardAt + kEye)) return false;
    const u32 who = rd32(kBoardAt + kWhose), man = who ? rd32(kBoardAt + kGuards + 4 + 32 * (who - 1)) : 0;
    for (u32 i = 0; i < 3; i++)
        at[i] = man ? rdf(man + kSoldierPos + 4 * i) : him[i], eye[i] = at[i] + rdf(kBoardAt + kEye + 4 * i);
    return true;
}

u32 labPlayer() { return rd32(kBoardAt) == kMagic ? rd32(kBoardAt + kPlayer) : 0; }

void labBlast(const float* at, u32 reach, u32 weapon) {
    logf("vr", "lab: explosion of %u, reach %u, at %.0f %.0f %.0f", weapon, reach, at[0], at[1], at[2]);
}

// The controller as the game's serial interface reads it (hw.cpp)
bool labPad(int port, PadState& p) {
    if (port || !lab() || rd32(kBoardAt) != kMagic || !rd32(kBoardAt + kPadOn)) return false;
    const u32 sticks = rd32(kBoardAt + kPadSticks), triggers = rd32(kBoardAt + kPadTriggers);
    p.connected = true;
    p.buttons = u16(0x0080 | rd32(kBoardAt + kPadButtons));
    p.stickX = u8(sticks >> 24), p.stickY = u8(sticks >> 16), p.substickX = u8(sticks >> 8), p.substickY = u8(sticks);
    p.triggerL = u8(triggers >> 8), p.triggerR = u8(triggers);
    return true;
}

}  // namespace rt::vr
