#pragma once

#include "ctx.h"

namespace rt {

bool realtimeCodecTracing();
bool realtimeCodecEnabled();
bool realtimeCodecOwnsCall();
bool realtimeCodecHudActive();
bool realtimeCodecToggleView();
u32 realtimeCodecSchedulerMask(u32 pauseMask);
// the actors run under the call (the scheduler released after the call's first voice read)
bool realtimeCodecLive();
// the call's pieces laid out as a HUD (gx_bridge codecLayerClip): live, or a mission call before its first voice
bool realtimeCodecHudLayout();
// cpu.cpp fnEntry, the actor scheduler: true = its levels' radio bit is off for this pass (End puts it back)
bool realtimeCodecSchedulerBegin(u32 address);
void realtimeCodecSchedulerGroup(int group);  // before each of the four passes (0..3)
void realtimeCodecSchedulerEnd();
// gx_bridge: the incoming call's CALL prompt texture loaded; input.cpp: the game's pad (START + A down)
void realtimeCodecIncomingPrompt();
void realtimeCodecPad(bool startA);
bool realtimeCodecTracksFunction(u32 address);
void realtimeCodecFunctionEntry(u32 address, const Ctx& context);
bool realtimeCodecSkipsFunction(u32 address, const Ctx& context);  // the codec opening's packet free kept out
void realtimeCodecOpened(u32 caller, u32 background, bool black);
void realtimeCodecClosed();
void realtimeCodecDiscRead(u64 offset, u32 bytes, u32 destination);
void realtimeCodecTexture(u32 address, u32 format, u32 width, u32 height, u64 hash);

}  // namespace rt
