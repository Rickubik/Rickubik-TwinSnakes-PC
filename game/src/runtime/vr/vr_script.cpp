// VR Missions: the special missions' own programs.
//
// On the disc each of these missions is a script: what is made as the stage comes in, what a zone runs when someone walks
// into it, what a death or a delay does, and a goal that waits for one of them. The converter keeps that program as it
// is (vr_data.h, Program) and it is run here, with the port's own targets, cameras and goal and the game's own soldiers
// in the places of the disc's actors. The disc's ticks are thirtieths of a second: two frames each.
#include "vr_core.h"

#include <algorithm>
#include <cmath>

namespace rt::vr {
namespace {

ScriptNow& S = now.script;

// the disc's names
constexpr u32 kIn = 0x0DD2, kOut = 0xD5CC, kAny = 0x14C9;
constexpr u32 kSnake = 0x21CA, kGoal = 0xED86, kViews = 0xC356;
constexpr u32 kDrawn = 0x1180000A, kPlaceVar = 0x11800010, kWeaponVar = 0x1180001C;
constexpr int kAhead = 85;  // the ticks the disc's window takes to go once the briefing ends: here the play starts then
constexpr int kFirstWay = 44;  // the stage's routes from there on are the disc's
constexpr float kNowhere = 30000.f;  // (a height: "no place given")
// a man's traits: he leaves his footprints in the snow, his belly aches, he runs once he is told to go, he is the dead one,
// he only seems to be, he is not yet known for what he is
constexpr u32 kPrints = 1, kAches = 2, kRuns = 4, kLies = 8, kSeemsDead = 64, kShy = 256;
constexpr u32 kGiant = 0xCB1F;
constexpr u32 kBump = 10, kBumpSound = 78;  // what he does at a point of his route: he walks into the wall

// a soldier's own structures, from his actor's address
constexpr u32 kBrain = kSoldierBrain, kWayWait = 0x2432, kForGood = 20000, kWay = 0x243C, kWayFirst = 0x243E,
              kWayPoint = 0x2440;  // the wait: frames left at the point he is at
constexpr u32 kEvents = kSoldierEvents,
              kStays = 390;  // in his brain: what has just happened, a bit each; 3: he is to go away
constexpr u32 kEventBack = 0x80000000, kMode = 772,
              kModeDead = 4;  // his brain in its dead mode: this brings him back at once

const Program& program() { return mission()->prog; }

s32& var(u32 id) {
    static s32 none;
    for (auto& v : S.var) {
        if (v.id == id) return v.v;
        if (!v.id) {
            v.id = id;
            return v.v;
        }
    }
    logf("vr", "program: no room for variable %08X", id);
    return none = 0;
}
// the disc's weapons (SOCOM, FA-MAS, grenade, Nikita, Stinger, claymore, C4, stun and chaff grenades, PSG1) and things
// (cigarettes, scope, three boxes, two pairs of goggles, gas mask, armour, ketchup, stealth, bandana, camera, ration,
// cold medicine, diazepam, two keys, bomb, mine detector, disc, rope, handkerchief, suppressor) by the game's numbers
constexpr s8 kWeapons[10] = {3, 18, 17, 6, 7, 8, 9, 10, 11, 4};
constexpr s8 kThings[24] = {17, 14, 16, 16, 16, 13, 12, 10, 7, -1, 8, -1, -1, 1, -1, 5, -1, -1, -1, 9, -1, -1, -1, 29};

s32 discWeapon() {
    const u32 r = record();
    const s32 w = r ? rs16(r + kWeaponNow) : 0;
    for (int k = 0; k < 10; k++)
        if (kWeapons[k] == w) return k;
    return -1;
}

// What a program does to the disc's status record reaches the game's: what is in his hands, how many of each he has.
// (His life is given him as he comes in)
void gear(u32 at, s32 v) {
    const u32 r = record(), ammo = rd32(A.ammo), most = rd32(A.ammoMax), item = rd32(A.items);
    if (!r) return;
    if (at == 0x1C) ws16(r + kWeaponNow, v >= 0 && v < 10 ? kWeapons[v] : 0);
    else if (at == 0x1E) ws16(r + kItemNow, v >= 0 && v < 24 && kThings[v] > 0 ? kThings[v] : 0);
    else if (at >= 0x22 && at < 0x36) {
        const u32 w = 2 * u32(kWeapons[(at - 0x22) / 2]);
        ws16(ammo + w, v);
        if (rs16(most + w) < v) ws16(most + w, v);
    } else if (at >= 0x36 && at < 0x4A) ws16(most + 2 * u32(kWeapons[(at - 0x36) / 2]), v);
    else if (at >= 0x4A && at < 0x7A && kThings[(at - 0x4A) / 2] > 0)
        ws16(item + 2 * u32(kThings[(at - 0x4A) / 2]), at == 0x78 && !v ? 1 : v);
}
s32 varRead(u32 id) { return id == kWeaponVar ? discWeapon() : var(id); }

s32 drawn(s32 n) {
    S.seed = S.seed * 1103515245u + 12345u;
    return n > 0 ? s32((S.seed >> 16 & 0x7FFF) % u32(n)) : 0;
}

void placed(const s32* v, float* to) {
    for (int i = 0; i < 3; i++) to[i] = float(v[i]) + program().shift[i];
}
Box boxOf(const s32* v) {
    Box b;
    placed(v, b.lo), placed(v + 3, b.hi);
    return b;
}

int manNamed(u32 name) {
    if (const Mission* q = mission())
        for (size_t i = 0; i < q->prog.men.size() && i < size_t(kMaxMen); i++)
            if (q->prog.men[i].name == name) return int(i);
    return -1;
}
const std::vector<RoutePoint>* wayOf(int route) {
    const auto it = program().ways.find(route);
    return it == program().ways.end() || it->second.empty() ? nullptr : &it->second;
}

void sound(Guest& g, u32 id) {
    // (from 128 on they are the stage's own; those below are every stage's, and the game has the menus' of them)
    if (id >= 128) stageSound(id);
    else if (id == 122 || id == 32) menuSound(g, 0xF9);
    else if (id == 31) menuSound(g, 0xF8);
    else if (id == 33) menuSound(g, 0xF7);
    else if (id == kPitFall) rt::vr::sound(kRoomSounds, kPitFall, nullptr, .6f);
}

void goalRun(Guest& g);

class Run {
public:
    Run(Guest& g, const s32* args) : g_(g), w_(program().words) {
        for (int i = 0; i < 7; i++) a_[i] = args ? args[i] : 0;
    }

