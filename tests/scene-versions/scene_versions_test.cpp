// clang++ -std=c++20 -I game/src/runtime tests/scene-versions/scene_versions_test.cpp
#include "scene_versions.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <set>
#include <string>

using namespace rt;

static int bad = 0, done = 0;
static void want(bool is, const char* what, int a = 0, int b = 0) {
    done++;
    if (!is) bad++, printf("FAILS: %s (%d, %d)\n", what, a, b);
}
static bool list(const SceneVersions& v, std::initializer_list<int> l) {
    int i = 0;
    for (const int m : l)
        if (i >= v.n || v.way[i++] != m) return false;
    return i == v.n;
}

int main() {
    // the numbers are in the players' settings files and in the pack: never another
    want(kSceneVanilla == 0 && kSceneReduced == 1 && kScenePs1 == 2 && kSceneCustom == 3, "the numbers of the file");
    want(!strcmp(sceneVersionName(0), "2004"), "0 is The Twin Snakes' own");
    want(!strcmp(sceneVersionName(1), "2004 (Reduced)"), "1 is that, shorter");
    want(!strcmp(sceneVersionName(2), "1998"), "2 is the one made again");

    want(list(sceneVersions(true, true), {2, 0, 1}), "1998, 2004, 2004 (Reduced)");
    want(list(sceneVersions(true, true, true), {2, 0, 1, 3}), "and each its own, last");
    want(list(sceneVersions(true, false), {0, 1}), "no pack");
    want(list(sceneVersions(false, true), {2, 0}), "nothing to leave out");
    want(list(sceneVersions(false, false), {0}), "a scene with no other version");
    want(list(sceneVersions(false, false, false, 2), {2, 0}), "the pack taken away: what was chosen is still shown");
    want(list(sceneVersions(false, false, false, 1), {0, 1}), "the same, the short one");

    for (int bits = 0; bits < 8; bits++)
        for (int held = 0; held < 4; held++) {
            const SceneVersions v = sceneVersions(bits & 1, bits & 2, bits & 4, held);
            want(v.at(held) >= 0, "the one chosen is in the list", bits, held);
            want(v.at(kSceneVanilla) >= 0, "the game's own always is", bits, held);
            std::set<int> seen;
            int m = held;
            for (int i = 0; i < v.n; i++) seen.insert(m), m = v.after(m);
            want(int(seen.size()) == v.n && m == held, "Y goes through all of them and back", bits, held);
            for (int i = 0; i < v.n; i++) {
                want(v.at(v.way[i]) == i, "each once", bits, held);
                want(v.after(v.way[i]) == v.way[(i + 1) % v.n], "in the order shown", bits, held);
            }
            want(v.at(4) == -1 && v.at(-1) == -1, "no other number", bits, held);
        }
    const SceneVersions all = sceneVersions(true, true);
    want(all.after(kSceneVanilla) == kSceneReduced && all.after(kSceneReduced) == kScenePs1, "Y from 2004");
    want(all.after(kSceneCustom) == kScenePs1, "Y from a mix: the first");
    want(sceneVersions(false, false).after(kSceneVanilla) == kSceneVanilla, "Y where there is one: that one");
    printf("%d of %d\n", done - bad, done);
    return bad != 0;
}
