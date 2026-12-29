// cl /std:c++20 /EHsc /I game/src/runtime tests/codec-ring/codec_ring_test.cpp
#include "codec_ring.h"

#include <cstdio>
#include <initializer_list>

using R = rt::CodecRing;

static int bad = 0, done = 0;
static void want(bool ok, const char* what) {
    done++;
    if (!ok) bad++, printf("FAILS: %s\n", what);
}

// a call that rings for so many frames, `step` retraces each; the frame it is answered for the player in, -1 never. As the
// game does, the codec opens in the frame it finds the call answered
static int ring(R& r, uint32_t& now, uint32_t whose, int frames, bool automatic, unsigned step = 1, int heldFrom = -1,
                int heldTo = -1, int buttonAt = -1, int offAt = -1) {
    bool answered = false;
    int at = -1, times = 0;
    for (int k = 0; k < frames; k++, now += step) {
        if (k == buttonAt) answered = true;
        R::In in;
        in.now = now, in.whose = whose, in.rings = true, in.answered = answered;
        in.held = k >= heldFrom && k < heldTo;
        in.automatic = automatic && (offAt < 0 || k < offAt);
        const R::Out out = r.update(in);
        want(out.began == (k == 0), "a call begins once");
        want(!out.over, "a call that rings is not over");
        want(!out.answer || (!in.held && !answered && in.automatic),
             "never answered while held back, twice or unasked");
        if (out.answer) answered = true, at = k, times++;
        want(r.waits(now), "Select answers it while it rings");
        if (answered && !in.held) break;
    }
    want(times <= 1, "answered once");
    now += step;
    R::In idle;
    idle.now = now;
    want(r.update(idle).over, "and it is over once it does not ring");
    want(!r.waits(now), "Select is the menu's again");
    now += step;
    idle.now = now;
    want(!r.update(idle).over, "over once");
    return at;
}

int main() {
    for (const unsigned step : {1u, 2u}) {
        for (const uint32_t start : {1000u, 0xFFFFFFC0u}) {  // (the second: the retraces' count goes round under it)
            R r;
            uint32_t now = start;
            want(!r.waits(now), "no call, nothing to answer");
            const int first = int(R::kFirst / step);
            want(ring(r, now, R::kWaits, 400, true, step) == first, "as the retraces' count goes round too");
            want(ring(r, now, R::kWaits, 400, false, step) == -1, "off: his call waits for him");
            want(ring(r, now, R::kWaits, 400, true, step) == first, "on: answered after its first ring");
            want(ring(r, now, R::kWaits, 400, true, step) == first, "the next one too, and it rings first");
            want(ring(r, now, R::kAnswersLate, 400, true, step) == first, "one the game answers later: the same");
            want(ring(r, now, R::kOrder, 3, true, step) == -1, "an order is answered by the game, at once");
            want(ring(r, now, R::kWaits, 400, true, step, 10, 300) == 300,
                 "held back: it waits, and is answered after");
            want(ring(r, now, R::kWaits, 400, true, step, -1, -1, 20) == -1,
                 "answered with the button first: not again");
            want(ring(r, now, R::kWaits, 400, true, step, 10, 300, 20) == -1, "answered while held back: not twice");
            want(ring(r, now, R::kWaits, 400, true, step, 10, 300, -1, 200) == -1,
                 "switched off while it waits: his again");
        }
    }
    // the codec the player opens, and what is no call at all, ring nobody
    for (const uint32_t whose : {uint32_t(R::kNone), uint32_t(R::kPlayers), 6u, 255u}) {
        R r;
        for (uint32_t now = 0; now < 200; now++) {
            R::In in;
            in.now = now, in.whose = whose, in.rings = true, in.automatic = true;
            const R::Out out = r.update(in);
            want(!out.began && !out.answer && !r.waits(now), "none of his own calls is answered or taken for one");
        }
    }
    // a pause stops the daemon: Select there is the menu's, and the call rings on after it
    {
        R r;
        R::In in;
        in.now = 100, in.whose = R::kWaits, in.rings = true;
        want(r.update(in).began, "it rings");
        want(r.waits(100 + R::kStale - 1), "between two frames of a slow game");
        want(!r.waits(100 + R::kStale), "not once the game is stopped");
        in.now = 900, in.automatic = true;
        const R::Out out = r.update(in);
        want(!out.began && out.answer, "the same call after the pause, answered if he chose so there");
        r.forget();
        want(!r.waits(901), "a save state loaded: no call");
        in.now = 902;
        want(r.update(in).began, "and the one in it is new");
    }
    printf("%d checks, %d fail\n", done, bad);
    return bad != 0;
}