    void block(u32 at) {
        if (!at || w_[at].kind != Word::Block || depth_ > 24) return;
        depth_++;
        for (u32 i = at + 1; i < w_[at].end;) {
            if (w_[i].kind == Word::Open) command(i);
            i = after(i);
        }
        depth_--;
    }
    static void proc(Guest& g, u32 name, const s32* args = nullptr) {
        const auto it = program().procs.find(name);
        if (it != program().procs.end()) Run(g, args).block(it->second);
    }

private:
    u32 after(u32 i) const { return (w_[i].end ? w_[i].end : i) + 1; }

    s32 value(u32& i) {
        const Word& w = w_[i];
        const u32 at = i;
        i = after(i);
        switch (w.kind) {
        case Word::Var: return varRead(u32(w.v));
        case Word::Arg: return w.v >= 1 && w.v <= 7 ? a_[w.v - 1] : 0;
        case Word::Sum: return sum(at);
        case Word::Block: return s32(at);
        default: return w.v;
        }
    }

    s32 sum(u32 at) {
        struct {
            s32 v;
            u32 id;
        } s[16] = {};
        int n = 0;
        for (u32 i = at + 1; i < w_[at].end;) {
            const Word& w = w_[i];
            if (w.kind != Word::Op) {
                if (n == 16) return 0;
                s[n].id = w.kind == Word::Var ? u32(w.v) : 0;
                s[n++].v = value(i);
                continue;
            }
            i++;
            if (n < 2) return 0;
            const s32 b = s[--n].v, a = s[n - 1].v;
            s32 v = 0;
            switch (w.v) {  // vr_data.cpp's order (those of one thing come with an empty one before it)
            case 0: v = -b; break;
            case 1: v = !b; break;
            case 2: v = ~b; break;
            case 3: v = a + b; break;
            case 4: v = a - b; break;
            case 5: v = a * b; break;
            case 6: v = b ? a / b : 0; break;
            case 7: v = b ? a % b : 0; break;
            case 8: v = a == b; break;
            case 9: v = a != b; break;
            case 10: v = a < b; break;
            case 11: v = a <= b; break;
            case 12: v = a > b; break;
            case 13: v = a >= b; break;
            case 14: v = a | b; break;
            case 15: v = a & b; break;
            case 16: v = a ^ b; break;
            case 17: v = a || b; break;
            case 18: v = a && b; break;
            case 19:
                if (s[n - 1].id) var(s[n - 1].id) = b;
                if (s[n - 1].id >> 16 == 0x1180) gear(s[n - 1].id & 0xFFFF, b);
                v = b;
                break;
            }
            s[n - 1] = {v, 0};
        }
        return n ? s[n - 1].v : 0;
    }

    // where an option's values begin (0: it is not there), and the values up to the next one
    u32 option(u32 at, char name) const {
        for (u32 i = at + 1; i < w_[at].end; i = after(i))
            if (w_[i].kind == Word::Opt && w_[i].v == name) return i + 1;
        return 0;
    }
    bool ends(u32 i) const {
        return w_[i].kind == Word::Opt || w_[i].kind == Word::Close || w_[i].kind == Word::BlockEnd ||
               w_[i].kind == Word::SumEnd;
    }
    int values(u32 i, s32* to, int most) {
        int n = 0;
        while (i && n < most && !ends(i)) to[n++] = value(i);
        return n;
    }
    s32 number(u32 at, char name, s32 none) {
        s32 v = none;
        values(option(at, name), &v, 1);
        return v;
    }

    void command(u32 at) {
        switch (u32(w_[at].v)) {
        case nameCode("call"): {
            s32 v[8] = {};
            values(at + 1, v, 8);
            proc(g_, u32(v[0]), v + 1);
            break;
        }
        case nameCode("if"): choose(at); break;
        case nameCode("eval"):
            if (w_[at + 1].kind == Word::Sum) sum(at + 1);
            break;
        case nameCode("rand"): {
            u32 i = at + 1;
            var(kDrawn) = drawn(value(i));
            break;
        }
        case nameCode("delay"): later(at); break;
        case nameCode("trap"):
        case nameCode("ntrap"): trap(at); break;
        case nameCode("mesg"): {
            s32 v[8] = {};
            const int n = values(at + 1, v, 8);
            if (n > 1) message(u32(v[0]), u32(v[1]), v + 2, n - 2);
            break;
        }
        case nameCode("chara"): made(at); break;
        case nameCode("camera"): camera(at); break;
        case nameCode("sound"): {
            s32 v[3];
            if (values(option(at, 'e'), v, 3) == 3) sound(g_, u32(v[2]));
            break;
        }
        case nameCode("func"): {
            float p[3];
            if (snakePos(p))
                for (u32 k = 0; k < 3; k++) var(kPlaceVar + 2 * k) = s32(p[k] - program().shift[k]);
            break;
        }
        case nameCode("menu"): S.radarOff = !number(at, 'r', !S.radarOff); break;
        default: break;
        }
    }

