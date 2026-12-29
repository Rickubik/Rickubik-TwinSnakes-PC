// cl /std:c++20 /EHsc /I game/src/runtime tests/posture-button/posture_button_test.cpp
#include "posture_button.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

using rt::PostureButton;
using P = PostureButton;

static int bad = 0, done = 0;
static void want(bool ok, const char* what) {
    done++;
    if (!ok) bad++, printf("FAILS: %s\n", what);
}

struct Run {
    std::vector<P::Posture> to;
    int game = 0;  // frames the game saw the button go down
};
// held for so many retraces from `is`; `step` retraces a frame of the game's
static Run press(P& b, uint32_t& now, P::Posture is, unsigned held, unsigned step = 1) {
    Run r;
    bool was = false;
    for (unsigned t = 0; t < held + 40; t += step, now += step) {
        const bool down = t < held;
        const auto o = b.update(down, now, is);
        if (down && !was && !o.mine) r.game++;
        was = down;
        if (o.to != P::kOther) r.to.push_back(o.to);
    }
    return r;
}

int main() {
    for (const unsigned step : {1u, 2u}) {
        P b;
        uint32_t now = 1000;
        const auto one = [&](P::Posture is, unsigned held, std::vector<P::Posture> to, int game, const char* what) {
            const Run r = press(b, now, is, held, step);
            want(r.to == to && r.game == game, what);
        };
        for (int again = 0; again < 3; again++) {
            one(P::kUp, 4, {}, 1, "standing, a tap: the game's own crouch and nothing more");
            one(P::kUp, 60, {P::kDown}, 1, "standing, held: the game's crouch, then down, once");
            one(P::kLow, 4, {P::kUp}, 0, "crouched, a tap: up as it is let go");
            one(P::kLow, 20, {P::kUp}, 0, "crouched, let go just before");
            one(P::kLow, 60, {P::kDown}, 0, "crouched, held: down, once");
            one(P::kLow, 600, {P::kDown}, 0, "crouched, held for long: once");
            one(P::kDown, 4, {}, 1, "lying, a tap: the game's way up, to a crouch");
            one(P::kDown, 60, {P::kUp}, 1, "lying, held: on to his feet, once");
            one(P::kOther, 4, {}, 1, "something else, a tap: the game's");
            one(P::kOther, 60, {}, 1, "something else, held: the game's");
        }
        // the posture he is in changes under the held button: what it means does not
        {
            const uint32_t t0 = now;
            int n = 0;
            P::Posture last = P::kOther;
            for (unsigned t = 0; t < 200; t += step, now += step) {
                const auto o = b.update(t < 150, now, now - t0 < 5 ? P::kUp : now - t0 < 40 ? P::kLow : P::kDown);
                if (o.to != P::kOther) n++, last = o.to;
            }
            want(n == 1 && last == P::kDown, "held from standing until he lies: he stays there");
        }
        {
            const uint32_t t0 = now;
            int n = 0;
            P::Posture last = P::kOther;
            for (unsigned t = 0; t < 200; t += step, now += step) {
                const auto o = b.update(t < 150, now, now - t0 < 5 ? P::kDown : now - t0 < 60 ? P::kLow : P::kUp);
                if (o.to != P::kOther) n++, last = o.to;
            }
            want(n == 1 && last == P::kUp, "held from lying until he stands: he stays there");
        }
        // dropped under the finger: nothing, and the next press is a press
        for (int t = 0; t < 5; t++) b.update(true, now++, P::kLow);
        b.drop();
        int n = 0;
        for (int t = 0; t < 60; t++) n += b.update(t < 50, now++, P::kLow).to != P::kOther;
        want(!n, "dropped while held: nothing comes of it");
        one(P::kLow, 4, {P::kUp}, 0, "and the next press is a press");
    }
    // anything at all: never two answers to one press, never one without a press
    P b;
    srand(7);
    bool down = false;
    int answers = 0;
    uint32_t now = 0;
    for (long i = 0; i < 4000000; i++, now += 1 + rand() % 2) {
        const bool was = down;
        if (rand() % 14 == 0) down = !down;
        if (down && !was) answers = 0;
        const auto o = b.update(down, now, P::Posture(rand() % 4));
        if (o.to != P::kOther && ++answers > 1) {
            want(false, "two answers to one press");
            break;
        }
    }
    want(true, "random");
    want(P::kHold * 1000 / 60 == 350, "a hold is 0.35 s");  // (the runs above count in kHold)
    printf("%d checks, %d fail\n", done, bad);
    return bad != 0;
}
