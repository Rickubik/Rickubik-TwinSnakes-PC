// Whose camera a duct or a gap under something has, with the camera mod's cameras and "Crawl in third person" on (hle_controls.cpp
// asks every retrace; pure: tests/crawl-camera). The game's own goes to his eyes there. The player's stays while there is room
// for it behind him, low down; where there is none it is the game's, and it stays the game's until he is out, so a bend does
// not have the picture go to and fro. Come to it from the side, or past a bend, the way behind the camera is a wall when the way
// behind him is not: it is turned to that one first (look).
#pragma once

namespace rt {

class CrawlCamera {
public:
    struct In {
        bool want = false;  // the switch, and one of the camera mod's cameras chosen
        bool zone = false;  // where the game would go to his eyes
        bool low = false;  // no room to stand up
        float behind = -1.f;  // how far it is clear behind him, low down; under 0: not measured
    };
    static constexpr float kEnough = 700.f, kReach = 800.f,
                           kInHim = 400.f;  // (nearer than that it is inside him: three times as soon)
    static constexpr int kPatience = 45, kOut = 12;  // retraces with too little; out of it all

    // how far it is clear the way the camera is, and straight behind him: what there is room for, and whether it should turn to him.
    // ahead: how much the camera is before him (1: he looks at it), where his head and arms take up the first of it
    struct Look {
        float behind = 0.f;
        bool turn = false;
    };
    static Look look(float camera, float him, float ahead) {
        if (ahead > 0.f) camera -= kReach * ahead;
        return {camera > him ? camera : him, camera < kEnough && him > camera + 100.f};
    }

    // true: the player's camera has this picture
    bool update(const In& i) {
        if (i.zone || i.low) {
            out_ = 0;
            tight_ = i.behind >= 0.f && i.behind < kEnough ? tight_ + (i.behind < kInHim ? 3 : 1) : 0;
            if (tight_ >= kPatience) given_ = true;
        } else if (++out_ >= kOut) {
            out_ = kOut, tight_ = 0, given_ = false;
        }
        return i.want && !given_;
    }
    bool given() const { return given_; }
    void forget() { *this = {}; }

private:
    int tight_ = 0, out_ = 0;
    bool given_ = false;  // to the game's, until he is out
};

}  // namespace rt
