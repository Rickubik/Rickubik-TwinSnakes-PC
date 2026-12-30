// The versions a cutscene of the remake can play in, as the player is told of them: by the year. "Original" and "vanilla"
// said nothing, with the PlayStation's game of 1998 before The Twin Snakes of 2004.
//
// The numbers are the settings file's (exaggerated_scenes, scene_modes), the saves' and the pack's, and are never put in
// another order: what is here is only how they are called, and listed one after the other in GAME > CINEMATICS and by Y in
// the DEMO THEATER (pure: tests/scene-versions).
#pragma once

#include <initializer_list>

namespace rt {

enum SceneMode : int { kSceneVanilla, kSceneReduced, kScenePs1, kSceneCustom };  // (the values of exaggerated_scenes)

struct SceneVersions {
    int way[4] = {}, n = 0;
    // where a mode stands in the list; -1: not in it
    constexpr int at(int mode) const {
        for (int i = 0; i < n; i++)
            if (way[i] == mode) return i;
        return -1;
    }
    // the next one round (Y); after one that is not in the list, or several at once, the first
    constexpr int after(int mode) const { return n ? way[(at(mode) + 1) % n] : mode; }
};

// Those there are here, in the order they are shown in. The game's own is always there; held: the one chosen, listed even
// where it is not to be had (a pack taken away), so that to look at the list changes nothing
constexpr SceneVersions sceneVersions(bool reduced, bool ps1, bool custom = false, int held = kSceneVanilla) {
    SceneVersions v;
    for (const int mode : {int(kScenePs1), int(kSceneVanilla), int(kSceneReduced), int(kSceneCustom)})
        if (mode == kSceneVanilla || mode == held || (mode == kSceneReduced && reduced) || (mode == kScenePs1 && ps1) ||
            (mode == kSceneCustom && custom))
            v.way[v.n++] = mode;
    return v;
}

// its name, a key of lang.h (kSceneCustom: the caller's own word, each scene its own or not all of them the same)
constexpr const char* sceneVersionName(int mode) {
    return mode == kScenePs1 ? "1998" : mode == kSceneReduced ? "2004 (Reduced)" : "2004";
}

}  // namespace rt
