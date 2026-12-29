// wheel_core.h on its own: no game, no controller
#include "wheel_core.h"

#include <cstdio>
#include <cstdlib>

using W = rt::WheelCore;
static int done = 0, bad = 0;
static void want(bool ok, const char* what) {
    done++;
    if (!ok) bad++, printf("FAIL  %s\n", what);
}
struct Run {
    W w;
    W::In in;
    W::Out out;
    int opened = 0, moved = 0, chosen = -1, closes = 0, choices = 0;
    W::Closed why = W::kNot;
    explicit Run(int count = 8, int step = 16) : step(step) {
        in.ms = 1000, in.may = true, in.count = count, in.now = 0;
    }
    int step;
    // for so many ms
    void go(int ms) {
        for (int t = 0; t < ms; t += step) {
            in.ms += unsigned(step);
            out = w.update(in);
            opened += out.opened, moved += out.moved;
            if (out.chosen >= 0) chosen = out.chosen, choices++;
            if (out.closed) why = out.closed, closes++;
            in.step = 0, in.take = false;
        }
    }
    void stick(float degrees, float push) {
        in.x = push * std::sin(degrees * W::kPi / 180), in.y = push * std::cos(degrees * W::kPi / 180);
    }
};

int main() {
    for (const int step : {4, 16, 33, 42}) {  // whatever the time between two looks at the controller
        {
            Run r(8, step);
            r.in.held = true, r.go(300);
            want(r.opened == 1 && r.out.up && r.out.size == 1.f && r.out.lit == -1, "held: up, nothing pointed at");
            r.stick(90, 1), r.go(200);
            want(r.out.lit == 2, "right: the third of eight");
            r.stick(0, 0), r.go(200);
            want(r.chosen == 2 && r.why == W::kChosen && !r.out.up, "the stick back at rest chooses");
            r.go(1000);
            want(r.opened == 1 && r.out.size == 0.f && !r.out.sticks, "still held: it does not come up again");
            r.in.held = false, r.go(100), r.in.held = true, r.go(100);
            want(r.opened == 2 && r.choices == 1, "let go and held: up again");
        }
        {
            Run r(8, step);
            r.in.held = true, r.go(300), r.in.held = false, r.go(100);
            want(r.why == W::kKept && r.chosen == -1, "let go with nothing pointed at: nothing chosen");
        }
        {
            Run r(14, step);
            r.in.held = true, r.go(200), r.stick(180, 0.9f), r.go(200), r.in.held = false, r.go(60);
            want(r.chosen == 7 && r.why == W::kChosen, "let go while pointing: chosen");
            want(r.out.sticks, "the stick still pushed is the wheel's");
            r.go(400);
            want(r.out.sticks && r.out.size == 0.f, "until it rests");
            r.stick(0, 0), r.go(50);
            want(!r.out.sticks, "then the game's");
        }
        {
            Run r(8, step);
            r.stick(90, 1), r.go(100), r.in.held = true, r.go(500);
            want(r.out.up && r.out.lit == -1, "a stick already pushed points at nothing");
            r.stick(0, 0), r.go(200);
            want(r.out.up && r.choices == 0, "its first rest chooses nothing");
            r.stick(270, 1), r.go(150), r.stick(0, 0), r.go(150);
            want(r.chosen == 6, "then it does");
        }
        {
            Run r(8, step);
            r.stick(90, 1), r.go(100), r.in.held = true, r.go(200), r.stick(200, 1), r.go(200);
            want(r.out.lit == 4, "or it clearly goes another way");
        }
        {
            Run r(8, step);
            r.in.held = true, r.go(300);
            for (int i = 0; i < 40; i++) r.stick(float(i * 77 % 360), 0.2f + 0.2f * float(i % 2)), r.go(step);
            want(r.out.up && r.choices == 0 && r.out.lit == -1, "a stick that trembles: nothing");
            r.in.hurt = true, r.go(step), r.in.hurt = false;
            want(r.why == W::kHurt && r.chosen == -1 && !r.out.up, "hit: closed, nothing chosen");
            r.go(60);
            want(r.out.size == 0.f, "in 50 ms");
            r.go(500);
            want(r.opened == 1, "and not up again while held");
        }
        {
            Run r(8, step);
            r.in.held = true, r.go(300), r.stick(90, 1), r.go(200), r.in.hurt = true, r.stick(0, 0), r.go(step);
            want(r.why == W::kHurt && r.choices == 0, "hit as the stick comes back: nothing chosen");
        }
        {
            Run r(8, step);
            r.in.held = true, r.go(300), r.stick(90, 1), r.go(200), r.in.may = false, r.in.held = false, r.go(step);
            want(r.why == W::kEnded && r.choices == 0, "the place ends it: nothing chosen, whatever else happens");
        }
        {
            Run r(8, step);
            r.in.may_take = ~(1u << 2);
            r.in.held = true, r.go(300), r.stick(90, 1), r.go(200), r.stick(0, 0), r.go(200);
            want(r.out.up && r.choices == 0 && r.out.lit == -1, "one he may not have: not taken, it stays up");
            r.stick(90, 1), r.go(200), r.in.held = false, r.go(step);
            want(r.why == W::kKept && r.choices == 0, "nor as the button is let go");
        }
    }
    {
        Run r(8, 8);
        r.in.held = true, r.go(300), r.stick(45, 1), r.go(100);
        const int lit = r.out.lit;
        for (int i = 0; i < 60; i++) r.stick(67.5f + float(i % 2 ? 4 : -4), 1), r.go(8);
        want(lit == 1 && r.out.lit == 1 && r.moved == 1, "trembling on the edge of two: the first one keeps it");
        r.stick(80, 1), r.go(50);
        want(r.out.lit == 2, "well over it: the other");
    }
    {
        Run r(8, 16);
        r.in.held = true, r.go(300), r.stick(90, 1), r.go(32), r.stick(0, 0), r.go(200);
        want(r.choices == 0 && r.out.up && r.out.lit == -1, "a touch: no choice");
    }
    {  // the mouse
        Run r(8, 16);
        r.in.pointer = true, r.in.held = true, r.go(300), r.stick(135, 1), r.go(100), r.stick(135, 0.1f), r.go(300);
        want(r.out.up && r.out.lit == 3, "the mouse back in the middle: still pointed at");
        r.in.held = false, r.go(32);
        want(r.chosen == 3, "the key let go chooses");
    }
    {
        Run r(5, 16);
        r.in.now = 3, r.in.held = true, r.go(300), r.in.step = 1, r.go(16);
        want(r.out.lit == 4, "the next one from the one he has");
        r.in.step = 1, r.go(16);
        want(r.out.lit == 0, "round");
        r.in.step = -1, r.go(16), r.in.take = true, r.go(16);
        want(r.chosen == 4 && !r.out.up, "back, and taken");
    }
    {
        Run r(1, 16);
        r.in.held = true, r.go(200), r.stick(211, 1), r.go(100), r.stick(0, 0), r.go(100);
        want(r.chosen == 0, "one alone: any way");
        Run z(0, 16);
        z.in.held = true, z.go(300);
        want(z.opened == 0, "none: it does not come up");
    }
    for (int n = 1; n <= 14; n++)
        for (int i = 0; i < n; i++) {
            Run r(n, 16);
            r.in.held = true, r.go(200), r.stick(W::middle(i, n) * 180 / W::kPi + (n > 1 ? 80.f / float(n) : 0), 1),
            r.go(100), r.in.held = false, r.go(16);
            if (r.chosen != i) want(false, "each of its places can be chosen"), i = n, n = 99;
        }
    // anything at all: size and state stay sane, nothing chosen but what may be, one choice for each time it came up
    srand(5);
    Run r(9, 16);
    bool good = true;
    int ups = 0;
    for (long i = 0; i < 3000000 && good; i++) {
        if (rand() % 12 == 0) r.in.held = !r.in.held;
        if (rand() % 50 == 0) r.in.may = rand() % 4 != 0;
        r.in.hurt = rand() % 90 == 0;
        if (rand() % 6 == 0) r.stick(float(rand() % 360), float(rand() % 101) / 100);
        if (rand() % 70 == 0) r.in.count = rand() % 15, r.in.may_take = unsigned(rand()) | unsigned(rand()) << 15;
        if (rand() % 90 == 0) r.in.pointer = rand() & 1;
        r.in.step = rand() % 60 == 0 ? (rand() & 1 ? 1 : -1) : 0, r.in.take = rand() % 80 == 0;
        r.in.ms += unsigned(rand() % 45);
        const auto o = r.w.update(r.in);
        ups += o.opened;
        if (o.size < 0 || o.size > 1) good = false;
        if (o.chosen >= 0 && (o.chosen >= r.in.count || !(r.in.may_take >> o.chosen & 1) || r.in.hurt || !r.in.may))
            good = false;
        if (o.up && (!r.in.may || (!o.sticks))) good = false;
        if (o.up && !r.in.held) good = false;
        if (o.lit >= std::max(r.in.count, 1) && o.up) good = false;
    }
    want(good && ups > 1000, "random");
    printf("%d checks, %d fail\n", done, bad);
    return bad != 0;
}