    // a condition and its block, then others after -i, and what is left after -e. (Some of the disc's blocks are followed
    // by a piece of themselves again: nothing the game ever ran)
    void choose(u32 at) {
        const u32 end = w_[at].end;
        for (u32 i = at + 1; i < end;) {
            const s32 yes = value(i);
            if (i < end && w_[i].kind == Word::Block) {
                if (yes) return block(i);
                i = after(i);
            }
            while (i < end && w_[i].kind != Word::Opt) i = after(i);
            if (i >= end) return;
            if (w_[i++].v == 'e') {
                if (w_[i].kind == Word::Block) block(i);
                return;
            }
        }
    }

    void later(u32 at) {
        const u32 e = option(at, 'e');
        if (!e || w_[e].kind != Word::Block) return;
        for (auto& d : S.delay) {
            if (d.block) continue;
            d.block = e;
            d.left = 2 * (number(at, 't', 0) - (S.begun ? 0 : kAhead));
            std::copy(a_, a_ + 7, d.arg);
            return;
        }
        logf("vr", "program: no room for a delay");
    }

    void trap(u32 at) {
        if (S.traps >= kMaxTraps) return;
        const bool plain = u32(w_[at].v) == nameCode("trap");
        s32 v[4] = {};
        const int n = values(at + 1, v, 4);
        auto& t = S.trap[S.traps];
        t = {};
        t.zone = u32(v[0]), t.who = u32(v[1]);
        t.dir = -1;
        if (plain) {
            t.what = u32(v[2]);
            t.block = n > 3 ? u32(v[3]) : 0;
        } else {
            t.what = u32(number(at, 'm', kAny));
            t.again = option(at, 'r') != 0;
            s32 d[2] = {-1, 512};
            if (values(option(at, 'd'), d, 2)) t.dir = d[0], t.near = d[1];
            const u32 e = option(at, 'e');
            t.block = e && w_[e].kind == Word::Block ? e : 0;
        }
        if (t.block) S.traps++;
    }

    void camera(u32 at) {
        s32 v[10] = {};
        const bool own = option(at, 's') != 0;  // one of the cameras that come and go; else the room's
        Box look, from;
        for (int i = 0; i < 3; i++) look.lo[i] = from.lo[i] = -32000, look.hi[i] = from.hi[i] = 32000;
        s32 b[6];
        if (values(option(at, 'b'), b, 6) == 6) from = boxOf(b);
        if (values(option(at, 'l'), b, 6) == 6) look = boxOf(b);
        if (own) {
            if (values(option(at, 's'), v, 10) < 10 || v[0] < 1 || v[0] > 3)
                return;  // (4, 5 and 7: before the briefing and after the end)
            auto& c = S.view[v[0]];
            c.fixed = v[1] != 0;
            c.at = look, c.from = from;
            if (c.fixed) placed(v + 4, c.eye), placed(v + 7, c.look), leans(c.eye, c.look);
            else away(c.off, v[7], v[8], v[9]);
            return;
        }
        auto& c = S.view[0];
        c.on = true, c.fixed = false;
        c.at = look, c.from = from;
        if (values(option(at, 'r'), v, 2) == 2) away(c.off, v[0], v[1], number(at, 't', 10000));
    }
    // (straight down a camera still has its side: the disc's looks north when nothing says otherwise)
    static constexpr float kLeast = 1.f / 512;
    static void away(float* off, s32 down, s32 turn, s32 far) {
        const float k = 6.28318531f / 4096, a = float(down) * k, b = float(turn) * k, d = float(far);
        float c = std::cos(a);
        if (std::fabs(c) < kLeast) c = c < 0 ? -kLeast : kLeast;
        off[0] = std::sin(b) * c * -d, off[1] = std::sin(a) * d, off[2] = std::cos(b) * c * -d;
    }
    static void leans(float* eye, const float* look) {
        const float far = std::fabs(eye[1] - look[1]) * kLeast;
        if (std::hypot(eye[0] - look[0], eye[2] - look[2]) < far) eye[0] = look[0], eye[2] = look[2] - far;
    }

    void message(u32 who, u32 what, const s32* v, int n) {
        if (who == kViews) {  // a camera comes on or goes off
            if (what >= 1 && what <= 3 && n) S.view[what].on = u32(v[0]) == kIn;
            return;
        }
        if (who == kGoal) return goal(what);
        if (const int i = manNamed(who); i >= 0) return man(i, what, v, n);
        if (what == 0x006B) {  // a barrier goes
            for (int k = 0; k < kMaxBars; k++)
                if (S.bar[k] && S.barName[k] == who) S.bar[k] = false, bar(k, false);
            return;
        }
        for (int k = 0; k < S.clues; k++) {
            auto& c = S.clue[k];
            if (c.name != who) continue;
            if (what == kIn) c.on = true;
            else if (what == kOut) c.on = false, c.seen = 0;
        }
        if (what == 0x9A1F || what == 0xC39B) targetsTold(g_, who, what);
        if (what == kIn) thingTold(who);
    }

