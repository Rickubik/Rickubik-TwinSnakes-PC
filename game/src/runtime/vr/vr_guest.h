// VR Missions: the game's memory and functions, from the port's side.
#pragma once
#include <initializer_list>
#include <string>

#include "../runtime.h"

namespace rt::vr {

#include "../../../config/vr_addresses.inc"

// The status record, as its own scripts count it, starts a word before where the port finds it, but for the American disc
#if defined(MGSTT_REGION_PAL) || defined(MGSTT_REGION_JAPAN)
constexpr u32 kRecordHead = 4, kVariantAt = 0x1A00, kWordsAt = 0x36D0;
#else
constexpr u32 kRecordHead = 0, kVariantAt = 0x19FC, kWordsAt = 0x36C8;
#endif
// The scripts' other variables, from the stage record: as they are, and as they are kept. The title's script goes by one of
// them to what it opens on: 0 the makers' names .. 5, and with any other its menu
constexpr u32 kWordsKept = 0x1C00, kTitleOpens = 0x62C, kTitleMenu = 6;

// The port's own guest memory for the VR Missions, in its arena (runtime.h): the targets the game's hit system links,
// the words and scripts handed to the game, and the test runs' board
constexpr u32 kVrArena = kPortArena + 0x80000u, kVrArenaSize = 0x100000u;
constexpr u32 kTargetsAt = kVrArena, kTargetBytes = 192;
constexpr u32 kScratchAt = kVrArena + 0x20000u, kScratchSize = 0x8000u;
constexpr u32 kBoardAt = kVrArena + 0x30000u;
constexpr u32 kHostFnAt = kVrArena + 0xF0000u;  // no memory of theirs is read: only addresses, known to lookupFn

inline float rdf(u32 a) { return bflt(rd32(a)); }
inline void wrf(u32 a, float v) { wr32(a, fbits(v)); }
inline s32 rs16(u32 a) { return s16(rd16(a)); }
inline void ws16(u32 a, s32 v) { wr16(a, u32(v) & 0xFFFFu); }
inline bool inRam(u32 a) { return a >= 0x80000000u && a < 0x80000000u + kMem1Mapped; }

// Calls into the game from the end of one of its functions, on the thread that ran it, as if that function's caller had
// made them: what a call may change in the registers is put back at the end.
class Guest {
public:
    explicit Guest(Ctx& c) : c_(c), r1_(c.r[1]) {
        for (int i = 0; i < 13; i++) r_[i] = c.r[i];
        for (int i = 0; i < 14; i++) f_[i] = c.f[i], p_[i] = c.ps1[i];
        lr_ = c.lr, ctr_ = c.ctr, cr_ = c.getcr(), xer_ = c.getxer();
        c.r[1] = (r1_ - 64) & ~15u;
        wr32(c.r[1], r1_);
    }
    ~Guest() {
        c_.r[1] = r1_;
        for (int i = 0; i < 13; i++) c_.r[i] = r_[i];
        for (int i = 0; i < 14; i++) c_.f[i] = f_[i], c_.ps1[i] = p_[i];
        c_.lr = lr_, c_.ctr = ctr_, c_.mtcrf(0xFF, cr_), c_.setxer(xer_);
    }
    Guest(const Guest&) = delete;
    Guest& operator=(const Guest&) = delete;

