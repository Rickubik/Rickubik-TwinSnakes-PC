// VR Missions: what the other players can do that Snake cannot (vr_people.cpp has the Ninja's own moves).
//
// Ocelot: his revolver, six shots and then he loads it again; a shot with nobody before him goes off the wall to whoever
// can be seen from there. Crouching he walks on instead of lying down (with X held he does lie down).
// Mantis: he floats. A: whoever or whatever is before him is thrown; B held: a man is lifted and held, and thrown as it
// is let go; X: he rises, and goes where there is no floor, until it is let go or his will is spent; Z held: he is not
// seen. All of it takes from his will, which comes back by itself.
// The Ninja, outside his own missions: with nobody near and the stick let go, his arm's cannon in place of the kick.
//
// It all goes with empty hands. What the mission is about stays so: with a weapon given to be learnt the player has that
// one alone, and with the SOCOM's rounds Ocelot's revolver has no more than those.
#include "vr_player.h"
#include "../posture.h"

#include <algorithm>
#include <cstring>

namespace rt::vr {
namespace {

PowersNow& me() { return now.powers; }

// --- who is before him ------------------------------------------------------------------------
constexpr u32 kSoldierMiddle =
    kSoldierPos + kMiddle;  // (his body's middle over the floor: a man lying down has it low)
constexpr float kChest = 350;

struct Mark {
    float at[3] = {}, far = 0;
    u32 man = 0;
    int target = -1;
    bool any() const { return man || target >= 0; }
};

bool standing(u32 a) {
    if (rd32(a + 4) != A.soldierAct || rdf(a + kSoldierPos) >= kPutAway) return false;
    const u32 st = rd32(a + kSoldierState);
    if (st == A.soldierFalls || st == A.soldierLies || st == A.soldierFallen || st == A.soldierAway ||
        rdf(a + kSoldierMiddle) < 500)
        return false;
    if (const Mission* q = mission(); q && q->programmed())
        if (const int i = manOf(a); i >= 0) {
            const auto& m = now.script.man[i];
            return !m.gone && !m.out && !m.hide && m.kind != kFriend && !m.size;
        }
    return true;
}

bool clearLine(Guest& g, const float* from, const float* to) {
    return !g.call(A.lineCheck, {rd32(A.mapNow), g.floats({from[0], from[1], from[2], 1}),
                                 g.floats({to[0], to[1], to[2], 1}), 5, 68, 68});
}

// The nearest to the way he points, no more than `wide` (of 4096) off it
Mark before(Guest& g, const float* from, int way, int wide, float reach, bool men, bool things) {
    Mark best;
    float least = 1e9f;
    const auto look = [&](const float* at, u32 man, int target) {
        const float dx = at[0] - from[0], dz = at[2] - from[2], far = std::hypot(dx, dz);
        if (far > reach) return;
        const int off = std::abs(((int(std::lround(std::atan2(dx, dz) / kTurn)) - way + 2048) & 4095) - 2048);
        if (off > wide) return;
        const float score = far + float(off) * 6;
        if (score >= least || !clearLine(g, from, at)) return;
        least = score, best.man = man, best.target = target, best.far = far;
        std::copy(at, at + 3, best.at);
    };
    if (men) {
        u32 some[64];
        int n = 0;
        eachActor([&](u32 a) {
            if (n < 64 && standing(a)) some[n++] = a;
        });
        for (int i = 0; i < n; i++) {
            const float at[3] = {rdf(some[i] + kSoldierPos), rdf(some[i] + kSoldierPos + 4) + kChest / 2,
                                 rdf(some[i] + kSoldierPos + 8)};
            look(at, some[i], -1);
        }
    }
    if (things)
        for (int i = 0; i < now.targets; i++) {
            const TargetNow& t = now.target[i];
            if (t.up && t.in && t.shown) look(t.at, 0, i);
        }
    return best;
}

void him(float* at, float up = kChest) {
    for (u32 i = 0; i < 3; i++) at[i] = rdf(snake() + kSnakePos + 4 * i);
    at[1] += up;
}

// --- a shot -----------------------------------------------------------------------------------
// The game's bullets, and the flash at a gun's mouth, go against their matrix's second row
u32 aimed(Guest& g, const float* from, const float* way) {
    const float flat = std::hypot(way[0], way[2]);
    const float x[3] = {flat > 0.01f ? way[2] / flat : 1, 0, flat > 0.01f ? -way[0] / flat : 0};
    const float z[3] = {x[2] * way[1] - x[1] * way[2], x[0] * way[2] - x[2] * way[0], x[1] * way[0] - x[0] * way[1]};
    return g.floats(
        {x[0], x[1], x[2], 0, -way[0], -way[1], -way[2], 0, z[0], z[1], z[2], 0, from[0], from[1], from[2], 1});
}
bool unit(const float* from, const float* to, float* way) {
    float l = 0;
    for (int i = 0; i < 3; i++) way[i] = to[i] - from[i], l += way[i] * way[i];
    l = std::sqrt(l);
    if (l < 1) return false;
    for (int i = 0; i < 3; i++) way[i] /= l;
    return true;
}

enum Shot : u32 { kTracer = 1, kSparks = 2, kHole = 0x20, kGreen = 0x40, kHeard = 0x2000 };
constexpr u32 kHis = 2, kPistol = 3, kRifle = 4;  // whose; as if of which weapon
constexpr s32 kBulletRuns = 1000;  // a frame
void bullet(Guest& g, const float* from, const float* way, u32 flags, u32 size, u32 life, u32 weapon = kPistol) {
    g.call(A.bullet, {aimed(g, from, way), flags, kHis, size, life, 40000, u32(kBulletRuns), weapon});
}

// --- Ocelot -----------------------------------------------------------------------------------
constexpr int kFires = 6, kLoads = 7;  // his own motions
constexpr s32 kCylinder = 6, kBetween = 16, kLoading = 110, kDrawn = 100;
constexpr u32 kShotSound = 1568, kRoundIn = 1569, kSpin = 1567, kRicochet = 40;
constexpr u32 kSocom = 3, kLoudShot = 10;
constexpr float kFarOff = 14000;

s32 reserve() {  // what is left to load with (-1: as much as he wants)
    const Mission* q = mission();
    if (!q || q->weapon != s32(kSocom)) return -1;
    return std::max(0, rs16(rd32(A.ammo) + 2 * kSocom));
}

// Where a shot that nobody is before goes: off the wall it meets, to whoever can be seen from there
void ricochet(Guest& g, const float* from, const float* way, int left) {
    float to[3], back[3];
    for (int i = 0; i < 3; i++) to[i] = from[i] + way[i] * kFarOff;
    if (clearLine(g, from, to)) return;
    const u32 p = g.floats({0, 0, 0, 1});
    g.call(A.linePoint, {p});
    float far = 0;  // (it is told from where the line begins)
    for (u32 i = 0; i < 3; i++)
        to[i] = rdf(p + 4 * i), far += to[i] * to[i], to[i] += from[i], back[i] = to[i] - way[i] * 60;
    // (the way it would come back by itself is not known: any side of the wall will do, those in his own line first)
    const Mark m = before(g, back, 0, 4096, 11000, true, true);
    if (lab())
        logf("vr", "lab: a shot from %.0f %.0f %.0f meets the wall at %.0f %.0f %.0f: %s", from[0], from[1], from[2],
             to[0], to[1], to[2], m.any() ? "someone is seen from there" : "nobody");
    if (!m.any()) return;
    for (auto& b : me().bounce) {
        if (b.in) continue;
        b.in = 1 + s32(std::sqrt(far) / float(kBulletRuns)), b.left = left;
        std::copy(back, back + 3, b.at);
        if (!unit(back, m.at, b.way)) b.in = 0;
        return;
    }
}
void bounces(Guest& g) {
    for (auto& b : me().bounce) {
        if (!b.in || --b.in) continue;
        bullet(g, b.at, b.way, kTracer | kSparks | kHole, 40, 12);
        g.call(A.seAt, {kRicochet, g.floats({b.at[0], b.at[1], b.at[2], 1}), 1});
        now.ricochets++;
    }
}

void fires(Guest& g) {
    float from[3], way[3];
    him(from);
    if (rd32(A.firstPerson)) {
        std::copy(now.camEye, now.camEye + 3, from);
        if (!unit(now.camEye, now.camAt, way)) return;
        for (int i = 0; i < 3; i++) from[i] += way[i] * 350;
    } else {
        if (const int to = stickWay(); to >= 0) turnTo(to, 700);
        const Mark m = before(g, from, facing(), 420, kFarOff, true, true);
        if (m.any()) {
            faceTo(int(std::lround(std::atan2(m.at[0] - from[0], m.at[2] - from[2]) / kTurn)) & 4095);
            if (!unit(from, m.at, way)) return;
        } else {
            const float turn = float(facing()) * kTurn;
            way[0] = std::sin(turn), way[1] = 0, way[2] = std::cos(turn);
            ricochet(g, from, way, 1);
        }
        upperAnim(g, now.ownMotions + kFires, 1, 2);
        for (int i = 0; i < 3; i++) from[i] += way[i] * 300;
    }
    bullet(g, from, way, kSparks | kHole | kHeard, 30, 12);
    if (!rd32(A.firstPerson)) g.call(A.gunFlash, {aimed(g, from, way), 0, 0});
    sound(kPlayerSounds, kShotSound, from);
    now.heard = kLoudShot;
    him(now.heardAt, 0);
    me().rounds--;
    if (reserve() > 0) ws16(rd32(A.ammo) + 2 * kSocom, reserve() - 1);
    me().wait = kBetween, me().drawn = kDrawn;
    now.shots++;
}

void ocelotFrame(Guest& g) {
    PowersNow& m = me();
    bounces(g);
    if (m.wait) m.wait--;
    if (m.drawn && !--m.drawn && !m.reload) upperAnim(g, ~0u);
    if (m.reload) {
        const s32 t = kLoading - m.reload--;
        const s32 more = reserve() < 0 ? kCylinder : std::min(kCylinder, reserve());
        float at[3];
        him(at);
        if (t >= 14 && t < 14 + 12 * more && (t - 14) % 12 == 0) sound(kPlayerSounds, kRoundIn, at);
        if (m.reload == 12) sound(kPlayerSounds, kSpin, at);
        if (!m.reload) m.rounds = more, upperAnim(g, ~0u);
        return;
    }
    if (!powersGo()) return;
    if (!m.rounds && !m.wait && reserve()) {
        m.reload = kLoading, m.drawn = 0;
        upperAnim(g, now.ownMotions + kLoads, 1.1f);
        return;
    }
    // (with the modern posture the stick never lays him down: posture.cpp walks him crouched as it does Snake)
    if (now.act == kFree && !postureModern() && rd32(work() + kStateFn) == A.snakeLies && !(now.padHeld & kPadCrouch))
        actBegin(g, kLowWalk);
    if (!(now.padPressed & kPadShoot) || m.wait) return;
    if (!standsFree() && now.act != kLowWalk && rd32(work() + kStateFn) != A.snakeCrouch) return;
    if (m.rounds) fires(g);
    else menuSound(g, 0xF7);
}

// --- walking as he crouches ------------------------------------------------------------------
constexpr u32 kLowSlow = 57;  // Snake's own, in his cardboard box
void lowWalk(Guest& g, s32 frame) {
    const int way = stickWay();
    if (!frame) g.call(A.snakeAnim, {work(), kLowSlow, 0, 8}), pace(1.15f);
    if (now.padPressed & kPadCrouch) return actEnds(&g);
    if (way < 0) {
        now.act = kFree;
        g.call(A.snakeState, {work(), A.snakeCrouch});
        return;
    }
    turnTo(way, 110);
    if (motionOver()) g.call(A.snakeAnim, {work(), kLowSlow, 0, 0}), pace(1.15f);
}

// --- Mantis ----------------------------------------------------------------------------------
constexpr int kFloats = 77, kFlies = 80, kThinks = 93, kThrows = 92;
constexpr float kWillMost = 600, kThrowTakes = 150, kHoldTakes = 2.2f, kRiseTakes = 1.6f, kHideTakes = 1.5f;
constexpr s32 kThrowAt = 14, kThrowAgain = 45;
constexpr float kReach = 7000, kLiftMost = 900, kManUp = 650;
constexpr u32 kPushSound = 1746, kHoldSound = 1751, kRiseSound = 1749, kLetGo = 1744;
constexpr s32 kStealthItem = 8;

void thrownAway(Guest& g, const float* at, float force, int life, int faint) {
    float from[3], way[3];
    him(from, 0);
    const float dx = at[0] - from[0], dz = at[2] - from[2], l = std::max(1.f, std::hypot(dx, dz));
    way[0] = dx / l * force, way[1] = force / 3, way[2] = dz / l * force;
    const float half[3] = {300, 500, 300};
    blow(g, at, half, life, faint, way);
}

void letGo(Guest& g, bool thrown) {
    PowersNow& m = me();
    if (!m.held) return;
    if (thrown && rd32(m.held + 4) == A.soldierAct) {
        const float at[3] = {rdf(m.held + kSoldierPos), rdf(m.held + kSoldierPos + 4), rdf(m.held + kSoldierPos + 8)};
        thrownAway(g, at, 260, m.heldFor > 90 ? 1000 : 0, m.heldFor > 90 ? 0 : 12);
        if (m.heldFor <= 90) m.dazed = m.held, m.dazedFor = 24;
        sound(kPlayerSounds, kLetGo, at);
    }
    m.held = 0, m.heldFor = 0;
    soundStop(kPlayerSounds, kHoldSound);
    upperAnim(g, ~0u);
}

void hide(Guest& g, bool on) {
    PowersNow& m = me();
    const u32 r = record(), items = rd32(A.items);
    if (m.hidden == on || !r) return;
    if (on) {
        m.itemWas = rs16(r + kItemNow), m.itemHad = rs16(items + 2 * kStealthItem);
        ws16(items + 2 * kStealthItem, 1), ws16(r + kItemNow, kStealthItem);
    } else {
        ws16(items + 2 * kStealthItem, m.itemHad);
        if (rs16(r + kItemNow) == kStealthItem) ws16(r + kItemNow, m.itemWas);
    }
    m.hidden = on;
    (void)g;
}

void mantisFrame(Guest& g) {
    PowersNow& m = me();
    const u32 held = now.padHeld, pressed = now.padPressed;
    if (m.dazedFor && m.dazedFor-- % 2 && rd32(m.dazed + 4) == A.soldierAct) {  // (let go too soon to die: he faints)
        const float at[3] = {rdf(m.dazed + kSoldierPos), rdf(m.dazed + kSoldierPos + 4),
                             rdf(m.dazed + kSoldierPos + 8)};
        thrownAway(g, at, 40, 0, 8);
    }
    const bool may = powersGo() && (standsFree() || now.act == kFloat);
    if (m.wait) m.wait--;
    float spent = 0;
    // not to be seen
    if (m.hidden && (!(held & kPadLook) || !powersGo() || m.will < 2)) hide(g, false);
    else if (!m.hidden && may && (pressed & kPadLook) && m.will > 60) hide(g, true);
    if (m.hidden) spent += kHideTakes;
    // a man held in the air
    if (m.held) {
        const u32 a = m.held;
        if (!(held & kPadPunch) || m.will < 3 || !may || !standing(a)) letGo(g, true);
        else {
            m.heldFor++, spent += kHoldTakes;
            const float up = kManUp * std::min(1.f, float(m.heldFor) / 40.f) + 40 * std::sin(float(m.heldFor) * 0.1f);
            wr32(a + kSoldierDecide, kHostFnAt + 4);
            if (rd32(a + kSoldierState) != A.soldierStands)
                wr32(a + kSoldierState, A.soldierStands), wr32(a + kSoldierStep, 0);
            g.call(A.controlPut, {a + kSoldierPos, g.floats({m.heldAt[0], m.heldAt[1] + up, m.heldAt[2], 1}), 0});
            if (motionOver(1)) upperAnim(g, now.ownMotions + kThinks, 1.5f);
        }
    } else if (may && (pressed & kPadPunch) && !m.wait && m.will > 100) {
        float from[3];
        him(from);
        const Mark w = before(g, from, facing(), 700, kReach, true, false);
        if (w.man) {
            m.held = w.man, m.heldFor = 0;
            for (u32 i = 0; i < 3; i++) m.heldAt[i] = rdf(w.man + kSoldierPos + 4 * i);
            upperAnim(g, now.ownMotions + kThinks, 1.5f);
            sound(kPlayerSounds, kHoldSound, m.heldAt, 0.8f, true);
            now.shots++;
        } else menuSound(g, 0xF7);
    }
    // whoever is before him is thrown
    if (!m.held && may && (pressed & kPadShoot) && !m.wait && !m.push && m.will > kThrowTakes) {
        m.push = kThrowAt, m.wait = kThrowAgain, m.will -= kThrowTakes;
        upperAnim(g, now.ownMotions + kThrows, 2.4f, 3);
    }
    if (m.push && !--m.push) {
        float from[3];
        him(from);
        Mark w = before(g, from, facing(), 620, kReach, true, false);
        if (!w.any())
            w = before(g, from, facing(), 620, kFarOff, false,
                       true);  // (the disc's targets are as far as its SOCOM goes)
        if (w.any())
            faceTo(int(std::lround(std::atan2(w.at[0] - from[0], w.at[2] - from[2]) / kTurn)) & 4095),
                thrownAway(g, w.at, 320, 1000, 0);
        sound(kPlayerSounds, kPushSound, w.any() ? w.at : from);
        now.shots++;
    }
    if (!m.held && !m.push && m.wait == 1) upperAnim(g, ~0u);
    // up
    if (now.act == kFree && may && (pressed & kPadCrouch) && m.will > 120) {
        float at[3];
        him(at);
        m.lift = 0, m.liftFrom = rdf(work() + kControl + kFeet), m.falls = 0;
        sound(kPlayerSounds, kRiseSound, at);
        actBegin(g, kFloat);
    }
    if (now.act == kFloat && !m.falls) spent += kRiseTakes;
    m.will = std::clamp(spent > 0 ? m.will - spent : m.will + 1.5f, 0.f, kWillMost);
}

void floats(Guest& g, s32 frame) {
    PowersNow& m = me();
    const int way = stickWay();
    if (!frame) m.flies = false, ownAnim(g, kFloats);
    if (way >= 0) turnTo(way, 90);
    if (m.flies != (way >= 0) || motionOver()) m.flies = way >= 0, ownAnim(g, m.flies ? kFlies : kFloats, 1, 12);
    if (!m.falls && (!(now.padHeld & kPadCrouch) || m.will < 3)) m.falls = 1;
    if (m.falls && (rd32(work() + kControl + kStands) & kOnFloor) && frame > 4) actEnds(&g);
}

// How he goes: his motions have no step of their own
void mantisGoes(u32 control) {
    PowersNow& m = me();
    const u32 fn = rd32(work() + kStateFn);
    const bool goes = now.act == kFloat ? stickWay() >= 0 : fn == A.snakeWalk && now.asked >= 0;
    const float most = !goes ? 0 : now.act == kFloat ? 55 : now.asked == 17 || now.asked == 142 ? 27 : 63;
    m.glide += (most - m.glide) * 0.12f;
    if (now.act != kFloat && fn != A.snakeWalk && fn != A.snakeStand) return void(m.glide = 0);
    const float turn = float(facing()) * kTurn;
    wrf(control + kPace, std::sin(turn) * m.glide), wrf(control + kPace + 8, std::cos(turn) * m.glide);
    if (now.act != kFloat) return;
    float feet = rdf(control + kFeet);
    if (!m.falls) m.lift = std::min(kLiftMost, m.lift + 24), feet = std::max(feet, m.liftFrom + m.lift);
    else m.falls = std::min(m.falls + 1, 60), feet -= float(m.falls);
    wrf(control + kPace + 4, 0);
    wrf(control + kFeet, feet);
}

}  // namespace

void shotFrom(Guest& g, const float* from, const float* to, u32 size, u32 life, u32 weapon) {
    float way[3];
    if (unit(from, to, way)) bullet(g, from, way, kTracer | kSparks, size, life, weapon);
}

// Nothing in his hands, and the mission does not give him a weapon to learn
bool powersGo() {
    const Mission* q = mission();
    const u32 r = record();
    return q && r && !rs16(r + kWeaponNow) && (!q->weapon || q->weapon == s32(kSocom));
}

bool enemyNear(float reach) {
    float at[3];
    him(at, 0);
    bool any = false;
    eachActor([&](u32 a) {
        any |= standing(a) && std::hypot(rdf(a + kSoldierPos) - at[0], rdf(a + kSoldierPos + 8) - at[2]) < reach;
    });
    for (int i = 0; i < now.targets; i++) {
        const TargetNow& t = now.target[i];
        any |= t.up && t.in && t.shown && std::hypot(t.at[0] - at[0], t.at[2] - at[2]) < reach;
    }
    return any;
}

void powersStart() {
    now.powers = {};
    if (const s32 left = reserve(); left >= 0) me().rounds = std::min(kCylinder, left);
}

void powersFrame(Guest& g) {
    if (now.cry && now.player == kOcelot) {
        float at[3];
        him(at);
        sound(kPlayerSounds, now.cry > 1 ? 1563 : 1552, at);
    }
    if (now.player == kOcelot) ocelotFrame(g);
    if (now.player == kMantis) mantisFrame(g);
}

void powersState(Guest& g, s32 frame) {
    if (now.act == kLowWalk) lowWalk(g, frame);
    if (now.act == kFloat) floats(g, frame);
}

bool powersControl(u32 control) {
    if (now.player != kMantis) return false;
    mantisGoes(control);
    return true;
}

bool handShown() { return now.player != kOcelot || me().drawn || me().reload || rd32(A.firstPerson); }

// The Ninja's: a bolt from his arm
constexpr s32 kCannonAgain = 80;
constexpr u32 kRaises = 3;
constexpr float kPalm[3] = {0, 0, 0};
void powersCannon(Guest& g) {
    PowersNow& m = me();
    if (m.wait) return;
    float from[3], way[3];
    him(from);
    const Mark w = before(g, from, facing(), 420, kFarOff, true, true);
    if (w.any()) {
        faceTo(int(std::lround(std::atan2(w.at[0] - from[0], w.at[2] - from[2]) / kTurn)) & 4095);
        if (!unit(from, w.at, way)) return;
    } else {
        const float turn = float(facing()) * kTurn;
        way[0] = std::sin(turn), way[1] = 0, way[2] = std::cos(turn);
    }
    upperAnim(g, kRaises, 0.6f, 4);  // (as Snake raises his gun)
    m.drawn = 40;
    onBone(kLeftHand, kPalm, from);
    for (int i = 0; i < 3; i++) from[i] += way[i] * 300;
    bullet(g, from, way, kTracer | kSparks | kHole | kGreen | kHeard, 90, 100, kRifle);
    g.call(A.gunFlash, {aimed(g, from, way), 0, 0});
    sound(kNinjaSounds, 208, from);
    now.heard = kLoudShot;
    him(now.heardAt, 0);
    m.wait = kCannonAgain;
    now.shots++;
}

// What he has left, below on the right, where the game shows a weapon
void powersText() {
    if (now.phase != Phase::Run || !powersGo()) return;
    const PowersNow& m = me();
    if (now.player == kOcelot) {
        std::string s;
        for (s32 i = 0; i < kCylinder; i++) s += i < m.rounds ? 'I' : '.';
        put(448, 372, s, m.reload ? 0xC83030 : 0xC8C8C8);
        if (reserve() >= 0) put(448, 394, std::to_string(reserve()), 0xC8C8C8);
    } else if (now.player == kMantis) {
        std::string s;
        for (int i = 0; i < 10; i++) s += float(i) < m.will / kWillMost * 10 ? 'I' : '.';
        put(440, 372, s, m.will < 100 ? 0xC83030 : 0xC8C8C8);
    }
}

}  // namespace rt::vr
