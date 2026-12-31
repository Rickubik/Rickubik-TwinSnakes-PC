// The game module: camera styles on the camera mod's free camera (MODS > GAMEPLAY > CAMERA).
//
// The camera mod (a main.dol of its own, its code in the .init section's spare room) patches the SDK's C_MTXLookAt:
// the game's call goes to the mod (0x80004888), which works out its free camera in its block at 0x80004C20 - the eye at
// +0x30, the point looked at at +0x40 (Snake's position, 200 above it) - and goes on into the SDK's function past its
// first word (0x800045DC: b C_MTXLookAt + 4) with r4 = the eye and r6 = that point. The patched function runs in the
// interpreter (code_patch.cpp), so a host hook at that branch's target (interp.cpp g_interpHookPc) sees the two
// points before the view matrix is made of them, and moves them:
//  - classic: the mod's own camera (distance, height and field of view as set)
//  - dynamic third person: nearer standing still, farther running, a little ahead of where he goes, and turning
//    slowly behind him while he runs and the right stick is left alone
//  - over the shoulder (as the third-person games that came after: Snake on the left third, the camera at his head's
//    height a couple of metres behind, turning behind him while he runs and the right stick rests; the right or the
//    left shoulder: L3 with the weapon down, X on the keyboard)
//  - first person: at his eyes, looking where the right stick points (level when it is left as it starts)
//  - aiming: with the weapon raised (its button held) the camera goes over the shoulder and narrows a little
//  - collision: the camera kept on Snake's side of the walls, by the game's own test of what blocks sight
//    (WallBetween, the guards' too): in at once, out again softly (keepInRoom); and Snake kept in the picture where they
//    push it close to him, or a run to the side leaves it behind (keepInPicture)
//  - aiming, the camera also turns behind him as he turns: the stick held to a side goes on turning him
// The mod's block also holds its field of view (+0x8C, copied to +0x88 while it drives) and the right stick's turn
// (+0xBC, per stick unit, the same for both axes): set from camera_fov and camera_sensitivity. Its yaw is the unit
// vector at +0x10 / +0x14 (from the point to the eye, on the ground), its pitch the sine / cosine at +0x18 / +0x2C.
// The camera button (R3 / V) goes round three cameras: the game's own, the mod's (the style set in the menu) and over the
// shoulder, then the game's again; two with the style over the shoulder. The pause menu's CAMERA goes round the same ones,
// and choosing a style in the options goes to the mod's (camera.h). Holding the first person view's button and
// pressing the action button (Triangle) locks first person - Snake walks and fights seen from his eyes - until the
// same again (or the camera button): the game's own first person view (its button held for the player, input.cpp),
// the camera styles idle under it. MGSTT_CAM_STYLE_LOG=1: a line a second with the points; =2: a line for every look.
// Where the game's own camera has the picture for a while (camera_native.h) the player's is kept, not switched: the mod's
// mode word says 2 meanwhile. The picture goes over from the one to the other in a fifth of a second when nothing is
// between them and the turn is a small one, else at once (passOver); after it the player's camera looks as it did if Snake is
// still about there, else from behind him (cameraBack); and a stick held through the change goes on taking him the same way
// (cameraKeepWay). MGSTT_CAM_PASS_LOG=1: a line for each change.
#include "../../config/addresses.h"
#include "camera.h"
#include "camera_native.h"
#include "crawl_camera.h"
#include "camera_frame.h"
#include "hle_game_internal.h"
#include "vr/vr.h"

#include <bit>

