// The pause of a VR mission (vr/vr_core.cpp keeps it): PAUSE and the disc's three rows over the picture standing still, in
// the look of the missions' other windows. In the middle of the window, 640x480 as high as it.
#include "../runtime.h"
#include "../settings.h"
#include "../vr/vr.h"
#include "lang.h"

#include <imgui.h>

#include <algorithm>

namespace rt::gfx {
void* menuFontHandle();  // menu.cpp

namespace {
constexpr ImU32 kLine = IM_COL32(90, 200, 150, 255), kGreen = IM_COL32(150, 255, 190, 255), kGold = IM_COL32(255, 210, 90, 255),
                kWhite = IM_COL32(235, 245, 240, 255), kPanel = IM_COL32(0, 24, 20, 200), kBar = IM_COL32(90, 255, 190, 60);
struct Row {
    const char *en, *key;  // the key in the languages' table: the same words are said otherwise elsewhere
};
constexpr Row kRows[3] = {{"CONTINUE", "CONTINUE (VR MISSION)"}, {"RETRY", "RETRY (VR MISSION)"}, {"EXIT", "EXIT (VR MISSION)"}};
}  // namespace

// menu_letters.cpp, each frame, under the port's own windows
void vrPauseDraw() {
    const vr::PauseLook look = vr::pauseLook();
    if (!look.on) return;
    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    ImFont* font = static_cast<ImFont*>(menuFontHandle());
    if (!font) font = ImGui::GetFont();
    const float k = std::min(io.DisplaySize.x / 640, io.DisplaySize.y / 480), cx = io.DisplaySize.x / 2, cy = io.DisplaySize.y / 2;
    const auto at = [&](float x, float y) { return ImVec2(cx + x * k, cy + y * k); };
    const auto text = [&](const char* s, float y, float size, ImU32 colour) {
        const ImVec2 all = font->CalcTextSizeA(size * k, 10000, 0, s);
        dl->AddText(font, size * k, ImVec2(cx - all.x / 2, cy + y * k - all.y / 2), colour, s);
    };
    dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 90));  // (the disc's takes a little of the light away)
    dl->AddRectFilled(at(-150, -86), at(150, 86), kPanel);
    dl->AddRect(at(-150, -86), at(150, 86), kLine, 0, 0, std::max(1.f, 1.5f * k));
    dl->AddLine(at(-136, -40), at(136, -40), kLine, std::max(1.f, 1.2f * k));
    text(lang::t("PAUSE"), -63, 28, kGold);
    const bool english = settings::languageNow() == "en";
    for (int i = 0; i < 3; i++) {
        const float y = -13 + 33 * float(i);
        if (i == look.row) dl->AddRectFilled(at(-136, y - 15), at(136, y + 15), kBar);
        text(english ? kRows[i].en : lang::t(kRows[i].key), y, 24, i == look.row ? kGreen : kWhite);
    }
}

}  // namespace rt::gfx
