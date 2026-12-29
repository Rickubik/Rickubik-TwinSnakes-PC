// VR Missions: what else of the disc's rooms moves or shows by itself: doors, the lights that look for him, what someone
// wears or carries, blood on the floor, the furnace. Each piece is a prop of the stage's script made for it, told apart by
// where it is born: 100 * its number, 30000 under the ground, 2000. The disc's ticks are thirtieths of a second.
#include "vr_core.h"

#include <algorithm>
#include <cmath>

namespace rt::vr {
namespace {

constexpr u32 kPropPos = 336, kPropTurn = 368, kPropObject = 32;
constexpr float kHidden = 30100.f, kTurn = 0.0015339808f;  // (4096 a turn)
constexpr int kLookWait = 61;  // how long a light stays at each end of its way
constexpr u32 kBox = 16;  // the item: the cardboard box
constexpr s32 kPrintSeen = 6;  // (of the game's noises: a slight one)

using Kind = Piece::Kind;

void put(Guest& g, u32 a, const float* at, int pitch, int yaw) {
    for (u32 i = 0; i < 3; i++) wrf(a + kPropPos + 4 * i, at[i]);
    ws16(a + kPropTurn, pitch), ws16(a + kPropTurn + 2, yaw);
    g.call(A.mtxSet, {a + kPropPos, a + kPropTurn});
    g.call(A.objPut, {rd32(a + kPropObject)});
}

// a leaf of a door: it slides away as someone the door is told of comes near, and back a second after he has gone
void door(Guest& g, const Piece& d, PieceNow& t, bool running) {
    float p[3];
    const bool near =
        t.prop && snakePos(p) && std::hypot(p[0] - d.n[1], p[2] - d.n[3]) < 1900 && std::fabs(p[1] - d.n[2]) < 4000;
    if (running) {
        if (near && t.hold) t.hold = 60;
        else if (t.hold) t.hold--;
        const float full = std::fabs(d.n[5]), step = d.n[6] / 2;
        t.v = std::clamp(t.v + (t.hold ? step : -step), 0.f, full);
        if (const bool shut = t.v < full * 0.6f; shut != t.on) t.on = shut, bar(int(d.n[0]), shut);
    }
    const float way = d.n[4] * kTurn, by = d.n[5] < 0 ? -t.v : t.v;
    const float at[3] = {d.n[1] + std::cos(way) * by, d.n[2], d.n[3] - std::sin(way) * by};
    if (t.prop) put(g, t.prop, at, 0, int(d.n[4]));
}

// A light looks for him: it turns between two ends, and he is found out as soon as he is in it; in the cardboard box only
// if he has moved
void light(Guest& g, const Piece& d, PieceNow& t, bool running) {
    const float range = d.n[7], pace = d.n[8] / 2;
    if (running) {
        if (t.hold) t.hold--;
        else {
            t.v += t.on ? -pace : pace;
            if (std::fabs(t.v) >= range) t.v = t.on ? -range : range, t.on = !t.on, t.hold = 2 * kLookWait;
        }
    }
    const float pitch = d.n[4] * kTurn, yaw = (d.n[5] + t.v) * kTurn;
    const float way[3] = {std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const float far = (d.n[1] - d.n[3]) / std::max(0.05f, std::sin(pitch));
    if (t.prop && d.kind == Kind::Ray) put(g, t.prop, d.n, int(d.n[4]), int(d.n[5] + t.v) & 4095);
    if (t.prop && d.kind == Kind::Spot) {
        const float at[3] = {d.n[0] + way[0] * far, d.n[3] + 15, d.n[2] + way[2] * far};
        put(g, t.prop, at, 0, int(d.n[5] + t.v) & 4095);
    }
    float p[3];
    if (!running || d.kind != Kind::Ray || !snakePos(p)) return;
    float to[3] = {p[0] - d.n[0], d.n[3] - d.n[1], p[2] - d.n[2]};
    const float n = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
    const bool in = n > 1 && std::fabs(p[1] - 1000 - d.n[3]) < 2500 &&
                    (to[0] * way[0] + to[1] * way[1] + to[2] * way[2]) / n > std::cos(d.n[6] * kTurn);
    const bool boxed = record() && rs16(record() + kItemNow) == int(kBox);
    if (!in) t.was = false;
    else if (!boxed) now.seenByBeam = true;
    else if (!t.was) t.was = true, std::copy(p, p + 3, t.at);
    else if (std::hypot(p[0] - t.at[0], p[2] - t.at[2]) > 50) now.seenByBeam = true;
}

// something on a part of someone's body: the game's objects go with another's as his weapon does
void held(Guest& g, PieceNow& t) {
    if (!t.prop) return;
    const u32 obj = t.prop + kPropObject;
    if (!t.on) return;
    if (!t.was) {
        u32 body = 0;
        if (t.who == kNobody) body = snake();
        else if (const u32 a = now.script.man[t.who].actor; a && inRam(a)) body = bodyOf(a);
        if (!body || !rd32(obj)) return;
        g.call(A.objJoin, {obj, body, u32(t.joint)});
        t.was = true;
    }
    if (t.who != kNobody && now.script.man[t.who].out) return;
    g.call(A.objFrame, {obj});
}

// whatever goes into the furnace does not come out
void furnace(Guest& g, const Piece& d, PieceNow& t, bool running) {
    if (!running) return;
    const auto in = [&](const float* p, float lower) {
        return p[0] > d.n[0] && p[0] < d.n[3] && p[1] - lower < d.n[4] && p[1] > d.n[1] - 3000 && p[2] > d.n[2] &&
               p[2] < d.n[5];
    };
    float p[3];
    if (snakePos(p) && in(p, 900) && p[1] < d.n[4]) return fail(Why::Fell);
    const float at[3] = {(d.n[0] + d.n[3]) / 2, (d.n[1] + d.n[4]) / 2 - 400, (d.n[2] + d.n[5]) / 2};
    const float half[3] = {(d.n[3] - d.n[0]) / 2, (d.n[4] - d.n[1]) / 2 - 400, (d.n[5] - d.n[2]) / 2},
                force[3] = {0, 10, 0};
    if (++t.hold % 4 == 0) blow(g, at, half, 1000, 0, force);
}

// Footprints in the snow: his own last thirteen seconds, and the guards go where they lead; a soldier's of a mystery's a
// minute. One model holds them all (its points and its picture's, in the game's memory), after four that stay as they were
// made: they tell where the picture's four strengths are
constexpr u32 kObjectModel = 0x48, kModelPoints = 0x50, kModelPicture = 0x58, kModelCount = 0x42;
constexpr float kStride = 620, kRunStride = 900, kFootHalf = 70, kFootLong = 140;
constexpr u16 kHisPrint = 2 * 391, kTheirPrint = 2 * 1800, kTheirFade = 2 * 690;

void printsDraw(const Piece& d, PieceNow& t) {
    const u32 obj = t.prop ? rd32(t.prop + kPropObject) : 0, model = inRam(obj) ? rd32(obj + kObjectModel) : 0;
    const int n = int(d.n[0]);
    if (!inRam(model) || rd16(model + kModelCount) != u32(8 * (n + 4))) return;
    const u32 points = rd32(model + kModelPoints), picture = rd32(model + kModelPicture);
    if (!inRam(points) || !inRam(picture)) return;
    for (int k = 0; k < n && k < kMaxPrints; k++) {
        const PrintNow& p = now.print[k];
        // its corners in a ring: ahead on the left, behind, behind on the right, ahead
        static constexpr float kSide[4] = {-1, -1, 1, 1}, kAhead[4] = {1, -1, -1, 1};
        const float a = p.yaw * kTurn, s = std::sin(a), c = std::cos(a), y = p.left ? d.n[3] + 13 : d.n[3] - 30;
        const float f = p.whole > kTheirFade ? std::min(1.f, float(p.left) / kTheirFade)
                        : p.whole            ? float(p.left) / p.whole
                                             : 0;
        const u32 level = f > .75f ? 0 : f > .5f ? 1 : f > .25f ? 2 : 3;
        for (int side = 0; side < 2; side++) {  // (seen from above, whichever way round the picture is drawn)
            static constexpr int kOrder[2][4] = {{0, 1, 3, 2}, {3, 2, 0, 1}};
            const u32 at = u32(4 * (4 + k + side * (n + 4)));
            for (u32 j = 0; j < 4; j++) {
                const int q = kOrder[side][j], from = p.mirrored ? 3 - q : q;
                const float u = p.left ? kSide[q] * kFootHalf : 0, v = p.left ? kAhead[q] * kFootLong : 0;
                ws16(points + 6 * (at + j), s32(p.x + u * c + v * s));
                ws16(points + 6 * (at + j) + 2, s32(y));
                ws16(points + 6 * (at + j) + 4, s32(p.z - u * s + v * c));
                static constexpr u32 kPlace[4] = {0, 1, 3, 2};  // (a corner's among the four points of its strip)
                wr32(picture + 4 * (at + j), rd32(picture + 4 * (4 * level + kPlace[from])));
            }
        }
    }
}

// One of the disc's soldiers who comes on them follows them: here they are something he hears, the freshest he sees
void printsFollowed(const Piece& d) {
    eachActor([&](u32 a) {
        if (rd32(a + 4) != A.soldierAct || rd32(a + kSoldierBrain + 772) != 0) return;
        const float x = rdf(a + kSoldierPos), z = rdf(a + kSoldierPos + 8), turn = rs16(a + kSoldierDir) * kTurn;
        const PrintNow* best = nullptr;
        for (int k = 0; k < 48; k++) {
            const PrintNow& p = now.print[k];
            const float dx = p.x - x, dz = p.z - z, far = std::hypot(dx, dz);
            if (!p.left || far > 4000 || far < 500 || std::min(std::fabs(dx), std::fabs(dz)) > 1200) continue;
            if ((dx * std::sin(turn) + dz * std::cos(turn)) < far * .7071f) continue;
            if (!best || p.left > best->left) best = &p;
        }
        if (best && lab()) logf("vr", "a guard at %.0f %.0f sees a footprint at %.0f %.0f", x, z, best->x, best->z);
        if (best)
            now.heard = kPrintSeen, now.heardAt[0] = best->x, now.heardAt[1] = d.n[3] + 500, now.heardAt[2] = best->z;
    });
}

void prints(Guest& g, const Piece& d, PieceNow& t, bool running) {
    if (running) {
        for (PrintNow& p : now.print) p.left -= p.left != 0;
        for (int i = 0; i < kWalkers; i++) {
            float at[3];
            const u32 who = u32(d.n[1]);
            if (i ? !(who & 2) || !manPrints(i - 1, at) : !(who & 1) || !snakePos(at)) continue;
            WalkerNow& w = now.walker[i];
            const float dx = at[0] - w.x, dz = at[2] - w.z, step = std::hypot(dx, dz);
            w.x = at[0], w.z = at[2];
            if (step > 400 || at[0] < d.n[2] || at[0] > d.n[5] || at[2] < d.n[4] || at[2] > d.n[7] ||
                std::fabs(at[1] - 1000 - d.n[3]) > 700) {
                w.gone = 0;
                continue;
            }
            w.gone += step;
            if (step < 2 || w.gone < (step > 35 ? kRunStride : kStride)) continue;
            w.gone = 0, w.other = !w.other;
            const int first = i && who & 1 ? 48 : 0, most = i ? 128 : 48;
            s32& next = now.printNext[i != 0];
            PrintNow& p = now.print[first + next];
            next = (next + 1) % most;
            const float side = w.other ? 95.f : -95.f;
            p.x = at[0] + dz / step * side, p.z = at[2] - dx / step * side;
            p.yaw = s16(std::lround(std::atan2(dx, dz) / kTurn));
            p.left = p.whole = i ? kTheirPrint : kHisPrint, p.mirrored = w.other;
        }
        if (u32(d.n[1]) & 1 && now.timer % 20 == 0) printsFollowed(d);
    }
    if (t.prop && !t.was) {
        const float at[3] = {};
        put(g, t.prop, at, 0, 0), t.was = true;
    }
    printsDraw(d, t);
}

}  // namespace

// a soldier's body: his model and its motions' player (28 parts; Snake's has 23)
u32 bodyOf(u32 actor) {
    const u32 at = actor + kSoldierBody;
    return inRam(actor) && inRam(rd32(at)) && inRam(rd32(at + 4)) ? at : 0;
}

void thingsStart(Guest& g) {
    std::fill(std::begin(now.piece), std::end(now.piece), PieceNow{});
    std::fill(std::begin(now.print), std::end(now.print), PrintNow{});
    std::fill(std::begin(now.walker), std::end(now.walker), WalkerNow{});
    now.printNext[0] = now.printNext[1] = 0;
    const Mission* q = mission();
    for (size_t k = 0; q && k < q->pieces.size() && k < size_t(kMaxPieces); k++) {
        PieceNow& t = now.piece[k];
        const Piece& d = q->pieces[k];
        if (d.kind == Kind::Door) t.on = true, bar(int(d.n[0]), true);
        if (d.kind == Kind::Ray || d.kind == Kind::Spot) t.hold = 2 * kLookWait;
    }
    (void)g;
}

void thingsFrame(Guest& g, bool running) {
    const Mission* q = mission();
    if (!q || q->pieces.empty()) return;
    const size_t n = std::min(q->pieces.size(), size_t(kMaxPieces));
    if (now.timer % 30 == 0) {
        eachActor([&](u32 a) {
            if (rd32(a + 4) != A.propAct || rdf(a + kPropPos + 4) != -30000.f || rdf(a + kPropPos + 8) != 2000.f)
                return;
            const long k = std::lround(rdf(a + kPropPos) / 100);
            if (k < 0 || size_t(k) >= n || now.piece[k].prop) return;
            now.piece[k].prop = a;
            if (lab()) logf("vr", "piece %ld: %08X, its model %08X", k, a, rd32(a + kPropObject));
        });
    }
    for (size_t k = 0; k < n && now.phase != Phase::Failed; k++) {
        const Piece& d = q->pieces[k];
        PieceNow& t = now.piece[k];
        switch (d.kind) {
        case Kind::Door: door(g, d, t, running); break;
        case Kind::Ray:
        case Kind::Spot: light(g, d, t, running); break;
        case Kind::Held: held(g, t); break;
        case Kind::Blood:
            if (t.prop && t.on != t.was) {
                const float at[3] = {0, t.on ? 0 : kHidden, 0};
                put(g, t.prop, at, 0, 0), t.was = t.on;
            }
            break;
        case Kind::Furnace: furnace(g, d, t, running); break;
        case Kind::Prints: prints(g, d, t, running); break;
        }
    }
}

// a mission's program: a door is told that someone is there; something shows, on someone's body or by itself
void thingTold(u32 name) {
    const Mission* q = mission();
    for (size_t k = 0; q && k < q->pieces.size() && k < size_t(kMaxPieces); k++)
        if (q->pieces[k].name == name && q->pieces[k].kind == Kind::Door) now.piece[k].hold = 60;
}
void thingMade(u32 name, int who, int joint) {
    const Mission* q = mission();
    for (size_t k = 0; q && k < q->pieces.size() && k < size_t(kMaxPieces); k++) {
        if (q->pieces[k].name != name || q->pieces[k].kind == Kind::Door) continue;
        PieceNow& t = now.piece[k];
        t.on = true, t.who = s32(who), t.joint = s32(joint);
        if (q->pieces[k].kind == Kind::Held) t.was = false;
    }
}

}  // namespace rt::vr