    void goal(u32 what) {
        auto& q = S.goal;
        switch (what) {
        case 0x3041: q.stopped = true; break;
        case 0x2F6B:
        case 0xB247: q.stopped = false; break;
        case 0xBF4C: q.count++, rt::vr::sound(kRoomSounds, kTargetDown, nullptr, .8f); break;
        case 0x11F8:
            std::copy(q.to, q.to + 3, q.at);
            q.moved = true;
            break;
        case 0x48C1: goalRun(g_); break;
        case 0x586C:
        case 0xEB2E:
            if (now.phase == Phase::Run) fail(Why::Rule);
            break;
        case 0xA6F9:
            if (now.phase == Phase::Run) clear();
            break;
        default: break;
        }
    }

    void man(int i, u32 what, const s32* v, int n) {
        auto& m = S.man[i];
        switch (what) {
        case 0x430F:  // another route, from here or from where he comes back
            if (n < 1) break;
            m.route = v[0], m.told = false;
            m.own = n >= 4 && float(v[2]) < kNowhere;
            if (m.own) placed(v + 1, m.place);
            break;
        case 0: m.moved = true; break;
        case 0xF1BD: m.hide = true; break;
        case 0x1DC4: m.hide = false, m.out = false, m.ask = true; break;
        case 0xD359: m.trait &= s32(~kShy); break;
        default: break;  // (his poses at the end)
        }
    }

    void made(u32 at) {
        s32 v[4] = {};
        const int n = values(at + 1, v, 4);
        const u32 kind = u32(v[0]), name = u32(v[1]);
        const u32 mark = n > 2 && w_[at + 3].kind == Word::Mark ? u32(v[2]) : ~0u;
        switch (kind) {
        case 0x6E9A:
        case 0x173C:
        case 0xCB1F:
        case 0xB30A: soldier(at, name); break;
        case kFriend:
            if (const int i = manNamed(name); i >= 0) S.man[i].kind = kind, S.man[i].proc = u32(number(at, 'b', 0));
            break;
        case 0xC6D7:
        case 0x9EB7: {
            for (const char k : {'n', 'm', 'c', 's'}) {
                s32 p[8];
                const int c = values(option(at, k), p, 8);
                for (int j = 0; j < c; j++) proc(g_, u32(p[j]));
            }
            S.comes = number(at, 'w', 0) == 2;
            S.most = number(at, 'b', 5);
            s32 p[3 * kMaxPlaces];
            S.places = values(option(at, 'v'), p, 3 * kMaxPlaces) / 3;
            for (int k = 0; k < S.places; k++) {
                placed(p + 3 * k, S.place[k]);
                // (one of the disc's is written 13500 below its floor; the PlayStation's game takes the nearest one they walk on)
                if (S.place[k][1] < now.lowest - 5000) S.place[k][1] = now.lowest;
            }
            break;
        }
        case 0xED86:
        case 0x30C8: goalMade(at, kind == 0x30C8); break;
        case 0x548E:
        case 0x548F:
        case 0xDF0F:
        case 0x5490: {
            if (mark == ~0u) break;
            s32 back = number(at, 't', 0);
            if (option(at, 'u')) back = number(at, 'u', 0) * 30;
            if (back) back = 2 * std::max(back, 30);
            const bool moves = kind == 0xDF0F || kind == 0x5490;
            targetMake(g_, int(mark), name, u32(number(at, 'e', 0)), number(at, 'l', 150), option(at, 'l') != 0,
                       number(at, 's', -1), back, !moves || option(at, 'i'));
            break;
        }
        case 0xB103:
            if (mark >= u32(kMaxBars)) break;
            S.bar[mark] = true, S.barName[mark] = name;
            bar(int(mark), true);
            break;
        case 0x118C:
        case 0xF74B: {
            if (S.clues >= kMaxClues) break;
            auto& c = S.clue[S.clues++];
            c = {};
            c.name = name, c.proc = u32(number(at, 'e', 0));
            c.take = kind == 0xF74B, c.on = c.take;
            s32 p[3] = {}, s[2] = {30, 30};
            values(option(at, 'p'), p, 3), values(option(at, 's'), s, 2);
            placed(p, c.at);
            c.w = s[0], c.h = s[1], c.ticks = 2 * number(at, 'w', 15);
            if (c.take) piece(at, name, true);
            break;
        }
        case 0xEC77:
        case 0xB98C: piece(at, name, true); break;
        case 0x4E95: thingMade(name, kNobody, 0); break;
        case 0xF59E: {  // something on someone's body: its model, whose, on which of the disc's joints
            const u32 who = u32(number(at, 'c', 0));
            const int i = who == kSnake ? int(kNobody) : manNamed(who);
            if (who == kSnake || i >= 0) thingMade(u32(number(at, 'm', 0)), i, jointHere(number(at, 'u', 0)));
            break;
        }
        case 0x51C6: {
            s32 p[6];
            if (values(option(at, 'c'), p, 6) < 6) break;
            placed(p, S.cut.eye), placed(p + 3, S.cut.look), leans(S.cut.eye, S.cut.look);
            S.cut.left = 2 * number(at, 't', 30);
            break;
        }
        default: break;
        }
    }

    // a piece of the set shows
    void piece(u32 at, u32 name, bool on) {
        s32 p[3] = {};
        values(option(at, 'p'), p, 3);
        float to[3];
        placed(p, to);
        const auto& sets = program().sets;
        for (size_t k = 0; k < sets.size() && k < size_t(kMaxSets); k++)
            if (sets[k].name == name && std::fabs(sets[k].at[0] - to[0]) < 2 && std::fabs(sets[k].at[2] - to[2]) < 2)
                S.set[k] = on;
    }

