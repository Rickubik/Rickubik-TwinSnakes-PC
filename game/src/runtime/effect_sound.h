// The PlayStation game's sound effects in play, in the menus and wherever else the game plays one of its own (what a
// cutscene's recording holds is scene_sound.h's), by the one switch of audio_source.h.
//
// An effect is a sample of the game's sound banks on one of the mixer's voices. The pack (effects.bin, in the folder of
// voice_pack.h) knows each sample by the 16 coefficients it was encoded with - the same on every disc - and has the
// PlayStation's sound for those that game has too, as loud as the one it stands for. The voice goes on being the game's:
// its place, its level, the room's echo, when it starts and stops; only the samples it puts out are the other's
// (hw/ax_dsp.cpp). Each effect is decided as it starts, so none is cut when the switch changes.
#pragma once
#include <string>
#include <vector>

#include "ctx.h"

namespace rt {

struct EffectSound {
    std::vector<s16> samples;  // 32 kHz, one channel
};

// the pack's folder ("" none) and its characters, as voice_pack.cpp finds them; how many effects the PlayStation has
void effectSoundFound(const std::string& folder, const std::vector<std::string>& characters);
int effectSoundCount();
int effectSoundMisplaced();  // the guards' cries of an old pack that are other characters': not taken

// an effect that starts at `second` of the game's sound, by its sample's coefficients: the PlayStation's to be heard in
// its place, or null - the game's own
const EffectSound* effectSoundStart(const u16* coefs, double second);
const EffectSound* effectSoundOf(const u16* coefs);  // the same sound, whatever the switch (a save state had it on)
// one of the PlayStation's by its number there (our own menus), or null
const EffectSound* effectSoundNumber(int number);

}  // namespace rt
