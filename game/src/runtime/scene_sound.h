// The PlayStation game's voices and effects in the cutscenes (the DEMO THEATER's too), by the same switches as everywhere
// (audio_source.h).
//
// A cutscene's sound is one recording, voices, effects and music together, decoded by the game and played by two stream
// voices (left, right). It is left as it is: where a cue of the pack begins - a line of a character's, or the scene's
// effects - and its switch is on, the difference between the two games is added to the samples as the mixer takes them:
// the PlayStation's voice in, The Twin Snakes' own out, all else in the recording (the music, the other characters)
// untouched. So any choice of switches is heard from the same recording, a cue that is playing is never cut, the next one
// follows the switches, and the demo's clock, which counts those samples, knows nothing of it.
//
// The pack (scenes.idx, the cues; scenes.bin, the sound, in the folder of voice_pack.h) knows a scene by the checksum of
// its recording's first piece, whatever disc, edition or translation it comes from, and before each cue compares what is
// played with what it was made from: with another recording (a dub) the game keeps its own.
//
// The caption goes with the voice (scenes.cap): a line heard from the PlayStation comes with that game's words, in the
// language the text is in, for as long as that voice speaks.
#pragma once
#include <string>
#include <vector>

#include "ctx.h"
#include "savestate.h"

namespace rt {

// the pack's folder ("" none) and its characters, as voice_pack.cpp finds them; a cue count per character, and for the
// effects ("")
void sceneSoundFound(const std::string& folder, const std::vector<std::string>& characters);
int sceneSoundCues(const std::string& key);
// A dub's cutscenes: the same three files in the dub's own folder (mods/voice-<code>), its lines in the place of The Twin
// Snakes' in the recordings every disc and edition has. While that dub is the one chosen its folder is given here ("" none)
// and its pack is the one heard, every line of it, whatever the switches; a line it does not have stays as it is
void sceneSoundDub(const std::string& folder);

// the game's side: a demo chosen (cut_trim.cpp), and what the drive read (hw/hw.cpp)
void sceneSoundPicked(u32 stream);
void sceneSoundDiscRead(u64 off, u8* data, u32 len);

// the mixer's side (hw/ax_dsp.cpp): a stream voice of 16-bit samples that runs - its block, where it reads in ARAM, its
// left and right volumes, the list's number - is one of the scene's two, or null; then each sample as it is taken
struct SceneTap;
SceneTap* sceneSoundTap(u32 block, u32 at, u16 left, u16 right, u64 list);
s16 sceneSoundMix(SceneTap& tap, s16 sample);
void sceneSoundDone(SceneTap& tap, u32 at, u64 list);

// hooks.txt, in the captions' actor: a caption's start or end as the actor compares it with the scene's time, its text
// as it is given to be drawn, and once it is drawn. A letter of that text's own (hle_GlyphAddr): its picture, or 0
u32 sceneCaptionWhen(u32 actor, u32 when, u32 end);
u32 sceneCaptionText(u32 actor, u32 text);
void sceneCaptionShown();
u32 sceneCaptionLetter(u32 code);

// a save state made in a cutscene (savestate.h): which one, each cue's choice, and where its two voices are
void sceneSoundSaveState(state::Writer& w);
void sceneSoundLoadState(state::Reader& r);

}  // namespace rt