    // the disc's bodies have 16 parts: hips, chest, right arm, neck, head, left arm, legs; here there are 21
    static int jointHere(int there) {
        static constexpr int kHere[16] = {0, 2, 4, 5, 6, 11, 12, 8, 9, 10, 13, 14, 15, 17, 18, 19};
        return there >= 0 && there < 16 ? kHere[there] : 0;
    }

    void soldier(u32 at, u32 name) {
        const int i = manNamed(name);
        if (i < 0) return;
        auto& m = S.man[i];
        m.name = name, m.kind = program().men[size_t(i)].kind;
        m.proc = u32(number(at, 'e', 0));
        m.look = number(at, 'b', 0), m.trait = number(at, 'k', 0);
        m.again = m.look == 90 ? 0 : number(at, 'g', 255);
        m.route = number(at, 'r', 0), m.told = true;
        m.move = m.route != program().men[size_t(i)].route;
        if (m.kind == kGiant) m.size = float(4096 + number(at, 's', 0)) / 4096, m.life = number(at, 'l', 0);
    }

    void goalMade(u32 at, bool match) {
        auto& q = S.goal;
        q = {};
        q.made = true, q.match = match;
        s32 p[3] = {};
        values(option(at, 'p'), p, 3);
        placed(p, q.at);
        std::copy(q.at, q.at + 3, q.to);
        if (values(option(at, 'h'), p, 3) == 3) placed(p, q.to);
        q.kind = number(at, 'f', 0);
        q.seenMay = match || option(at, 'v');
        for (const char k : {'s', 'b', 'c'}) {
            s32 v[2] = {};
            const int n = values(option(at, k), v, 2);
            if (!n) continue;
            q.what = k, q.need = v[0], q.proc = n > 1 ? u32(v[1]) : 0;
            q.waits = q.proc != 0;
            q.soon = k == 'b' ? 30 : 20;
        }
    }

