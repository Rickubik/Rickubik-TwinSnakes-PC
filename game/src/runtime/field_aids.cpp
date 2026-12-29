// The game module: four aids drawn over the world, each off as it comes. They look at what the game has in memory and ask it
// with its own rays; nothing of it is written, and nothing but Snake himself is shown where the camera does not see it.
//  - item lights (item_lights): the things that lie there to be taken are small from the camera mod's cameras. Each of them
//    seen from the camera - nothing between by the map - has a soft light on it and a ring on the floor, less with the distance
//  - throw guide (throw_guide): while a grenade is held ready, the way it would go and where it would come down
//    (throw_path.h). The hand's swing as it lets go and the luck of the frame are not known before: the ring where it comes
//    down is as wide as what those may change
//  - claymore guide (claymore_guide): with a claymore in hand, where it would lie, which way and where it would be set off
//  - Snake's outline (snake_outline): with the camera mod's cameras, his own shape where something stands before him
//    (gfx/world_figure.h), from where his bones are
// MGSTT_AIDS_LOG=1: each item once; each grenade thrown and claymore laid with what was said of it before, and how far off.
#include "field_aids.h"

#include "camera.h"
#include "gfx/world_figure.h"
#include "gfx/world_paint.h"
#include "guest_rays.h"
#include "throw_path.h"
#include "vr/vr.h"

#include <cmath>
#include <map>

