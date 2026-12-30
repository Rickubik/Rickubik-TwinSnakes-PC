// clang++ -std=c++20 -I game/src/runtime tests/tape-look/tape_look_test.cpp
#include "gfx/tape_look.h"

#include <cstdio>
#include <initializer_list>

using namespace rt::gfx;

static int bad = 0, done = 0;
static void want(bool ok, const char* what) {
    done++;
    if (!ok) bad++, printf("FAILS: %s\n", what);
}

// the flat draws of the briefing, in their order, as the game sends them
static TapeDraw flat(bool lines, uint32_t count, uint32_t wide, uint32_t tall, uint32_t format) {
    TapeDraw d;
    d.lines = lines, d.quads = !lines, d.count = count, d.wide = wide, d.tall = tall, d.format = format;
    d.x0 = -1, d.x1 = 1, d.y0 = -1, d.y1 = 1;
    return d;
}
static TapeDraw coloured(TapeDraw d, bool black, float y0, float y1) {
    d.coloured = true, d.black = black, d.y0 = y0, d.y1 = y1;
    return d;
}
static TapeDraw at(TapeDraw d, float x0, float x1, float y0, float y1) {
    d.x0 = x0, d.x1 = x1, d.y0 = y0, d.y1 = y1;
    return d;
}

static const TapeDraw kPicture = flat(false, 4, 512, 448, 1), kTorn = flat(true, 224, 512, 448, 1),
                      kBand = coloured(flat(false, 4, 8, 8, 6), false, .2f, .35f),
                      kLine = coloured(flat(true, 2, 8, 8, 6), true, .2f, .2f),
                      kRows = coloured(flat(true, 224, 8, 8, 6), true, -1, 1),
                      kBars = coloured(flat(false, 8, 0, 0, 0), true, -1, 1),
                      kTime = at(flat(false, 4, 320, 42, 8), -.9f, -.2f, .7f, .8f),
                      kWords = at(flat(false, 4, 504, 80, 0), -.8f, .8f, -.95f, -.7f);

static void aBriefing(TapeLook& look) {
    look.frame();
    want(!look.mark(kPicture), "the picture itself stays");
    want(look.mark(kTorn), "lines out of their place");
    want(look.mark(kBand), "the band");
    want(look.mark(kLine), "the black line");
    want(look.mark(kRows), "the black rows");
    want(!look.mark(kTime), "the time stays");
    want(look.mark(kBars), "the bars");
    want(!look.mark(kWords), "the words stay");
}

int main() {
    TapeLook look;
    aBriefing(look), aBriefing(look);
    // a picture of the same place without the tape's own copy (a menu, a fade): nothing of it is touched
    look.frame();
    for (const TapeDraw& d : {kTorn, kBand, kLine, kRows, kBars, kTime, kWords})
        want(!look.mark(d), "nothing before the tape's picture is up");
    // the copy counts only as it is put up: the whole screen, one quad, grey
    for (int i = 0; i < 6; i++) {
        look.frame();
        TapeDraw d = kPicture;
        if (i == 0) d.format = 6;
        if (i == 1) d.wide = 256;
        if (i == 2) d.tall = 224;
        if (i == 3) d.x1 = .5f;
        if (i == 4) d.y0 = -.5f;
        if (i == 5) d.count = 8;
        want(!look.mark(d) && !look.mark(kRows), "another picture is not the tape's");
    }
    // over the tape's picture, what is not a mark of it
    look.frame(), look.mark(kPicture);
    want(!look.mark(at(kLine, -.5f, .5f, .2f, .2f)), "a line of a drawing");
    want(!look.mark(coloured(flat(false, 4, 0, 0, 0), true, -1, 1)), "a fade to black");
    want(!look.mark(coloured(flat(false, 4, 8, 8, 6), true, -1, 1)), "a fade with the same texture");
    want(!look.mark(coloured(flat(false, 8, 0, 0, 0), false, -1, 1)), "two quads of a colour");
    want(!look.mark(coloured(flat(false, 8, 0, 0, 0), true, -1, 0)), "two black quads of one half");
    want(!look.mark(flat(false, 8, 0, 0, 0)), "two quads with no colour of their own");
    want(!look.mark(flat(false, 4, 504, 80, 0)), "words as wide as the screen");
    want(!look.mark(at(flat(false, 4, 8, 8, 6), -1, 1, .2f, .35f)), "a strip with no colour of its own");
    TapeDraw strip = kRows;
    strip.lines = false;
    want(!look.mark(strip), "neither lines nor quads");
    want(!look.mark(kPicture) && look.mark(kRows), "the picture twice: the same");
    look.frame();
    want(!look.mark(kRows), "the next picture begins without it");
    printf("%d checks, %d failed\n", done, bad);
    return bad != 0;
}
