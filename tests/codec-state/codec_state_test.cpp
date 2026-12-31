// cl /std:c++20 /EHsc /I game/src/runtime tests/codec-state/codec_state_test.cpp
#include "codec_state.h"

#include <cstdio>
#include <cstdlib>

using namespace rt::codec;
using S = State;

static int bad = 0, done = 0;
static void want(bool ok, const char* what, int a = -1, int b = -1) {
    done++;
    if (!ok) bad++, printf("FAILS: %s (%d %d)\n", what, a, b);
}

int main() {
    // every combination of what is known gives one state, and its owners keep to the rules
    for (int m = 0; m < 512; m++) {
        Signals s;
        s.active = m & 1, s.rings = m & 2, s.wantsGame = m & 4, s.runs = m & 8, s.overScene = m & 16;
        s.scripted = m & 32, s.alert = m & 64, s.between = m & 128, s.leaving = m & 256;
        const State at = stateOf(s);
        const Owners o = ownersOf(at);
        want(at < S::kCount, "a state it knows", m);
        want(s.active || at == S::kIdle || at == S::kRinging || at == S::kBetween, "no call, no call's state", m);
        want(!o.skips || at == S::kNative, "only the Codec's own screen lets a button hurry a line", m, int(at));
        want(o.ownScreen == (at == S::kNative), "its fade and its screen are never seen live", m, int(at));
        want(o.pads != Pads::kGame || o.world, "the controllers answer to a game that runs", m, int(at));
        want(o.pads != Pads::kCall || at == S::kNative, "the call reads the controllers on its own screen alone", m);
        if (s.active && s.wantsGame && s.runs && !s.overScene && s.alert)
            want(o.pads == Pads::kGame, "in an alert Snake is his player's", m);
        if (s.active && s.wantsGame && s.runs && !s.overScene && !s.alert && s.scripted)
            want(o.pads == Pads::kNobody && o.world && o.lines,
                 "scripted: the world and the words go on, no button does", m);
    }
    for (int a = 0; a < int(S::kCount); a++) {
        want(follows(S(a), S(a)), "a frame more of the same", a);
        want(follows(S(a), S::kIdle), "any call can end", a);
        want(kNames[a] && *kNames[a], "a name", a);
    }
    for (int m = 0; m < 2; m++) {
        Signals s;
        s.between = true, s.alert = m;
        want((ownersOf(stateOf(s)).pads == Pads::kNobody) == !m,
             "between the script's calls: no button, unless in an alert", m);
    }
    want(follows(S::kFree, S::kLeaving) && follows(S::kScripted, S::kLeaving) && follows(S::kLeaving, S::kNative),
         "he crouches on the way to the Codec's own screen");
    want(!follows(S::kLeaving, S::kFree), "once asked for, it goes there");
    want(!follows(S::kScene, S::kLeaving), "over a scene's picture there is no Snake to crouch");
    want(!follows(S::kNative, S::kBetween), "on the Codec's own screen the player keeps the game's ways to go on");
    want(!follows(S::kScene, S::kFree), "no world comes under a scene's call");
    want(!follows(S::kIdle, S::kHeld), "an alert holds a call that is there");
    want(!follows(S::kFree, S::kScripted) && !follows(S::kScripted, S::kFree),
         "the script does not change its mind halfway");
    want(follows(S::kNative, S::kFree) && follows(S::kFree, S::kNative), "the player's button, both ways");
    // any walk along what may follow never leaves two owners, and always comes back to no call in one step
    srand(7);
    State at = S::kIdle;
    for (int i = 0; i < 20000; i++) {
        const State next = S(rand() % int(S::kCount));
        if (!follows(at, next)) continue;
        at = next;
        want(follows(at, S::kIdle), "the way out", int(at));
    }
    printf("codec-state: %d checks, %d failed\n", done, bad);
    return bad != 0;
}
