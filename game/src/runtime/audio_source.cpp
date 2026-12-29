// Which of the two games a sound comes from (audio_source.h).
#include "audio_source.h"

#include <cstdlib>

#include "runtime.h"
#include "settings.h"
#include "voice_pack.h"

namespace rt::audiosource {

unsigned voices() { return voicepack::wanted(); }
bool effects() { return settings::get().ps1Effects; }
bool ps1(What what, int who) {
    switch (what) {
    case What::Voice: return who >= 0 && who < 32 && (voices() >> who & 1u);
    case What::Effect: return effects();
    case What::Music: break;
    }
    return false;
}

void played(const char* way, const std::string& cue, What what, const std::string& who, bool fromPs1, Why why,
            double second) {
    static const bool on = !envGet("MGSTT_SOUND_LOG") || atoi(envGet("MGSTT_SOUND_LOG")) != 0;
    if (!on) return;
    static const char* const kWhat[] = {"voice", "effects", "music"};
    static const char* const kWhy[] = {"", ", the PlayStation game has none", ", not in the pack yet",
                                       ", another recording than the pack's", ", the pack's sound came late"};
    const bool asked = what == What::Effect ? effects() : what == What::Voice && fromPs1;
    logf("sound", "%s %s at %.2f s: %s%s%s: %s (switch %s%s)", way, cue.c_str(), second, kWhat[int(what)],
         who.empty() ? "" : " of ", who.c_str(), fromPs1 ? "PlayStation" : "Twin Snakes",
         fromPs1 || asked       ? "on"
         : why == Why::Switched ? "off"
                                : "on",
         kWhy[int(why)]);
}

}  // namespace rt::audiosource