namespace rt {
namespace {
using V = ThrowPath::V;
// his work
constexpr u32 kAt = 0x40, kFacing = 0x62, kWeapon = 0x9B0, kState = 0xA44, kAction = 0xA58, kPart = 0xA78,
              kHeld = 0xA7C;
constexpr u32 kMap = 0xA4;  // of his control, the word before his slot
// his status, two words before his slot (cover.cpp)
constexpr u32 kStatusHi = 0x4C, kStatusLo = 0x48, kFirstPerson = 1, kLow = 0x20, kOverShoulder = 0x400;
constexpr u32 kClaymore = 8, kChaff = 10, kStun = 11, kMagazine = 16, kGrenade = 17;  // (cheat_list.h)
constexpr u32 kSightMarks = 0x10000;
constexpr float kTurn = 6.2831853f;

V place(u32 a) { return {guestFloat(a), guestFloat(a + 4), guestFloat(a + 8)}; }
float smooth(float a, float b, float v) {
    const float t = std::clamp((v - a) / (b - a), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}
float wave(u32 vi, float seconds) { return .5f + .5f * std::sin(float(vi % 36000) * kTurn / (seconds * 60)); }
bool logs() {
    static const bool on = envFlag("MGSTT_AIDS_LOG");
    return on;
}
struct Game {
    u32 slot = gameSym("PlayerSlot"), item = gameSym("ItemUpdate"), grenade = gameSym("GrenadeUpdate"),
        claymore = gameSym("ClaymoreUpdate"), throws = gameSym("SnakeThrows"), other = gameSym("SnakeThrowsOther"),
        inView = gameSym("SnakeThrowsInView"), pitch = gameSym("FirstPersonPitch"), yaw = gameSym("FirstPersonYaw");
};
const Game& game() {
    static const Game g;
    return g;
}

// --- the items ---
constexpr u32 kItemAt = 0x230, kItemTaken = 0x5C, kItemModel = 0x21C, kModelFlags = 0x50, kHidden = 0x3000;
constexpr float kItemNear = 6500, kItemFar = 11000;
struct Item {
    float shown = 0;
    u32 seen = 0;
    bool clear = false, told = false;
};
std::map<u32, Item> s_items;

void itemLights(const Ctx& c, u32 room, u32 vi) {
    float eye[3], ahead[3];
    if (!settings::get().itemLights || cameraPicked() == kCameraGame || cameraModLent() ||
        !gfx::paintView(eye, ahead)) {
        s_items.clear();
        return;
    }
    GuestRays q(c);
    q.map = room;
    gfx::paintBegin(gfx::PaintOwner::Items);
    for (const u32 actor : actorsThatRun(game().item, kItemAt + 12)) {
        const V at = place(actor + kItemAt);
        const u32 model = rd32(actor + kItemModel);
        const bool there = !rd32(actor + kItemTaken) && isMem1(model) && !(rd32(model + kModelFlags) & kHidden);
        Item& k = s_items[actor];
        if (k.seen != vi - 1 && k.seen != vi) k = {};  // (another one in the same place in memory, or he was away)
        k.seen = vi;
        if (logs() && !k.told && there)
            logf("aids", "item %08X at %.0f %.0f %.0f, %u %u", actor, at.x, at.y, at.z, rd32(actor + 0x30),
                 rd32(actor + 0x34)),
                k.told = true;
        const float to[3] = {at.x, at.y + 60, at.z},
                    away = (V{to[0], to[1], to[2]} - V{eye[0], eye[1], eye[2]}).length();
        if (((vi + (actor >> 4)) & 3) == 0) k.clear = there && away < kItemFar && !q.between(eye, to, kSightMarks);
        k.shown = std::clamp(k.shown + (there && k.clear ? .08f : -.12f), 0.f, 1.f);
        const float a = k.shown * (1 - smooth(kItemNear, kItemFar, away)), beat = wave(vi, 1.8f);
        if (a <= .01f) continue;
        const float up[3] = {0, 1, 0};
        gfx::paintPoint(to, 230 + 30 * beat, {.55f, .9f, 1, a * (.16f + .1f * beat)});
        gfx::paintRing(to, 200 + 14 * beat, 14, {.6f, .95f, 1, a * (.35f + .25f * beat)}, up);
    }
    gfx::paintEnd(gfx::PaintOwner::Items);
    std::erase_if(s_items, [&](const auto& i) { return i.second.seen != vi; });
}

// --- the grenade ---
// where it leaves the hand, from his place with it held ready and as he faces: to his side, up, ahead. Standing he takes a
// step as he throws. Measured
constexpr V kHandUp{-188, -35, 1173}, kHandLow{-188, -30, 796}, kHandInView{-215, -35, 501};
constexpr u32 kSettling = 0x78;  // his height
constexpr float kCrouched = 500;
constexpr float kDots = 280;  // from one dot of the way to the next
constexpr u32 kHarder = 30;  // frames it is held for the next of the three
constexpr u32 kThrown = 0x84, kThrownAlso = 0x02000084;  // the marks a grenade's own control looks for
struct Guess {
    V from, first, last;
    float yaw = 0, pitch = 0;
    int hard = 0, frames = 0;
    bool low = false, back = false, view = false;
    u32 vi = 0;
};
Guess s_guess;
struct Flown {
    Guess said;
    V from, by, first;
    bool met = false, told = false;
    u32 seen = 0;
};
std::map<u32, Flown> s_flown;

// From behind him, what he throws goes where his own back is before it: what only he hides is drawn over him, fainter.
class OverHim {
public:
    OverHim(GuestRays& rays, V him, bool his) : rays_(rays), him_(him) {
        float ahead[3];
        seen_ = gfx::paintView(eye_, ahead) && !his;
    }
    // for what is painted next, there: how much of its light it has
    float at(V a) const {
        gfx::paintHiddenWithin(1);
        if (!seen_) return 1;
        const V eye{eye_[0], eye_[1], eye_[2]}, way = a - eye, his = him_ - eye;
        const float far = way.length(), near = his.dot(way) / std::max(far, 1.f);
        if (near < kBefore || far < near + kBehind) return 1;
        const V off = eye + way * (near / far) - him_;
        if (std::hypot(off.x, off.z) > kHalfWide || std::fabs(off.y) > kHalfTall) return 1;
        const float to[3] = {a.x, a.y, a.z};
        if (rays_.between(eye_, to, kSightMarks)) return 1;
        gfx::paintHiddenWithin((near - kBefore) / far);
        return .6f;
    }
    float width(V a, float least) const {  // no thinner than a line that can be seen from here
        return seen_ ? std::max(least, .003f * (a - V{eye_[0], eye_[1], eye_[2]}).length()) : least;
    }

private:
    static constexpr float kBefore = 600, kBehind = 300, kHalfWide = 750, kHalfTall = 1200;
    GuestRays& rays_;
    V him_;
    float eye_[3] = {};
    bool seen_;
};

bool throwGuide(const Ctx& c, u32 me, u32 room, u32 vi) {  // (whether it drew one)
    const Game& g = game();
    const u32 weapon = rd32(me + kWeapon), state = rd32(me + kState), action = rd32(me + kAction);
    const bool ready = settings::get().throwGuide && GuestRays::surfaces() &&
                       (weapon == kChaff || weapon == kStun || weapon == kGrenade || weapon == kMagazine) &&
                       (state == g.throws || state == g.other || state == g.inView || action == g.inView) &&
                       rd32(me + kPart) == 1;
    if (!ready) return false;
    Guess s;
    const u32 hi = rd32(g.slot - kStatusHi), lo = rd32(g.slot - kStatusLo);
    s.low = lo & kLow, s.back = hi & kOverShoulder, s.view = lo & kFirstPerson;
    s.hard = int(std::min((rd32(me + kHeld) >> 16) / kHarder, 2u));  // (let go now)
    s.yaw = float(rd16s(s.view ? g.yaw : me + kFacing)), s.pitch = s.view ? float(rd16s(g.pitch)) : 0;
    s.vi = vi;
    const V him = place(me + kAt), hand = s.view                                   ? kHandInView
                                          : guestFloat(me + kSettling) < kCrouched ? kHandLow
                                                                                   : kHandUp;
    s.from = him + ThrowPath::turned({hand.x, 0, hand.z}, s.yaw, 0) + V{0, hand.y, 0};

    GuestRays q(c);
    q.map = room;
    const auto ask = [&](V a, V b) {
        const float p[3] = {a.x, a.y, a.z}, r[3] = {b.x, b.y, b.z};
        ThrowPath::Met m;
        if (!q.between(p, r, kThrown, kThrownAlso)) return m;
        float at[3], n[3];
        q.met(at), q.faces(n);
        m.any = true, m.wall = q.kind() == GuestRays::kWalls, m.at = {at[0], at[1], at[2]},
        m.faces = {n[0], n[1], n[2]};
        return m;
    };
    ThrowPath way(s.from, ThrowPath::turned(ThrowPath::speed(s.hard, s.low, s.back, 2), s.yaw, s.pitch));
    gfx::paintBegin(gfx::PaintOwner::Throw);
    const OverHim over(q, him, s.view);
    bool met = false;
    V last = way.at;
    float since = 0;  // of the way since the last dot: they are as far apart however fast it goes
    while (way.frames < 240 && way.step(ask)) {
        const V leg = way.at - last;
        const float n = leg.length();
        for (; since + kDots <= n; since += kDots) {
            const V a = last + leg * ((since + kDots) / n);
            const float shown = over.at(a), p[3] = {a.x, a.y, a.z};
            gfx::paintPoint(p, met ? 26.f : 34.f, {.75f, 1, .85f, (met ? .28f : .6f) * shown}, .35f);
        }
        since -= n, last = way.at;
        if (way.meets && !met) met = true, s.first = way.at;
    }
    s.last = way.at, s.frames = way.frames;
    if (!met) s.first = way.at;
    // the luck of the frame is up to a twelfth of the way, the hand's place a little more
    const V off = s.first - s.from;
    const float wide = 120 + .08f * std::hypot(off.x, off.z), up[3] = {0, 1, 0};
    const float first[3] = {s.first.x, s.first.y - ThrowPath::kBody + 12, s.first.z},
                rests[3] = {s.last.x, s.last.y - ThrowPath::kBody + 12, s.last.z};
    float shown = over.at(s.first);
    gfx::paintRing(first, wide, over.width(s.first, 18), {.75f, 1, .85f, .7f * shown}, up);
    shown = over.at(s.last);
    gfx::paintRing(rests, wide * 1.4f, over.width(s.last, 14), {1, .85f, .5f, .55f * shown}, up);
    gfx::paintPoint(rests, wide * 1.4f, {1, .85f, .5f, .12f * shown});
    gfx::paintEnd(gfx::PaintOwner::Throw);
    s_guess = s;
    return true;
}

// (the log: what became of it)
void thrown(u32 me, u32 vi) {
    if (!logs()) return;
    for (const u32 a : actorsThatRun(game().grenade, 0x35C)) {
        const V at = place(a + 0x20), by = place(a + 0x30);
        const auto [i, is] = s_flown.try_emplace(a);
        Flown& f = i->second;
        if (is) {  // (it has moved once and fallen once: back to where it was let go)
            const V let = at - by - V{0, ThrowPath::kFall, 0};
            f = {s_guess, let, by, {}, false, false, vi};
            const V him = place(me + kAt), off = let - him;
            const V side = ThrowPath::turned({off.x, 0, off.z}, -f.said.yaw, 0);
            logf(
                "aids",
                "thrown %08X: from %.0f %.0f %.0f of him (side, up, ahead), speed %.1f %.1f %.1f; said %u frames before: "
                "hard %d low %d back %d view %d yaw %.0f pitch %.0f, %.0f from where it was let go",
                a, side.x, off.y, side.z, by.x, by.y, by.z, vi - f.said.vi, f.said.hard, f.said.low, f.said.back,
                f.said.view, f.said.yaw, f.said.pitch, (let - f.said.from).length());
        }
        f.seen = vi;
        if (!f.met && (rd16(a + 0x346) & 1)) f.met = true, f.first = at;
        if (rd32(a + 0x358) != 1 || f.told) continue;
        f.told = true;
        logf(
            "aids",
            "thrown %08X rests: %.0f %.0f %.0f, said %.0f %.0f %.0f, %.0f off; first met %.0f %.0f %.0f, said %.0f %.0f "
            "%.0f, %.0f off; %.0f from the hand",
            a, at.x, at.y, at.z, f.said.last.x, f.said.last.y, f.said.last.z, (at - f.said.last).length(), f.first.x,
            f.first.y, f.first.z, f.said.first.x, f.said.first.y, f.said.first.z, (f.first - f.said.first).length(),
            (f.first - f.from).length());
    }
    std::erase_if(s_flown, [&](const auto& f) { return f.second.seen + 2 < vi; });
}

// --- the claymore ---
// where it is left, from his place and as he faces; what sets it off: a box before it, its middle and its halves
constexpr V kLaid{-40, 0, 588}, kZone{0, 339, 886}, kZoneHalf{400, 400, 800};
bool claymoreGuide(const Ctx& c, u32 me, u32 room) {  // (whether it drew one)
    const Game& g = game();
    const u32 lo = rd32(g.slot - kStatusLo);
    if (!settings::get().claymoreGuide || rd32(me + kWeapon) != kClaymore || (lo & kFirstPerson) || codecOpen())
        return false;
    const float yaw = float(rd16s(me + kFacing));
    const V him = place(me + kAt);
    V at = him + ThrowPath::turned({kLaid.x, 0, kLaid.z}, yaw, 0);
    GuestRays q(c);
    q.map = room;
    const float from[3] = {him.x, him.y, him.z}, to[3] = {at.x, him.y, at.z};
    if (q.between(from, to, kThrown, kThrownAlso) || !q.floorUnder(at.x, him.y, at.z, at.y)) return false;
    at.y += 10;
    const auto of = [&](float side, float ahead) {
        const V p = at + ThrowPath::turned({side, 0, ahead}, yaw, 0);
        return std::array<float, 3>{p.x, p.y, p.z};
    };
    constexpr gfx::PaintColour kEdge{1, .62f, .3f, .75f}, kIn{1, .5f, .25f, .16f}, kFar{1, .5f, .25f, .03f},
        kMine{.8f, 1, .85f, .9f};
    const float side = kZoneHalf.x, back = kZone.z - kZoneHalf.z, front = kZone.z + kZoneHalf.z;
    const auto a = of(-side, back), b = of(side, back), d = of(side, front), e = of(-side, front);
    gfx::paintBegin(gfx::PaintOwner::Claymore);
    gfx::paintFlat(a.data(), b.data(), d.data(), kIn, kIn, kFar);
    gfx::paintFlat(a.data(), d.data(), e.data(), kIn, kFar, kFar);
    gfx::paintLine(a.data(), e.data(), 16, kEdge, kFar);
    gfx::paintLine(b.data(), d.data(), 16, kEdge, kFar);
    gfx::paintLine(a.data(), b.data(), 16, kEdge);
    // itself, and the way it faces
    gfx::paintLine(of(-110, 0).data(), of(110, 0).data(), 34, kMine);
    gfx::paintLine(of(0, 60).data(), of(0, 330).data(), 16, kMine);
    gfx::paintLine(of(-90, 230).data(), of(0, 330).data(), 16, kMine);
    gfx::paintLine(of(90, 230).data(), of(0, 330).data(), 16, kMine);
    gfx::paintEnd(gfx::PaintOwner::Claymore);
    return true;
}

void laid(u32 me, u32 vi) {
    if (!logs()) return;
    struct Mine {
        V at;
        float yaw;
        u32 seen;
    };
    static std::map<u32, Mine> known;
    const V him = place(me + kAt);
    for (const u32 a : actorsThatRun(game().claymore, 0x37C)) {
        const auto [i, is] = known.try_emplace(a, Mine{place(a + 0x150), float(rd16s(me + kFacing)), vi});
        i->second.seen = vi;
        if (!is) continue;
        const V at = place(a + 0x150), zone = place(a + 0x140);
        const float yaw = float(rd16s(me + kFacing));
        const V off = at - him, side = ThrowPath::turned({off.x, 0, off.z}, -yaw, 0), z = zone - at,
                zs = ThrowPath::turned({z.x, 0, z.z}, -yaw, 0);
        logf(
            "aids",
            "claymore %08X laid: %.0f %.0f %.0f of him (side, up, ahead), its zone %.0f %.0f %.0f on from it, its way %d, his %.0f; "
            "halves %.0f %.0f %.0f",
            a, side.x, off.y, side.z, zs.x, z.y, zs.z, int(rd32(a + 0x378)), yaw, guestFloat(a + 0x180),
            guestFloat(a + 0x184), guestFloat(a + 0x188));
    }
    std::erase_if(known, [&](const auto& k) {  // (set off, or taken back)
        if (k.second.seen == vi) return false;
        const V off = him - k.second.at, side = ThrowPath::turned({off.x, 0, off.z}, -k.second.yaw, 0);
        logf("aids", "claymore %08X gone: he is %.0f %.0f of it (side, ahead)", k.first, side.x, side.z);
        return true;
    });
}

// --- his outline ---
// His bones, the same twenty-one in every one of his models: a matrix each, its place in the last row
constexpr u32 kBones = 0x1BC, kBone = 0x144, kBonePlace = 0x30, kInBox = 0x4000;
enum Bone : u32 {
    Hips,
    Waist,
    Chest,
    ArmR = 4,
    ElbowR,
    HandR,
    ArmL = 8,
    ElbowL,
    HandL,
    Neck,
    Head,
    LegR,
    KneeR,
    FootR,
    ToesR,
    LegL,
    KneeL,
    FootL,
    ToesL,
    BoneCount
};
void snakeOutline(u32 me) {
    const Game& g = game();
    static const u32 actor = gameSym("SnakeActorPtr");
    if (!settings::get().snakeOutline || cameraPicked() == kCameraGame || cameraModLent() || !actor ||
        (rd32(g.slot - kStatusLo) & kFirstPerson) || (rd32(g.slot - kStatusHi) & kInBox))
        return;
    const u32 him = rd32(actor), model = isMem1(him) ? rd32(him) : 0;
    if (!isMem1(model) || !isMem1(model + kBones + kBone * BoneCount)) return;
    std::array<V, BoneCount> at;
    for (u32 b = 0; b < BoneCount; b++) at[b] = place(model + kBones + kBone * b + kBonePlace);
    if (!((at[Hips] - place(me + kAt)).length() < 1500)) return;  // (not his yet: a new room)
    std::array<gfx::Limb, 18> limbs;
    size_t n = 0;
    const auto limb = [&](V a, V b, float ra, float rb, bool carried = false) {
        limbs[n++] = {{a.x, a.y, a.z}, {b.x, b.y, b.z}, ra, rb, carried};
    };
    const auto on = [&](Bone from, Bone to, float by) { return at[to] + (at[to] - at[from]) * by; };
    limb(at[Hips], at[Chest], 140, 150), limb(at[Chest], at[Neck], 150, 85);
    limb(at[ArmR], at[ArmL], 82, 82), limb(at[LegR], at[LegL], 105, 105);
    limb(at[Head], on(Neck, Head, 1), 88, 98);
    for (const u32 side : {u32(ArmR), u32(ArmL)}) {
        const V elbow = at[side + 1], hand = at[side + 2];
        limb(at[side], elbow, 66, 52), limb(elbow, hand, 52, 42), limb(hand, hand + (hand - elbow) * .45f, 46, 40);
    }
    for (const u32 side : {u32(LegR), u32(LegL)}) {
        limb(at[side], at[side + 1], 96, 68), limb(at[side + 1], at[side + 2], 64, 52);
        limb(at[side + 2], at[side + 3], 56, 46);
    }
    if (rd32(me + kWeapon)) limb(at[HandR], on(ElbowR, HandR, 3), 110, 110, true);
    gfx::paintFigure({limbs.data(), n}, {.62f, .93f, 1, .85f});
}
}  // namespace

void fieldAidsTick(Ctx& c, u32 me) {
    const Game& g = game();
    const auto& set = settings::get();
    if (!(set.itemLights || set.throwGuide || set.claymoreGuide || set.snakeOutline || logs()) ||
        !(s_inPlay || vr::inPlay()) || !g.slot || !GuestRays::whole() || !isMem1(me) || rd32(g.slot) != me)
        return;
    const u32 control = rd32(g.slot - 4), vi = viRetraceCount();
    if (!isMem1(control)) return;
    const u32 room = rd32(control + kMap);
    if (!room) return;
    itemLights(c, room, vi);
    const int drawn = int(throwGuide(c, me, room, vi)) + 2 * int(claymoreGuide(c, me, room));
    if (static int told = 0; logs() && drawn != told)
        logf("aids", "guides drawn: throw %d, claymore %d", drawn & 1, drawn >> 1), told = drawn;
    thrown(me, vi);
    laid(me, vi);
    snakeOutline(me);
}
}  // namespace rt
