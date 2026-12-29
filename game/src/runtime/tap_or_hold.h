// The weapon wheel's own button and key: a tap takes the weapon off or puts it back on, as the D-pad's weapons direction and
// the triggers do, and held it is the wheel. A press that was not for it (a menu, a call) is nobody's until it is let go.
// Pure: tests/tap-or-hold
#pragma once

#include <cstdint>

namespace rt::input {

class TapOrHold {
public:
    static constexpr uint32_t kTap = 200,
                              kRest = 25;  // ms: a tap at most (the triggers' 12 retraces); a contact that bounces
    struct Out {
        bool tap = false;  // once, as it is let go
        bool hold = false;  // from the end of a tap's time until it is let go
    };
    // `play`: a press begun now would be for it, and one that waits still is
    Out update(bool down, bool play, uint64_t now) {
        Out out;
        if (down) {
            if (!down_) down_ = true, at_ = now, ours_ = true;
            up_ = false;
            if (!play && !held_) ours_ = false;
            if (ours_ && now - at_ >= kTap) held_ = true;
        } else if (down_) {
            if (!up_) up_ = true, upAt_ = now;
            if (!play && !held_) ours_ = false;
            if (now - upAt_ >= kRest) out.tap = ours_ && !held_, down_ = ours_ = held_ = false;
        }
        out.hold = held_;
        return out;
    }
    void drop() { ours_ = held_ = false; }  // what is down now is nobody's, until it is let go

private:
    bool down_ = false, up_ = false, ours_ = false, held_ = false;
    uint64_t at_ = 0, upAt_ = 0;
};

}  // namespace rt::input
