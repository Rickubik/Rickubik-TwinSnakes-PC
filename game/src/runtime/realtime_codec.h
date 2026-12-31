#pragma once

#include "codec_state.h"
#include "ctx.h"

namespace rt {

bool realtimeCodecTracing();
bool realtimeCodecEnabled();
bool realtimeCodecOwnsCall();
bool realtimeCodecHudActive();
bool realtimeCodecToggleView();
float realtimeCodecDark();  // on the way to and from the Codec's own screen: how dark the picture is, 0 to 1
// L3 + R3 and F8 are the codec's: during a call of its, as one is about to open and for a moment after it
bool realtimeCodecTakesKeys();
// a conversation is under way and its view can be switched: not on the tuner, nor while the call asks something
bool realtimeCodecTalks();
// the actors run under the call (the scheduler released after the call's first voice read)
bool realtimeCodecLive();
// a live call over the last picture of the scene it follows (no area, nothing running): the Codec's background is drawn
bool realtimeCodecOverPicture();
codec::State realtimeCodecState();  // where the call is (codec_state.h)
// a call that a chase stopped rings again: its CALL is on the screen (lit: this moment of its blink); waits: the player's
// to answer. cpu.cpp: its sound; input.cpp: the codec's button answers it (true: that press is not the game's)
bool realtimeCodecRings();
bool realtimeCodecRingLit();
bool realtimeCodecRingWaits();
void realtimeCodecRing(const Ctx& c);
bool realtimeCodecAnswers(bool startA);
// a call that has been live, in the original view now: its background stays the last picture of the game
bool realtimeCodecBackgroundKept();
// a call bound for the game before its lines run: the controllers held back (no skipping its first line)
bool realtimeCodecHoldsInput();
// the call's pieces laid out as a HUD (gx_bridge codecLayerClip): live, or a mission call before its first voice
bool realtimeCodecHudLayout();
// cpu.cpp fnEntry, the actor scheduler: true = its levels' radio bit is off for this pass (End puts it back)
bool realtimeCodecSchedulerBegin(u32 address);
constexpr int kCodecSchedulerGroups = 5;  // level 0, level 1 (the game's actors), level 1 (the call's), 2-10, 11
void realtimeCodecSchedulerGroup(int group);  // before each pass (0..kCodecSchedulerGroups - 1)
// the pass itself, each actor with its side's pause; false: the game's own scheduler runs it (MGSTT_CODEC_LIVE_PLAYMASK=0)
bool realtimeCodecSchedulerPass(Ctx& c, int group);
// cpu.cpp fnEntry, the game's mail between actors: true = the radio's pause bit is off for this call (End puts it back)
bool realtimeCodecMailBegin(u32 address);
void realtimeCodecMailEnd();
void realtimeCodecPlayLevel1();  // (a frame of play, no codec: level 1's actors noted)
void realtimeCodecSchedulerEnd();
// gx_bridge: the incoming call's CALL prompt texture loaded; input.cpp: the game's pad (START + A down)
void realtimeCodecIncomingPrompt();
void realtimeCodecPad(bool startA);
bool realtimeCodecTracksFunction(u32 address);
void realtimeCodecFunctionEntry(u32 address, const Ctx& context);
// cpu.cpp fnEntry: the call the game makes before and after each object of its 2D list (false: another one)
bool realtimeCodecObject(u32 address, const Ctx& context);
bool realtimeCodecSkipsFunction(u32 address, const Ctx& context);  // the codec opening's packet free kept out
bool realtimeCodecHidesOption(u32 address,
                              Ctx& context);  // an option of a script's command the live call must not have
bool codecDarkens(char option, u32 liveOverAt);  // codec_dark.cpp: that option is a darkness for a live call
// black: the codec asks for no background; lit: how much of the game's last picture is not black, in thousandths
void realtimeCodecOpened(u32 caller, u32 background, bool black, u32 lit);
void realtimeCodecClosed();
bool realtimeCodecKeepsArea();  // the next area was asked for under a live call, and waits for its end
// codec_lines.cpp: whose caption is on, or was the last one on in this call: 0 the caller's side, 1 Snake's, -1 not known
int codecSpeaker();
void codecSpeakerForget();
// a save state was loaded: none is saved during a call that has a live view, so there is none now
void realtimeCodecStateLoaded();
void codecFlagsApply();  // cpu.cpp: fnEntry sees the functions followed here
void realtimeCodecDiscRead(u64 offset, u32 bytes, u32 destination);
void realtimeCodecTexture(u32 address, u32 format, u32 width, u32 height, u64 hash);

}  // namespace rt
