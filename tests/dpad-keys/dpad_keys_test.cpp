// cl /std:c++20 /EHsc /I game/src/runtime tests/dpad-keys/dpad_keys_test.cpp
#include "dpad_keys.h"

#include <cstdio>
#include <cstdlib>
#include <functional>

using D = rt::input::DpadKeys;

static int bad = 0, done = 0;
static void want(bool ok, const char* what) {
    done++;
    if (!ok) bad++, printf("FAILS: %s\n", what);
}
struct Sum {
    int native[4] = {}, items = 0, weapons = 0, quick = 0, wheel = 0, codec = 0, camera = 0, shoulder = 0, cover = 0,
        map = 0, view = 0;
    int all() const {
        return native[0] + native[1] + native[2] + native[3] + items + weapons + quick + wheel + codec + camera +
               shoulder + cover + map + view;
    }
};
static void add(Sum& s, const D::Out& o) {
    for (int i = 0; i < 4; i++) s.native[i] += (o.native >> i) & 1;
    s.items += o.items, s.weapons += o.weapons, s.quick += o.quick, s.wheel += o.wheel, s.codec += o.codec,
        s.camera += o.camera;
    s.shoulder += o.shoulder, s.cover += o.cover, s.map += o.map, s.view += o.view;
}
using At = std::function<void(int, D::Where&, D::How&)>;  // the context at each retrace
static Sum run(D& d, uint32_t dirs, int held, D::Where w, D::How h, const At& at = {}, int after = 30) {
    Sum s;
    for (int t = 0; t < held + after; t++) {
        if (at) at(t, w, h);
        add(s, d.update(t < held ? dirs : 0, w, h));
    }
    return s;
}

// anything at all, in any context: one answer a press at most, never two owners at once, nothing when nothing is down
static void anything(D& d, D::How h) {
    srand(3);
    uint32_t down = 0;
    D::Where w;
    int answers[4] = {};
    bool good = true;
    int quiet = 0;
    for (long i = 0; i < 6000000 && good; i++) {
        const uint32_t was = down;
        if (rand() % 9 == 0) down ^= 1u << rand() % 4;
        if (rand() % 40 == 0) w.play = rand() & 1;
        if (rand() % 40 == 0) w.window = rand() % 4 == 0;
        if (rand() % 40 == 0) w.talk = rand() % 3 == 0;
        if (rand() % 40 == 0) w.shoulder = rand() & 1;
        if (rand() % 60 == 0) w.muted = rand() % 5 == 0;
        if (rand() % 200 == 0)
            h.on = rand() % 4 != 0, h.wheel = rand() & 1, h.downSwitches = rand() & 1,
            h.does[0] = D::Does(rand() % D::kDoesCount);
        for (int k = 0; k < 4; k++)
            if ((down & ~was) >> k & 1) answers[k] = 0;
        const auto o = d.update(down, w, h);
        const int once = o.codec + o.camera + o.shoulder + o.cover + o.map + o.view;
        if (o.view && (o.codec || (o.native & D::kDown))) good = false;
        if (o.view && !w.talk) good = false;
        if (o.wheel && (o.weapons || o.quick)) good = false;
        if (h.on && w.play && !w.window && o.native) good = false;
        if (once > 1 + (down & ~was ? 3 : 0)) good = false;
        quiet = down ? 0 : quiet + 1;
        if (quiet > 12 && (once || o.native || o.items || o.weapons || o.wheel || o.quick)) good = false;
    }
    want(good, "random contexts and buttons");
}

