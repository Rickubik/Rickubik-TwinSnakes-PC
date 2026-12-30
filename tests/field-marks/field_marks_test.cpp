// clang++ -std=c++20 -I game/src/runtime tests/field-marks/field_marks_test.cpp
#include "field_colours.h"
#include "mine_marks.h"
#include "pickup_look.h"

#include <cstdio>
#include <cstring>
#include <iterator>

using namespace rt;

static int bad = 0, done = 0;
static void want(bool ok, const char* what, float is = 0) {
    done++;
    if (!ok) bad++, printf("FAILS: %s (%g)\n", what, double(is));
}

static void opacity() {
    for (const float base : {.03f, .05f, .16f, .20f, .37f, .45f, .6f, .7f, .75f, .9f, 1.f}) {
        want(fieldAlpha(base, 0) == 0, "0: nothing of it", base);
        want(fieldAlpha(base, -5) == 0, "below 0", base);
        want(std::fabs(fieldAlpha(base, kFieldOpacity) - std::min(base, .995f)) < 1e-4f, "as it comes", base);
        for (int p = 5; p <= 100; p += 5) {
            want(fieldAlpha(base, p) > fieldAlpha(base, p - 5) || base > .8f, "more is more", float(p));
            want(fieldAlpha(base, p) >= fieldAlpha(base, p - 5) && fieldAlpha(base, p) <= 1, "never over 1", float(p));
        }
        want(fieldAlpha(base, 400) == fieldAlpha(base, 100), "over 100", base);
    }
    want(fieldAlpha(0, 100) == 0, "what is not there at all does not come with it");
    want(fieldAlpha(.37f, 100) > .75f, "a camera with him in sight, at its strongest", fieldAlpha(.37f, 100));
    want(fieldAlpha(.75f, 100) > .98f, "an edge at 100", fieldAlpha(.75f, 100));
    want(fieldAlpha(.37f, 50) > .5f && fieldAlpha(.37f, 50) < .6f, "half way", fieldAlpha(.37f, 50));
}

static void colours() {
    const char* const words[] = {"red", "yellow", "green", "blue", "white"};
    want(int(std::size(kFieldTints)) == kFieldColours && int(std::size(kFieldColourWords)) == kFieldColours &&
             int(std::size(kFieldColourNames)) == kFieldColours,
         "five of each");
    for (int i = 0; i < kFieldColours; i++) {
        want(!strcmp(kFieldColourWords[i], words[i]), words[i]);
        want(strlen(kFieldColourNames[i]) == strlen(words[i]), "its name in the menu", float(i));
        const FieldTint t = fieldTint(i), d = fieldDeeper(t, .4f), p = fieldPaler(t, .5f);
        for (const float v : {t.r, t.g, t.b, d.r, d.g, d.b, p.r, p.g, p.b}) want(v >= 0 && v <= 1, "a colour", v);
        want(d.r <= t.r && d.g <= t.g && d.b <= t.b, "deeper", float(i));
        want(p.r >= t.r && p.g >= t.g && p.b >= t.b, "paler", float(i));
        for (int k = 0; k < i; k++) {
            const FieldTint o = fieldTint(k);
            want(std::fabs(o.r - t.r) + std::fabs(o.g - t.g) + std::fabs(o.b - t.b) > .5f, "told from each other",
                 float(i * 10 + k));
        }
    }
    const FieldTint red = fieldTint(0), yellow = fieldTint(1), green = fieldTint(2), blue = fieldTint(3);
    want(red.r > .9f && red.g < .3f && red.b < .3f, "red");
    want(yellow.r > .9f && yellow.g > .7f && yellow.b < .4f, "yellow");
    want(green.g > .9f && green.r < .4f && green.b < .5f, "green");
    want(blue.b > .9f && blue.r < .4f && blue.g < .6f, "blue");
    want(fieldTint(4).r + fieldTint(4).g + fieldTint(4).b == 3, "white");
    want(fieldTint(-3).g == red.g && fieldTint(77).g == 1, "a number that is none of them");
}

static void mines() {
    want(mineOfHis(1, 0, 0), "one of his");
    want(mineOfHis(1, -3, 0), "shot at, about to go off");
    want(!mineOfHis(2, 0, 0), "the map's own");
    want(!mineOfHis(3, 0, 0), "neither one nor the other");
    want(!mineOfHis(0, 0, 0), "nothing yet");
    want(!mineOfHis(0x101, 60, 0), "going off");
    want(!mineOfHis(0x101, 0, 0), "gone off");
    want(!mineOfHis(0x201, 0, 0), "taken back");
    want(!mineOfHis(1, 60, 0), "its last frames");
    want(!mineOfHis(1, 0, 1), "the game wants it gone");
    want(!mineOfHis(1, 0, 2), "not there just now");
    want(mineOfHis(1, 0, 4) && mineOfHis(0x401, 0, 8), "other marks of it");
}

static void pickups() {
    want(pickupLift(166, 900, 1) == 332, "a ration in the open: by its own height", pickupLift(166, 900, 1));
    want(pickupLift(166, 900, 0) == 0 && pickupLift(166, 900, -1) == 0, "not at all");
    for (const float half : {0.f, 60.f, 166.f, 176.f, 400.f})
        for (const float room : {-50.f, 0.f, 100.f, 206.f, 210.f, 300.f, 500.f, 900.f})
            for (const float by : {.5f, 1.f, 1.5f}) {
                const float up = pickupLift(half, room, by);
                want(up >= 0, "never lower than the game has it", up);
                want(up == 0 || up + half < room, "its top under what is over it", up);
                want(up <= pickupLift(half, room, by + .5f), "more is no less", up);
            }
    want(pickupGlow(0) == 0 && std::fabs(pickupGlow(kPickupBeat / 2) - kPickupGlow) < .01f,
         "from nothing to all of it");
    want(kPickupBeat >= 1.5 && kPickupBeat <= 2.5, "slowly");
    float most = 0;
    for (int i = 0; i < 2000; i++) {
        const float a = pickupGlow(i / 60.), b = pickupGlow((i + 1) / 60.);
        want(a >= 0 && a <= kPickupGlow, "no more than that", a);
        most = std::max(most, std::fabs(a - b));
    }
    want(most < 4, "no blinking: a little each picture", most);
}

int main() {
    pickups();
    opacity();
    colours();
    mines();
    printf("%d of %d\n", done - bad, done);
    return bad != 0;
}
