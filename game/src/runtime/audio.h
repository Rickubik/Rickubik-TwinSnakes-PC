#pragma once
// The game's sound on its way out: ARAM, the audio interface's trail (hw/hw_audio.cpp) and the host's output (audio.cpp).
#include <string>

#include "ctx.h"

namespace rt {

u8* aramBase();  // hw.cpp: the 16 MiB of ARAM
void aiTraceEvent(char kind, u32 v);  // hw.cpp: MGSTT_AI_LOG's audio event trail

namespace audio {
void init();  // host audio output (SDL3); MGSTT_NO_AUDIO=1 for none, MGSTT_AUDIO_DUMP=<file.wav>
// One AI DMA block as it starts playing: big-endian 16-bit stereo frames.
void push(const u8* data, u32 frames, u32 rate);
// Output gain (0..1, applied by the SDL stream): the menu's volume, muted while the window is
// in the background if the player wants that.
void setGain(float gain);
// The speakers setting (settings::Speakers): the output reopens with 2, 6 or 8 channels when that
// changes what it should be.
void setSpeakers(int speakers);
int outputChannels();  // what the output plays (or would, with no device): 2, 6 or 8
void deviceEvent(const void* sdlEvent);  // every SDL event: playback devices come and go
std::string perfText();                 // what was played since the last call (perf lines)
}  // namespace audio

}  // namespace rt
