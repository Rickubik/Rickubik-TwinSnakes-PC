// L3 and R3 in and out of a Codec call (game/src/runtime/stick_clicks.h): what each press comes to, retrace by retrace.
//   cl /std:c++20 /I game/src/runtime tests/stick-clicks/stick_clicks_test.cpp
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "stick_clicks.h"

using rt::input::StickClicks;

namespace {

constexpr uint32_t L = 1, R = 2;
int failures = 0, checks = 0;
void check(bool ok, const std::string& what) {
    checks++;
    if (!ok) failures++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

// what a run of presses came to: 'l' / 'r' a click, 'T' the codec's switch, each with its retrace
struct Run {
    std::string what;
    std::vector<int> at;
    int held[2] = {};  // retraces the bindings had each button
};
struct Step {
    int frames;
    uint32_t down;
    bool call = true, closed = false;
};
Run play(const std::vector<Step>& steps, int after = 40) {
    StickClicks s(L, R);
    Run run;
    int now = 0;
    auto go = [&](const Step& step) {
        for (int i = 0; i < step.frames; i++, now++) {
            const auto out = s.update(step.down, step.call, step.closed);
            if (out.clicks & L) run.what += 'l', run.at.push_back(now);
            if (out.clicks & R) run.what += 'r', run.at.push_back(now);
            if (out.together) run.what += 'T', run.at.push_back(now);
            run.held[0] += (out.held & L) != 0, run.held[1] += (out.held & R) != 0;
        }
    };
    for (const Step& step : steps) go(step);
    if (after) go({after, 0, steps.back().call, steps.back().closed});
    return run;
}
void expect(const std::string& name, const std::vector<Step>& steps, const std::string& want, int after = 40) {
    const Run run = play(steps, after);
    check(run.what == want, name + ": \"" + run.what + "\"" + (run.what == want ? "" : ", not \"" + want + "\""));
}

}  // namespace

int main() {
    // out of a call: at once, each its own
    {
        const Run r = play({{3, 0, false}, {6, R, false}, {6, 0, false}});
        check(r.what == "r" && r.at[0] == 3 && r.held[1] == 6 && r.held[0] == 0,
              "out of a call R3 is the camera's as it goes down");
    }
    expect("out of a call L3 and R3 are two clicks", {{4, L, false}, {6, L | R, false}}, "lr");
    expect("held for a second it is one click", {{60, R, false}}, "r");

    // in a call, together
    for (int lead = 0; lead <= 30; lead += (lead < 10 ? 1 : 10)) {
        expect("L3 " + std::to_string(lead) + " retraces ahead of R3", {{lead, L}, {10, L | R}}, "T");
        expect("R3 " + std::to_string(lead) + " retraces ahead of L3", {{lead, R}, {10, L | R}}, "T");
    }
    expect("held together for five seconds", {{300, L | R}}, "T");
    expect("R3 let go and L3 a moment later, not both down at any time", {{4, R}, {2, 0}, {6, L}}, "T");
    expect("the same too far apart: two clicks", {{4, R}, {12, 0}, {6, L}}, "rl");
    expect("one let go, then the other", {{8, L | R}, {30, R}}, "T");
    expect("one let go and pressed again under the other", {{8, L | R}, {10, R}, {8, L | R}, {10, L}, {8, L | R}}, "T");
    expect("a contact that bounces", {{6, L | R}, {1, R}, {5, L | R}, {1, 0}, {5, L | R}, {2, 0}, {3, L}}, "T");
    expect("switched four times", {{8, L | R}, {10, 0}, {8, L | R}, {10, 0}, {8, L | R}, {10, 0}, {8, L | R}}, "TTTT");

    // in a call, on its own
    {
        const Run r = play({{6, R}});
        check(r.what == "r" && r.at[0] == int(StickClicks::kTogether) && r.held[1] == int(StickClicks::kPulse),
              "R3 on its own in a call: one click, " + std::to_string(StickClicks::kTogether) +
                  " retraces after it went down");
    }
    {
        const Run r = play({{50, R}});
        check(r.what == "r" && r.at[0] == 50 && r.held[1] >= 40,
              "R3 held in a call: the bindings have it held, one click as it is let go");
    }
    expect("R3 clicked twice", {{3, R}, {2, 0}, {3, R}}, "rr");
    expect("R3 held for a while, then L3 too: the codec's and no click", {{40, R}, {10, L | R}, {20, R}}, "T");

    // the call's two ends
    expect("both held as the call opens: nothing", {{10, L | R, false}, {60, L | R}}, "lr");
    expect("R3 pressed before the call and L3 in it", {{5, R, false}, {5, R}, {8, L | R}}, "rT");
    expect("both held as the call ends", {{10, L | R}, {60, L | R, false}, {20, 0, false}}, "T");
    expect("let go one by one after the call", {{10, L | R}, {10, R, false}, {10, 0, false}}, "T");
    expect("pressed again after the call before both were up",
           {{10, L | R}, {10, R, false}, {10, L | R, false}, {10, 0, false}}, "T");
    expect("R3 held as the call ends: not the camera's", {{12, R}, {30, R, false}, {10, 0, false}}, "");
    expect("and the next R3 is the camera's at once",
           {{10, L | R}, {4, 0}, {6, 0, false}, {4, R, false}, {4, 0, false}}, "Tr");

    // a menu over the call
    expect("under a menu nothing", {{10, L | R, true, true}, {10, 0, true, true}}, "");
    expect("held as the menu closes: nothing until let go", {{10, L | R, true, true}, {20, L | R}, {8, 0}, {8, L | R}},
           "T");
    expect("the menu opens under both", {{3, L}, {10, L | R, true, true}, {10, 0, true, true}, {10, 0}}, "");

    // whatever is pressed: never a click of a press that switched the view, never two switches without both up between
    std::mt19937 dice(20261226);
    int bad = 0, switches = 0, clicks = 0;
    for (int game = 0; game < 20000; game++) {
        StickClicks s(L, R);
        uint32_t down = 0, seen = 0;  // seen: pressed since both were up
        bool call = dice() & 1, switched = false;
        int up = 100;
        for (int t = 0; t < 400; t++) {
            if (dice() % 9 == 0) down ^= L;
            if (dice() % 9 == 0) down ^= R;
            if (dice() % 90 == 0) call = !call;
            up = down ? 0 : up + 1;
            const auto out = s.update(down, call, false);
            seen |= down;
            if (out.together) {
                if (switched || !call || out.clicks) bad++;
                switched = true, switches++;
            } else if (out.clicks) {
                if (switched) bad++;
                clicks++;
            }
            if (up >= int(StickClicks::kRest)) switched = false, seen = 0;
        }
    }
    check(!bad && switches > 1000 && clicks > 1000, "8 million retraces at random: " + std::to_string(switches) +
                                                        " switches, " + std::to_string(clicks) + " clicks, " +
                                                        std::to_string(bad) + " of them a press used twice");
    printf("%d checks, %d fail\n", checks, failures);
    return failures != 0;
}
