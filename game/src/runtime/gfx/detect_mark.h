// The mark of who is noticing Snake (detect_mark.cpp): told by the guards' own sight (guards.cpp), drawn over the picture
#pragma once

#include "../ctx.h"

struct ImDrawList;
struct ImVec2;

namespace rt::gfx {
// each time a guard looks for him: which one (his senses), the way from Snake to him on the ground, the game's answer (0 no,
// 1 a wall between, 2 he wonders, 3 seen), how sure he is (0 to 1; below 0: not known) and how far, in ranges of his sight
void detectNote(u32 who, float dx, float dz, int answer, float sure, float far);
// the mark itself: `angle` from straight up, with the clock; `strong` and `red` 0 to 1; `k` its size (1: at 1080 lines)
void detectArc(ImDrawList* dl, const ImVec2& middle, float radius, float angle, float strong, float red, float k);
void detectDraw();  // menu_letters.cpp, each frame
}  // namespace rt::gfx