namespace rt {
extern u32 g_interpHookPc;  // interp.cpp
extern void (*g_interpHookFn)(Ctx&);  // interp.cpp

namespace {

constexpr u32 kCore = addr::kCameraMod;
constexpr u32 kEye = kCore + 0x30, kTarget = kCore + 0x40;
constexpr u32 kYawX = kCore + 0x10, kYawZ = kCore + 0x14, kPitchSin = kCore + 0x18, kPitchCos = kCore + 0x2C;
constexpr u32 kStickX = kCore + 0x20;
constexpr u32 kFovNow = kCore + 0x88, kFovSet = kCore + 0x8C, kTurn = kCore + 0xBC;
constexpr u32 kBranchBack = addr::kCameraModBack;  // the mod's b back into C_MTXLookAt
constexpr u32 kPitchStart = addr::kCameraModPitch;  // its pitch's sine and cosine as it starts

struct V3 {
    float x = 0.f, y = 0.f, z = 0.f;
    bool operator==(const V3&) const = default;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float len(V3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
V3 lerp(V3 a, V3 b, float t) { return a + (b - a) * t; }
float rdf(u32 a) { return std::bit_cast<float>(rd32(a)); }
void wrf(u32 a, float v) { wr32(a, std::bit_cast<u32>(v)); }
V3 rdv(u32 a) { return {rdf(a), rdf(a + 4), rdf(a + 8)}; }
void wrv(u32 a, V3 v) { wrf(a, v.x), wrf(a + 4, v.y), wrf(a + 8, v.z); }
bool sane(V3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z) && len(a) < 1e7f; }
float envf(const char* name, float def) {
    const char* e = rt::envGet(name);
    return e && *e ? float(atof(e)) : def;
}

std::atomic<bool> s_weaponHeld{false};
std::atomic<bool> s_famasAim{false};  // (cameraStyleFamasAim) the FAMAS aimed over the shoulder
std::atomic<int> s_shoulderFlips{0};
// the player's camera, whether the game's own stands in for it (stairs, ducts), and the first person lock
std::atomic<int> s_picked{kCameraMod};
std::atomic<bool> s_standIn{false};
std::atomic<bool> s_fpLock{false};
constexpr int kShoulderStyle = 2;
// the style in use: over the shoulder on that camera, else the menu's
int styleNow(const settings::Settings& set) {
    return s_picked.load() == kCameraShoulder ? kShoulderStyle : set.cameraStyle;
}

// the style's shape, blended from one to the next
struct Shape {
    float dist = 1.f;  // times the mod's distance
    float side = 0.f;  // units beside him (to the shoulder's side)
    float lift = 0.f;  // units above the point the mod looks at (Snake's position, 200 up)
    float fp = 0.f;  // 1: first person
    float zoom = 1.f;  // the field of view's narrowing (aiming)
};
Shape lerp(const Shape& a, const Shape& b, float t) {
    return {a.dist + (b.dist - a.dist) * t, a.side + (b.side - a.side) * t, a.lift + (b.lift - a.lift) * t,
            a.fp + (b.fp - a.fp) * t, a.zoom + (b.zoom - a.zoom) * t};
}

struct State {
    bool valid = false;
    u32 retrace = 0;
    V3 rawEye, rawTarget, outEye, outTarget;
    Shape shape;
    float side = 1.f;  // the shoulder's side, blended (+1 right, -1 left)
    V3 lastPivot, vel;
    V3 smoothEye, smoothTarget;
    float way = 1.f, sideWay = 1.f, upWay = 1.f;  // (keepInRoom) how much of the way to the eye, the side, up is clear
    float over = 0.f;  // (keepInRoom) how far over his head the camera went for want of room
    float low = 0.f;  // (crawling) how far it is on its way down behind him
    float aside = 0.f, turned = 0.f,
          lower = 0.f;  // (keepInPicture) units to his side; radians it looks to his side, and lower
    u64 lastMs = 0;
    bool aiming = false;
    u32 caller = 0;  // the game's call (its return address): each of its look-ats keeps its own state
    u64 calls = 0;
};
// (the game makes more than one view a picture through C_MTXLookAt, and the mod hands each its camera: the main view's
// caller is the one called most)
State s_cams[4];
State& mainCam() {
    State* best = &s_cams[0];
    for (auto& st : s_cams)
        if (st.calls > best->calls) best = &st;
    return *best;
}

// crawling where the game would go to his eyes, or where he cannot stand up (cameraCrawls)
struct {
    bool on = false;
    float ground = 0.f, room = 0.f;
    float behind = -1.f;  // clear behind him, as the camera last looked
    bool turn = false;  // it looks along a wall, and straight behind him there is room
    u32 at = 0;
} s_crawl;
constexpr float kHisBack = 260.f, kLowEye = 480.f, kUnderRoof = 110.f, kBehind = 1900.f;

std::atomic<bool> s_hangs{false}, s_hangTurn{false};  // (cameraHangs) by his hands from an edge; just now
constexpr float kHangBack = 3700.f, kHangLift = -150.f;  // the whole of him, from his hands to his feet

std::atomic<u32> s_overShoulderAt{0};  // the last retrace whose picture was seen from over his shoulder (+ 1)

bool weaponInHand() {
    static const u32 mag = gameSym("MagazineSize");
    return mag && rd16s(mag) > 0;
}

// Snake's control (the word before the player's slot): the map he is on +0xA4, his facing +0x22 (s16, 4096 a turn)
u32 snakeControl() {
    static const u32 slot = gameSym("PlayerSlot");
    const u32 ctl = slot ? rd32(slot - 4) : 0;
    return isMem1(ctl) && isMem1(ctl + 0xB0) ? ctl : 0;
}

// the game's own question of a wall between two points, asked on its thread below the stack in use
bool wallBetween(Ctx& c, u32 map, V3 from, V3 to) {
    static const GuestFn fn = lookupFn(gameSym("WallBetween"));
    if (!fn) return false;
    const Ctx saved = c;
    c.r[1] = (c.r[1] - 0x800u) & ~0xFu;
    const u32 a = c.r[1] + 0x400, b = a + 0x10;
    wrv(a, from), wrf(a + 12, 1.f), wrv(b, to), wrf(b + 12, 1.f);
    c.r[3] = map, c.r[4] = a, c.r[5] = b;
    c.lr = 0;
    fn(c);
    const bool hit = c.r[3] != 0;
    c = saved;
    return hit;
}

// how much of the way from one point to the other is clear (1: all of it)
float clearWay(Ctx& c, u32 map, V3 from, V3 to) {
    if (!wallBetween(c, map, from, to)) return 1.f;
    float lo = 0.f, hi = 1.f;
    for (int i = 0; i < 6; ++i) {
        const float mid = (lo + hi) * 0.5f;
        (wallBetween(c, map, from, lerp(from, to, mid)) ? hi : lo) = mid;
    }
    return lo;
}

// the camera in the same room as Snake: the point looked at clear of the walls beside him, and the eye clear of the
// ones behind it, short of them by a margin
void keepInRoom(Ctx& c, State& st, V3 body, V3& pivot, V3& eye, float dt, bool cut) {
    const u32 ctl = settings::get().cameraCollision ? snakeControl() : 0;
    if (!ctl) {
        st.way = st.sideWay = st.upWay = 1.f, st.over = 0.f;
        return;
    }
    const u32 map = rd32(ctl + 0xA4);
    constexpr float kMargin = 160.f, kOut = 0.3f;  // units; seconds
    auto ease = [&](float& now, float want) {
        now = cut || want < now ? want : now + (want - now) * (1.f - std::exp(-dt / kOut));
    };
    auto shortOf = [&](V3 from, V3 to) {
        const float d = len(to - from);
        if (d < 1.f) return 1.f;
        const V3 past = to + (to - from) * (kMargin / d);
        const float clear = clearWay(c, map, from, past) * (d + kMargin) - kMargin;
        return std::clamp(clear / d, 0.02f, 1.f);
    };
    const V3 side = pivot - body;
    ease(st.sideWay, shortOf(body, pivot));
    const V3 moved = side * (st.sideWay - 1.f);
    pivot = pivot + moved, eye = eye + moved;
    ease(st.way, shortOf(pivot, eye));
    eye = lerp(pivot, eye, st.way);
    // no room left behind him: over his head instead of inside his back
    constexpr float kRoom = 1100.f, kOver = 850.f;
    const float off = std::hypot(eye.x - body.x, eye.z - body.z);
    const float over = std::clamp((kRoom - off) / (kRoom - 300.f), 0.f, 1.f);
    const V3 up{0.f, st.low < 0.5f ? kOver + body.y - eye.y : 0.f, 0.f};  // (not where something is over him)
    if (up.y > 0.f) ease(st.upWay, shortOf(eye, eye + up));
    const float most = up.y > 0.f ? over * st.upWay : 0.f;
    st.over += (most - st.over) * (cut ? 1.f : 1.f - std::exp(-dt / 0.12f));
    if (up.y > 0.f) eye = eye + up * st.over, pivot = pivot + V3{0.f, 700.f * st.over, 0.f};
    // (from up there beside his shoulder he is below the picture: over him, as with the camera behind him)
    const V3 aside = V3{pivot.x - body.x, 0.f, pivot.z - body.z} * std::clamp((st.over - 0.3f) / 0.4f, 0.f, 1.f);
    eye = eye - aside, pivot = pivot - aside;
}

// and Snake in its picture (camera_frame.h). His chest is what has to be there: his head hangs when he is cold or tired.
// `share`, `low`: where he is with nothing in the way, by the style; there is no going past them nor past half the picture's side
void keepInPicture(Ctx& c, State& st, V3 chest, float share, float low, V3& pivot, V3& eye, float dt, bool cut) {
    const float dx = pivot.x - eye.x, dz = pivot.z - eye.z, flat = std::hypot(dx, dz);
    if (flat < 1.f) return;
    const V3 right{-dz / flat, 0.f, dx / flat};
    const V3 to = chest - eye;
    const float k = cut ? 1.f : 1.f - std::exp(-dt / 0.08f);
    static const u32 record = gameSym("CameraRecord");  // (+0xC0: the projection last drawn with)
    const float beside = std::max(share, besideShare(record ? rdf(record + 0xC0) : 0.f));
    const float off = to.x * right.x + to.z * right.z, far = (to.x * dx + to.z * dz) / flat;
    float want = towardHim(off, far, beside), turn = 0.f;
    if (want != 0.f && settings::get().cameraCollision)
        if (const u32 ctl = snakeControl()) {  // (not through a wall: there it stays, and looks towards him)
            const V3 there = eye + right * want, way = there - chest;
            if (wallBetween(c, rd32(ctl + 0xA4), chest, there + way * (160.f / std::max(len(way), 1.f))))
                want = 0.f, turn = turnToHim(off, far, beside);
        }
    st.aside += (want - st.aside) * k;
    eye = eye + right * st.aside, pivot = pivot + right * st.aside;
    st.turned += (turn - st.turned) * k;
    if (std::fabs(st.turned) > 1e-4f) {
        const float ahead = std::cos(st.turned), aside = std::sin(st.turned) * flat;
        pivot.x = eye.x + dx * ahead + right.x * aside, pivot.z = eye.z + dz * ahead + right.z * aside;
    }
    const float rise = eye.y - pivot.y;
    const float under =
        belowMiddle(eye.y - chest.y, std::hypot(chest.x - eye.x, chest.z - eye.z), rise, flat) - std::max(low, 0.274f);
    st.lower += (std::max(under, 0.f) - st.lower) * k;
    pivot.y = eye.y - lookLower(rise, flat, st.lower);
}

// in a duct, under something: the camera low behind him, looking along the floor. The point it looks at then (his back)
V3 lowBehindHim(Ctx& c, State& st, V3 target, V3 dir, V3 right, float dist, float dt, bool cut, V3& pivot, V3& eye) {
    st.low += (float(s_crawl.on) - st.low) * (cut ? 1.f : 1.f - std::exp(-dt / 0.18f));
    const V3 back{target.x, s_crawl.ground + std::min(kHisBack, s_crawl.room * 0.5f), target.z};
    if (st.low <= 0.001f) return back;
    const float level = std::hypot(dir.x, dir.z);
    V3 far = back + (level > 1e-3f ? V3{dir.x / level, 0.f, dir.z / level} : right) * std::min(dist, kBehind);
    if (s_crawl.on && &st == &mainCam()) {
        const u32 ctl = snakeControl();
        CrawlCamera::Look is{-1.f, false};
        if (ctl) {
            const float a = float(rd16s(ctl + 0x22)) * 6.2831853f / 4096.f;
            const V3 way = far - back, faces{std::sin(a), 0.f, std::cos(a)}, his = back - faces * len(way);
            const u32 map = rd32(ctl + 0xA4);
            is = CrawlCamera::look(clearWay(c, map, back, far) * len(way), clearWay(c, map, back, his) * len(way),
                                   (way.x * faces.x + way.z * faces.z) / std::max(len(way), 1.f));
        }
        s_crawl.behind = is.behind, s_crawl.turn = is.turn, s_crawl.at = viRetraceCount();
    }
    far.y = s_crawl.ground + std::min(kLowEye, s_crawl.room - kUnderRoof);
    pivot = lerp(pivot, back, st.low), eye = lerp(eye, far, st.low);
    return back;
}

float shoulderSide() {  // how far beside him the point is that the shoulder camera looks at
    static const float side = envf("MGSTT_CAM_SIDE", 450.f);
    return side;
}
// the shape the style in use, aiming or hanging asks for; d0: the mod's own distance
Shape wantedShape(int style, bool aiming, float d0, float speed) {
    // (over the shoulder and aiming: at most this far - the mod's own distance changes from room to room). Snake stands
    // ~1550 units from his feet to his eyes (the mod's point is 200 above his feet): the shoulder camera looks at a point
    // beside his chest from ~2 m behind - him on the left third, his head near the upper third (the Dock, three framings
    // side by side) - the aim from ~1 m, nearer the shoulder.
    static const float otsDist = envf("MGSTT_CAM_OTS_DIST", 1800.f), otsLift = envf("MGSTT_CAM_LIFT", 450.f),
                       aimDist = envf("MGSTT_CAM_AIM_DIST", 950.f), aimSide = envf("MGSTT_CAM_AIM_SIDE", 520.f),
                       aimLift = envf("MGSTT_CAM_AIM_LIFT", 800.f);
    // (with the walls tested here the mod's own shortening, to a hand's breadth of his back, is not needed)
    const bool walls = settings::get().cameraCollision && snakeControl();
    const float otsMult = walls ? otsDist / d0 : std::min(1.f, otsDist / d0);
    const float aimMult = walls ? aimDist / d0 : std::min(1.f, aimDist / d0);
    Shape want;
    switch (style) {
    case 1: want.dist = 0.85f + 0.32f * std::clamp(speed / 4000.f, 0.f, 1.f); break;
    case 2: want = {otsMult, shoulderSide(), otsLift, 0.f, 1.f}; break;
    case 3: want = {0.f, 0.f, 0.f, 1.f, 1.f}; break;
    default: break;
    }
    if (aiming) want = {aimMult, aimSide, aimLift, 0.f, 0.78f};
    if (s_hangs && style != 3) want = {std::max(want.dist, kHangBack / d0), 0.f, kHangLift, 0.f, 1.f};
    return want;
}

void modLook(Ctx& c) {
    const auto& set = settings::get();
    const V3 eye = rdv(kEye), target = rdv(kTarget);
    if (!sane(eye) || !sane(target)) return;
    const u32 retrace = viRetraceCount();
    State* slot = nullptr;
    for (auto& st : s_cams)
        if (st.caller == c.lr) slot = &st;
    if (!slot) {
        slot = &s_cams[0];
        for (auto& st : s_cams)
            if (st.calls < slot->calls) slot = &st;
        *slot = State{};
        slot->caller = c.lr;
        static int lines = 0;
        if (lines++ < 12) logf("camera", "camera styles: a look-at from %08X", c.lr);
    }
    auto& st = *slot;
    st.calls++;
    // (called more than once a picture: the same points give the same answer)
    if (st.valid && retrace == st.retrace && eye == st.rawEye && target == st.rawTarget) {
        wrv(kEye, st.outEye), wrv(kTarget, st.outTarget);
        return;
    }
    const u64 now = SDL_GetTicks();
    const float dt = st.valid ? std::clamp(float(now - st.lastMs) / 1000.f, 0.f, 0.25f) : 0.f;
    const bool cut = !st.valid || dt >= 0.25f || len(target - st.rawTarget) > 1500.f;
    st.lastMs = now, st.retrace = retrace, st.rawEye = eye, st.rawTarget = target;

    // Snake's speed on the ground (smoothed), for the dynamic style
    if (cut) st.vel = {};
    else if (dt > 0.f) st.vel = lerp(st.vel, (target - st.lastPivot) * (1.f / dt), std::min(1.f, dt * 6.f));
    st.lastPivot = target;
    const float speed = std::sqrt(st.vel.x * st.vel.x + st.vel.z * st.vel.z);

    // (MGSTT_CAM_AIM_TEST=<s>: aiming from that many seconds into the hook's life, for the lab)
    static const float aimTest = envf("MGSTT_CAM_AIM_TEST", -1.f);
    static const u64 born = now;
    const bool aimForced = aimTest >= 0.f && float(now - born) / 1000.f >= aimTest;
    const int style = styleNow(set);
    const bool aiming =
        style != 3 && ((set.cameraAim && ((s_weaponHeld.load() && weaponInHand()) || aimForced)) || s_famasAim.load());
    if (aiming != st.aiming) {
        st.aiming = aiming;
        static int lines = 0;
        if (lines++ < 20) logf("camera", "camera style: aiming over the shoulder %s", aiming ? "on" : "off");
    }
    const V3 off = eye - target;
    const float d0 = len(off);
    if (d0 < 1.f) return;
    const Shape want = wantedShape(style, aiming, d0, speed);
    const float k = cut ? 1.f : 1.f - std::exp(-dt / 0.16f);
    st.shape = lerp(st.shape, want, k);
    st.side += ((set.cameraShoulder ? -1.f : 1.f) - st.side) * (cut ? 1.f : 1.f - std::exp(-dt / 0.12f));

    const V3 dir = off * (1.f / d0), fwd = dir * -1.f;
    const float flat = std::sqrt(fwd.x * fwd.x + fwd.z * fwd.z);
    const V3 right = flat > 1e-4f ? V3{-fwd.z / flat, 0.f, fwd.x / flat} : V3{1.f, 0.f, 0.f};
    const auto& sh = st.shape;
    const float height = float(set.cameraHeight) * envf("MGSTT_CAM_HEIGHT_STEP", 6.f);
    const float sideUnits = sh.side * st.side;
    const float liftUnits = sh.lift;
    V3 pivot = target + V3{0.f, liftUnits + height, 0.f} + right * sideUnits;
    if (style == 1 && !aiming) {  // (a little ahead of where he goes)
        const V3 ahead{st.vel.x * 0.12f, 0.f, st.vel.z * 0.12f};
        const float a = len(ahead);
        pivot = pivot + (a > 600.f ? ahead * (600.f / a) : ahead);
    }
    const float dist = d0 * std::max(sh.dist, 0.05f) * float(set.cameraDistance) / 100.f;
    V3 e3 = pivot + dir * dist;
    const V3 back = lowBehindHim(c, st, target, dir, right, dist, dt, cut, pivot, e3);

    V3 outEye = e3, outTarget = pivot;
    if (sh.fp > 0.001f) {
        // at his eyes: the yaw as the stick turned it, the pitch from where it starts (level then)
        static const float p0 = std::atan2(rdf(kPitchStart), rdf(kPitchStart + 4));
        const float pitch = std::atan2(rdf(kPitchSin), rdf(kPitchCos)) - (std::isfinite(p0) ? p0 : 0.f);
        const V3 flatFwd = flat > 1e-4f ? V3{fwd.x / flat, 0.f, fwd.z / flat} : V3{0.f, 0.f, -1.f};
        const V3 look = V3{flatFwd.x * std::cos(pitch), -std::sin(pitch), flatFwd.z * std::cos(pitch)};
        const V3 head =
            target + V3{0.f, envf("MGSTT_CAM_EYES", 1350.f), 0.f} + flatFwd * envf("MGSTT_CAM_EYES_AHEAD", 160.f);
        outEye = lerp(e3, head, sh.fp);
        outTarget = lerp(pivot, head + look * 2000.f, sh.fp);
    }
    // the player's smoothing (none in first person: the view is his own)
    const float smooth = float(set.cameraSmoothing) / 100.f * (1.f - sh.fp);
    if (cut || smooth <= 0.f) {
        st.smoothEye = outEye, st.smoothTarget = outTarget;
    } else {
        const float tau = 0.02f + 0.22f * smooth;
        const float a = 1.f - std::exp(-dt / tau);
        st.smoothEye = lerp(st.smoothEye, outEye, a);
        st.smoothTarget = lerp(st.smoothTarget, outTarget, a);
        // (never far behind: a turn of the stick or a run stays with him)
        if (const float far = len(st.smoothTarget - outTarget); far > 900.f) {
            st.smoothTarget = lerp(outTarget, st.smoothTarget, 900.f / far);
            st.smoothEye = lerp(outEye, st.smoothEye, 900.f / far);
        }
    }
    st.outEye = st.smoothEye, st.outTarget = st.smoothTarget;
    static const bool log = envFlag("MGSTT_CAM_STYLE_LOG");
    static u64 wallNs = 0, wallRuns = 0;
    if (sh.fp < 0.5f) {
        const u64 t0 = log ? SDL_GetTicksNS() : 0;
        keepInRoom(c, st, lerp(target + V3{0.f, std::max(liftUnits, 600.f), 0.f}, back, st.low), st.outTarget,
                   st.outEye, dt, cut);
        const V3 chest = lerp(target + V3{0.f, 200.f, 0.f}, back, st.low);
        keepInPicture(c, st, chest, std::abs(sideUnits) / std::max(dist, 1.f),
                      belowMiddle(e3.y - chest.y, std::hypot(e3.x - chest.x, e3.z - chest.z), e3.y - pivot.y,
                                  std::hypot(e3.x - pivot.x, e3.z - pivot.z)),
                      st.outTarget, st.outEye, dt, cut);
        if (log) wallNs += SDL_GetTicksNS() - t0, wallRuns++;
    }
    st.valid = true;
    wrv(kEye, st.outEye), wrv(kTarget, st.outTarget);
    if (sh.fp < 0.5f && sh.side > 0.4f * shoulderSide() && &st == &mainCam()) s_overShoulderAt = retrace + 1;

    static const bool each = envf("MGSTT_CAM_STYLE_LOG", 0.f) > 1.f;
    if (each)
        logf(
            "camera",
            "look %08X vi=%u dt %.3f: mod's eye %.0f away, height %.0f, turn %.4f -> eye %.1f %.1f %.1f point %.1f %.1f %.1f "
            "(dist %.3f way %.3f side %.3f up %.3f over %.3f beside %.1f turned %.4f lower %.4f)",
            st.caller, retrace, dt, d0, off.y, std::atan2(off.x, off.z), st.outEye.x, st.outEye.y, st.outEye.z,
            st.outTarget.x, st.outTarget.y, st.outTarget.z, sh.dist, st.way, st.sideWay, st.upWay, st.over, st.aside,
            st.turned, st.lower);
    static u64 logged = 0;
    if (log && now - logged > 1000) {
        logged = now;
        logf(
            "camera",
            "style %d aim %d: point %.0f %.0f %.0f eye %.0f %.0f %.0f -> point %.0f %.0f %.0f eye %.0f %.0f %.0f "
            "(dist %.2f side %.2f fp %.2f speed %.0f pitch %.3f/%.3f way %.2f/%.2f/%.2f facing %d yaw %.2f walls %.1f us, beside %.0f turned %.2f)",
            style, int(aiming), target.x, target.y, target.z, eye.x, eye.y, eye.z, st.outTarget.x, st.outTarget.y,
            st.outTarget.z, st.outEye.x, st.outEye.y, st.outEye.z, sh.dist, sh.side, sh.fp, speed, rdf(kPitchSin),
            rdf(kPitchCos), st.way, st.sideWay, st.over, snakeControl() ? int(rd16s(snakeControl() + 0x22)) : -1,
            std::atan2(rdf(kYawX), rdf(kYawZ)), wallRuns ? double(wallNs) / 1000. / double(wallRuns) : 0., st.aside,
            st.turned);
        wallNs = wallRuns = 0;
    }
}

// The main picture's eye and point as last drawn, by the game's camera or the mod's, and the way from the one to the other
struct Drawn {
    V3 eye, target;
    float fov = 1.f;
    u32 retrace = 0;
    bool valid = false, mods = false, scene = false;
};
Drawn s_drawn;
struct Pass {
    V3 eye, target;  // where it began
    float fov = 1.f;
    u64 at = 0;
};
Pass s_pass;
std::atomic<bool> s_passing{false};
constexpr float kPassMs = 200.f;

float between(V3 a, V3 b) {  // the angle, radians
    const float l = len(a) * len(b);
    return l < 1e-3f ? 0.f : std::acos(std::clamp((a.x * b.x + a.y * b.y + a.z * b.z) / l, -1.f, 1.f));
}
bool mayPass(Ctx& c, V3 eye, V3 target) {
    if (cameraNativeWhy() & CameraNative::kSight) return false;  // (through his back)
    if (len(eye - s_drawn.eye) > 14000.f || between(target - eye, s_drawn.target - s_drawn.eye) > 1.75f) return false;
    const u32 ctl = snakeControl();
    return ctl && !wallBetween(c, rd32(ctl + 0xA4), s_drawn.eye, eye);
}
void passOver(Ctx& c, bool mods) {
    static const bool log = envFlag("MGSTT_CAM_PASS_LOG");
    V3 eye = rdv(c.r[4]), target = rdv(c.r[6]);
    if (!sane(eye) || !sane(target)) {
        s_drawn.valid = false, s_passing = false;
        return;
    }
    const u64 now = SDL_GetTicks();
    const u32 retrace = viRetraceCount();
    const int level = cameraLevelNow();
    const bool scene = level == 0 || level == 1;  // (as it is in this picture)
    float fov = rdf(kFovNow);
    if (!s_drawn.valid || retrace - s_drawn.retrace > 8 || !s_inPlay) {
        s_passing = false;
    } else if (mods != s_drawn.mods) {
        const bool on = !scene && !s_drawn.scene && mayPass(c, eye, target);
        s_pass = {s_drawn.eye, s_drawn.target, s_drawn.fov, now};
        s_passing = on;
        if (log)
            logf("camera", "pass: to the %s camera %s (%.0f apart, %.0f degrees), vi=%u", mods ? "mod's" : "game's",
                 on ? "gliding" : "at once", len(eye - s_drawn.eye),
                 between(target - eye, s_drawn.target - s_drawn.eye) * 57.3f, retrace);
    }
    if (s_passing) {
        const float t = float(now - s_pass.at) / kPassMs;
        if (t >= 1.f) {
            s_passing = false;
        } else {
            const float k = t * t * (3.f - 2.f * t);
            eye = lerp(s_pass.eye, eye, k), target = lerp(s_pass.target, target, k);
            fov = s_pass.fov + (fov - s_pass.fov) * k;
            wrv(kEye, eye), wrv(kTarget, target), wrf(kFovNow, fov == 1.f ? 0.9999f : fov);
            c.r[4] = kEye, c.r[6] = kTarget;  // (the game's points are its own: not written over)
        }
    }
    s_drawn = {eye, target, fov, retrace, true, mods, scene};
}

void lookAtHook(Ctx& c) {
    static const u32 record = gameSym("CameraRecord");
    const bool mods = c.r[4] == kEye && c.r[6] == kTarget;
    if (static const bool log = envFlag("MGSTT_CAM_EYE_LOG"); log && viRetraceCount() % 30 < 2) {
        const V3 e = rdv(c.r[4]), at = rdv(c.r[6]);
        const u32 ctl = snakeControl();
        const V3 him = ctl ? rdv(ctl) : V3{};
        logf("camera",
             "eye: vi=%u from %08X, %s, record %d: eye %.0f %.0f %.0f at %.0f %.0f %.0f, him %.0f %.0f %.0f; "
             "status %08X, his eyes %d, why %u, the mod's words %08X %08X %08X",
             viRetraceCount(), c.lr, mods ? "the mod's" : "the game's", record && c.r[30] == record, e.x, e.y, e.z,
             at.x, at.y, at.z, him.x, him.y, him.z, rd32(gameSym("ViewMode")), firstPersonAim(), cameraNativeWhy(),
             rd32(addr::kCameraModMode), rd32(addr::kCameraModAside), rd32(kCore + 0x188));
    }
    if (mods) modLook(c);
    if (record && c.r[30] == record) passOver(c, mods);  // (the main picture: the mod's own test)
}

// The player's camera again after the game's: as it looked before, or from behind him
struct Away {
    bool on = false;
    V3 at;  // where he was as the game's took over
};
Away s_away;
std::atomic<bool> s_newArea{false};
void behindHim(const char* why) {
    const u32 ctl = snakeControl();
    if (!ctl || rd32(kCore) != 0x4D475322u) return;
    const float yaw = float(rd16s(ctl + 0x22)) * 6.2831853f / 4096.f + 3.14159265f;
    wrf(kYawX, std::sin(yaw)), wrf(kYawZ, std::cos(yaw));
    logf("camera", "the player's camera behind him (%s)", why);
}
void cameraBack(bool lent, bool foreign) {
    const u32 ctl = snakeControl();
    if (foreign) s_away.on = false, s_newArea = false;
    if (!ctl || !s_inPlay) return;
    const V3 at = rdv(ctl);
    if (lent && !s_away.on) s_away = {true, at};
    if (lent) {
        s_hangTurn = false;
        return;
    }
    const bool moved = s_away.on && len(at - s_away.at) > 1500.f;
    s_away.on = false;
    if (s_newArea.exchange(false)) behindHim("a new area");
    else if (s_hangTurn.exchange(false)) behindHim("he hangs from an edge");
    else if (moved) behindHim("he is somewhere else");
}

// dynamic third person: behind him while he runs and the right stick rests
// (over the shoulder too, sooner and gentler: the camera settles behind him as in the shoulder games)
float turnLeft(float want, float cur) {  // the way round to it, the shorter one
    float d = want - cur;
    while (d > 3.14159265f) d -= 6.2831853f;
    while (d < -3.14159265f) d += 6.2831853f;
    return d;
}
void turnTo(float want, float step) {
    const float yx = rdf(kYawX), yz = rdf(kYawZ);
    if (!std::isfinite(yx) || !std::isfinite(yz) || std::abs(yx * yx + yz * yz - 1.f) > 0.05f) return;
    const float cur = std::atan2(yx, yz);
    const float d = std::clamp(turnLeft(want, cur), -step, step);
    wrf(kYawX, std::sin(cur + d)), wrf(kYawZ, std::cos(cur + d));
}

void followBehind(float dt, bool shoulder) {
    const auto& st = mainCam();
    if (!st.valid) return;
    if (st.aiming && s_famasAim.load()) {  // the FAMAS over the shoulder: Snake faces where the camera looks
        const u32 ctl = snakeControl();
        const float yx = rdf(kYawX), yz = rdf(kYawZ);
        if (!ctl || !std::isfinite(yx) || !std::isfinite(yz)) return;
        // (the camera behind him looks along his facing: its yaw is his facing turned half round, as just below)
        const float facing = std::atan2(yx, yz) - 3.14159265f;
        wr16(ctl + 0x22, u16(s16(std::lround(facing * 4096.f / 6.2831853f)) & 0x0FFF));
        return;
    }
    if (st.aiming) {  // behind the weapon: where he faces (the right stick looks away from it while it is held)
        const u32 ctl = snakeControl();
        if (!ctl || std::abs(s32(rd32(kStickX))) >= 20) return;
        const float facing = float(rd16s(ctl + 0x22)) * 6.2831853f / 4096.f;
        turnTo(facing + 3.14159265f, 1.9f * float(settings::get().cameraSensitivity) / 100.f * dt);
        return;
    }
    const float speed = std::sqrt(st.vel.x * st.vel.x + st.vel.z * st.vel.z);
    static float rest = 0.f;
    const int sx = s32(rd32(kStickX)), sy = s32(rd32(kStickX + 4));
    rest = (std::abs(sx) < 20 && std::abs(sy) < 20) ? rest + dt : 0.f;
    if (s_crawl.on) {  // (round the bends with him)
        const u32 ctl = snakeControl();
        if (!ctl || (speed <= 60.f && !s_crawl.turn) || rest <= (s_crawl.turn ? 0.05f : 0.3f)) return;
        const float behind = float(rd16s(ctl + 0x22)) * 6.2831853f / 4096.f + 3.14159265f;
        if (s_crawl.turn && std::abs(turnLeft(behind, std::atan2(rdf(kYawX), rdf(kYawZ)))) > 1.9f) {
            behindHim("no room for it on the other side");  // (at once: round him it would go through him in here)
            mainCam().valid = false;
        } else {
            turnTo(behind, (s_crawl.turn ? 6.f : 1.6f) * dt);
        }
        return;
    }
    if (speed < (shoulder ? 900.f : 1500.f) || rest < (shoulder ? 0.6f : 1.2f)) return;
    turnTo(std::atan2(-st.vel.x, -st.vel.z), (shoulder ? 0.9f : 1.1f) * dt);  // (radians a second)
}

}  // namespace

// input.cpp, every poll: the weapon's button (the game's A) and the shoulder switch (L3 with the weapon down, X)
void cameraStylePad(bool weaponHeld, bool shoulderClick) {
    s_weaponHeld = weaponHeld;
    if (shoulderClick && input::cameraModActive()) s_shoulderFlips++;
}
bool cameraStyleFamasAimOk() {
    return settings::get().famasShoulderAim && input::cameraModActive() && styleNow(settings::get()) != 3;
}
void cameraStyleFamasAim(bool on) {
    on = on && cameraStyleFamasAimOk();
    if (on != s_famasAim.exchange(on)) {
        static int lines = 0;
        if (lines++ < 40) logf("camera", "the FAMAS over the shoulder %s", on ? "on" : "off");
    }
}

void cameraCrawls(bool on, float ground, float room) {
    if (on != s_crawl.on)
        logf("camera", "crawling in third person %s (%.0f from the floor to what is over him)", on ? "on" : "over",
             room);
    s_crawl.on = on;
    if (on) s_crawl.ground = ground, s_crawl.room = std::max(room, 300.f);
    else s_crawl.turn = false;
}
void cameraHangs(bool on) {
    if (on != s_hangs.exchange(on)) s_hangTurn = on;
}
float cameraRoomBehind() { return s_crawl.on && viRetraceCount() - s_crawl.at < 5 ? s_crawl.behind : -1.f; }

int cameraPicked() { return s_picked.load(); }
bool cameraOverShoulder() {
    const u32 at = s_overShoulderAt.load();
    return at && viRetraceCount() + 1 - at < 6;  // (a picture every other retrace at 30, and one late)
}
int cameraBeside(int camera, int step) {
    const int n = settings::get().cameraStyle == kShoulderStyle ? kCameraShoulder : kCameraShoulder + 1;
    return (std::min(camera, n - 1) + n + step) % n;
}
const char* cameraPickName(int camera) {
    if (camera == kCameraGame) return "ORIGINAL";
    return camera == kCameraShoulder || settings::get().cameraStyle == kShoulderStyle ? "OVER THE SHOULDER"
                                                                                      : "FREE (MOD)";
}
void cameraPick(int camera, const char* why) {
    s_fpLock = false;  // (the camera asked for is seen at once)
    if (s_picked.exchange(camera) == camera) return;
    logf("camera", "%s: %s (style %d)", why,
         camera == kCameraGame  ? "the game's camera"
         : camera == kCameraMod ? "the mod's camera"
                                : "over the shoulder",
         styleNow(settings::get()));
}

// The mod's mode word: 0 its camera, anything else the game's own, and its own switch (both sides of the D-pad at once)
// turns its lowest bit over. Written from the player's camera every retrace: 1 the game's, 2 the mod's with the game's own
// standing in. Left to itself a 2 would never find its way back to 0.
void cameraWordTick(bool standIn, bool foreign) {
    if (!input::cameraModOn()) return;
    constexpr u32 kModeWord = addr::kCameraModMode, kStandIn = 2;
    static bool ours = false;
    static u32 last = 0;
    const u32 cur = rd32(kModeWord);
    if (ours && !foreign && cur != last) cameraPick(cur & 1 ? kCameraGame : kCameraMod, "the mod's own switch");
    const bool game = s_picked.load() == kCameraGame;
    last = game ? 1 : standIn ? kStandIn : 0;
    if (cur != last) wr32(kModeWord, last);
    ours = true;
    s_standIn = standIn && !game;
    cameraBack(standIn || game, foreign);
}
bool cameraModLent() { return s_standIn.load(); }
void cameraNewArea() { s_newArea = true; }
bool cameraPassing() { return s_passing.load(); }

// The way he goes is the stick's angle and the way ahead of the camera in use: the game's own, or the mod's, which turns the
// stick from the one to the other. When it changes under a stick that is held, the stick is turned by the difference. So it is
// too when the game's, standing in for the player's, cuts to another of its own (at the foot of a staircase, a camera that
// notices him): he ran back up the stairs he had just come down. One that turns with him is followed as in the game.
//
// The mod's own turn of the stick had him go off by up to fifteen degrees and more, the stick held still, and is put right here:
//  - it goes by the game's camera as it was when the stick was pushed, for as long as it is held, and the game by the one of
//    the moment, which changes behind the mod's picture as he runs from place to place
//  - it turns the stick with the game's dead zone in it, 15 on each axis, which the game takes off after: a push a hair beside
//    straight ahead was ten degrees beside it
// The stick is handed to it so that what comes out of its turn is what the game is to have.
// lists: the stick is for an open window or his own eyes (the mod leaves it alone there too).
void cameraKeepWay(signed char& stickX, signed char& stickY, bool lists) {
    static const u32 back = gameSym("StickBack"), status = gameSym("ViewMode");
    static bool on = false, wasMods = false, known = false;
    static int turn = 0, from = 0, last = 0;
    static u32 drew = 0, drewAt = 0;  // the retrace the mod last drew a picture in: it turns the stick for six more
    if (const u32 at = rd32(kCore + 0x0C); at != drew) drew = at, drewAt = viRetraceCount();
    constexpr float kDead = 15.f, kTurns = 4096.f / 6.2831853f;
    const auto bare = [](int v) { return std::abs(v) > int(kDead) ? float(v) - std::copysign(kDead, float(v)) : 0.f; };
    const auto dressed = [](float v) { return std::fabs(v) < 0.5f ? 0.f : v + std::copysign(kDead, v); };
    const auto wrap = [](int a) { return ((a + 2048) & 4095) - 2048; };
    const float x = bare(stickX), y = bare(stickY), push = std::hypot(x, y);
    // (his own eyes, not the crawl view: the stick looks about there)
    if (!input::cameraModOn() || !back || !status || !inHand() || !push || lists || codecOpen() ||
        (rd32(status) & 3) == 1) {
        on = known = false, turn = 0;
        return;
    }
    // (0x80004D8C, 0x80004D94: the mod's mode word, and not driving this picture by its own reasons. It leaves the picture to the
    // game's for others too that it does not tell, as when that one looks at a place far from him: the corners of the towers.
    // 0x80004DA8: it has the game's camera, whose way back on the ground is at 0x80004DA0)
    const bool mods = !rd32(kCore + 0x16C) && !rd32(kCore + 0x174) && rd32(kCore + 0x188) && !(rd32(status) & 3) &&
                      viRetraceCount() - drewAt <= 6;
    const float modX = rdf(kYawX), modZ = rdf(kYawZ), gameX = rdf(kCore + 0x180), gameZ = rdf(kCore + 0x184);
    const int game = s32(rd32(back)), way = int(std::lround(std::atan2(-x, y) * kTurns));
    const int now = (mods ? int(std::lround(std::atan2(modX, modZ) * kTurns)) : game) + 2048;
    if (push > 15.f) {
        const bool cut =
            !mods && s_standIn.load() && std::abs(wrap(now - last)) > 120;  // (10 degrees from one retrace to the next)
        if (known && (mods != wasMods || cut)) turn = wrap(last + (on ? turn : 0) - now), from = way, on = true;
        wasMods = mods, last = now, known = true;
        if (on && std::abs(wrap(way - from)) > 512) on = false;
    } else {
        on = known = false;
    }
    if (!mods && !on) return;
    // the stick the game is to have, by its own camera of the moment
    const float a = std::atan2(-x, y) + float(wrap((on ? turn : 0) + (mods ? now - 2048 - game : 0))) / kTurns;
    float outX = dressed(-std::sin(a) * push), outY = dressed(std::cos(a) * push);
    if (mods) {  // (its turn, undone before it is done; and it keeps the longer axis as long as it finds it)
        const float c = gameX * modX + gameZ * modZ, s = gameZ * modX - gameX * modZ,
                    longest = std::max(std::fabs(outX), std::fabs(outY));
        const float inX = c * outX + s * outY, inY = c * outY - s * outX,
                    k = longest / std::max(1.f, std::max(std::fabs(inX), std::fabs(inY)));
        outX = inX * k, outY = inY * k;
    }
    stickX = (signed char)std::clamp(int(std::lround(outX)), -127, 127);
    stickY = (signed char)std::clamp(int(std::lround(outY)), -127, 127);
}

// input.cpp, the camera button: the next camera; true = it is another one now
bool cameraCycleStep() {
    if (s_fpLock.exchange(false)) {  // (the button out of the first person lock: the camera that was under it)
        logf("camera", "camera button: first person unlocked");
        return false;
    }
    cameraPick(cameraBeside(s_picked.load(), 1), "camera button");
    return true;
}

// input.cpp, the first person view's button held + the action button: the lock of the game's own first person view on
// or off (input.cpp keeps its button held while it is on); false: no switch of the mod's camera
bool cameraFpLockToggle() {
    const bool on = !s_fpLock.load();
    s_fpLock = on;
    logf("camera", "first person %s (the game's own view)", on ? "locked" : "unlocked");
    return false;
}
void cameraFpUnlock(const char* why) {
    if (s_fpLock.exchange(false)) logf("camera", "first person unlocked (%s)", why);
}
bool cameraFpLocked() { return s_fpLock.load(); }

// Every retrace (hle_controls.cpp): the hook at the mod's way back into C_MTXLookAt, its field of view and turn
void cameraStyleTick() {
    if (!input::cameraModOn()) return;
    auto& set = settings::get();
    if (!g_interpHookPc) {
        const u32 w = rd32(kBranchBack);
        if (rd32(kCore) != 0x4D475322u || (w >> 26) != 18 || (w & 3)) return;
        const u32 to = kBranchBack + u32(s32(w << 6) >> 6 & ~3);
        g_interpHookFn = lookAtHook;
        g_interpHookPc = to;
        logf("camera", "camera styles: the mod's look-at at %08X (style %d, aim %d, shoulder %s)", to, set.cameraStyle,
             int(set.cameraAim), set.cameraShoulder ? "left" : "right");
    }
    if (const int flips = s_shoulderFlips.exchange(0); flips & 1) {
        set.cameraShoulder = set.cameraShoulder ? 0 : 1;
        settings::save();
        logf("camera", "camera styles: over the %s shoulder", set.cameraShoulder ? "left" : "right");
    }
    // the mod's own field of view and turn, kept as read the first time, then as set
    static float baseFov = 0.f, baseTurn = 0.f;
    const float fov = rdf(kFovSet), turn = rdf(kTurn);
    if (baseFov == 0.f && fov > 0.3f && fov < 1.5f) baseFov = fov;
    if (baseTurn == 0.f && turn < 0.f && turn > -0.01f) baseTurn = turn;
    const float zoom = mainCam().valid ? mainCam().shape.zoom : 1.f;
    if (baseFov > 0.f) {
        // (the mod's factor scales the projection: smaller is wider)
        float want = baseFov * 100.f / float(std::clamp(set.cameraFov, 70, 130)) / zoom;
        if (want == 1.f) want = 0.9999f;  // (1.0 is the mod's own "not driving", hle_title_camera.cpp)
        if (rdf(kFovSet) != want) wrf(kFovSet, want);
    }
    if (baseTurn < 0.f) {
        const float want = baseTurn * float(std::clamp(set.cameraSensitivity, 25, 300)) / 100.f;
        if (rdf(kTurn) != want) wrf(kTurn, want);
    }
    static u64 last = 0;
    const u64 now = SDL_GetTicks();
    const float dt = last ? std::min(float(now - last) / 1000.f, 0.1f) : 0.f;
    last = now;
    const int style = styleNow(set);
    if ((style == 1 || style == 2 || s_crawl.on || mainCam().aiming) && s_inPlay && !codecOpen() &&
        input::cameraModActive())
        followBehind(dt, style == 2);
}

}  // namespace rt
