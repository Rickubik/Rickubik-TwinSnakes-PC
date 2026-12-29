// VR Missions: the missions' course (see vr.h).
//
// A mission runs while its stage is loaded, from Snake's coming in: the briefing's window over the room, everything held
// still; then the clock, until the goal, an alert, a fall or the time's end; then the game's own Game Over, or the window
// with the times. On the PlayStation the clock counts thirtieths of a second; here sixtieths.
#include "vr_core.h"
#include "vr_player.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <utility>

#include "../achievements_vr.h"
#include "../savestate.h"
#include "../table.h"

namespace rt::vr {

Now now;

namespace {

bool s_on = false, s_there[2] = {true, true};  // (s_there: by disc)
u32 s_schedulerIx = ~0u, s_menuIx = ~0u, s_textIx = ~0u, s_soldierIx = ~0u, s_eventsIx = ~0u, s_placeIx = ~0u,
    s_sensesIx = ~0u, s_padTurnIx = ~0u, s_blastIx = ~0u, s_motionIx = ~0u, s_makeIx = ~0u, s_controlIx = ~0u,
    s_pushIx = ~0u, s_keepIx = ~0u, s_keptIx = ~0u, s_walkIx = ~0u, s_putIx = ~0u, s_cameraIx = ~0u, s_snakeIx = ~0u;
u32 s_cameraFn = 0, s_snakeFn = 0;
std::atomic<int> s_pauseLook{0};  // 0 none, 1 + the row chosen
std::mutex s_endMutex;
EndLook s_endLook;
BriefLook s_briefLook;
std::vector<HudLine> s_hud, s_hudNext;  // (as shown; as this frame writes them)
u32 s_bestWas = kNoTime;  // the record before this one
std::atomic<bool> s_curtain{false};
u32 s_curtainFrames = 0;

// layouts and clips (files made by the converter)
constexpr u32 kLayBrief = 0x5652C6, kClipBrief = 0x565380;  // + 2 * variant open, + 1 close, + 0x10 + variant unseen
constexpr u32 kRunLimit = 54000;  // VR MISSION: its ten stages in a row in 15 minutes
constexpr int kUsualLife = 100;
constexpr u32 kHoldBit = 0x10;  // of the game's pause mask: the actors in play answer to it

u32 functionIndex(u32 addr) {
    for (u32 i = 0; i < g_funcCount; i++)
        if (g_funcTable[i].addr == addr) return i;
    return ~0u;
}

}  // namespace

void original(Ctx& c, u32 index) {
    g_fnFlags[index] &= u8(~kFnVr);
    g_funcTable[index].fn(c);
    g_fnFlags[index] |= kFnVr;
}

// (his body keeps it, and the game's record is written from there)
void lifeIs(int life) {
    ws16(record() + kLife, life);
    if (snake()) ws16(snake() + kSnakeHurt + kHurtLife, life);
}

namespace {

u32 alertPhase() {
    const u32 r = record();
    return r ? rd16(r + kAlertPhase) : 0;
}

bool isRun(int stage) { return stage >= 96 && stage <= 105; }  // VR MISSION, whose stages follow one another

// --- the camera ------------------------------------------------------------------------------
// The VR room's, as on the PlayStation: it looks at Snake (kept inside the point's box) from a fixed side and distance (the
// eye kept inside its own box). The game hands each picture's eye and point to a function whose address is in its camera
// manager: they are changed as it starts. The first person view goes through as it is.
constexpr u32 kCameraFnAt = 32 + 2268, kCameraSize = 2272;

void cameraFind() {
    const u32 m = rd32(A.cameraManager);
    if (!inRam(m)) return;
    const u32 fn = rd32(m + kCameraFnAt);
    if (fn == s_cameraFn || fn < 0x7F000000u || fn >= 0x80000000u) return;
    if (s_cameraIx != ~0u) g_fnFlags[s_cameraIx] &= u8(~kFnVr);
    s_cameraFn = fn;
    s_cameraIx = functionIndex(fn);
    if (s_cameraIx != ~0u) g_fnFlags[s_cameraIx] |= kFnVr;
}

// the same with Snake's own function
void snakeFind() {
    const u32 fn = rd32(snake() - kSnakeBody + 4);
    if (fn == s_snakeFn || fn < 0x7F000000u || fn >= 0x80000000u) return;
    if (s_snakeIx != ~0u) g_fnFlags[s_snakeIx] &= u8(~kFnVr);
    s_snakeFn = fn;
    s_snakeIx = functionIndex(fn);
    if (s_snakeIx != ~0u) g_fnFlags[s_snakeIx] |= kFnVr;
}

// what he sees is not the room's camera's: his own eyes, a sight, or the missile he steers
bool ownView() { return rd32(A.firstPerson) || rd32(A.missile); }

void cameraLook(Ctx& c) {
    const Mission* q = mission();
    float p[3];
    if (!q || now.phase == Phase::Idle || now.phase == Phase::Wait || !snakePos(p)) return;
    const u32 m = rd32(A.cameraManager), rec = c.r[3];
    if (rec >= m + 32 + kCameraSize && rec < m + 32 + 2 * kCameraSize) return;  // (its second camera)
    if (ownView()) {  // as it is: what he looks at is all that is wanted
        for (u32 i = 0; i < 3; i++) now.script.eye[i] = rdf(c.r[4] + 4 * i), now.script.look[i] = rdf(c.r[5] + 4 * i);
        return;
    }
    u32 which = 0;
    const ScriptNow::View* view = q->programmed() ? scriptView(which) : nullptr;
    if (!view && q->cams.empty()) return;
    Camera made;
    const Camera* cam = view ? &made : &q->cams[0];
    if (view) made.at = view->at, made.eye = view->from, std::copy(view->off, view->off + 3, made.off);
    for (u32 k = 1; !view && k < q->cams.size(); k++)  // the others hold while Snake is in one of their places
        for (const Box& b : q->cams[k].where)
            if (b.has(p, 200)) cam = &q->cams[k], which = k;
    now.camY += (p[1] - now.camY) * 0.0625f;  // his breathing does not shake the picture
    if (std::fabs(p[1] - now.camY) > 1000.f) now.camY = p[1];
    p[1] = now.camY;
    float at[3], eye[3];
    for (int i = 0; i < 3; i++) {
        at[i] = std::min(std::max(p[i], cam->at.lo[i]), cam->at.hi[i]);
        eye[i] = std::min(std::max(at[i] + cam->off[i], cam->eye.lo[i]), cam->eye.hi[i]);
        if (view && view->fixed) at[i] = view->look[i], eye[i] = view->eye[i];
    }
    // The stick goes with the picture; but on his way, as another camera takes over, he keeps to it until it is let go
    if (std::hypot(at[0] - eye[0], at[2] - eye[2]) > 1) {
        const s32 to = s32(std::lround(std::atan2(at[0] - eye[0], at[2] - eye[2]) * 651.8986f)) & 4095;
        const s32 by = (to - now.padTurn + 2048) & 4095;
        if (now.timer < 2 || rs16(A.padWords + 16) == -1 || std::abs(by - 2048) < 600) now.padTurn = to;
    }
    if (float him[3]; snakePos(him) && labCamera(him, eye, at)) now.camGone = 1;
    if (now.timer < 2 || now.phase == Phase::Brief) now.camGone = 1;
    else if (which != now.camNow) now.camGone = 0;
    now.camNow = which;
    if (now.camGone < 1) {  // from one camera to the next in half a second
        now.camGone = std::min(1.f, now.camGone + 1.f / 30);
        for (int i = 0; i < 3; i++) {
            at[i] = now.camAt[i] + (at[i] - now.camAt[i]) * now.camGone;
            eye[i] = now.camEye[i] + (eye[i] - now.camEye[i]) * now.camGone;
        }
    }
    for (int i = 0; i < 3; i++) {
        now.camAt[i] = at[i], now.camEye[i] = eye[i];
        wrf(c.r[4] + 4 * i, eye[i]);
        wrf(c.r[5] + 4 * i, at[i]);
    }
}

// The game turns the stick by a camera's own angle only where that camera is marked so (bit 9 of its flags: up goes to
// its angle); in the others up is always -z. In the VR rooms it goes by the picture
constexpr u32 kCameraYaw = 130, kCameraFlags = 144, kCameraKind = 152, kCameraTurns = 0x200;
void padTurn(Ctx& c, u32 index) {
    const Mission* q = mission();
    const u32 camera = c.r[3];
    const bool ours = q && now.phase != Phase::Idle && now.phase != Phase::Wait && !ownView() && inRam(camera) &&
                      (!q->cams.empty() || q->programmed());
    if (!ours) return original(c, index);
    const u32 yaw = rd16(camera + kCameraYaw), flags = rd32(camera + kCameraFlags), kind = rd32(camera + kCameraKind);
    wr16(camera + kCameraYaw, u32(now.padTurn));
    wr32(camera + kCameraFlags, flags | kCameraTurns), wr32(camera + kCameraKind, 0);
    original(c, index);
    wr16(camera + kCameraYaw, yaw);
    wr32(camera + kCameraFlags, flags), wr32(camera + kCameraKind, kind);
}

// --- the soldiers -----------------------------------------------------------------------------
// One who is killed stays killed: with the alarm on the game sends him back within five frames of taking him away. Once
// his body has gone he decides nothing any more, and once he is put away his actor does nothing at all.
// How far they see: the disc's 4000 whatever the phase, where this game has 6000, and 9000 in an alert. In his brain: now,
// and in each phase. And no further: here they are also struck by what goes on up to half as far again, unless told not to
void shortSight(u32 a) {
    wr32(a + kSoldierTraits, rd32(a + kSoldierTraits) | kNoGlimpse);
    for (const u32 at : {560u, 568u, 576u, 580u, 584u, 588u}) {
        const u32 far = rd32(a + kSoldierBrain + at);
        if (far == 6000 || far == 9000) wr32(a + kSoldierBrain + at, 4000);
    }
}
constexpr float kFarDown = 25000;
bool soldierRests(u32 a) {
    const Mission* q = mission();
    if (now.phase != Phase::Idle) shortSight(a);
    if (now.phase != Phase::Run || !q || (q->rules & kSeenEnds)) return false;
    const u32 st = rd32(a + kSoldierState);
    // over the edge with no floor below, he would fall for good and never be counted out: the game's own end of him
    if (st == A.soldierDrops && rdf(a + kSoldierPos + 4) < now.lowest - kFarDown) {
        wr32(a + kSoldierState, A.soldierAway), wr32(a + kSoldierStep, 0);
        for (u32 k = 0; k < 3; k++) wrf(a + kSoldierPos + 4 * k, 1000000);
    }
    if (q->programmed()) {  // (his mission's program says when he comes back)
        const int i = manOf(a);
        if (i < 0 || now.script.man[i].ask) return false;
        if (st == A.soldierFallen || st == A.soldierAway) wr32(a + kSoldierDecide, kHostFnAt + 4);
        return manRests(i);
    }
    if (st == A.soldierFallen || st == A.soldierAway) wr32(a + kSoldierDecide, kHostFnAt + 4);
    return st == A.soldierAway && rdf(a + kSoldierPos) >= kPutAway;
}
void hostNowhere(Ctx& c) { c.r[3] = ~0u; }

// --- what he carries --------------------------------------------------------------------------
void loadout() {
    const Mission* q = mission();
    const u32 r = record(), ammo = rd32(A.ammo), most = rd32(A.ammoMax), item = rd32(A.items);
    if (!q || !r) return;
    if (!now.runOn) now.runTime = 0, now.runAll = q->stage == 96;
    if (now.runOn) {  // (the next one of a run: he keeps what he has)
        now.runOn = false;
        return;
    }
    static constexpr u8 kMost[22] = {0, 46, 0, 61, 61, 0, 40, 40, 16, 16, 20, 20, 0, 0, 0, 0, 0, 20, 211, 61, 0, 0};
    for (u32 i = 1; i < 22; i++) ws16(ammo + 2 * i, -1);
    for (u32 i = 1; i < 43; i++) ws16(item + 2 * i, int(i) == q->item ? (i == 5 ? 3 : 1) : -1);
    if (q->weapon) {
        const u32 w = u32(q->weapon);
        if (rs16(most + 2 * w) < 1) ws16(most + 2 * w, kMost[w]);
        ws16(ammo + 2 * w, q->ammo ? q->ammo : rs16(most + 2 * w));
        if (rs16(most + 2 * w) < rs16(ammo + 2 * w)) ws16(most + 2 * w, rs16(ammo + 2 * w));
        if (w == 3) ws16(item + 2 * 29, 1);  // the suppressor
    }
    for (const Kit& k : q->kit) {
        if (k.slot >= 64) {
            ws16(item + 2 * u32(k.slot - 64), k.count);
            continue;
        }
        ws16(ammo + 2 * u32(k.slot), k.count);
        if (rs16(most + 2 * u32(k.slot)) < k.count) ws16(most + 2 * u32(k.slot), k.count);
    }
    // his life: the usual, or as much of it as the mission says, whatever was left of it in the last one
    const int life = q->life ? std::min(32000, kUsualLife * q->life / 256) : kUsualLife;
    ws16(r + kLifeFull, std::max(kUsualLife, life));
    lifeIs(life);
    now.guardsMost = 0;
    ws16(r + kWeaponNow, now.player != kSnakeHimself && q->weapon == 3
                             ? 0
                             : q->weapon);  // (the SOCOM stays put away: he has his own ways)
    if (rs16(item + 2 * u32(std::max(0, rs16(r + kItemNow)))) < 1) ws16(r + kItemNow, 0);
}

// --- the briefing -----------------------------------------------------------------------------
void briefing(Guest& g) {
    const Mission* q = mission();
    const u32 v = u32(q->variant);
    if (now.after < 12)
        if (const u32 a = snake()) ws16(a + kSnakeDir, q->dir);
    now.after++;
    if (now.briefStep < 4) showAway();
    if (now.after > 12) hold(true);  // (the camera takes its place first: it stands still with the rest)
    if (now.briefStep == 0) {
        if (now.after <= 20) return;
        now.briefOurs = gfx::vrBriefHas(q->stage, int(v));
        if (now.briefOurs) now.layout = -1, now.briefStep = 3, sound(kRoomSounds, kWindowOpens);
        else
            now.layout = layLoad(g, kLayBrief, 4),
            now.briefStep = 1;  // (content of another time: the window it came with)
        return;
    }
    if (now.briefOurs ? now.after < 34 : layBusy(g, now.layout)) return;
    switch (now.briefStep) {
    case 1: layPlay(g, now.layout, kClipBrief + 0x10 + v); break;  // its picture is read, as good as unseen
    case 2: layPlay(g, now.layout, kClipBrief + 2 * v), sound(kRoomSounds, kWindowOpens); break;
    case 3:
        if (!(keys() & 0x100080u)) return;
        if (!now.briefOurs) layPlay(g, now.layout, kClipBrief + 2 * v + 1);
        sound(kRoomSounds, kWindowCloses);
        break;
    default:
        if (!showIn(keys() & 0x100080u)) return;
        hold(false);
        now.phase = Phase::Run;
        now.timer = now.after = 0;
        if (q->programmed()) scriptBegin(g);
        return;
    }
    now.briefStep++;
}

// --- the ending -------------------------------------------------------------------------------
// One window for both (gfx/vr_end.cpp): cleared, the time, the best one and NEXT, RETRY, EXIT; failed, what for and RETRY,
// EXIT. The game's Game Over is for him who dies, and for nobody else.
void ending(Guest& g) {
    const Mission* q = mission();
    const u32 r = record(), key = keys();
    const bool won = now.phase == Phase::Clear, next = won && q->next;
    now.after++;
    if (!won && now.endStep < 4 && r && rs16(r + kLife) <= 0) return;  // he died: the game sees to it
    if (now.after == 1) now.endStep = 0, now.endShown = false, now.endRow = next ? 0 : 1;
    if (won && now.endStep < 4) {  // (he goes first, and all stands still for it)
        hold(true);
        if (!showOut()) return;
    }
    if (now.after < (won ? 40u : 30u)) return;
    if (now.endStep < 5) hold(true);  // (held while the next stage loads, the game runs out of memory)
    switch (now.endStep) {
    case 0:
        layFree(g, now.layout);  // (the briefing's)
        now.endShown = true;
        now.after = 100;
        sound(kRoomSounds, kWindowOpens);
        now.endStep = 4;
        break;
    case 4:
        if (won) {  // (the time counts up in the window: gfx/vr_end.cpp)
            const u32 t = now.after - 100;
            if (t >= 24 && t < 64 && t % 5 == 0) sound(kRoomSounds, kCounts, nullptr, .5f);
            if (t == 70 && now.lastTime < s_bestWas) sound(kRoomSounds, kRecord);
        }
        if (now.after < 118) break;  // (it opens; the button he was playing with is not for it)
        if (key & 0x5000u) {
            const u32 rows = next ? 3 : 2, first = 3 - rows;
            now.endRow = first + (now.endRow - first + (key & 0x1000u ? rows - 1 : 1)) % rows;
            menuSound(g, 0xF8);
        } else if (key & 0x100080u) {
            menuSound(g, 0xF9);
            logf("vr", "stage %d.%d: %s, from the ending", now.stage, now.variant,
                 now.endRow == 1 ? "again"
                 : now.endRow    ? "left"
                                 : "the next one");
            now.endShown = false;
            sound(kRoomSounds, kWindowCloses);
            curtain(true);
            now.endStep = 5, now.after = 40;
        }
        break;
    case 5:
        if (now.after < 58) break;  // (the curtain comes down first)
        hold(false);
        now.endStep = 6, now.after = 40;
        break;
    case 6:
        if (now.after < 44) break;
        if (rd32(A.stageRequest) || g.call(A.stageBusy)) break;  // asked again until it is taken
        if (now.endRow == 1) wr32(A.stageRequest, 0x40);  // the stage again
        else if (now.endRow == 2) loadTitle(g), now.endStep = 7;
        else {
            if (isRun(now.stage)) now.runOn = true, now.runTime += now.lastTime;
            loadMission(g, q->next, now.variant);
            now.endStep = 7;
        }
        break;
    }
}
void endingShow() {
    EndLook e;
    const Mission* q = mission();
    e.on = q && now.endShown && (now.phase == Phase::Clear || now.phase == Phase::Failed);
    if (e.on) {
        e.won = now.phase == Phase::Clear, e.next = e.won && q->next;
        e.score = q->programmed() && now.script.goal.match;
        e.why = now.why == Why::Seen   ? 0
                : now.why == Why::Fell ? 1
                : now.why == Why::Hurt ? 2
                : now.why == Why::Time ? 3
                                       : 4;
        e.row = int(now.endRow);
        const u32 b = best(recordSlot(q, q->slot, now.player));
        e.now = e.score ? u32(now.script.goal.count) : now.lastTime;
        e.best = b == kNoTime ? b : e.score ? kCounted - b : b;
        e.record = e.won && b < s_bestWas;
    }
    std::lock_guard lk(s_endMutex);
    s_endLook = e;
    s_briefLook = {q && now.briefOurs && now.phase == Phase::Brief && now.briefStep == 3, now.stage,
                   q ? q->variant : 0};
}

// --- the curtain -------------------------------------------------------------------------------
// From the choice of a screen until the next one is all there: the room taken apart, the game's main menu, the title that
// was gone through before
void curtainFrame() {
    if (!s_curtain) return;
    s_curtainFrames++;
    const bool room = (now.phase == Phase::Brief && now.after >= 14) || now.phase == Phase::Run;
    if ((room && now.endStep < 5) || menuList() || s_curtainFrames > 30 * 60) curtain(false);
}

// --- the pause --------------------------------------------------------------------------------
// START in a mission, as on the disc: all stands still under PAUSE and three rows (drawn over the picture,
// gfx/vr_pause.cpp): CONTINUE, RETRY and EXIT. START again goes on too, and so does the button that goes back.
constexpr u32 kStart = 0x100000, kBackKey = 0x20, kAcceptKey = 0x80;
void pauseEnds() {
    now.pause = 0;
    hold(false);
}
void pauseFrame(Guest& g) {
    const u32 key = keys(), r = record();
    if (!now.pause) {
        if (!(key & kStart) || paused() || !r || rs16(r + kLife) <= 0) return;
        now.pause = 1, now.pauseRow = 0;
        menuSound(g, 0xF9);
        logf("vr", "stage %d.%d: paused at %s", now.stage, now.variant, clock(now.timer).c_str());
    } else if (now.pause == 2) {  // (the button that chose CONTINUE is not his)
        if (!(keysHeld() & (kStart | kBackKey | kAcceptKey))) return pauseEnds();
    } else if (key & 0x5000u) {
        now.pauseRow = (now.pauseRow + (key & 0x1000u ? 2 : 1)) % 3;
        menuSound(g, 0xF8);
    } else if ((key & (kStart | kBackKey)) || ((key & kAcceptKey) && !now.pauseRow)) {
        now.pause = 2;
        menuSound(g, 0xF7);
    } else if (key & kAcceptKey) {
        menuSound(g, 0xF9);
        logf("vr", "stage %d.%d: %s, from the pause", now.stage, now.variant, now.pauseRow == 1 ? "again" : "left");
        layFree(g, now.layout);
        pauseEnds();
        now.phase = Phase::Leave;
        now.after = now.endStep = 0;
        curtain(true);
        return;
    }
    hold(true);
}
void leaving(Guest& g) {
    if (++now.after < 22 || now.endStep || rd32(A.stageRequest) || g.call(A.stageBusy))
        return;  // asked again until it is taken
    if (now.pauseRow == 1) wr32(A.stageRequest, 0x40);  // the stage again
    else loadTitle(g), now.endStep = 1;
}

void start(Guest& g, int stage) {
    if (const int k = roomHere(); k >= 0)
        now.variant = now.slotVariant[k], now.player = now.slotPlayer[k];  // (both may hold it)
    now.stage = stage;
    now.timer = now.after = now.briefStep = now.endStep = 0;
    now.endShown = false;
    now.why = Why::None;
    now.phase = Phase::Brief;
    now.pause = 0;
    now.camY = 0;
    playerStart(g);
    loadout();
    vraw::missionStarts(now.runAll && stage == 96);
    powersStart();
    targetsStart(g);
    thingsStart(g);
    const Mission* q = mission();
    if (!q) return;
    now.lowest = std::min(q->start[1], q->goal[1] - 1000);
    if (!q->programmed()) {
        for (const auto& w : q->routes)
            for (const RoutePoint& r : w) now.lowest = std::min(now.lowest, r.at[1]);
        return;
    }
    for (const auto& w : q->prog.ways)
        for (const RoutePoint& r : w.second) now.lowest = std::min(now.lowest, r.at[1]);
    scriptSetUp(g);
}

bool inGoal(const float* p) {
    const Mission* q = mission();
    for (int i = 0; i < 3; i++)
        if (std::fabs(p[i] - q->goal[i]) > q->goalHalf[i]) return false;
    return true;
}

void run(Guest& g) {
    const Mission* q = mission();
    float p[3];
    const bool at = snakePos(p);
    if (paused()) return;
    if (q->programmed()) {
        const ScriptNow::Goal& o = now.script.goal;
        if (!o.stopped) now.timer++;
        if (!o.seenMay && o.made && (alertPhase() == 1 || now.seenByBeam)) return fail(Why::Seen);
        if (at && p[1] < now.lowest - 2500.f) return fail(Why::Fell);
        return scriptFrame(g);
    }
    now.timer++;
    if ((q->rules & kSeenEnds) && (alertPhase() == 1 || now.seenByBeam)) return fail(Why::Seen);
    if (at && (p[1] < std::min(-2500.f, q->goal[1] - 1000) || pitFell(p)))
        return fail(Why::Fell);  // (a goal may be on a lower floor)
    if (q->rules & kNoHurt) {  // one of the soldiers he was to leave alone
        const int n = guardsUp();
        now.guardsMost = std::max(now.guardsMost, n);
        if (n < now.guardsMost) return fail(Why::Hurt);
    }
    if (at && inGoal(p) && goalReady()) return clear();
    if ((q->limit && now.timer >= q->limit) || (isRun(now.stage) && now.runTime + now.timer >= kRunLimit))
        fail(Why::Time);
    (void)g;
}

void frame(Guest& g) {
    now.frames++;
    if (lab()) labFrame(g);
    const int here = stageHere();
    // the stage's script picks its people by the variant, a word of the status record nothing on the disc uses
    if (here || menuOpen()) {
        if (const u32 r = record()) ws16(r - kRecordHead + kVariantAt, now.variant);
        ws16(A.stageA + kVariantAt, now.variant);
    }
    if (!snake()) now.left = true;  // (the next stage's name is there while he is still in the last one)
    if (here) {  // the title opens on its menu, and that one where the mission was chosen
        now.comesBack = true;
        for (const u32 at : {0u, kWordsKept}) ws16(A.stageA + kWordsAt + at + kTitleOpens, kTitleMenu);
    }
    if (!here || !snake()) {
        if (now.phase == Phase::Clear || now.phase == Phase::Brief || now.pause) pauseEnds();
        if (now.targetsIn) targetsEnd(g);
        now.phase = here ? Phase::Wait : Phase::Idle;
    } else if ((now.phase == Phase::Idle || now.phase == Phase::Wait) && now.left) start(g, here);
    if (here) cameraFind();
    if (here && snake()) snakeFind();
    if (now.phase == Phase::Brief) {
        if (const Mission* q = mission(); q && q->programmed()) scriptHold(g);
        briefing(g);
    }
    if (now.phase == Phase::Run) pauseFrame(g);
    if (now.phase == Phase::Run) playerFrame(g);
    if (now.phase == Phase::Run || now.phase == Phase::Brief) targetsFrame(g, now.phase == Phase::Run && !paused());
    if (now.phase == Phase::Run || now.phase == Phase::Brief) thingsFrame(g, now.phase == Phase::Run && !paused());
    if (now.phase == Phase::Run) run(g);
    if (now.phase == Phase::Run) smokeFrame(!paused());
    burstsFrame(!paused());
    if (now.phase == Phase::Run || now.phase == Phase::Brief) airFrame(g, now.phase == Phase::Run && !paused());
    if (now.phase == Phase::Failed || now.phase == Phase::Clear) ending(g);
    if (now.phase == Phase::Leave) leaving(g);
    s_pauseLook = now.pause == 1 ? 1 + int(now.pauseRow) : 0;
    endingShow();
    curtainFrame();
    musicFrame(g);
    titleShow();
    selectShow();
}

// Over the picture: the game empties its list of words as the frame starts and draws it before the actors are done, so
// what is written here goes in right after the emptying
void words() {
    const Mission* q = mission();
    const bool match = q && q->programmed() && now.script.goal.match;
    // in play, as on the disc: the limit and the time below, red in its last 14 seconds; how many are down on the right
    if (now.phase == Phase::Run && q && q->limit) {
        const u32 left = q->limit > now.timer ? q->limit - now.timer : 0;
        const bool last = left < 14 * 60 && left % 60 >= 32;
        put(268, 372, "LIMIT " + clock(q->limit), 0xC8C8C8);
        put(268, 394, "TIME  " + clock(now.timer), last ? 0xC83030 : 0xC8C8C8);
        if (left && left < 10 * 60 && left % 60 == 0) sound(kRoomSounds, kLastSeconds);
    }
    if (now.phase == Phase::Run && q && q->programmed()) {
        const ScriptNow::Goal& o = now.script.goal;
        if (o.need && (match || (o.what == 'b' && o.waits))) {
            put(440, 140, "TARGET", 0xC8C8C8);
            put(440, 162, std::to_string(o.count) + "/" + std::to_string(o.need), 0xC8C8C8);
        }
    }
    powersText();
    std::lock_guard lk(s_endMutex);
    s_hud = std::exchange(s_hudNext, {});
}

// the game is to run a piece of its script language: load '<stage>' -r '<who>'
void loadStage(Guest& g, const char* stage, const char* who) {
    const auto name = [](const char* s) { return std::string("\x07") + char(strlen(s) + 1) + s + '\0'; };
    const std::string arg = name(stage), opt = "r" + name(who);
    std::string cmd = "\x84\xC8\x37";
    cmd += char(arg.size());
    cmd += arg + char(0x50 | opt.size()) + opt + '\0';
    std::string code;
    if (gameInTitle()) code += std::string("\x74\x9F\x6C\x3A\0", 5);  // (the title's own way out)
    code += '\x6D';
    code += char(cmd.size());
    code += cmd + '\0';
    const u32 none = g.bytes(std::string(8, '\0'));
    std::string args(8, '\0');  // no arguments
    for (int i = 0; i < 4; i++) args[size_t(4 + i)] = char(none >> (24 - 8 * i));
    g.call(A.scriptRun, {g.bytes(code), g.bytes(args), 0});
}

}  // namespace

// --- shared ----------------------------------------------------------------------------------

const Mission* mission() { return data() && now.stage ? data()->find(now.stage, now.variant) : nullptr; }
bool paused() { return rd32(A.pauseMask) != 0; }

// which of the two stages is loaded (-1 none)
int roomHere() {
    char n[9] = {};
    for (u32 i = 0; i < 8; i++) n[i] = char(rd8(A.stageA + 0x30 + i));
    for (int k = 0; k < 2; k++)
        if (!strcmp(n, kStageNames[k])) return k;
    return -1;
}
int stageHere() {
    const int k = roomHere();
    return k < 0 ? 0 : now.slot[k];
}
bool inPlay() { return s_on && stageHere() != 0; }
bool running() { return s_on && now.phase == Phase::Run && !now.pause && stageHere() != 0; }
PauseLook pauseLook() {
    const int v = s_pauseLook.load();
    return {s_on && v > 0, std::max(0, v - 1)};
}
EndLook endLook() {
    std::lock_guard lk(s_endMutex);
    return s_on ? s_endLook : EndLook{};
}
std::vector<HudLine> hudLines() {
    std::lock_guard lk(s_endMutex);
    return s_hud;
}
BriefLook briefLook() {
    std::lock_guard lk(s_endMutex);
    return s_on ? s_briefLook : BriefLook{};
}
bool curtainOn() { return s_on && s_curtain; }
void curtain(bool on) {
    if (on == s_curtain) return;
    s_curtain = on;
    s_curtainFrames = 0;
}
std::string folder() { return data() ? data()->folder : std::string(); }

int guardsUp() {
    int n = 0;
    eachActor([&](u32 a) { n += rd32(a + 4) == A.soldierAct && rdf(a + kSoldierPos) < kPutAway; });
    return n;
}

// The game's own way of not drawing him, in the first person view: a bit of his model's flags (his model: the word after
// the first of his work) and of each of his pieces'
constexpr u32 kSnakeModel = 4, kModelFlags = 0x28, kNotDrawn = 0x1000, kPieces = 0x124C, kPiece = 0x144;
constexpr int kPiecesOfHis = 23;
// What he wears besides (pouches, holster) are things of their own, each kept with the bone it hangs on, him and its
// matrices: they were made right after him
constexpr u32 kWornNear = 0x9000, kWornMatrices = 0x380, kWornPieces = 0x27C,
              kWornMark = 0xC022;  // (one piece each; the mark: its flags' own)
bool s_bodyAway = false;
std::vector<u32> s_worn;
void wornFind() {
    const size_t had = s_worn.size();
    s_worn.clear();
    const u32 him = snake();
    for (u32 at = him; at < him + kWornNear && inRam(at + 12); at += 4) {
        const u32 bone = rd32(at - 4), its = rd32(at + 8);
        if (rd32(at) != him || rd32(at + 4) || bone < him || bone > him + kWornNear || !inRam(its) ||
            rd32(at + 12) != its + 0xC0)
            continue;
        if (const u32 worn = its - kWornMatrices;
            (rd32(worn + kWornPieces) & kWornMark) == kWornMark && s_worn.size() < 16)
            s_worn.push_back(worn);
    }
    if (lab() && s_worn.size() != had) logf("vr", "lab: %zu things on him", s_worn.size());
}
void bodySeen(bool yes) {
    const u32 model = snake() ? rd32(snake() + kSnakeModel) : 0;
    if (!inRam(model) || (yes && !s_bodyAway)) return;
    if (!yes) wornFind();  // (they are made after him: looked for in each frame he is not there)
    s_bodyAway = !yes;
    const auto mark = [&](u32 at) {
        const u32 was = rd32(at), is = yes ? was & ~kNotDrawn : was | kNotDrawn;
        if (was != is) wr32(at, is);
    };
    mark(model + kModelFlags);
    for (int i = 0; i < kPiecesOfHis; i++)
        if (const u32 at = snake() + kPieces + kPiece * u32(i); rd32(at) >> 16 == 0x0100) mark(at);
    for (const u32 worn : s_worn)
        if ((rd32(worn + kWornPieces) & kWornMark) == kWornMark) mark(worn + kWornPieces);
}

void hold(bool stop) {
    const u32 m = rd32(A.pauseMask);
    wr32(A.pauseMask, stop ? m | kHoldBit : m & ~kHoldBit);
}

void fail(Why why) {
    now.phase = Phase::Failed;
    now.why = why;
    now.lastTime = now.timer;
    now.after = 0;
    if (why == Why::Time) sound(kRoomSounds, kTimeOver);
    if (why == Why::Fell && mission()->prog.words.empty())
        sound(kRoomSounds, kPitFall, nullptr, .6f);  // (a stage with its own program plays it itself)
    logf("vr", "stage %d.%d: failed (%s) at %s", now.stage, now.variant,
         why == Why::Seen   ? "seen"
         : why == Why::Fell ? "fell"
         : why == Why::Hurt ? "a soldier hurt"
         : why == Why::Time ? "time"
                            : "its rule",
         clock(now.timer).c_str());
}

void clear() {
    const Mission* q = mission();
    now.phase = Phase::Clear;
    now.why = Why::Goal;
    now.lastTime = now.timer;
    now.after = 0;
    s_bestWas = best(recordSlot(q, q->slot, now.player));
    recordClear(recordSlot(q, q->slot, now.player),
                q->programmed() && now.script.goal.match ? kCounted - u32(now.script.goal.count) : now.timer);
    const bool whole = now.stage == 105 && now.runAll;
    if (whole) recordClear(recordSlot(q, kRunSlot, now.player), now.runTime + now.timer);
    vraw::missionWon({recordSlot(q, q->slot, now.player), now.timer,
                      q->programmed() && now.script.goal.match ? u32(now.script.goal.count) : 0,
                      whole ? recordSlot(q, kRunSlot, now.player) : -1, now.runTime + now.timer});
    logf("vr", "stage %d.%d: cleared in %s", now.stage, now.variant, clock(now.timer).c_str());
}

void loadMission(Guest& g, int stage, int variant) {
    const int k = roomHere() ? 0 : 1;  // (not the one that is loaded)
    now.left = false;
    now.slot[k] = stage, now.slotVariant[k] = variant;
    now.variant = variant;
    const int who = now.slotPlayer[k] = playerFor(data()->find(stage, variant));
    const Mission* q = data()->find(stage, variant);
    now.withFriend =
        q && std::any_of(q->prog.men.begin(), q->prog.men.end(), [](const auto& m) { return m.kind == kFriend; });
    stageHolds(k + 1, stage);
    outfitWanted(who);
    logf("vr", "stage %d.%d asked for, as %s", stage, variant, kStageNames[k]);
    loadStage(g, kStageNames[k], who ? kOutfitNames[who - 1] : "r_sna");
}
void loadTitle(Guest& g) { loadStage(g, "n_title", "r_title"); }
// (the lab: a command of the story's own scripts, as it is on the disc)
void runCommand(Guest& g, const std::string& cmd) {
    const u32 none = g.bytes(std::string(8, '\0'));
    std::string args(8, '\0');
    for (int i = 0; i < 4; i++) args[size_t(4 + i)] = char(none >> (24 - 8 * i));
    g.call(A.scriptRun, {g.bytes(std::string("\x6D") + char(cmd.size()) + cmd + '\0'), g.bytes(args), 0});
}

void menuSound(Guest& g, u32 sound) { g.call(A.menuSe, {0x20, 0x3F, sound}); }
u32 keys() { return rd32(A.padWords + 8); }
u32 keysHeld() { return rd32(A.padWords + 4); }

s32 layLoad(Guest& g, u32 name, u32 layer) {
    const s32 id = s32(g.call(A.layLoad, {name, layer, 0, 0}));
    g.call(A.layStart, {u32(id)});
    return id;
}
bool layBusy(Guest& g, s32 id) { return g.call(A.layBusy, {u32(id)}) != 0; }
void layPlay(Guest& g, s32 id, u32 clip) {
    g.call(A.layStop, {u32(id)});
    g.call(A.layPlay, {u32(id), clip});
}
void layFree(Guest& g, s32& id) {
    if (id >= 0) g.call(A.layFree, {u32(id)});
    id = -1;
}

std::string clock(u32 t) {
    char b[24];
    snprintf(b, sizeof b, "%02u:%02u.%02u", t / 3600, t / 60 % 60, t % 60 * 100 / 60);
    return b;
}
void put(int x, int y, const std::string& text, u32 color) { s_hudNext.push_back({x, y, color, text}); }

// --- the port's side -------------------------------------------------------------------------

bool loaded() { return s_on; }
bool on() { return s_on && s_there[discNumber() & 1]; }
void discHasThem(int disc, bool yes) { s_there[disc & 1] = yes; }

std::atomic<bool> s_folderNew{false};
bool folderIsNew() { return s_folderNew.load(std::memory_order_relaxed) && s_folderNew.exchange(false); }

void init(const std::string& folder) {
    static std::string last;
    if (folder == last && (s_on || folder.empty())) return;
    last = folder;
    s_on = false;
    s_there[0] = s_there[1] = true;
    if (folder.empty()) return;
    std::string error;
    if (!load(folder, error)) {
        logf("vr", "VR Missions: %s", error.c_str());
        return;
    }
    s_on = true;
    s_folderNew = true;
    soundsFrom(folder);
    logf("vr", "VR Missions: %zu missions in %d stages, %zu menu pages", data()->missions.size(), data()->stages(),
         data()->pages.size());
    flagsApply();
}

void flagsApply() {
    if (!s_on) return;
    s_schedulerIx = functionIndex(A.scheduler);
    s_menuIx = functionIndex(A.menuInput);
    s_textIx = functionIndex(A.textAct);
    s_soldierIx = functionIndex(A.soldierAct);
    s_eventsIx = functionIndex(A.soldierEvents);
    s_placeIx = functionIndex(A.soldierPlace);
    s_sensesIx = functionIndex(A.soldierSenses);
    s_padTurnIx = functionIndex(A.padTurn);
    s_blastIx = functionIndex(A.blast);
    s_motionIx = functionIndex(A.motionSet);
    s_makeIx = functionIndex(A.objMake);
    s_controlIx = functionIndex(A.control);
    s_putIx = functionIndex(A.objPut);
    s_pushIx = functionIndex(A.wallPush);
    s_walkIx = functionIndex(A.soldierWalks);
    s_keepIx = functionIndex(A.soldierKeep);
    s_keptIx = functionIndex(A.soldierKept);
    const u32 all[] = {s_putIx,    s_walkIx,    s_schedulerIx, s_menuIx,    s_textIx,  s_soldierIx,
                       s_eventsIx, s_placeIx,   s_sensesIx,    s_padTurnIx, s_blastIx, s_motionIx,
                       s_makeIx,   s_controlIx, s_pushIx,      s_keepIx,    s_keptIx};
    for (u32 i : all) {
        if (i == ~0u) {
            logf("vr", "VR Missions: not in this edition's code: off");
            s_on = false;
            return;
        }
    }
    for (u32 i : all) g_fnFlags[i] |= kFnVr;
}

// Two walls in one line, as the disc's platforms have them, and a body right on it (one who falls off the edge): the game
// looks for the point where they meet and divides by next to nothing. One of them is enough then
void wallPush(Ctx& c, u32 index) {
    const u32 by = c.r[3], walls = c.r[4], first = c.r[5], radius = c.r[6];
    const auto sane = [&] { return std::hypot(rdf(by), rdf(by + 8)) < 3 * std::abs(float(s16(radius))) + 100; };
    original(c, index);
    if (walls < 2 || sane()) return;
    c.r[3] = by, c.r[4] = 1, c.r[5] = first, c.r[6] = radius;
    original(c, index);
    if (!sane()) wrf(by, 0), wrf(by + 8, 0);
}

bool entry(Ctx& c, u32 addr, u32 index) {
    if (!on()) return false;
    if (index == s_schedulerIx) {
        original(c, index);
        Guest g(c);
        frame(g);
        return true;
    }
    if (index == s_textIx) {
        original(c, index);
        Guest g(c);
        words();
        return true;
    }
    if (index == s_menuIx) return menuInput(c, c.r[3]);
    if (index == s_soldierIx) return soldierRests(c.r[3]);
    if (index == s_eventsIx || index == s_placeIx) {
        const Mission* q = mission();
        if (!q || !q->programmed() || now.phase != Phase::Run) return false;
        const u32 brain = index == s_eventsIx ? c.r[3] : c.r[31];  // (kept there by the one that asks for a place)
        const int i = manOf(brain - kSoldierBrain);
        if (i < 0) return false;
        if (index == s_eventsIx) {
            if (manDeaf(i)) return wr32(brain + kSoldierEvents, 0), c.r[3] = 0, true;
            original(c, index);
            manThinks(i, brain);
            return true;
        }
        Guest g(c);
        float to[3];
        const u32 place = c.r[3], map = c.r[4];
        if (!manPlace(&g, i, to)) return false;
        for (u32 k = 0; k < 3; k++) wrf(place + 4 * k, to[k]);
        wrf(place + 12, 1);
        wr32(map, 0);  // (0: found by the place)
        return true;
    }
    if (index == s_sensesIx) {
        const Mission* q = mission();
        const u32 at = c.r[3] + kSoldierFlags;
        const int i = q && q->programmed() ? manOf(c.r[3]) : -1;
        if (i < 0 || !manSenseless(i)) return false;
        if (manDeaf(i)) return true;
        const u32 one = rd32(at), two = rd32(at + 4);
        wr32(at, one | kSightless), wr32(at + 4, two | kSenseless);
        original(c, index);
        wr32(at, one), wr32(at + 4, two);
        return true;
    }
    // the game remembers who was killed in a stage, by its name, and the missions take turns in two names: nobody is, here
    if (index == s_keepIx) return stageHere() || now.phase != Phase::Idle;
    if (index == s_keptIx) return stageHere() && ((c.r[3] = 0), true);
    if (index == s_padTurnIx) return padTurn(c, index), true;
    if (index == s_pushIx) return wallPush(c, index), true;
    if (index == s_putIx) return giantPut(c, index);
    if (index == s_controlIx && giantMoves(c)) return true;
    if (index == s_walkIx) {
        const Mission* q = mission();
        const int i = q && q->programmed() ? manOf(c.r[3] - kSoldierWork) : -1;
        if (i >= 0 && manRuns(i) && !rd16(c.r[3] + kGait)) wr16(c.r[3] + kGait, kGaitRun);
    }
    if (index == s_snakeIx) {
        playerPad();
        if (now.heard) {  // (it has to be there before the soldiers' turn in the frame)
            Guest g(c);
            g.call(A.noise,
                   {u32(now.heard), g.floats({now.heardAt[0], now.heardAt[1], now.heardAt[2], 1}), rd32(A.mapNow)});
            now.heard = 0;
        }
    }
    if (index == s_cameraIx) cameraLook(c);
    if (index == s_motionIx) playerMotion(c);
    if (index == s_makeIx) playerModel(c), friendModel(c);
    if (index == s_controlIx && (now.air + now.act + now.airOut || now.player == kMantis) && now.phase != Phase::Idle)
        playerControl(c, c.r[3]);
    if (index == s_controlIx && now.phase != Phase::Idle && manStill(c.r[3]))
        wrf(c.r[3] + 0x10, 0), wrf(c.r[3] + 0x18, 0);
    if (index == s_blastIx) targetsBlast(c.r[3], c.r[5], c.r[9]);
    (void)addr;
    return false;
}

GuestFn hostFn(u32 addr) {
    if (!s_on) return nullptr;
    switch (addr - kHostFnAt) {
    case 0: return hostTouched;
    case 4: return hostNowhere;
    case 8: return hostPlayerAct;
    case 12: return hostPlayerDie;
    case 16: return hostPlayerState;
    default: return nullptr;
    }
}

void saveState(state::Writer& w) {
    w.section("VRMI");
    w.pod(now);
}
void loadState(state::Reader& r) {
    r.section("VRMI");
    r.pod(now);
    s_curtain = false;
    showEnd();
    if (snake()) wornFind();
    s_bodyAway = now.phase == Phase::Brief || now.phase == Phase::Clear;  // (the moment may be one without him)
    vraw::stateLoaded(now.phase == Phase::Run, now.phase == Phase::Brief,
                      now.phase == Phase::Brief && now.runAll && now.stage == 96);
    for (int k = 0; k < 2; k++)
        if (s_on && now.slot[k]) stageHolds(k + 1, now.slot[k]), outfitWanted(now.slotPlayer[k]);
}

}  // namespace rt::vr
