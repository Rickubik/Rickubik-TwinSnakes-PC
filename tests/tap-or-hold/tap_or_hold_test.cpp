// cl /std:c++20 /EHsc /I game/src/runtime tests/tap-or-hold/tap_or_hold_test.cpp
#include "tap_or_hold.h"

#include <cstdio>
#include <functional>

using T = rt::input::TapOrHold;

static int bad = 0, done = 0;
static void want(bool ok, const char* what, int at = 0) {
    done++;
    if (!ok) bad++, printf("FAILS: %s (%d)\n", what, at);
}

struct Seen {
    int taps = 0, held = 0, from = -1, to = -1, tapAt = -1;
};
// so many ms, a retrace every `step`: what is down and whether the game is played, by the ms since the first one
static Seen run(T& t, int ms, int step, const std::function<bool(int)>& down, const std::function<bool(int)>& play,
                uint64_t from = 5000) {
    Seen s;
    for (int k = 0; k <= ms; k += step) {
        const T::Out o = t.update(down(k), play(k), from + uint64_t(k));
        want(!(o.tap && o.hold), "never both at once", k);
        if (o.tap) s.taps++, s.tapAt = k;
        if (o.hold) s.held++, s.to = k, s.from = s.from < 0 ? k : s.from;
    }
    return s;
}
static const auto always = [](int) { return true; };
static const auto never = [](int) { return false; };

int main() {
    for (const int step : {1, 4, 8, 16, 20}) {
        for (int len = step; len <= 900; len += step) {  // every length of a press, let go for good
            T t;
            const Seen s = run(t, len + 200, step, [&](int k) { return k < len; }, always);
            const int last = (len - 1) / step * step;  // the last look that found it down
            if (last < int(T::kTap)) {
                want(s.taps == 1 && !s.held, "short: one tap and no wheel", len);
                want(s.tapAt >= last && s.tapAt <= last + int(T::kRest) + 2 * step, "and at once", len);
            } else {
                want(!s.taps && s.held > 0, "long: the wheel and no tap", len);
                want(s.from >= int(T::kTap) && s.from < int(T::kTap) + step, "the wheel after a tap's time", len);
                want(s.to <= last + int(T::kRest) + step, "and gone as it is let go", len);
            }
        }
        T t;
        Seen s = run(t, 1000, step, [](int k) { return k < 60 || (k >= 300 && k < 360); }, always);
        want(s.taps == 2 && !s.held, "two taps are two", step);
        T c;  // a contact that bounces, on its way down and up
        s = run(c, 900, step, [](int k) { return (k < 600 && k / 10 != 3 && k / 10 != 45); }, always);
        want(!s.taps && s.held, "a bounce is no tap", step);
        T m;  // pressed in a menu, held on into the game
        s = run(m, 900, step, [](int k) { return k < 700; }, [](int k) { return k > 60; });
        want(!s.taps && !s.held, "a press made in a menu is nobody's", step);
        s = run(m, 400, step, [](int k) { return k < 60; }, always, 9000);
        want(s.taps == 1, "and the next one is", step);
        T q;  // a call opens while it waits
        s = run(q, 900, step, [](int k) { return k < 120; }, [](int k) { return k < 60; });
        want(!s.taps && !s.held, "what the call cut short is no tap", step);
        s = run(q, 900, step, [](int k) { return k < 700; }, [](int k) { return k < 60 || k > 100; }, 9000);
        want(!s.taps && !s.held, "nor the wheel once it is over", step);
        T h;  // the wheel stays the wheel while it is held: the game itself is paused behind it at times
        s = run(h, 900, step, [](int k) { return k < 700; }, [](int k) { return k < 400; });
        want(!s.taps && s.to >= 680, "the wheel that is up stays till the button is let go", step);
        T d;
        run(d, 300, step, always, always);
        d.drop();
        s = run(d, 400, step, [](int k) { return k < 200; }, always, 5400);
        want(!s.taps && !s.held, "dropped: nobody's until it is let go", step);
        T n;
        s = run(n, 500, step, never, always);
        want(!s.taps && !s.held, "nothing from nothing", step);
    }
    T z;  // the clock's zero is a time as any
    z.update(true, true, 0);
    z.update(false, true, 0);
    want(!z.update(false, true, 10).tap && z.update(false, true, 40).tap, "from the clock's zero");
    printf("%d checks, %d fail\n", done, bad);
    return bad != 0;
}
