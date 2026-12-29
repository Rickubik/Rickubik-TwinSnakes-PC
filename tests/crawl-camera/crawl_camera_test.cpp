// cl /std:c++20 /EHsc /I game/src/runtime tests/crawl-camera/crawl_camera_test.cpp
#include "crawl_camera.h"

#include <cstdio>

using rt::CrawlCamera;
static int bad = 0, done = 0;
static void want(bool is, bool should, const char* what) {
    done++;
    if (is != should) bad++, printf("FAILS: %s\n", what);
}

int main() {
    using In = CrawlCamera::In;
    const In open{true, false, false, -1.f}, roomy{true, true, true, 1900.f}, tight{true, true, true, 500.f};
    {
        CrawlCamera c;
        want(c.update({false, true, true, 1900.f}), false, "off: the game's");
        want(c.update({false, false, false, -1.f}), false, "off, in the open");
    }
    {
        CrawlCamera c;
        want(c.update(open), true, "in the open: nothing to give");
        for (int i = 0; i < 400; i++) want(c.update(roomy), true, "room behind him, for as long as it takes");
        for (int i = 0; i < 15; i++) want(c.update(tight), true, "a bend, for a quarter of a second");
        want(c.update(roomy), true, "past it");
        for (int i = 0; i < CrawlCamera::kPatience - 1; i++)
            want(c.update(tight), true, "the next bend counts from nothing");
        want(c.update(tight), false, "no room: the game's");
        for (int i = 0; i < 400; i++) want(c.update(i & 32 ? roomy : tight), false, "and it stays the game's");
        want(c.given(), true, "given");
        for (int i = 0; i < CrawlCamera::kOut - 1; i++) want(c.update(open), false, "just out of it");
        want(c.update(roomy), false, "and back in: still the game's");
        for (int i = 0; i < CrawlCamera::kOut - 1; i++) want(c.update(open), false, "out again");
        want(c.update(open), true, "out for good: the player's again");
        want(c.update(roomy), true, "the next duct is asked anew");
    }
    {  // before him, his head and arms are in the way: what is enough beside him is not
        want(CrawlCamera::look(900.f, 1500.f, 1.f).turn, true, "turned from his face");
        want(CrawlCamera::look(900.f, 300.f, 1.f).behind < CrawlCamera::kEnough, true, "no room on either side");
        want(CrawlCamera::look(900.f, 1500.f, -1.f).turn, false, "over his legs it is enough");
        want(CrawlCamera::look(1900.f, 1900.f, 1.f).turn, false, "and far enough before him too");
    }
    {  // nearer than his own length: given up three times as soon
        CrawlCamera c;
        const In inside{true, true, true, 200.f};
        for (int i = 0; i < CrawlCamera::kPatience / 3 - 1; i++)
            want(c.update(inside), true, "inside him, for a moment");
        want(c.update(inside), false, "and no longer");
    }
    {  // across a duct: the wall is behind the camera, the way he came behind him
        const auto across = CrawlCamera::look(400.f, 1900.f, 0.f);
        want(across.turn, true, "turned to the way he came");
        want(across.behind >= CrawlCamera::kEnough, true, "and there is room for it");
        want(CrawlCamera::look(1900.f, 300.f, 0.f).turn, false, "it has room where the player holds it: left there");
        want(CrawlCamera::look(1900.f, 300.f, 0.f).behind == 1900.f, true, "with that much of it");
        want(CrawlCamera::look(400.f, 420.f, 0.f).turn, false, "no better behind him");
        want(CrawlCamera::look(400.f, 420.f, 0.f).behind < CrawlCamera::kEnough, true, "and no room");
        want(CrawlCamera::look(CrawlCamera::kEnough, 1900.f, 0.f).turn, false, "just enough");
    }
    {  // where it is not measured (the game's has the picture) it says nothing against it
        CrawlCamera c;
        for (int i = 0; i < 100; i++) want(c.update({true, true, false, -1.f}), true, "not measured");
        for (int i = 0; i < 100; i++) want(c.update({true, false, true, CrawlCamera::kEnough}), true, "just enough");
        for (int i = 0; i < CrawlCamera::kPatience; i++) c.update({true, false, true, 100.f});
        want(c.given(), true, "too low to stand and no room: given as in a duct");
        c.forget();
        want(c.update(roomy), true, "a state loaded: from nothing");
    }
    {  // the switch in the middle
        CrawlCamera c;
        want(c.update({false, true, true, 1900.f}), false, "off");
        want(c.update(roomy), true, "on: at once");
        want(c.update({false, true, true, 1900.f}), false, "off: at once");
        for (int i = 0; i < CrawlCamera::kPatience; i++) c.update({false, true, true, 100.f});
        want(c.update(roomy), false, "given while it was off is given");
    }
    printf("%d checks, %d bad\n", done, bad);
    return bad ? 1 : 0;
}
