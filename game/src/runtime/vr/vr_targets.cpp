// VR Missions: the targets, the infrared sensors and the goal's mark.
//
// A target is one of the game's own hit system (the bullets, blasts and missiles look through its list and call back who
// they touch), drawn by a prop of the stage's script that is moved here along the disc's route. The script's props are
// told apart by where they are born: 100 * their number, 30000 under the ground. A target's structure (192 bytes): +4
// flags, +8 the map, +0C side, +50 middle, +70 half its box, +80 where it was touched, +90 and +94 what touched it (a bit
// per weapon), +9C the kinds of touch (bit 0: damage).
#include "vr_core.h"

#include <algorithm>
#include <cmath>

#include "../../../config/addresses.h"
#include "../gfx/world_paint.h"

namespace rt::vr {
namespace {

constexpr u32 kFlags = 0x02000211;  // the surveillance camera's (02004211), without its turned box
constexpr u32 kPropPos = 336, kPropTurn = 368, kPropYaw = 370, kPropObjects = 400, kPropObject = 32,
              kPropObjectSize = 44;
constexpr int kGoalProp = 99, kBeamProps = 50, kMoreProps = 100, kSetProps = 200,
              kPitProps = 300;  // (the targets' from 50 on go after the goal's)
constexpr float kHidden = 30100.f;
// A blast touches a target whose middle is within its reach (C4: 750), and a glass pane's middle is 1000 above the floor
// the charge lies on. So a pane has more targets: two slabs of its lower half, one before each face, each in four (a
// blast that near reaches no corner of a box 2000 wide).
constexpr int kPaneModel = 6, kPaneModelTurned = 9, kPaneCells = 4;
constexpr float kPaneSlab = 60;
constexpr u32 kWallsKept = kVrArena + 0x40000u,
              kMostWalls = 4096;  // the walls below as the stage has them: how many, 16 bytes each
constexpr int kBarWalls = 160, kPitFloors = 200;  // a program's barriers among them, and the trap doors' floors
constexpr s32 kPitOpen = 80;  // how long one stays open
constexpr u32 kFists = 0x00800000u, kBlasts = 1u << 6 | 1u << 7 | 1u << 9 | 1u << 17;  // (Nikita, Stinger, C4, grenade)
constexpr float kBlast = 2000;
constexpr int kFistModel = 10;

constexpr u32 targetAt(int i) { return kTargetsAt + u32(i) * kTargetBytes; }
constexpr u32 paneAt(int k) { return targetAt(kMaxTargets + k); }
constexpr int kGlassNumber = 4000, kPanesMost = kMaxPanes - kMaxGlass;  // (the last of them are vr_air.cpp's glass)

void panesFree(Guest& g, int i) {
    for (int k = 0; k < now.panes; k++)
        if (now.paneOf[k] == i) g.call(A.tgtFree, {paneAt(k)}), now.paneOf[k] = -1;
}
void targetGone(Guest& g, int i) {
    TargetNow& t = now.target[i];
    if (!t.in) return;
    g.call(A.tgtFree, {targetAt(i)});
    panesFree(g, i);
    t.in = false;
}

void targetDraw(Guest& g, int i, bool seen) {
    const TargetNow& t = now.target[i];
    const float at[3] = {t.at[0], seen ? t.at[1] + mission()->targets[size_t(i)].draw : kHidden, t.at[2]};
    propPut(g, t.prop, at, t.yaw);
}

// The walls of the standing targets, in the stage's collision (the converter lists them at its end, after VRTWMGST): a
// broken target's go out of the way, and are put back for one that comes again
// The stage before may have left its list behind, in memory the game has given to others since: writing there spoiled its
// actors, and the game stopped (155 and 167 one after the other). Ours is in the map in use: its header points into
// itself, and the game's own data, below the heaps, points at it
using addr::kGameData, addr::kHeaps;
bool mapInUse(u32 base) {
    if (base < kHeaps || !inRam(base + 0x40) || rd32(base + 0x28) != base + 0x40) return false;
    for (u32 a = kGameData; a < kHeaps; a += 4)
        if (rd32(a) == base) return true;
    return false;
}
void wallsFind() {
    now.wallList = 0;
    wr32(kWallsKept, 0);
    for (u32 q = kHeaps; q < 0x80000000u + kMem1Mapped - 32; q += 32)
        if (rd32(q) == 0x56525457u && rd32(q + 4) == 0x4D475354u && mapInUse(q - rd32(q + 8))) {
            now.wallList = q;
            break;
        }
    const u32 q = now.wallList;
    if (!q) return;
    const u32 base = q - rd32(q + 8), n = std::min(rd32(q + 12), kMostWalls);
    logf("vr", "stage %d: %u walls of its targets, in the map at %08X", now.stage, n, base);
    for (u32 k = 0; k < n; k++)
        for (u32 j = 0; j < 16; j += 4)
            wr32(kWallsKept + 16 + 16 * k + j, rd32(base + (rd32(q + 16 + 4 * k) & 0xFFFFFFu) + j));
    wr32(kWallsKept, n);
}
void walls(int i, bool in) {
    const u32 q = now.wallList;
    if (!q || rd32(q) != 0x56525457u) return;
    const u32 base = q - rd32(q + 8), n = std::min(rd32(q + 12), rd32(kWallsKept));
    for (u32 k = 0; k < n; k++) {
        const u32 w = rd32(q + 16 + 4 * k);
        if (int(w >> 24) != i) continue;
        for (u32 j = 0; j < 16; j += 2)
            if (j != 6 && j != 14) ws16(base + (w & 0xFFFFFFu) + j, in ? rs16(kWallsKept + 16 + 16 * k + j) : 32000);
    }
}

// the script's props find their work
void propsFind(Guest& g) {
    eachActor([&](u32 a) {
        if (rd32(a + 4) != A.propAct || rdf(a + kPropPos + 4) != -30000.f || rdf(a + kPropPos + 8) == 2000.f)
            return;  // (those: vr_things.cpp)
        int i = int(std::lround(rdf(a + kPropPos) / 100));
        if (i >= kPitProps) {
            if (i - kPitProps < 2 * kMaxPits) now.pitProp[(i - kPitProps) / 2][i & 1] = a;
            return;
        }
        if (i >= kSetProps) {
            if (i - kSetProps < kMaxSets) now.script.setProp[i - kSetProps] = a;
            return;
        }
        if (i >= kMoreProps) i -= kMoreProps - kBeamProps;
        else if (i == kGoalProp) {
            now.goalProp = a, now.goalOpen = 2;
            return;
        } else if (i >= kBeamProps && i < kBeamProps + kMaxBeams) {
            if (now.beamProp[i - kBeamProps]) return;
            now.beamProp[i - kBeamProps] = a;
            const float away[3] = {0, kHidden, 0};
            propPut(g, a, away, 0);
            return;
        }
        if (i >= 0 && i < now.targets && !now.target[i].prop && rdf(a + kPropPos + 8) == 0) {
            now.target[i].prop = a;
            targetDraw(g, i, now.target[i].up);
        }
    });
}

// One frame of a target along its route, as the disc's actor: at a point (nearer than a step) it takes the point's orders -
// how long it waits (halves of thirty ticks), whether it shows, how fast it goes on - and turns to the next
void targetWalk(int i) {
    const Target& d = mission()->targets[size_t(i)];
    TargetNow& t = now.target[i];
    const RoutePoint& to = d.route[size_t(t.to)];
    t.yaw = (t.yaw + 32) & 4095;
    if (t.wait) {
        t.wait--;
        return;
    }
    float v[3], n = 0;
    for (int k = 0; k < 3; k++) v[k] = to.at[k] - t.at[k], n += v[k] * v[k];
    n = std::sqrt(n);
    if (n < float(t.speed) + 25) {
        const u32 c = to.orders;
        t.wait = s32((c >> 5 & 7) * 60);
        if (d.hides) t.shown = c & 1;
        if (d.speed < 0) t.speed = s32((c >> 10 & 7) * 20);
        t.to = (t.to + 1) % s32(d.route.size());
        return;
    }
    for (int k = 0; k < 3; k++) t.at[k] += v[k] * float(t.speed) / 2 / n;
}

// One of them as light: a fine red line with its glow, from one lamp to the other. In the goggles it is there from end to
// end; the smoke shows it where it drifts, thick and thin
void beamPaint(const float* from, float to, float y, bool smoke, int which) {
    constexpr gfx::PaintColour kGlow{1.f, .05f, .03f, 1}, kCore{1.f, .55f, .45f, 1};
    constexpr int kParts = 24;
    const auto strength = [&](int i) {
        if (!smoke) return .95f;
        const float x = float(i) / kParts * 9 + float(which) * 3.7f, t = float(now.frames) / 60;
        const float s = std::sin(x * 1.3f + t * 1.1f) + std::sin(x * 2.9f - t * 1.9f + 1.4f) * .7f +
                        std::sin(x * 6.1f + t * 3.1f) * .35f;
        return std::clamp(.52f + .27f * s, .10f, 1.f);
    };
    const auto lit = [](gfx::PaintColour c, float a) {
        c.a *= a;
        return c;
    };
    for (int i = 0; i < kParts; i++) {
        const float a[3] = {from[0] + (to - from[0]) * float(i) / kParts, y, from[2]},
                    b[3] = {from[0] + (to - from[0]) * float(i + 1) / kParts, y, from[2]};
        const float sa = strength(i), sb = strength(i + 1);
        gfx::paintLine(a, b, 95, lit(kGlow, .55f * sa), lit(kGlow, .55f * sb));
        gfx::paintLine(a, b, 15, lit(kCore, sa), lit(kCore, sb));
    }
    for (const float x : {from[0], to}) {
        const float at[3] = {x, y, from[2]};
        gfx::paintStar(at, 210, lit(kGlow, .9f)), gfx::paintPoint(at, 45, lit(kCore, .9f));
    }
}

// The infrared sensors: a line along x that goes up and down; Snake across it is found out. Seen only with the smoke or
// the goggles, as on the disc
void beamsFrame(Guest& g, bool running) {
    const u32 r = record();
    float p[3];
    if (!r || !snakePos(p)) return;
    const int item = rs16(r + kItemNow);
    const bool seen = item == 17 || item == 13;
    int n = 0;
    if (seen && !mission()->beams.empty()) gfx::paintBegin(gfx::PaintOwner::VrBeams);
    for (const Beam& b : mission()->beams) {
        const u32 full = u32(b.ticks) * 2;
        u32 t = now.timer % (2 * full);
        if (t > full) t = 2 * full - t;
        const float y = b.at[1] + float(b.up) * float(t) / float(full);
        if (n < kMaxBeams && now.beamProp[n]) {
            const float at[3] = {b.at[0], kHidden, b.at[2]};  // (its picture, a coarse one: put away)
            propPut(g, now.beamProp[n], at, 0);
        }
        if (seen) beamPaint(b.at, b.x1, y, item == 17, n);
        n++;
        const float top =
            b.at[1] + (p[1] - b.at[1]) * 1.65f;  // his middle is what is known: his head as high again, less something
        if (running && p[1] > b.at[1] && p[1] < b.at[1] + 4000 && y < top && p[0] > b.at[0] && p[0] < b.x1 &&
            std::fabs(p[2] - b.at[2]) < 150)
            now.seenByBeam = true;
    }
    gfx::paintEnd(gfx::PaintOwner::VrBeams);
}

// The goal's mark: there from the start where nobody is to be killed and nothing destroyed, in the others once that is done
void goalFrame(Guest& g) {
    const Mission* q = mission();
    if (q->programmed()) {  // where its program has it (some have it far from any floor until it is time)
        const ScriptNow::Goal& s = now.script.goal;
        const u32 open = scriptGoalOpen() && s.at[1] > -20000 ? 1 + s.moved : 0;
        if (!now.goalProp || (open == now.goalOpen && now.timer % 60)) return;
        now.goalOpen = open;
        const float at[3] = {s.at[0], open ? s.at[1] - 990 : kHidden, s.at[2]};
        return propPut(g, now.goalProp, at, 0);
    }
    const u32 open = goalReady();
    if (!now.goalProp || open == now.goalOpen) return;
    if (open && now.goalOpen == 0 && now.phase == Phase::Run) sound(kRoomSounds, kGoalOpens);
    now.goalOpen = open;
    const float at[3] = {q->goal[0], open ? q->goal[1] - 990 : kHidden, q->goal[2]};
    propPut(g, now.goalProp, at, 0);
}

// the pieces of the set its program shows
void setsFrame(Guest& g) {
    const std::vector<Program::Set>& sets = mission()->prog.sets;
    for (size_t k = 0; k < sets.size() && k < size_t(kMaxSets); k++) {
        const u32 a = now.script.setProp[k];
        if (!a || !inRam(a)) continue;
        const float at[3] = {sets[k].at[0], now.script.set[k] ? sets[k].at[1] : kHidden, sets[k].at[2]};
        if (rdf(a + kPropPos + 4) != at[1]) propPut(g, a, at, sets[k].yaw);
    }
}

// The trap doors, as the disc's: one opens some ticks after he steps on it, stays open a while and closes, and is as
// before; its two leaves swing down and bounce. The floor goes with them
void pitsFrame(Guest& g, bool running) {
    const Mission* q = mission();
    float p[3];
    const bool at = snakePos(p);
    for (size_t i = 0; i < q->pits.size() && i < size_t(kMaxPits); i++) {
        const Pit& b = q->pits[i];
        s32& n = now.pit[i];
        const s32 opens = 2 * (b.ticks + 1);
        if (running) {
            const bool on = at && p[0] > b.at.lo[0] + 100 && p[0] < b.at.hi[0] - 100 && p[2] > b.at.lo[2] + 100 &&
                            p[2] < b.at.hi[2] - 100 && p[1] > b.at.lo[1] && p[1] < b.at.hi[1];
            if (n || on) n++;
            if (n == opens) walls(kPitFloors + int(i), false);
            if (n >= opens + kPitOpen) n = 0, walls(kPitFloors + int(i), true);
        }
        float &turn = now.pitTurn[i], &rate = now.pitRate[i];
        if (now.frames & 1) {
            if (n >= opens) {
                rate += 40 * std::cos(turn * 6.2831853f / 4096), turn += rate;
                if (turn > 1024) turn = 2048 - turn, rate = -rate / 4;
            } else turn = turn < 8 ? 0 : turn * 0.75f, rate = 0;
        }
        for (int k = 0; k < 2; k++) {
            const u32 a = now.pitProp[i][k];
            if (!a || !inRam(a) || rd32(a + 4) != A.propAct) continue;
            const float to[3] = {k && !b.turned ? b.at.hi[0] : b.at.lo[0], b.floor(),
                                 b.turned && !k ? b.at.hi[2] : b.at.lo[2]};
            const s32 roll = s32(std::lround(k ? turn : -turn));
            if (rdf(a + kPropPos + 4) == to[1] && rs16(a + kPropTurn + 4) == roll) continue;
            ws16(a + kPropTurn + 4, u32(roll));
            propPut(g, a, to, b.turned ? 1024 : 0);
        }
    }
}

bool minesIn() {
    const Mission* q = mission();
    return !(q->rules & kMines) || rs16(rd32(A.ammo) + 16) >= q->mines;
}

}  // namespace

bool goalReady() {
    const Mission* q = mission();
    return (!now.targetsLeft || (q->rules & kTargetsMay)) && (!(q->rules & kKillAll) || !guardsUp()) && minesIn();
}

// an object of the stage's script to another place (0: none)
void propPut(Guest& g, u32 a, const float* at, int yaw) {
    if (!a || !inRam(a) || rd32(a + 4) != A.propAct) return;
    for (u32 i = 0; i < 3; i++) wrf(a + kPropPos + 4 * i, at[i]);
    ws16(a + kPropYaw, yaw);
    g.call(A.mtxSet, {a + kPropPos, a + kPropTurn});
    for (u32 k = 0; k < rd32(a + kPropObjects) && k < 6; k++)
        g.call(A.objPut, {rd32(a + kPropObject + kPropObjectSize * k)});
}

void targetBorn(Guest& g, u32 t, int number, const float* at, const float* half) {
    const u32 map = rd32(A.mapNow), none = g.floats({0, 0, 0, 1}), h = g.floats({half[0], half[1], half[2], 0});
    g.call(A.tgtInit, {t, kFlags, map, 2, h, none});
    g.call(A.tgtCall, {t, kHostFnAt, u32(number)});
    g.call(A.tgtMask, {t, 0, 0, 0});
    g.call(A.tgtMove, {t, g.floats({at[0], at[1], at[2], 1}), map});
    g.call(A.tgtAdd, {t});
}

// (called by the game: who touched, target, its number) As on the disc: a SOCOM round takes 128 of a life of 150, a FA-MAS
// one 64, the PSG1's all of it, a fist 2 of the ones made for it. (Nothing by: a thrown grenade that knocks on it)
void hostTouched(Ctx& c) {
    const u32 by = c.r[3], me = c.r[4], i = c.r[5];
    const u32 how = rd32(me + 0x94);
    if (lab()) labTouched(i, how, by, me);
    if (i < u32(now.targets) && (rd32(me + 0x9C) & 1) && (rd32(by + 4) & 1)) {
        const Target& d = mission()->targets[i];
        TargetNow& t = now.target[i];
        int hurt = 0;
        if (blowOf(by)) hurt = 256;
        else if (how & kFists) hurt = d.model == kFistModel ? 2 : 0;
        else if (how & 1u << 3) hurt = 128;
        else if (how & 1u << 18) hurt = 64;
        else if (how && !(how & kBlasts)) hurt = 256;  // (an explosion: targetsBlast)
        if (hurt && t.up && t.shown && !t.cool && now.phase == Phase::Run) t.life -= hurt, t.cool = 3;
    }
    if (i >= u32(kGlassNumber) && i < u32(kGlassNumber + kMaxGlass) && how && !(how & (kFists | kBlasts)) &&
        now.phase == Phase::Run)
        glassTouched(int(i) - kGlassNumber, false);
    wr32(me + 0x90, 0);
    wr32(me + 0x94, 0);
}

// An explosion is, as on the disc, the end of any target within 2000 of its middle, box to box, but of those given their own
// life: 128 of it, twice that within 1000. The game's own reach some 750 (C4) to 1500, walls or no walls
void targetsBlast(u32 place, u32 reach, u32 weapon) {
    if (!now.targetsIn || now.phase != Phase::Run || !place) return;
    const float at[3] = {rdf(place), rdf(place + 4), rdf(place + 8)};
    if (lab()) labBlast(at, reach, weapon);
    giantsBlast(at);
    glassBlast(at, kBlast);
    for (int i = 0; i < now.targets; i++) {
        TargetNow& t = now.target[i];
        if (!t.up || !t.in || !t.shown) continue;
        const Target& d = mission()->targets[size_t(i)];
        float far = 0;
        for (int k = 0; k < 3; k++) far = std::max(far, std::fabs(at[k] - t.at[k]) - d.half[k]);
        if (far < kBlast) t.life -= far < kBlast / 2 || !t.strong ? 256 : 128;
    }
}

bool pitFell(const float* p) {
    const Mission* q = mission();
    for (size_t i = 0; i < q->pits.size() && i < size_t(kMaxPits); i++) {
        const Pit& b = q->pits[i];
        if (now.pit[i] > 2 * (b.ticks + 1) && b.at.has(p, 3000) && p[1] < b.floor() + 100) return true;
    }
    return false;
}

void glassBorn(Guest& g, int i, const float* at, const float* half) {
    targetBorn(g, paneAt(kPanesMost + i), kGlassNumber + i, at, half);
}
void glassFree(Guest& g, int i) { g.call(A.tgtFree, {paneAt(kPanesMost + i)}); }

void targetsEnd(Guest& g) {
    burstsEnd();
    airEnd(g);
    giantsEnd(g);
    for (int i = 0; i < now.targets; i++) targetGone(g, i);
    now.targetsIn = false;
    now.panes = 0;
}

namespace {

// it is there to be hit, with the panes' more targets
void targetStands(Guest& g, int i) {
    const Target& d = mission()->targets[size_t(i)];
    TargetNow& t = now.target[i];
    t.in = true;
    targetBorn(g, targetAt(i), i, t.at, d.half);
    if (d.model != kPaneModel && d.model != kPaneModelTurned) return;
    const int n = d.half[0] < d.half[2] ? 0 : 2;  // across the pane
    float half[3];
    half[1] = d.half[1] / 2, half[n] = kPaneSlab, half[2 - n] = d.half[2 - n] / kPaneCells;
    for (int k = 0; k < 2 * kPaneCells && now.panes < kPanesMost; k++) {
        float low[3] = {t.at[0], t.at[1] - half[1], t.at[2]};
        low[n] += k & 1 ? d.half[n] + kPaneSlab : -(d.half[n] + kPaneSlab);
        low[2 - n] += half[2 - n] * float(2 * (k >> 1) + 1) - d.half[2 - n];
        now.paneOf[now.panes] = i;
        targetBorn(g, paneAt(now.panes++), i, low, half);
    }
}

}  // namespace

// a mission's program puts one of its targets there
void targetMake(Guest& g, int i, u32 name, u32 proc, int life, bool strong, int speed, int back, bool goes) {
    if (i < 0 || i >= now.targets) return;
    const Target& d = mission()->targets[size_t(i)];
    TargetNow& t = now.target[i];
    if (t.in) targetGone(g, i);
    const u32 prop = t.prop;
    t = {};
    t.prop = prop;
    std::copy(d.at, d.at + 3, t.at);
    t.made = true, t.goes = goes, t.strong = strong;
    t.full = t.life = life, t.speed = speed >= 0 ? speed : std::max(0, d.speed), t.back = back;
    t.yaw = d.turn, t.up = t.shown = true;
    t.name = name, t.proc = proc;
    targetStands(g, i);
    walls(i, true);
    if (t.prop) targetDraw(g, i, true);
}
void targetsTold(Guest& g, u32 name, u32 what) {
    for (int i = 0; i < now.targets; i++) {
        TargetNow& t = now.target[i];
        if (!t.made || t.name != name) continue;
        if (what == 0x9A1F) t.goes = true;
        else {  // off they go, none comes back
            t.back = t.away = 0;
            if (!t.up) continue;
            t.up = false;
            g.call(A.seAt, {78, g.floats({t.at[0], t.at[1], t.at[2], 1}), 1});
            targetDraw(g, i, false);
            targetGone(g, i);
        }
    }
}
void bar(int i, bool in) { walls(kBarWalls + i, in); }

void targetsStart(Guest& g) {
    const Mission* q = mission();
    targetsEnd(g);
    now.targets = now.targetsLeft = 0;
    now.goalProp = 0, now.goalOpen = 2, now.seenByBeam = false;
    std::fill(std::begin(now.beamProp), std::end(now.beamProp), 0u);
    std::fill(std::begin(now.pit), std::end(now.pit), 0);
    std::fill(std::begin(now.pitTurn), std::end(now.pitTurn), 0.f);
    std::fill(&now.pitProp[0][0], &now.pitProp[0][0] + 2 * kMaxPits, 0u);
    if (!q) return;
    now.targets = s32(std::min(q->targets.size(), size_t(kMaxTargets)));
    wallsFind();
    now.targetsIn = true;
    airStart(g);
    for (int i = 0; i < now.targets; i++) {
        const Target& d = q->targets[size_t(i)];
        TargetNow& t = now.target[i];
        t = {};
        std::copy(d.at, d.at + 3, t.at);
        if (q->programmed()) {  // (its program puts them there)
            walls(i, false);
            continue;
        }
        t.life = 150, t.speed = std::max(0, d.speed), t.yaw = d.turn, t.up = t.shown = true;
        targetStands(g, i);
    }
    now.targetsLeft = q->programmed() ? 0 : now.targets;
    for (int k = 0; k < kMaxBars && q->programmed(); k++) bar(k, false);
}

void targetsFrame(Guest& g, bool running) {
    if (!mission()) return;
    if (now.timer % 30 == 0) propsFind(g);
    goalFrame(g);
    if (mission()->programmed()) setsFrame(g);
    beamsFrame(g, running);
    pitsFrame(g, running);
    if (!now.targetsIn || !running) return;
    const u32 map = rd32(A.mapNow);
    for (int i = 0; i < now.targets; i++) {
        TargetNow& t = now.target[i];
        const bool walks = !mission()->targets[size_t(i)].route.empty() && (!t.made || t.goes);
        if (!t.up) {  // (one that is to come back goes its way meanwhile)
            if (!t.away) continue;
            if (walks) targetWalk(i);
            if (--t.away) continue;
            t.up = t.shown = true, t.life = t.full, t.cool = t.fuse = 0;
            targetStands(g, i);
            targetDraw(g, i, true);
            continue;
        }
        if (t.cool) t.cool--;
        const int bomb = mission()->targets[size_t(i)].bomb;
        if (t.life < 0 && bomb && !t.fuse) t.fuse = std::max(1, 2 * (bomb - 1));
        if (t.fuse ? !--t.fuse : t.life < 0) {
            t.up = false;
            t.away = t.back;
            if (!t.made) now.targetsLeft--;
            sound(kRoomSounds, kTargetDown, nullptr, .8f);
            g.call(A.seAt, {78, g.floats({t.at[0], t.at[1], t.at[2], 1}), 1});
            burst(t.at, mission()->targets[size_t(i)].half, bomb != 0);
            targetDraw(g, i, false);
            walls(i, false);
            targetGone(g, i);
            if (bomb) {
                const u32 at = g.floats({t.at[0], t.at[1], t.at[2], 1});
                targetsBlast(at, u32(kBlast), 17);  // (what is called from here is not looked in at)
                g.call(A.blast, {at, 3, u32(kBlast), u32(kBlast), 40, 10, 17, 0});
            }
            if (t.made) scriptDown(g, i);
            if (now.phase != Phase::Run) return;
            continue;
        }
        if (!walks) continue;
        targetWalk(i);
        g.call(A.tgtMove, {targetAt(i), g.floats({t.at[0], t.at[1], t.at[2], 1}), map});
        targetDraw(g, i, t.shown);
    }
}

}  // namespace rt::vr
