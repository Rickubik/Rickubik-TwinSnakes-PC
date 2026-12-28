// VR Missions: the disc's giant ("godzila.c"): one of its soldiers, drawn seven times his size, who comes along his ways to
// the one he is after. He sees and hears nothing, no wall stops him, and only what goes off on him hurts him: five boxes on
// his body, each of a leg's width, stop a missile, and a blast there takes 256 of the life his mission gives him.
#include "vr_core.h"

#include <algorithm>
#include <cmath>

namespace rt::vr {
namespace {

constexpr int kParts = 5, kGiants = 2;
constexpr u32 kBones[kParts] = {0, 2, 12, 14, 18};  // his hips, chest, head and shins
constexpr float kPart[3] = {600, 1500, 600}, kNear = 800;
constexpr int kBlastHurts = 256, kStunned = 70, kFallen = 150;  // frames
constexpr int kWaits = 0, kWalks = 1, kStaggers = 164, kFalls = 146;  // his motions
constexpr float kPace = 18;                                           // a soldier's own: so far in a frame
constexpr s32 kTurns = 24;                                            // of 4096, in a frame
constexpr u32 kFeet = 0x3C, kYaw = 0x22, kYawTo = 0x2A;  // in his control
constexpr float kHerReach = 1500;
// what he is heard by ("godzila.c"): a foot and the other as they come down, two cries when he is hit, his fall and the two
// blows of it, so many frames after (his roar is his mission's own program's)
constexpr u32 kFoot[2] = {198, 197}, kCries[2] = {132, 139}, kDrops = 201, kBlows[2] = {205, 206};
constexpr int kBlowAt[2] = {86, 146};
constexpr float kStepRise = 90;
constexpr u32 kABody = 0x01000000, kSecondFlags = 816, kHerMark = 0x10000000;  // (from a soldier's brain: his script's -t)
constexpr u32 kAllJoints = 0xFFFFFF, kBoneAt = 444, kBoneBytes = 324;    // an object's bones, each with where it is

u32 partAt(int n, int k) { return kTargetsAt + u32(kMaxTargets + kMaxPanes + kParts * n + k) * kTargetBytes; }

void partPlace(u32 body, int k, float* to) {
    const u32 m = rd32(body) + kBoneAt + kBoneBytes * kBones[k] + 48;
    for (u32 j = 0; j < 3; j++) to[j] = rdf(m + 4 * j);
}

void partsGone(Guest& g, ScriptNow::Man& m, int n) {
    for (int k = 0; k < kParts && m.solid; k++) g.call(A.tgtFree, {partAt(n, k)});
    m.solid = false;
}

void moves(Guest& g, u32 body, int motion) {
    const u32 layer = rd32(rd32(body + 4) + 4);
    if (inRam(layer) && int(rd32(layer)) != motion) g.callWithStack(A.motionSet, {body, 0, u32(motion), 0, 12, kAllJoints, 0}, {});
}

const std::vector<RoutePoint>* wayOf(int route) {
    const auto& ways = mission()->prog.ways;
    const auto it = ways.find(route);
    return it == ways.end() || it->second.empty() ? nullptr : &it->second;
}
float from(const float* p, const RoutePoint& q) { return std::hypot(p[0] - q.at[0], p[2] - q.at[2]); }

// At the end of the way he was told to take he goes on along the one that starts nearest
int nextWay(const ScriptNow::Man& m, const float* p) {
    int next = -1;
    float least = 6000;
    for (const auto& q : mission()->prog.ways)
        if (q.first != m.route && q.second.size() > 1 && from(p, q.second[0]) < least) least = from(p, q.second[0]), next = q.first;
    return next;
}

// one frame of his walk: true, he is on his way
bool walks(ScriptNow::Man& m, u32 control) {
    const auto* w = wayOf(m.route);
    if (!w || w->size() < 2) return false;
    if (m.way != m.route) m.way = m.route, m.leg = 1;
    float p[3] = {rdf(control), 0, rdf(control + 8)};
    const float* to = (*w)[size_t(m.leg)].at;
    const float dx = to[0] - p[0], dz = to[2] - p[2], far = std::hypot(dx, dz);
    if (far > kPace) {
        wrf(control, p[0] + dx * kPace / far), wrf(control + 8, p[2] + dz * kPace / far);
        const s32 want = s32(std::lround(std::atan2(dx, dz) * 2048 / 3.14159265f)), is = rs16(control + kYaw);
        const s32 off = ((want - is + 2048) & 4095) - 2048;
        ws16(control + kYaw, is + std::clamp(off, -kTurns, kTurns)), ws16(control + kYawTo, is + std::clamp(off, -kTurns, kTurns));
        return true;
    }
    if (size_t(++m.leg) < w->size()) return true;
    m.leg--;
    const int next = nextWay(m, p);
    if (next < 0) return false;
    logf("vr", "stage %d: the giant %04X goes on along way %d", now.stage, m.name, next);
    m.route = next, m.told = true;
    m.way = next, m.leg = 0;
    return true;
}

}  // namespace

// his body takes its place, larger
bool giantPut(Ctx& c, u32 index) {
    const u32 object = c.r[3];
    for (const auto& m : now.script.man) {
        if (!m.size || !inRam(m.actor) || rd32(m.actor + kSoldierBody) != object) continue;
        original(c, index);
        const float feet = rdf(m.actor + kSoldierPos + kFeet);
        for (u32 k = 0; k < 11; k++)
            if (k % 4 < 3) wrf(object + 4 + 4 * k, rdf(object + 4 + 4 * k) * m.size);
        wrf(object + 56, feet + (rdf(object + 56) - feet) * m.size);
        return true;
    }
    return false;
}

// his body moves: by itself, once he is on his way
bool giantMoves(Ctx& c) {
    const u32 control = c.r[3];
    for (auto& m : now.script.man) {
        if (!m.size || !m.actor || control != m.actor + kSoldierPos) continue;
        if (now.phase != Phase::Run || (!m.way && !m.route)) return false;
        for (u32 k = 0; k < 3; k++) wrf(control + 0x10 + 4 * k, 0);
        m.goes = !m.stun && !m.fallen && walks(m, control);
        Guest g(c);
        g.call(A.mtxSet, {control, control + 32});  // (where his body is to be: as the game's own ends)
        return true;
    }
    return false;
}

// a foot comes down: its shin, that was up by more than a little, goes down no more
void footfalls(ScriptNow::Man& m, u32 body, const float* at) {
    float* const legs[2] = {m.leg0, m.leg1};
    for (int k = 0; k < 2; k++) {
        float p[3];
        partPlace(body, 3 + k, p);
        float &was = legs[k][0], &top = legs[k][1];  // (top: the highest since the last step, 0 once it has been heard)
        const float high = p[1] - at[1];
        if (high > was) top = std::max(top, high);
        else if (top > 0 && was - high < 1.5f && top - high > kStepRise) stageSound(kFoot[k], p), top = 0;
        if (high > was && top == 0) top = high;
        was = high;
    }
}

void giantsBlast(const float* at) {
    for (int i = 0; i < kMaxMen; i++) {
        auto& m = now.script.man[i];
        if (m.kind == kFriend && inRam(m.actor)) {
            const u32 p = m.actor + kSoldierPos;
            m.hit |= std::hypot(at[0] - rdf(p), at[1] - rdf(p + 4), at[2] - rdf(p + 8)) < kHerReach;
        }
        if (!m.size || !m.solid || m.fallen) continue;
        const u32 body = bodyOf(m.actor);
        for (int k = 0; k < kParts && body; k++) {
            float p[3], far = 0;
            partPlace(body, k, p);
            for (int j = 0; j < 3; j++) far = std::max(far, std::fabs(at[j] - p[j]) - kPart[j]);
            if (far > kNear) continue;
            m.life -= kBlastHurts, m.stun = kStunned;
            if (m.life >= 0) stageSound(kCries[u32(m.life / kBlastHurts) & 1], p);
            logf("vr", "stage %d: the giant %04X is hit: %d left", now.stage, m.name, m.life);
            break;
        }
    }
}

void giantsFrame(Guest& g) {
    int n = 0;
    for (int i = 0; i < kMaxMen && n < kGiants; i++) {
        auto& m = now.script.man[i];
        if (!m.size) continue;
        const int me = n++;
        const u32 a = m.actor, body = inRam(a) ? bodyOf(a) : 0;
        if (!body) continue;
        const u32 map = rd32(A.mapNow);
        const float heard[3] = {rdf(a + kSoldierPos), rdf(a + kSoldierPos + kFeet), rdf(a + kSoldierPos + 8)};
        for (int k = 0; k < kParts && !m.fallen; k++) {
            float p[3];
            partPlace(body, k, p);
            if (m.solid) g.call(A.tgtMove, {partAt(me, k), g.floats({p[0], p[1], p[2], 1}), map});
            else targetBorn(g, partAt(me, k), kGiantParts + i, p, kPart);
        }
        m.solid = !m.fallen;
        if (m.life < 0 && !m.fallen) {
            m.fallen = 1, m.stun = 0;
            stageSound(kDrops, heard);
            partsGone(g, m, me);
        }
        if (!m.way && !m.fallen && !m.stun) continue;  // (he stands where he was made)
        wr32(a + kSoldierDecide, kHostFnAt + 4);
        if (rd32(a + kSoldierState) != A.soldierStands) wr32(a + kSoldierState, A.soldierStands), wr32(a + kSoldierStep, 0);
        m.posed = true;
        moves(g, body, m.fallen ? kFalls : m.stun ? kStaggers : m.goes ? kWalks : kWaits);
        if (m.goes && !m.stun && !m.fallen) footfalls(m, body, heard);
        for (int k = 0; k < 2; k++)
            if (m.fallen == kBlowAt[k]) stageSound(kBlows[k], heard);
        if (m.stun) m.stun--;
        if (m.fallen && m.fallen <= kFallen && m.fallen++ == kFallen) scriptRuns(g, m.proc);
        if (now.phase != Phase::Run) return;
    }
}

// Her soldier's script has a mark of its own among its flags: her body is made of her model, which moves as his would
void friendModel(Ctx& c) {
    if (c.r[4] != kGenome || !(c.r[5] & kABody) || !now.withFriend) return;
    const u32 a = c.r[3] - kSoldierBody;
    // (a dead man's body left lying is made here too: an actor of another kind, and a shorter one)
    if (inRam(a) && rd32(a + 4) == A.soldierAct && rd32(a + kSoldierBrain + kSecondFlags) & kHerMark) c.r[4] = kMeryl;
}

// She stands guard where she is. What goes off near her is the end: her own procedure
void friendsFrame(Guest& g) {
    for (auto& m : now.script.man) {
        if (m.kind != kFriend || !inRam(m.actor)) continue;
        const u32 a = m.actor;
        wr32(a + kSoldierDecide, kHostFnAt + 4);
        if (rd32(a + kSoldierState) != A.soldierStands) wr32(a + kSoldierState, A.soldierStands), wr32(a + kSoldierStep, 0);
        m.posed = true;
        if (const auto* w = wayOf(m.route))
            for (u32 at : {kYaw, kYawTo}) ws16(a + kSoldierPos + at, s32((*w)[0].orders >> 8 & 3) * 1024);
        if (!m.hit || now.phase != Phase::Run) continue;
        m.hit = false;
        scriptRuns(g, m.proc);
        return;
    }
}

void giantsEnd(Guest& g) {
    int n = 0;
    for (auto& m : now.script.man)
        if (m.size && n < kGiants) partsGone(g, m, n++);
}

}  // namespace rt::vr
