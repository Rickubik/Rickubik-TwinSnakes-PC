// The weapon wheel, apart from the game: when it is up, what the stick points at, what is chosen and how far it has grown.
// All of it in real time (milliseconds), whatever the game's own pace.
//  - it comes up as its button is held and stays while it is. Something is chosen by pointing at it and letting the stick
//    back to its rest, or by letting the button go while it is pointed at; the button let go with nothing pointed at changes
//    nothing. Closed, it does not come up again before the button is up
//  - a stick already pushed as it comes up points at nothing until it has rested, or has clearly gone another way. A touch
//    shorter than kMeant, or one that never got to kPush, is no choice
//  - what the wheel had of the sticks as it closes stays its own until they are at rest: nothing of it reaches the game
//  - the place, the game's screens or a hit can end it: at once, and nothing is chosen
// Pure: tests/wheel-core
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rt {

class WheelCore {
public:
    static constexpr float kPush = 0.55f, kRest = 0.28f;  // of a stick's travel
    static constexpr unsigned kIn = 160, kOut = 130, kHit = 50, kMeant = 50, kSettle = 25;  // ms
    static constexpr float kPi = 3.14159265f;
    enum Closed : uint8_t { kNot, kChosen, kKept, kEnded, kHurt };

    struct In {
        uint64_t ms = 0;
        bool held = false;   // its button
        bool may = false;    // it can be up here and now
        bool hurt = false;   // he was hit
        float x = 0, y = 0;  // the stick, y up
        bool pointer = false;  // the mouse is the stick: it stays where it is put, and only the button chooses
        int step = 0;        // the next one round (1), the one before (-1)
        bool take = false;   // chosen by a press of its own
        int count = 0;       // how many there are round it
        int now = -1;        // the one he has
        uint32_t may_take = ~0u;  // those he may have in his hand here
    };
    struct Out {
        bool up = false, opened = false, moved = false;  // up: open, not closing. The others: just now
        int lit = -1;                                    // pointed at
        int chosen = -1;                                 // just now
        Closed closed = kNot;                            // just now, why
        float size = 0;                                  // 0..1, linear in time
        bool sticks = false;                             // the sticks are the wheel's
    };

    Out update(const In& in) {
        Out out;
        const unsigned dt = last_ && in.ms > last_ ? unsigned(std::min<uint64_t>(in.ms - last_, 100)) : 0;
        last_ = in.ms;
        const float push = std::hypot(in.x, in.y);
        if (!in.held) again_ = true;
        if (state_ == kDown && in.held && again_ && in.may && !in.hurt && in.count > 0) {
            state_ = kUp, again_ = false, size_ = 0, lit_ = -1, meant_ = 0, rest_ = 0, stepped_ = false;
            waits_ = !in.pointer && push >= kRest, fromX_ = in.x, fromY_ = in.y;
            sticks_ = true;
            out.opened = true;
        }
        if (state_ == kUp) {
            size_ = std::min(1.f, size_ + float(dt) / float(kIn));
            if (!in.may || in.hurt || in.count <= 0) {
                close(in.hurt ? kHurt : kEnded, kHit, out);
            } else {
                if (lit_ >= in.count) lit_ = -1, meant_ = 0;
                point(in, push, dt, out);
                const bool good = lit_ >= 0 && (in.may_take >> lit_ & 1);
                const bool back = !in.pointer && !stepped_ && lit_ >= 0 && meant_ >= kMeant && rest_ >= kSettle;
                if (in.take || back || !in.held) {
                    if (good && (in.take || meant_ >= kMeant)) out.chosen = lit_, close(kChosen, kOut, out);
                    else if (!in.held) close(kKept, kOut, out);
                    else if (back) lit_ = -1, meant_ = 0;  // (one he may not have: it stays up)
                }
            }
        } else if (state_ == kGoing) {
            size_ -= float(dt) / float(out_);
            if (size_ <= 0) size_ = 0, state_ = kDown;
        }
        if (state_ != kUp && sticks_ && push < kRest) sticks_ = false;
        out.up = state_ == kUp, out.lit = lit_, out.size = size_, out.sticks = sticks_;
        return out;
    }
    void forget() { *this = {}, again_ = false; }  // (what holds it is let go first)

    // the middle of a place, clockwise from the top, in radians
    static float middle(int place, int count) { return 2 * kPi * float(place) / float(std::max(count, 1)); }

private:
    enum State : uint8_t { kDown, kUp, kGoing };
    static float between(float a, float b) { return std::remainder(a - b, 2 * kPi); }

    void point(const In& in, float push, unsigned dt, Out& out) {
        const int was = lit_;
        if (in.step) {
            const int from = lit_ >= 0 ? lit_ : in.now >= 0 && in.now < in.count ? in.now : in.step > 0 ? -1 : 0;
            lit_ = ((from + in.step) % in.count + in.count) % in.count;
            meant_ = kMeant, stepped_ = true;  // (no stick to come back: its button or a press takes it)
        }
        rest_ = push < kRest ? rest_ + dt : 0;
        if (waits_) {
            const float turned = push >= kPush ? std::fabs(between(std::atan2(in.x, in.y), std::atan2(fromX_, fromY_))) : 0;
            if (push < kRest || turned > 0.7f) waits_ = false;
        }
        if (!waits_ && push >= kPush) {
            const float at = std::atan2(in.x, in.y), half = kPi / float(in.count);
            // (the one pointed at keeps it a little past its edge)
            if (lit_ < 0 || std::fabs(between(at, middle(lit_, in.count))) > half * 1.25f) {
                const float turn = at < 0 ? at + 2 * kPi : at;
                lit_ = int(std::lround(turn / (2 * half))) % in.count;
            }
            if (stepped_) stepped_ = false, meant_ = 0;
            meant_ = std::min(meant_ + dt, 1000u);
        } else if (lit_ >= 0 && rest_ >= kSettle && meant_ < kMeant && !in.pointer) {
            lit_ = -1, meant_ = 0;  // (a touch)
        }
        out.moved = lit_ != was && lit_ >= 0;
    }
    void close(Closed why, unsigned ms, Out& out) {
        state_ = kGoing, out_ = ms;
        out.closed = why;
        if (why != kChosen) lit_ = -1;
    }

    State state_ = kDown;
    bool again_ = true, waits_ = false, sticks_ = false, stepped_ = false;
    int lit_ = -1;
    unsigned meant_ = 0, rest_ = 0, out_ = kOut;
    float size_ = 0, fromX_ = 0, fromY_ = 0;
    uint64_t last_ = 0;
};

}  // namespace rt