int main() {
    D d;
    D::Where play;
    play.play = true;
    D::Where none;
    D::How on;
    on.on = true, on.wheel = true;
    D::How off;
    Sum s;
    // the game's own: he walks, everywhere
    s = run(d, D::kLeft, 20, play, off);
    want(s.native[2] == 20 && s.all() == 20, "shortcuts off: the game's");
    s = run(d, D::kDown, 20, none, on);
    want(s.native[1] == 20 && s.all() == 20, "in a menu or list: the game's");
    // the shortcuts
    s = run(d, D::kLeft, 20, play, on);
    want(s.items == 20 && s.all() == 20, "left: the items, as long as held");
    s = run(d, D::kDown, 40, play, on);
    want(s.codec == 1 && s.all() == 1, "down: the Codec, once");
    s = run(d, D::kUp, 40, play, on);
    want(s.all() == 0, "up, any camera: nothing until the player says so");
    D::Where over = play;
    over.shoulder = true;
    s = run(d, D::kUp, 40, over, on);
    want(s.shoulder == 1 && s.all() == 1, "up, over the shoulder: the other shoulder, once");
    D::How cam = on;
    cam.does[0] = D::kCamera;
    s = run(d, D::kUp, 40, play, cam);
    want(s.camera == 1 && s.all() == 1, "up on the camera, any other camera");
    s = run(d, D::kUp, 40, over, cam);
    want(s.shoulder == 1 && s.all() == 1, "up on the camera, over the shoulder: the shoulder's alone");
    s = run(d, D::kUp, 40, play, cam, [](int t, D::Where& w, D::How&) { w.shoulder = t >= 5; });
    want(s.camera == 1 && s.all() == 1, "the camera comes over the shoulder under the finger: no second answer");
    // the weapons: a tap, the wheel, the window
    s = run(d, D::kRight, 8, play, on);
    want(s.quick == D::kQuick && s.all() == D::kQuick, "right, a tap: the weapon off or on");
    s = run(d, D::kRight, D::kTap, play, on);
    want(s.quick == D::kQuick && !s.wheel, "right, the longest tap");
    s = run(d, D::kRight, 40, play, on);
    want(s.wheel == 40 - D::kTap && s.all() == s.wheel, "right, held: the wheel and no tap");
    D::How own = on;
    own.wheel = false;
    s = run(d, D::kRight, 40, play, own);
    want(s.weapons == 40 && s.all() == 40, "the wheel off: the game's window at once");
    d.update(D::kRight, play, on);
    for (int t = 0; t < 20; t++) d.update(D::kRight, play, on);
    d.drop();
    s = run(d, D::kRight, 60, play, on);
    want(s.all() == 0, "the wheel closed under the finger: not again until it is let go");
    s = run(d, D::kRight, 40, play, on);
    want(s.wheel == 40 - D::kTap, "and then it opens again");
    // the windows: the directions choose in them; the one that holds it open is not one of theirs
    D::Where win = play;
    win.window = true;
    s = run(d, D::kUp | D::kRight, 10, win, on);
    want(s.native[0] == 10 && s.native[3] == 10 && s.all() == 20, "in a window: the game's");
    s = run(d, D::kLeft, 40, play, on, [](int t, D::Where& w, D::How&) { w.window = t >= 13; });
    want(s.items == 40 && s.all() == 40, "left holds its own window open");
    // a press goes with where it was made
    s = run(d, D::kDown, 60, play, on, [](int t, D::Where& w, D::How&) { w.play = t < 6; });
    want(s.codec == 1 && s.all() == 1, "down opens the Codec: its lists do not see it");
    s = run(d, D::kDown, 60, none, on, [](int t, D::Where& w, D::How&) { w.play = t >= 20; });
    want(s.native[1] == 20 && s.all() == 20, "down in the Codec as it closes: nothing in the game");
    s = run(d, D::kRight, 60, play, on, [](int t, D::Where& w, D::How&) { w.play = t < 30; });
    want(s.wheel == 30 - D::kTap && s.all() == s.wheel, "the wheel ends with the play");
    s = run(d, D::kRight, 8, play, on, [](int t, D::Where& w, D::How&) { w.play = t < 6; });
    want(s.all() == 0, "a tap whose end is in another screen: nothing");
    // the conversation
    D::How sw = on;
    sw.downSwitches = true;
    D::Where talk = play;
    talk.talk = true;
    s = run(d, D::kDown, 40, talk, sw);
    want(s.view == 1 && s.all() == 1, "down in a live call: its view, once");
    D::Where screen;
    screen.talk = true;
    s = run(d, D::kDown, 40, screen, sw);
    want(s.view == 1 && s.all() == 1, "down in the Codec's own screen, talking: its view, once");
    s = run(d, D::kDown, 40, talk, on);
    want(s.all() == 0, "down in a live call with L3 + R3 as the switch: the Codec is up already");
    s = run(d, D::kDown, 40, screen, on);
    want(s.native[1] == 40 && s.all() == 40, "with L3 + R3 as the switch: the game's");
    s = run(d, D::kDown, 40, none, sw);
    want(s.native[1] == 40 && s.all() == 40, "in the tuner, or as it asks something: the game's");
    s = run(d, D::kDown, 40, play, sw, [](int t, D::Where& w, D::How&) { w.play = t < 6, w.talk = t >= 20; });
    want(s.codec == 1 && s.all() == 1, "held from the press that called: no switch");
    s = run(d, D::kUp | D::kLeft | D::kRight, 20, screen, sw);
    want(s.native[0] == 20 && s.native[2] == 20 && s.native[3] == 20 && s.view == 0,
         "the others in a call: the game's");
    D::How classic = off;
    classic.downSwitches = true;
    s = run(d, D::kDown, 40, screen, classic);
    want(s.view == 1 && s.all() == 1, "the switch without the shortcuts");
    s = run(d, D::kDown, 40, play, classic);
    want(s.native[1] == 40 && s.all() == 40, "and in play he walks");
    // the hotkeys, and the player's own bindings
    D::Where back = play;
    back.muted = true;
    s = run(d, D::kRight, 40, back, on);
    want(s.all() == 0, "with a hotkey's modifier: the hotkey's");
    s = run(d, D::kRight, 40, back, on, [](int t, D::Where& w, D::How&) { w.muted = t < 10; });
    want(s.all() == 0, "and still so with the modifier let go first");
    D::How mine = on;
    mine.ours = D::kAll & ~D::kRight;
    s = run(d, D::kRight, 40, play, mine);
    want(s.native[3] == 40 && s.all() == 40, "a direction the player bound: as he bound it");
    // two at once, a contact that bounces
    s = run(d, D::kLeft | D::kDown, 20, play, on);
    want(s.items == 20 && s.codec == 1 && s.all() == 21, "a diagonal: each its own");
    s = {};
    for (int t = 0; t < 60; t++) add(s, d.update((t < 20 && t != 4 && t != 9) ? D::kDown : 0, play, on));
    want(s.codec == 1 && s.all() == 1, "a contact that bounces: one press");
    s = {};
    for (int t = 0; t < 60; t++) add(s, d.update((t < 5 || (t > 12 && t < 18)) ? D::kUp : 0, over, on));
    want(s.shoulder == 2 && s.all() == 2, "two quick presses: two");
    // the port's menu paused the game: what is held as it gives it back was not pressed for it
    s = {};
    d.drop(D::kDown | D::kUp);
    for (int t = 0; t < 60; t++) add(s, d.update(t < 30 ? D::kDown | D::kUp : 0, over, on));
    want(s.all() == 0, "held through the end of a pause: nobody's");
    s = {};
    for (int t = 0; t < 60; t++) add(s, d.update(t < 6 ? D::kUp : 0, over, on));
    want(s.shoulder == 1 && s.all() == 1, "and pressed again it is a press");
    anything(d, sw);
    printf("%d checks, %d fail\n", done, bad);
    return bad != 0;
}
