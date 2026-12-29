// When a picture's 3D scene is complete (game/src/runtime/gfx/scene_end.h): pictures as runs of draws, W of the world and F
// flat, with the HUD's first flat draw marked; what goes under the HUD must be told at that one.
//   cl /std:c++20 /I game/src/runtime/gfx tests/scene-end/scene_end_test.cpp
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "scene_end.h"

using rt::gfx::SceneEnd;

namespace {

int failures = 0, checks = 0;
void check(bool ok, const std::string& what) {
    checks++;
    if (ok) return;
    failures++;
    if (failures < 20) printf("FAIL %s\n", what.c_str());
}

struct Run {
    unsigned world, flat;  // so many of the world's, then so many flat ones
};
using Pass = std::vector<Run>;
constexpr int kAtTheCopy = -1, kNever = -2;

// the run of flat draws (from 0) at which the scene was said to be complete, or at the copy, or never
int drawn(SceneEnd& s, const Pass& p, unsigned least = 20) {
    int at = kNever;
    for (size_t i = 0; i < p.size(); i++) {
        for (unsigned n = 0; n < p[i].world; n++) s.world();
        for (unsigned n = 0; n < p[i].flat; n++) {
            s.flat();
            if (at == kNever && s.complete(least)) at = int(i);
        }
    }
    if (at == kNever && s.drawn() >= least) at = kAtTheCopy;
    s.copied();
    return at;
}
int picture(SceneEnd& s, const Pass& p) {
    const int at = drawn(s, p);
    s.frameEnd();
    return at;
}

void cases() {
    SceneEnd s;
    check(picture(s, {{100, 5}}) == 0, "the first picture of all, nothing before it");
    check(picture(s, {{100, 5}}) == 0, "the same again");
    const Pass sky{{50, 2}, {50, 5}};
    picture(s, sky);
    for (int i = 0; i < 3; i++) check(picture(s, sky) == 1, "flat draws in the middle of the scene are not the HUD");
    check(picture(s, {{50, 2}, {40, 5}}) == 1, "a part of the world gone: still at the HUD");
    check(picture(s, {{50, 2}, {41, 5}}) == 1, "and in the picture after");
    check(picture(s, {{30, 2}, {10, 5}}) == 1, "more than half of it gone");
    check(picture(s, {{50, 2}, {50, 5}}) == 0, "(back at once: its first half is all there was before)");
    check(picture(s, sky) == 1, "and then right again");

    SceneEnd items;  // (a HUD with a few things of the world's kind in it)
    const Pass hud{{100, 3}, {2, 3}, {2, 3}};
    picture(items, hud);
    check(picture(items, hud) == 0, "a HUD with models in it: before all of it");
    check(picture(items, {{60, 3}, {2, 3}, {2, 3}}) == 0, "and with a part of the world gone");

    SceneEnd halves;  // (the top half of the picture has another count than the bottom one)
    const Pass top{{30, 1}, {30, 4}}, bottom{{200, 1}, {40, 4}};
    for (int i = 0; i < 4; i++) {
        const int a = drawn(halves, top), b = drawn(halves, bottom);
        halves.frameEnd();
        check(i == 0 || (a == 1 && b == 1), "two halves, each as its own before");
    }
    check(drawn(halves, {{30, 1}, {20, 4}}) == 1 && drawn(halves, {{200, 1}, {9, 4}}) == 1, "and with less in both");

    SceneEnd few;
    check(picture(few, {{19, 5}}) == kNever, "a few of the world's draws are not a scene");
    check(drawn(few, {{6, 5}}, 4) == 0, "unless as few will do");
    SceneEnd none;
    picture(none, {{100, 5}});
    check(picture(none, {{100, 0}}) == kAtTheCopy, "no HUD: at the copy");
    check(picture(none, {{100, 5}}) == 0, "and at the HUD once there is one");
    SceneEnd cut;
    picture(cut, {{300, 5}});
    check(picture(cut, {{40, 5}}) == kAtTheCopy, "another place, a sixth of the draws: not known before the copy");
    check(picture(cut, {{40, 5}}) == 0, "and known in the next");
    SceneEnd many;
    Pass long_(100, {3, 1});
    picture(many, long_);
    check(picture(many, long_) >= 60, "more runs than are kept");
}

// a scene of a few parts, some of them out of view for a picture or more: never over the HUD, never before half the world
void random() {
    std::mt19937 r(5);
    auto in = [&](int a, int b) { return int(a + r() % unsigned(b - a + 1)); };
    for (int scene = 0; scene < 400; scene++) {
        const int parts = in(1, 5);
        std::vector<int> size(parts);
        for (int& x : size) x = in(12, 90);
        SceneEnd s;
        for (int i = 0; i < 60; i++) {
            Pass p;
            int all = 0;
            for (int k = 0; k < parts; k++) {
                // (each part loses up to a third for a picture: what the camera turned from)
                const int now = size[k] - (in(0, 3) ? 0 : in(0, size[k] / 3));
                p.push_back({unsigned(now), k + 1 < parts ? 1u : 6u});
                all += now;
            }
            if (all < 20) continue;
            const int at = picture(s, p);
            check(i == 0 || at != kAtTheCopy,
                  "over the HUD in scene " + std::to_string(scene) + ", picture " + std::to_string(i));
        }
    }
}

}  // namespace

int main() {
    cases();
    random();
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
