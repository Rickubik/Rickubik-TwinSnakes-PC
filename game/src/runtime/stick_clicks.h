// L3 and R3 are the only buttons two things ask for at once: pressed together during a call the Live Codec has a view of,
// they switch that view; on their own they are the camera's, the shoulder's, the weapon's, or whatever the player put there
// (CONTROLS). Which of the two a press was is decided here and nowhere else, once a retrace (input.cpp): everyone reads the
// answer and nobody the buttons.
//  - out of a call a click is a click as the stick goes down: nothing waits
//  - in a call a click on its own counts as the stick is let go, kTogether retraces after it went down at the soonest; the
//    player's own bindings have the button held from then on
//  - both down, whichever came first, or one after the other within kTogether: the codec's switch, once. Neither stick is
//    anyone else's until it is let go, and there is no second switch, nor a click, before both are up (kRest retraces: a
//    contact that bounces is not a press)
//  - what was pressed in a call and is still down when it is over is nobody's; under a menu both are the menu's
// tests/stick-clicks
#pragma once

#include <cstdint>

namespace rt::input {

class StickClicks {
public:
    static constexpr unsigned kTogether = 8, kPulse = 4, kRest = 4;  // retraces

    struct Out {
        uint32_t held = 0;      // the two buttons as the bindings and the hotkeys get them
        uint32_t clicks = 0;    // one retrace each: the camera, the shoulder, the weapon lowered, cover
        bool together = false;  // the codec's switch of view
    };

    constexpr StickClicks(uint32_t left, uint32_t right) : sticks_{{left}, {right}} {}

    // down: the buttons as the controller has them; call: a call whose view can be switched; closed: a menu is up
    Out update(uint32_t down, bool call, bool closed) {
        Out out;
        bool pressed = false, up = true;
        for (Stick& s : sticks_) {
            const bool was = s.down;
            s.down = (down & s.bit) != 0;
            up = up && !s.down;
            if (s.age < 0xFFFF) s.age++;
            if (closed) {
                s.is = s.down ? Spent : Up, s.pulse = 0;
                continue;
            }
            if (s.down && !was) {
                if (s.is == Asked) out.clicks |= s.bit;  // (clicked twice: the first one was on its own)
                s.is = !rested_ ? Spent : call ? Asked : Given;
                if (s.is == Given) out.clicks |= s.bit;
                s.age = 0;
                pressed = pressed || rested_;
            } else if (!s.down && s.is != Asked) {
                s.is = Up;
            }
        }
        if (call && !closed && pressed && taken(sticks_[0]) && taken(sticks_[1])) {
            out.together = true;
            out.clicks = 0;
            rested_ = false;
            for (Stick& s : sticks_) s.is = s.down ? Spent : Up, s.pulse = 0;
        }
        rest_ = up ? rest_ + 1 : 0;
        if (rest_ >= kRest || (closed && up)) rested_ = true;
        for (Stick& s : sticks_) {
            if (s.is == Asked) {
                if (!call) {
                    s.is = s.down ? Spent : Up;
                } else if (s.age >= kTogether) {
                    if (s.down) {
                        out.held |= s.bit;
                    } else {
                        out.clicks |= s.bit;
                        s.is = Up, s.pulse = kPulse;
                    }
                }
            }
            if (s.is == Given) out.held |= s.bit;
            if (s.pulse) out.held |= s.bit, s.pulse--;
        }
        return out;
    }

private:
    // Asked: pressed in a call, on its own or not; Given: a click already; Spent: nobody's until it is let go
    enum Is : uint8_t { Up, Asked, Given, Spent };
    struct Stick {
        uint32_t bit;
        Is is = Up;
        bool down = false;
        unsigned age = 0, pulse = 0;
    };
    static bool taken(const Stick& s) { return s.is == Asked || (s.is == Given && s.down); }

    Stick sticks_[2];
    bool rested_ = true;  // both were up since the last switch
    unsigned rest_ = 0;
};

}  // namespace rt::input
