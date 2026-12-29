// A call the game's codec got, from its first ring to its answer: whether one rings for the player to answer, and when it is
// to be answered for him (the setting codec_auto_answer). codec_answer.cpp says where the game keeps each of these; pure:
// tests/codec-ring
#pragma once

#include <cstdint>

namespace rt {

class CodecRing {
public:
    // whose call the game's codec has
    enum Whose : uint32_t { kNone, kPlayers, kWaits, kAnswersLate, kOrder, kOrderAlone };
    static constexpr uint32_t kFirst = 90;  // retraces it rings before it is answered for the player
    static constexpr uint32_t kStale = 30;  // retraces without the codec's daemon: a pause stops it

    struct In {
        uint32_t now = 0;  // the retrace
        uint32_t whose = kNone;
        bool rings = false;  // the daemon's own word for it
        bool answered = false;  // by the button, or by the game
        bool held = false;  // a scene, a pause of the game's, a script that holds the codec back
        bool automatic = false;  // the setting, as it is now
    };
    struct Out {
        bool began = false, over = false;  // just now
        bool answer = false;  // for the player, just now
    };

    // each frame of the daemon's
    Out update(const In& in) {
        Out out;
        // (one the player opened rings nobody)
        const bool rings = in.rings && in.whose >= kWaits && in.whose <= kOrderAlone;
        if (!rings) {
            out.over = on_;
            on_ = false;
            return out;
        }
        if (!on_) out.began = on_ = true, from_ = in.now;
        seen_ = in.now;
        out.answer = in.automatic && !in.answered && !in.held && in.now - from_ >= kFirst;
        return out;
    }
    // a press of Select answers it
    bool waits(uint32_t now) const { return on_ && now - seen_ < kStale; }
    void forget() { on_ = false; }

private:
    bool on_ = false;
    uint32_t from_ = 0, seen_ = 0;
};

}  // namespace rt
