// The pause of a VR mission (vr/vr_core.cpp keeps it): PAUSE and the disc's three rows over the picture standing still, in
// the look of the missions' other windows (vr_canvas.h).
#include "../runtime.h"
#include "../settings.h"
#include "../vr/vr.h"
#include "lang.h"
#include "vr_canvas.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>

namespace rt::gfx {
using namespace vrui;
namespace {
struct Row {
    const char *en, *key;  // the key in the languages' table: the same words are said otherwise elsewhere
};
constexpr Row kRows[3] = {{"CONTINUE", "CONTINUE (VR MISSION)"}, {"RETRY", "RETRY (VR MISSION)"}, {"EXIT", "EXIT (VR MISSION)"}};
float s_open = 0, s_bar = 0;
u64 s_last = 0;
}  // namespace

// menu_letters.cpp, each frame, under the port's own windows
void vrPauseDraw() {
    const vr::PauseLook look = vr::pauseLook();
    const u64 t = SDL_GetTicks();
    const float dt = s_last ? std::min(100.f, float(t - s_last)) : 0;
    s_last = t;
    if (!look.on) {  // (gone at once: the picture moves again)
        s_open = 0;
        return;
    }
    if (s_open <= 0) s_bar = float(look.row);
    s_open = std::min(1.f, s_open + dt / 160);
    s_bar += (float(look.row) - s_bar) * std::min(1.f, dt / 55);
    Canvas c = canvas();
    const ImVec2 all = ImGui::GetIO().DisplaySize;
    c.dl->AddRectFilled(ImVec2(0, 0), all, IM_COL32(0, 0, 0, int(90 * s_open)));  // (the disc's takes a little of the light away)
    const float x0 = 640, x1 = 1280, y0 = 372, y1 = 708, words = ease(.4f, 1, s_open), step = 66, y = y0 + 122;
    c.all = std::min(1.f, .3f + s_open);
    panel(c, x0, y0, x1, y1, kGreen, ease(0, 1, s_open));
    c.text(lang::t("PAUSE"), 960, y0 + 54, 54, kGold, words);
    c.fade(x0 + 50, y0 + 97, 960, y0 + 99, kGreen, 0, .9f * words), c.fade(960, y0 + 97, x1 - 50, y0 + 99, kGreen, .9f * words, 0);
    const float by = y + (s_bar + .5f) * step;
    c.fade(x0 + 60, by - 27, 960, by + 27, kLine, 0, .32f * words), c.fade(960, by - 27, x1 - 60, by + 27, kLine, .32f * words, 0);
    c.fade(x0 + 60, by - 28, 960, by - 26, kGreen, 0, .8f * words), c.fade(960, by - 28, x1 - 60, by - 26, kGreen, .8f * words, 0);
    c.fade(x0 + 60, by + 26, 960, by + 28, kGreen, 0, .8f * words), c.fade(960, by + 26, x1 - 60, by + 28, kGreen, .8f * words, 0);
    const bool english = settings::languageNow() == "en";
    for (int i = 0; i < 3; i++) {
        const std::string s = english ? kRows[i].en : lang::t(kRows[i].key);
        const float size = std::min(42.f, 42 * (x1 - x0 - 120) / std::max(1.f, c.width(s, 42)));
        c.text(s, 960, y + (float(i) + .5f) * step, size, i == look.row ? kGreen : kGrey, words);
    }
}

}  // namespace rt::gfx
