// clang++ -std=c++20 -I game/src/runtime tests/own-view/own_view_test.cpp
#include "own_view.h"

#include <cstdio>

static int bad = 0, done = 0;
static void want(bool ok, const char* what) {
    done++;
    if (!ok) bad++, printf("FAILS: %s\n", what);
}

int main() {
    using rt::ownView;
    // the words as read in play: standing on the dock, and lying under its box
    want(!ownView(0, 0x00000000, false), "on his feet");
    want(ownView(1, 0x06000001, false), "on his feet, the button held");
    want(!ownView(1, 0x00000022, true), "crawling under the box: the stick crawls");
    want(ownView(1, 0x06000023, true), "under the box, the button held: the stick looks");
    want(!ownView(0, 0x00000022, false), "crawling in the open");
    want(!ownView(0, 0x06000023, true), "the game does not show his view");
    want(ownView(1, 0x00000800, false), "through a weapon's sight: as it was");
    want(!ownView(2, 0x06000001, false), "another number");
    printf("%d checks, %d failed\n", done, bad);
    return bad != 0;
}
