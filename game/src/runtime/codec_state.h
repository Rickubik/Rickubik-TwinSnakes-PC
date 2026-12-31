// Where a Codec call is, one name at a time, and what answers to whom in each (realtime_codec.cpp; tests/codec-state)
#pragma once

namespace rt::codec {
enum class State {
    kIdle,       // no call
    kRinging,    // one asks to be answered: the game goes on
    kOpening,    // bound for the game, its first voice not come yet
    kFree,       // in the game, Snake his player's
    kScripted,   // in the game, the area's script waiting for it with Snake where it wants him
    kScene,      // in the game, over the last picture of the scene it comes at the end of
    kHeld,       // in the game, waiting for an alert to be over
    kNative,     // on the Codec's own screen
    kLeaving,    // on its way from the game to the Codec's own screen: Snake crouches first, then it goes dark
    kBetween,    // the script goes on from one of its calls to the next, Snake still where it wants him
    kCount
};
constexpr const char* kNames[] = {"idle",
                                  "ringing",
                                  "opening",
                                  "live",
                                  "live, scripted",
                                  "live, over a scene",
                                  "live, held by an alert",
                                  "the Codec's own screen",
                                  "on its way to the Codec's own screen",
                                  "between two of the script's"};

struct Signals {
    bool active = false;     // the Codec has the radio's pause on
    bool rings = false;      // the prompt
    bool wantsGame = false;  // the call is shown in the game, nothing holds it on its own screen
    bool runs = false;       // the game's actors run under it
    bool overScene = false, scripted = false, alert = false;
    bool leaving = false;  // the player asked for the Codec's own screen
    bool between = false;  // no call, one of the script's just over and the next to come
};
constexpr State stateOf(const Signals& s) {
    if (!s.active) return s.between && !s.alert ? State::kBetween : s.rings ? State::kRinging : State::kIdle;
    if (!s.wantsGame) return State::kNative;
    if (!s.runs) return State::kOpening;
    if (s.overScene) return State::kScene;
    if (s.alert) return State::kHeld;
    if (s.leaving) return State::kLeaving;
    return s.scripted ? State::kScripted : State::kFree;
}

// What each state gives, and to whom. A thing has one owner or none, never two
enum class Pads { kNobody, kGame, kCall };
struct Owners {
    Pads pads;       // who the controllers answer to
    bool world;      // the game's actors run
    bool lines;      // the conversation goes on, by its own clock
    bool skips;      // a button may hurry or end it
    bool ownScreen;  // the Codec's opening, its screen and its close are seen
};
constexpr Owners ownersOf(State s) {
    switch (s) {
    case State::kIdle:
    case State::kRinging: return {Pads::kGame, true, false, false, false};
    case State::kOpening: return {Pads::kNobody, false, false, false, false};
    case State::kFree: return {Pads::kGame, true, true, false, false};
    case State::kLeaving:
    case State::kScripted: return {Pads::kNobody, true, true, false, false};
    case State::kBetween: return {Pads::kNobody, true, false, false, false};
    case State::kScene: return {Pads::kNobody, false, true, false, false};
    case State::kHeld: return {Pads::kGame, true, false, false, false};
    default: return {Pads::kCall, false, true, true, true};
    }
}

// Whether one may follow another. A call ends from anywhere (its script's end, a load, a death); it begins on either
// side; between the two sides only the player's own button or a danger as it opens takes it
constexpr bool follows(State from, State to) {
    using S = State;
    if (from == to || to == S::kIdle) return true;
    switch (from) {
    case S::kIdle: return to != S::kHeld && to != S::kBetween && to != S::kLeaving;
    case S::kRinging: return to != S::kHeld && to != S::kScene && to != S::kBetween && to != S::kLeaving;
    case S::kOpening:
        return to == S::kFree || to == S::kScripted || to == S::kScene || to == S::kNative || to == S::kHeld;
    case S::kFree: return to == S::kHeld || to == S::kNative || to == S::kRinging || to == S::kLeaving;
    case S::kLeaving: return to == S::kNative || to == S::kHeld || to == S::kBetween || to == S::kRinging;
    case S::kScripted:
        return to == S::kLeaving || to == S::kHeld || to == S::kNative || to == S::kRinging || to == S::kBetween;
    case S::kBetween: return to == S::kScripted || to == S::kScene || to == S::kNative || to == S::kOpening;
    case S::kScene: return to == S::kNative;
    case S::kHeld: return to == S::kFree || to == S::kScripted || to == S::kNative || to == S::kRinging;
    default: return to != S::kHeld && to != S::kBetween && to != S::kLeaving;
    }
}
}  // namespace rt::codec
