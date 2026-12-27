// Which of the two games a sound comes from, The Twin Snakes or the PlayStation's: decided in one place, by what the
// sound is and, for a voice, by whose it is (AUDIO > PSX AUDIO MOD: one switch per character, one for the effects).
//
// Every way the game has of playing recorded sound asks here and none has a switch of its own: the Codec's calls and the
// lines spoken in play (voice_pack.cpp), the cutscenes and the DEMO THEATER (scene_sound.cpp), the effects in play
// (hw/ax_dsp.cpp). Meryl switched on is Meryl's PlayStation voice in all of them. Music is never decided here: it has its
// own switches (the ps1-soundtrack mod's).
#pragma once
#include <string>

#include "ctx.h"

namespace rt::audiosource {

enum class What : u8 { Voice, Effect, Music };

unsigned voices();                 // the characters heard as on the PlayStation, a bit per key of the pack
bool effects();                    // PSX SOUND EFFECTS
bool ps1(What what, int who = -1);  // now, for a sound that has a PlayStation equivalent (who: the key's bit)

// What was played, a line of the log a cue: where (the Codec, a cutscene...), which cue, whose, from which game and why
enum class Why : u8 {
    Switched,   // as its switch says
    Absent,     // the PlayStation game has nothing for it
    Pending,    // it has, not in the pack yet
    Unmatched,  // the recording that plays is not the one the pack was made from
    Late,       // the pack's sound was not read in time
};
void played(const char* way, const std::string& cue, What what, const std::string& who, bool fromPs1, Why why, double second);

}  // namespace rt::audiosource