    u32 call(u32 fn, std::initializer_list<u32> ints = {}, std::initializer_list<float> floats = {}) {
        const GuestFn f = lookupFn(fn);
        if (!f) {
            logf("vr", "no function at %08X", fn);
            return 0;
        }
        int i = 3;
        for (u32 v : ints) c_.r[i++] = v;
        i = 1;
        for (float v : floats) c_.f[i] = c_.ps1[i] = double(v), i++;
        c_.cr[1] = 0;  // (no floating point among an unnamed list of arguments)
        c_.lr = 0;
        f(c_);
        return c_.r[3];
    }
    // (the ninth argument and on go in the caller's frame)
    u32 callWithStack(u32 fn, std::initializer_list<u32> ints, std::initializer_list<u32> more) {
        u32 at = c_.r[1] + 8;
        for (u32 v : more) wr32(at, v), at += 4;
        return call(fn, ints);
    }
    // words in memory for the call to come (a few at a time: the room goes round)
    u32 text(const std::string& s) {
        const u32 a = take(u32(s.size()) + 1);
        memcpy(hp(a), s.c_str(), s.size() + 1);
        return a;
    }
    u32 bytes(const std::string& s) { return text(s); }
    u32 floats(std::initializer_list<float> v) {
        const u32 a = take(u32(v.size()) * 4);
        u32 i = 0;
        for (float x : v) wrf(a + 4 * i++, x);
        return a;
    }

private:
    static u32 take(u32 n) {
        static u32 next = 0;
        n = (n + 31) & ~31u;
        if (next + n > kScratchSize) next = 0;
        const u32 a = kScratchAt + next;
        next += n;
        return a;
    }
    Ctx& c_;
    u32 r1_, r_[13], lr_, ctr_, cr_, xer_;
    double f_[14], p_[14];
};

// The actors on the scheduler's twelve lists: +0 the next one, +4 what it does each frame
template <class Fn>
void eachActor(Fn&& fn) {
    for (u32 l = 0; l < 12; l++) {
        u32 a = rd32(A.actorLists + l * 0x44u);
        for (u32 k = 0; inRam(a) && k < 512; k++) {
            const u32 next = rd32(a);
            fn(a);
            a = next;
        }
    }
}

// a soldier's actor (soldierAct)
constexpr u32 kSoldierPos = 0x30, kSoldierDir = 0x52, kSoldierBody = 0x1C0, kSoldierState = 0x1800,
              kSoldierStep = 0x1808, kSoldierDecide = 0x14B4, kSoldierBrain = 0x2480;
constexpr u32 kSoldierEvents = 592;  // (from his brain) what has just happened to him, a bit each
constexpr u32 kSoldierWork = 0x4F0, kGait = 0xF4E,
              kGaitRun = 7;  // what his states are given: that far into his actor; how he goes along
constexpr u32 kSoldierTraits = 0x1414, kNoGlimpse = 0x400;
constexpr u32 kSoldierFlags = 0x1470, kSightless = 0x1000,
              kSenseless =
                  8;  // this frame's flags, two words: he sees nothing (the first), nothing happens to him (the second)
constexpr float kPutAway = 900000.f;  // (a dead one stays on the lists, put away at 1000000)
// Snake's: what the game calls his is his body, that far into his actor
constexpr u32 kSnakeHurt = 0x5A0,
              kHurtLife = 0x12;  // (from the body) what has hit him: force, +12 his life, +14 what it takes, +16 faint
constexpr u32 kSnakeBody = 0x1D0;
constexpr u32 kSnakePos = 0x330, kSnakeDir = 0xF2;  // (the way he is told to face as he comes in)
constexpr u32 kSnakeFacing = 0x352, kSnakeHolds = 0x6A8, kSoldierHeld = 0x5C0,
              kSoldierHeldFor =
                  0x1494;  // the way he faces; who he has in his arms: into that one's actor; and for how long
// the status record
constexpr u32 kRecordFromAmmo = 0x2D4, kLife = 0x11E, kLifeFull = 0x120, kWeaponNow = 0x128, kItemNow = 0x12A,
              kAlertPhase = 0x13E;

inline u32 snake() {
    const u32 a = rd32(A.snakeActor);
    return inRam(a) ? a : 0;
}
inline u32 record() {
    const u32 a = rd32(A.ammo);
    return inRam(a) && a >= 0x80000000u + kRecordFromAmmo ? a - kRecordFromAmmo : 0;
}
inline bool snakePos(float* p) {
    const u32 a = snake();
    if (!a) return false;
    for (u32 i = 0; i < 3; i++) p[i] = rdf(a + kSnakePos + 4 * i);
    return true;
}

}  // namespace rt::vr