    Guest& g_;
    const std::vector<Word>& w_;
    s32 a_[7];
    static int depth_;
};
int Run::depth_ = 0;

// what the goal waited for has come about
void goalRun(Guest& g) {
    if (!S.goal.waits) return;
    S.goal.waits = false;
    Run::proc(g, S.goal.proc);
}

void delaysRun(Guest& g) {
    for (int n = 0; n < 4 * kMaxDelays; n++) {  // those that are due, the oldest first (what one runs may add others)
        ScriptNow::Delay* next = nullptr;
        for (auto& d : S.delay)
            if (d.block && d.left <= 0 && (!next || d.left < next->left)) next = &d;
        if (!next) return;
        const ScriptNow::Delay d = *next;
        next->block = 0;
        Run(g, d.arg).block(d.block);
    }
}

// --- the soldiers -----------------------------------------------------------------------------

bool standsIn(u32 a) { return rdf(a + kSoldierPos) < kPutAway; }

// The route whose points he has, and the one he is to have: the game takes the points of the second when they differ, and
// one who is calm and stands for good at the end of the first has to be told to look
void route(Guest& g, u32 a, int r) {
    ws16(a + kWayFirst, kFirstWay + r);
    if (standsIn(a)) {
        if (rd32(a + kBrain + kMode) == 0) g.call(A.soldierCalm, {a + kBrain});
        return;
    }
    ws16(a + kWay, kFirstWay + r);
    wr8(a + kWayPoint, 0);
}

// Each of the stage's soldiers is found by the place he was made at, the first point of his route
void menFind() {
    const auto& men = program().men;
    u32 free[16];
    int n = 0;
    eachActor([&](u32 a) {
        if (rd32(a + 4) != A.soldierAct) return;
        for (const auto& m : S.man)
            if (m.actor == a) return;
        if (n < 16) free[n++] = a;
    });
    for (size_t i = 0; i < men.size() && i < size_t(kMaxMen); i++) {
        if (S.man[i].actor) continue;
        const auto* w = wayOf(men[i].route);
        int best = -1;
        float least = 1500;
        for (int k = 0; k < n && w; k++) {
            const float d =
                std::hypot(rdf(free[k] + kSoldierPos) - (*w)[0].at[0], rdf(free[k] + kSoldierPos + 8) - (*w)[0].at[2]);
            if (d < least) least = d, best = k;
        }
        if (best < 0) continue;
        S.man[i].actor = free[best];
        free[best] = free[--n];
    }
}

// what the game does when it puts one of them somewhere
void manPut(Guest& g, u32 a, const float* at) {
    const u32 control = rd32(a + kBrain + 4);
    if (!inRam(control)) return;
    g.call(A.controlPut, {control, g.floats({at[0], at[1] + 1000, at[2], 1}), 0});  // (his middle)
    g.call(A.mtxSet, {control, control + 32});
}

// One too nearsighted to see the wall walks into it, where his route has it: known by that
void bumps(Guest& g, int i) {
    auto& m = S.man[i];
    const auto* w = wayOf(m.route);
    for (size_t k = 0; w && k < w->size(); k++) {
        const RoutePoint& p = (*w)[k];
        if ((p.orders & 31) != kBump ||
            std::hypot(rdf(m.actor + kSoldierPos) - p.at[0], rdf(m.actor + kSoldierPos + 8) - p.at[2]) > 450)
            continue;
        m.trait &= s32(~kShy);
        g.call(A.seAt, {kBumpSound, g.floats({p.at[0], p.at[1] + 1500, p.at[2], 1}), 1});
        logf("vr", "stage %d: %04X has walked into the wall", now.stage, m.name);
        return;
    }
}

// What the disc's soldiers do at a point of their routes and this game's do not, each with a motion theirs have: he lies
// there, he cannot keep still, he salutes, he looks at something on the floor
struct Pose {
    u32 act;
    int motion;
    float pace;
};
constexpr Pose kPoses[] = {{13, 212, 1}, {14, 193, 1.5f}, {11, 6, 1}, {15, 92, 1}};
constexpr int kBellyAche = 158, kGetsUp = 228;
constexpr u32 kMotionOver = 4, kSoldierJoints = 0xFFFFFF;

void poses(Guest& g, int i) {
    auto& m = S.man[i];
    const u32 a = m.actor, body = bodyOf(a), layer = body ? rd32(rd32(body + 4) + 4) : 0;
    m.posed = false;
    if (!inRam(layer)) return;
    if (const auto* w = wayOf(m.route);
        w && m.trait & s32(kLies | kSeemsDead) && !m.gone) {  // he decides nothing, and stays in his place
        wr32(a + kSoldierDecide, kHostFnAt + 4);
        if (rd32(a + kSoldierState) != A.soldierStands)
            wr32(a + kSoldierState, A.soldierStands), wr32(a + kSoldierStep, 0);
        if (std::hypot(rdf(a + kSoldierPos) - (*w)[0].at[0], rdf(a + kSoldierPos + 8) - (*w)[0].at[2]) > 40)
            manPut(g, a, (*w)[0].at);
    }
    if (rd32(a + kSoldierState) != A.soldierStands) return;
    int want = m.trait & s32(kAches) ? kBellyAche : -1;
    float pace = 1;
    const auto* w = wayOf(m.route);
    for (size_t k = 0; w && k < w->size() && want < 0; k++) {
        const RoutePoint& p = (*w)[k];
        if (std::hypot(rdf(a + kSoldierPos) - p.at[0], rdf(a + kSoldierPos + 8) - p.at[2]) > 450) continue;
        for (const Pose& q : kPoses)
            if (q.act == (p.orders & 31)) want = q.motion, pace = q.pace;
    }
    const int is = int(rd32(layer));
    if (m.moved && m.trait & s32(kSeemsDead)) {
        if (is != kPoses[0].motion) return;
        want = kGetsUp;
    }
    m.posed = want >= 0;
    if (want < 0 || (is == want && !(rd32(layer + 24) & kMotionOver))) return;
    g.callWithStack(A.motionSet, {body, 0, u32(want), 0, 8, kSoldierJoints, 0}, {});
    wrf(layer + 52, 5 * pace);
}

// He has been waiting at a point of his route for good: he is told, and goes on
bool goesOn(u32 a) {
    if (rd32(a + kSoldierState) != A.soldierStands || rd16(a + kWayWait) < kForGood) return false;
    ws16(a + kWayWait, 1);
    return true;
}

constexpr s32 kReady = -1;  // (a man's wait: over, but there are enough of them for this alert)
void menFrame(Guest& g, bool running) {
    menFind();
    const int men = int(std::min(program().men.size(), size_t(kMaxMen)));
    const u32 r = record();
    const bool alert = r && rd16(r + kAlertPhase) == 1;
    if (alert && !S.alert) S.backs = 0;
    S.alert = alert;
    for (int i = 0; i < men; i++) {
        auto& m = S.man[i];
        const u32 a = m.actor;
        if (!a || !inRam(a) || rd32(a + 4) != A.soldierAct) continue;
        const bool in = standsIn(a);
        if (in) poses(g, i);
        if (m.move && in) {  // he starts at another of his places
            if (const auto* w = wayOf(m.route)) manPut(g, a, (*w)[0].at);
            route(g, a, m.route);
            m.move = false, m.told = true;
        }
        if (!running) continue;
        if (in && !m.told && !m.ask) route(g, a, m.route), m.told = true;
        if (m.hide && !in) m.hide = false, m.out = true;
        if (m.out || m.hide) continue;
        if (!in && !m.gone && !m.ask) {
            m.gone = true;
            S.returned++;
            if (m.look >= 67 && m.look <= 70 && S.goal.kind == 3) return fail(Why::Hurt);  // one he was to take alive
            m.wait = S.comes && m.again ? 2 * (i + 1) : 0;
            if (m.proc) Run::proc(g, m.proc);
            if (now.phase != Phase::Run) return;
        }
        if (in && m.trait & s32(kShy)) bumps(g, i);
        if (in && m.moved && !m.went && m.trait & s32(kRuns)) m.went = goesOn(a);
        if (m.gone && m.wait > 0 && !--m.wait) m.wait = kReady, S.backs++;
        if (m.gone && m.wait == kReady && (!alert || S.most == 255 || S.backs <= S.most)) {
            m.wait = 0, m.ask = true;
            if (m.again != 255) m.again--;
        }
        if (m.ask && in) {  // back
            m.ask = m.gone = false;
            route(g, a, m.route), m.told = true;
        }
    }
}

// The one he has in his arms. The game's soldiers get away after 150 frames; the disc's struggle, but only he lets go of
// them, and its missions have them dragged a long way
void heldFind() {
    const u32 a = snake(), l = a ? rd32(a + kSnakeHolds) : 0;
    S.held = inRam(l) ? manOf(l - kSoldierHeld) : -1;
    if (S.held < 0) return;
    const u32 man = S.man[S.held].actor;
    if (rd32(man + kSoldierHeldFor) > 120) wr32(man + kSoldierHeldFor, 120);
}

int menLeft() {
    int n = 0;
    const int men = int(std::min(program().men.size(), size_t(kMaxMen)));
    for (int i = 0; i < men; i++) n += S.man[i].actor && !S.man[i].gone;
    return n;
}

// --- zones ------------------------------------------------------------------------------------

// (a zone's far sides are not in it, and those who walk are as high in it as on the disc, a little less than here)
constexpr float kLower = 177;

bool inZone(u32 zone, const float* p, float lower) {
    const float q[3] = {p[0], p[1] - lower, p[2]};
    for (const auto& z : program().zones) {
        if (z.first != zone) continue;
        bool in = true;
        for (int i = 0; i < 3; i++) in = in && q[i] >= z.second.lo[i] && q[i] < z.second.hi[i];
        if (in) return true;
    }
    return false;
}
// someone of that name is in the zone
bool isIn(u32 zone, u32 who, float* at) {
    if (who == kSnake || !who) {
        if (snakePos(at) && inZone(zone, at, kLower)) return true;
        if (who) return false;
    }
    if (const int i = manNamed(who); i >= 0) {
        const auto& m = S.man[i];
        if (!m.actor || m.out || !inRam(m.actor) || !standsIn(m.actor)) return false;
        for (u32 k = 0; k < 3; k++) at[k] = rdf(m.actor + kSoldierPos + 4 * k);
        return inZone(zone, at, kLower);
    }
    for (int i = 0; i < now.targets; i++) {
        const TargetNow& t = now.target[i];
        if (t.made && t.up && t.name == who && inZone(zone, t.at, 0)) return std::copy(t.at, t.at + 3, at), true;
    }
    return false;
}

void trapsFrame(Guest& g) {
    const u32 a = snake();
    for (int k = 0; k < S.traps; k++) {
        auto& t = S.trap[k];
        float at[3] = {};
        bool in = isIn(t.zone, t.who == kAny ? 0 : t.who, at);
        if (in && t.dir >= 0 && a) {
            const s32 d = (rs16(a + kSnakeFacing) - t.dir) & 4095;
            in = std::min(d, 4096 - d) <= t.near;
        }
        const bool was = t.in;
        t.in = in;
        if (in == was && !(in && t.again)) continue;
        const u32 what = in ? kIn : kOut;
        if (t.what != kAny && t.what != what) continue;
        const float* s = program().shift;
        const s32 arg[7] = {s32(t.zone),       s32(t.who),        s32(what), s32(at[0] - s[0]),
                            s32(at[1] - s[1]), s32(at[2] - s[2]), 0};
        Run(g, arg).block(t.block);
        if (now.phase != Phase::Run) return;
    }
}

// A clue is found by looking at it in the first person view for a while: near the picture's middle, so many of the disc's
// picture points (320 across, seen from 320 away) to each side. A thing to take, by walking over it
void cluesFrame(Guest& g) {
    float p[3];
    const bool there = snakePos(p), first = rd32(A.firstPerson) != 0;
    for (int k = 0; k < S.clues; k++) {
        auto& c = S.clue[k];
        if (!c.on || c.done) continue;
        if (c.take) {
            if (!there || std::fabs(p[0] - c.at[0]) > 600 || std::fabs(p[2] - c.at[2]) > 600 ||
                std::fabs(p[1] - c.at[1]) > 1500)
                continue;
            c.done = true;
            for (size_t j = 0; j < program().sets.size() && j < size_t(kMaxSets); j++)
                if (program().sets[j].name == c.name) S.set[j] = false;
            Run::proc(g, c.proc);
            continue;
        }
        bool seen = false;
        if (first) {
            float f[3], d[3], n = 0;
            for (int i = 0; i < 3; i++) f[i] = S.look[i] - S.eye[i], d[i] = c.at[i] - S.eye[i], n += f[i] * f[i];
            n = std::sqrt(n);
            if (n > 1) {
                for (float& x : f) x /= n;
                const float h = std::hypot(f[0], f[2]);
                const float z = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
                if (z > 1 && h > 0.001f) {
                    const float x = (d[0] * f[2] - d[2] * f[0]) / h;
                    const float y = d[1] * h - f[1] * (d[0] * f[0] + d[2] * f[2]) / h;
                    seen = std::fabs(x) * 320 < float(c.w) * z && std::fabs(y) * 320 < float(c.h) * z;
                }
            }
        }
        c.seen = seen ? c.seen + 1 : 0;
        if (c.seen < c.ticks) continue;
        c.done = true;
        logf("vr", "stage %d: clue %04X found", now.stage, c.name);
        Run::proc(g, c.proc);
        if (now.phase != Phase::Run) return;
    }
}

// --- the goal ---------------------------------------------------------------------------------

void goalStep(Guest& g) {
    auto& q = S.goal;
    const Mission* m = mission();
    if (!q.made) return;
    if (q.match) {  // a minute, and as many as he can
        if (now.timer < m->limit) return;
        if (q.count >= q.need) clear();
        else fail(Why::Time);
        return;
    }
    if (q.waits) {
        const bool done = q.what == 's'   ? S.returned && !menLeft()
                          : q.what == 'b' ? q.count >= q.need
                                          : rs16(rd32(A.ammo) + 16) >= q.need;
        if (done && --q.soon <= 0) goalRun(g);
    }
    if (now.phase != Phase::Run) return;
    float p[3];
    if (scriptGoalOpen() && snakePos(p) && std::fabs(p[0] - q.at[0]) <= 500 && std::fabs(p[1] - q.at[1]) <= 1000 &&
        std::fabs(p[2] - q.at[2]) <= 500) {
        if (q.kind != 3) return clear();
        if (S.held >= 0) {  // he is to bring the right one
            const auto& h = S.man[S.held];
            const bool right = (h.look == 67 || h.look == 69) && !(h.trait & s32(kShy));
            if (right) return clear();
            return fail(Why::Rule);
        }
    }
    if (m->limit && now.timer >= m->limit) fail(Why::Time);
}

}  // namespace

// --- shared -----------------------------------------------------------------------------------

bool scriptGoalOpen() { return S.goal.made && !S.goal.match && !S.goal.waits; }

void scriptSetUp(Guest& g) {
    S = {};
    S.held = -1;
    S.seed = now.frames * 2654435761u + u32(tbNow());
    const Program& p = program();
    for (const auto& v : p.vars) var(v.first) = v.second;
    const int men = int(std::min(p.men.size(), size_t(kMaxMen)));
    for (int i = 0; i < men; i++)
        S.man[i].name = p.men[size_t(i)].name, S.man[i].route = p.men[size_t(i)].route, S.man[i].told = true;
    Run::proc(g, p.main);
    delaysRun(g);  // (what it left for a few ticks later)
    S.setUp = true;
    menFrame(g, false);
}

void scriptHold(Guest& g) {
    if (S.setUp) menFrame(g, false), friendsFrame(g);
}

void scriptBegin(Guest& g) {
    if (program().begin) Run::proc(g, program().begin);
    S.begun = true;
}

void scriptFrame(Guest& g) {
    S.ticks++;
    heldFind();
    menFrame(g, true);
    if (now.phase == Phase::Run) giantsFrame(g);
    if (now.phase == Phase::Run) friendsFrame(g);
    if (now.phase != Phase::Run) return;
    for (auto& d : S.delay)
        if (d.block) d.left--;
    delaysRun(g);
    if (now.phase != Phase::Run) return;
    trapsFrame(g);
    if (now.phase != Phase::Run) return;
    cluesFrame(g);
    if (S.cut.left) S.cut.left--;
    if (now.phase == Phase::Run) goalStep(g);
}

void scriptRuns(Guest& g, u32 proc) {
    if (proc) Run::proc(g, proc);
}

// a target of its is no more
void scriptDown(Guest& g, int i) {
    S.goal.count++;
    if (now.target[i].proc) Run::proc(g, now.target[i].proc);
}

const ScriptNow::View* scriptView(u32& which) {
    static ScriptNow::View cut;
    if (S.cut.left) {
        cut = {};
        cut.on = cut.fixed = true;
        std::copy(S.cut.eye, S.cut.eye + 3, cut.eye), std::copy(S.cut.look, S.cut.look + 3, cut.look);
        which = kMaxViews;
        return &cut;
    }
    for (u32 k = kMaxViews - 1; k; k--)
        if (S.view[k].on) return which = k, &S.view[k];
    which = 0;
    return S.view[0].on ? &S.view[0] : nullptr;
}

int manOf(u32 actor) {
    for (int i = 0; i < kMaxMen; i++)
        if (S.man[i].actor == actor && actor) return i;
    return -1;
}

bool manRests(int i) {
    const auto& m = S.man[i];
    return (m.gone || m.out) && !m.ask && !standsIn(m.actor);
}

// (on the disc these two neither see nor hear)
bool manDeaf(int i) { return S.man[i].size || S.man[i].kind == kFriend; }
bool manSenseless(int i) {
    return manDeaf(i) || S.man[i].look == 67 || S.man[i].look == 68 || S.man[i].trait & s32(kLies | kSeemsDead);
}
bool manStill(u32 control) {
    for (const auto& m : S.man)
        if (m.posed && inRam(m.actor) && rd32(m.actor + kBrain + 4) == control) return true;
    return false;
}
bool manPrints(int i, float* at) {
    const auto& m = S.man[i];
    if (!(m.trait & s32(kPrints)) || !inRam(m.actor) || m.out || !standsIn(m.actor)) return false;
    for (u32 k = 0; k < 3; k++) at[k] = rdf(m.actor + kSoldierPos + 4 * k);
    return true;
}
bool manRuns(int i) { return S.man[i].moved && S.man[i].trait & s32(kRuns); }

// (before the game makes up his mind: his events are this frame's)
void manThinks(int i, u32 brain) {
    const auto& m = S.man[i];
    if (m.ask && !standsIn(m.actor) && rd32(brain + kMode) == kModeDead)
        wr32(brain + kEvents, rd32(brain + kEvents) | kEventBack);
    if (m.hide && standsIn(m.actor)) ws16(brain + kStays, 3);
}

// Where the dead come back, as the disc has it: his own place, or the first of the places given that is over 5000 from
// Snake and out of the picture, starting anywhere among them
bool manPlace(Guest* g, int i, float* to) {
    const auto& m = S.man[i];
    if (m.own) return std::copy(m.place, m.place + 3, to), true;
    if (!S.places) {
        const auto* w = wayOf(m.route);
        if (!w) return false;
        return std::copy((*w)[0].at, (*w)[0].at + 3, to), true;
    }
    float p[3] = {};
    snakePos(p);
    const int from = int(now.frames / 2 % u32(S.places));
    int k = 0;
    for (int j = 0; j < S.places; j++) {
        const float* q = S.place[(from + j) % S.places];
        if (std::hypot(q[0] - p[0], q[1] - p[1], q[2] - p[2]) <= 5000) continue;
        if (g && (g->call(A.inPicture, {g->floats({q[0], q[1], q[2], 1}), 0}) & 1)) continue;
        k = (from + j) % S.places;
        break;
    }
    return std::copy(S.place[k], S.place[k] + 3, to), true;
}

}  // namespace rt::vr
