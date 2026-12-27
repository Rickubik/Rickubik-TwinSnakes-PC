// VR Missions: what Snake's actor has where, and what a player of another kind does with it (vr_people.cpp, vr_powers.cpp)
#pragma once
#include "vr_core.h"

#include <algorithm>
#include <cmath>

namespace rt::vr {

constexpr u32 kPeopleAt = kVrArena + 0x28000u;  // the player's things: an object of the game's each (48 bytes)
constexpr u32 kPropObj = kPeopleAt;             // what he has in his hand
constexpr u32 kRightHand = 6, kLeftHand = 10;   // Snake's bones, as everyone's
constexpr u32 kUpperBody = 0x1FFE;              // (from the belt up, as the game's own: its second layer of motions)

// `snake()` is his body, 1D0 into his actor (the game's functions take the actor)
constexpr u32 kTurnNow = 0x62, kTurnTo = 0x6A;                 // (from the actor) the way he faces, the way he turns to
constexpr u32 kActName = 0xA40, kStateFn = 0xA44;              // what he does: a name, and the function
constexpr u32 kHitBox = 0x4E0, kHurt = kSnakeHurt;             // (from the body) where he is hit; what has hit him
constexpr u32 kPad = 0xACC, kHeld = 4, kPressed = 8;           // (from the actor) -> the pad's words he goes by
constexpr u32 kWay = 0x400, kMay = 0xA68;                      // the stick's way in the world (-1: let go); what is held back from him (two words)
constexpr u32 kPadShoot = 0x80, kPadPunch = 0x20, kPadCrouch = 0x40, kPadLook = 8;  // A, B, X, Z: the PlayStation's square, circle, cross and R1
constexpr u32 kPunching = 0x6940B3;
// what moves him and keeps him on the floor (40 into the actor): +10 his step (the game takes 96 a frame off its height
// while he is in the air), +34 his middle's height over the floor as the motion has it, +3C the height his feet are at,
// +98 bit 8: he stands on something
constexpr u32 kControl = 0x40, kPace = 0x10, kMiddle = 0x34, kFeet = 0x3C, kStands = 0x98, kOnFloor = 0x100;
constexpr float kStandingMiddle = 1060;
constexpr float kTurn = 0.0015339808f;  // radians in one of 4096

inline u32 work() { return snake() - kSnakeBody; }
inline void place(const float* at, u32 to) {
    for (u32 i = 0; i < 3; i++) wrf(to + 4 * i, at[i]);
    wrf(to + 12, 1);
}
// a place of one of his bones' own
inline void onBone(u32 bone, const float* from, float* to) {
    const u32 m = rd32(snake()) + 444 + 324 * bone;
    for (u32 k = 0; k < 3; k++)
        to[k] = rdf(m + 4 * k) * from[0] + rdf(m + 16 + 4 * k) * from[1] + rdf(m + 32 + 4 * k) * from[2] + rdf(m + 48 + 4 * k);
}

// his motions' layers: 0 all of him, 1 what his upper body does over it
constexpr u32 kLayerBytes = 104;
inline u32 layerAt(u32 layer) {
    const u32 play = rd32(snake() + 4), first = inRam(play) ? rd32(play + 4) : 0;
    return inRam(first) ? first + layer * kLayerBytes : 0;
}
inline void motionAt(float clock) {
    if (const u32 l = layerAt(0)) wrf(l + 48, clock);
}
inline float clockNow(u32 layer = 0) {
    const u32 l = layerAt(layer);
    return l ? rdf(l + 48) : 0;
}
inline bool motionOver(u32 layer = 0) {
    const u32 l = layerAt(layer);
    return !l || (rd32(l + 24) & 4);
}
inline void pace(float to, u32 layer = 0) {
    if (const u32 l = layerAt(layer)) wrf(l + 52, 5 * to);  // (five ticks a frame)
}
// one of his own motions
inline void ownAnim(Guest& g, int motion, float fast = 1, u32 blend = 6) {
    g.call(A.snakeAnim, {work(), now.ownMotions + u32(motion), 0, blend});
    pace(fast);
}
// a motion (by its number in his archive) for his upper body alone; ~0u: none any more
inline void upperAnim(Guest& g, u32 motion, float fast = 1, u32 blend = 6) {
    g.call(A.motionSet, {snake(), 1, motion, 0, 0, kUpperBody, blend});
    if (motion != ~0u) pace(fast, 1);
}

// the way the stick points in the world (-1: let go)
inline int stickWay() {
    const s32 way = s32(rd32(work() + kWay));
    return way < 0 ? -1 : way & 4095;
}
inline int facing() { return rs16(work() + kTurnNow) & 4095; }
inline void faceTo(int way) { ws16(work() + kTurnNow, way), ws16(work() + kTurnTo, way); }
// he turns to it, so much of a turn at most
inline void turnTo(int way, int most) {
    const s32 by = ((way - facing() + 2048) & 4095) - 2048;
    faceTo((facing() + std::clamp(by, -most, most)) & 4095);
}

// what he does of his own: his state among the game's is the port's (vr_people.cpp)
enum Act : s32 { kFree, kGuard, kCut, kRunCut, kFlip, kKick, kJump, kField, kFloat, kLowWalk };
void actBegin(Guest& g, s32 act);
void actEnds(Guest* g);  // null: the game has him do something else already
bool standsFree();       // he is free to begin something
bool ninjaMission(const Mission* q);

// --- vr_powers.cpp: Ocelot's revolver, Mantis's mind, the Ninja's cannon
void powersStart();                    // his stage has come in
bool powersGo();                       // nothing of the game's in his hand, and nothing else asked of him by the mission
void powersFrame(Guest& g);            // a frame in play
void powersState(Guest& g, s32 frame); // his state among the game's: kFloat, kLowWalk
bool powersControl(u32 control);       // his body is about to be moved: true, by this
void powersText(Guest& g);
void powersCannon(Guest& g);           // the Ninja's
void shotFrom(Guest& g, const float* from, const float* to, u32 size, u32 life, u32 weapon);  // the game's bullet, as his
bool enemyNear(float reach);
bool handShown();                      // what he has in his hand is to be seen

}  // namespace rt::vr
