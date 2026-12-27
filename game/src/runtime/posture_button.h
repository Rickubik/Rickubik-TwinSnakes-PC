// The posture button as a tap or a hold (posture.cpp: CONTROLS > Crouch and lie down, MODERN). Pure: tests/posture-button
//
//                 a tap                     held
//   standing      he crouches               he crouches and lies down
//   crouched      he stands up              he lies down
//   lying         he gets up to a crouch    and from there to his feet
//
// What a press means is told by the posture it found him in, and there is one posture at the end of it: nothing repeats
// while the button is held and letting go of it does nothing more. Standing or lying the game's own answer to the press is
// the first half of either, so it is not waited for; crouched, the tap is known as it is let go.
// Where he is in the middle of something else - against a wall, in a roll, in a duct - the press is the game's.
#pragma once

#include <cstdint>

namespace rt {

class PostureButton {
public:
    static constexpr uint32_t kHold = 21;  // retraces: 0.35 s, whatever the frame rate

    enum Posture : uint8_t { kOther, kUp, kLow, kDown };
    struct Out {
        bool mine = false;      // the press is not for the game to see
        Posture to = kOther;    // where he is to go from now on (kOther: nothing new)
    };

    // down: the button as the game has it; now: the retraces; is: his posture before this frame of his
    Out update(bool down, uint32_t now, Posture is) {
        Out out;
        if (down && !down_) from_ = is, at_ = now, told_ = is == kOther;
        out.mine = from_ == kLow && (down || down_);
        if (!told_) {
            if (now - at_ >= kHold) out.to = from_ == kDown ? kUp : kDown, told_ = true;
            else if (!down) out.to = from_ == kLow ? kUp : kOther, told_ = true;
        }
        down_ = down;
        return out;
    }
    // held as something else took the buttons: this press means nothing any more
    void drop() { told_ = true, from_ = kOther; }
    bool held() const { return down_; }

private:
    Posture from_ = kOther;
    uint32_t at_ = 0;
    bool down_ = false, told_ = true;
};

}  // namespace rt
