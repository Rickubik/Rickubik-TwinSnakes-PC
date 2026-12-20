// 60 FPS cutscenes: the calls config/<id>/hooks.txt places in the translated game code.
//
// Every region: the demo stream player's decode loop asks cut60HoldLift whether to decode this call
// (hle_game.cpp). Europe also has routes to a 60-frame demo.dat a mod may install (cut60_route.cpp,
// linked into the PAL module only): when the game picks a demo that has one, the player streams the
// replacement, checked byte for byte against its hash as the disc reads it, and paces it by the
// retrace clock.
#pragma once
#include "runtime.h"

namespace rt {

// What cut60Event reports (the values identify the hook site in the stream player)
enum : u32 {
    kCut60Select = 0x001,        // a demo is chosen: subject = its node, value = the stream id
    kCut60Attach = 0x102,        // the player takes the node: subject = player, value = node
    kCut60End = 0x103,           // the player ends: subject = player
    kCut60Stop = 0x104,          // the player's decoder stops: subject = player + 0x30
    kCut60ClockDivided = 0x111,  // the player's clock is set from the sample position: value = clock
    kCut60ClockQueried = 0x112,  // ... from the sound library's query
    kCut60ClockScaled = 0x113,   // ... from the frame count (never paced)
};

// Europe (cut60_route.cpp; empty elsewhere where called from shared code)
void cut60Event(u32 kind, u32 subject, u32 value);
u32 cut60SelectStream(u32 node, u32 source);  // the stream to play: a route's replacement, or source
u32 cut60RouteArg(u32 original);              // 1 while a route plays, else original
bool cut60RouteActive();
u32 cut60DecodeLead(u32 owner, u32 pts);      // how far ahead of the clock the player decodes
u32 cut60VisualClock(u32 owner, u32 clock);   // the paced clock the player compares against
u64 cut60HoldFrame(u32 owner, u32 normal, u32 pts);  // (hold << 32) | pts to show
void cut60Mount(unsigned disc, u64 base, bool valid);
void cut60Transfer(u64 pos, const u8* data, u32 len);

// Every region (hle_game.cpp)
bool cut60HoldLift(u32 owner);
void cut60HoldStop(u32 catchUp);
void cut60CamoSlide(u32 actor);  // the stealth camouflage coming on or going off: its slide, per call

}  // namespace rt
