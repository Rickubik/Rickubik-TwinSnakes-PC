// What the port's own windows of the VR Missions are drawn with (vr_brief.cpp, vr_end.cpp, vr_select.cpp): their colours, thin lines and the
// menu's letters at the window's own resolution. Everything is placed in 1920x1080, in the middle of the window.
#pragma once

#include "../runtime.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace rt::gfx {
void* menuFontHandle();  // menu.cpp
}
namespace rt::gfx::vrui {
struct Rgb {
    int r, g, b;
};
inline constexpr Rgb kLine{90, 200, 150}, kGreen{150, 255, 190}, kGold{255, 210, 90}, kWhite{225, 240, 233},
    kGrey{130, 165, 150}, kRed{255, 84, 70};

struct Canvas {
    ImDrawList* dl;
    ImFont* font;
    ImVec2 o;
    float k, all;
    ImVec2 at(float x, float y) const { return {o.x + x * k, o.y + y * k}; }
    ImU32 colour(Rgb c, float a) const {
        return IM_COL32(c.r, c.g, c.b, int(std::clamp(a * all, 0.f, 1.f) * 255 + .5f));
    }
    float width(const std::string& s, float size) const {
        return font->CalcTextSizeA(size * k, 1e6f, 0, s.c_str()).x / k;
    }
    // side: -1 from x on, 0 around it, 1 up to it; y the middle
    void text(const std::string& s, float x, float y, float size, Rgb c, float a, int side = 0) const {
        const ImVec2 t = font->CalcTextSizeA(size * k, 1e6f, 0, s.c_str());
        const ImVec2 p{o.x + x * k - (side < 0 ? 0 : side ? t.x : t.x / 2), o.y + y * k - t.y / 2};
        dl->AddText(font, size * k, ImVec2(p.x + 2 * k, p.y + 2 * k),
                    IM_COL32(0, 0, 0, int(std::clamp(a * all, 0.f, 1.f) * 150)), s.c_str());
        dl->AddText(font, size * k, p, colour(c, a), s.c_str());
    }
    void line(float x0, float y0, float x1, float y1, Rgb c, float a, float w = 1.5f) const {
        dl->AddLine(at(x0, y0), at(x1, y1), colour(c, a), std::max(1.f, w * k));
    }
    void box(float x0, float y0, float x1, float y1, Rgb c, float a) const {
        dl->AddRectFilled(at(x0, y0), at(x1, y1), colour(c, a));
    }
    // from one strength to another, left to right
    void fade(float x0, float y0, float x1, float y1, Rgb c, float a, float b) const {
        const ImU32 l = colour(c, a), r = colour(c, b);
        dl->AddRectFilledMultiColor(at(x0, y0), at(x1, y1), l, r, r, l);
    }
    // from nothing at both ends to its strength in the middle of the frame
    void glow(float x0, float y0, float x1, float y1, Rgb c, float a) const {
        fade(x0, y0, 960, y1, c, 0, a), fade(960, y0, x1, y1, c, a, 0);
    }
    // the chosen row's bar, around y
    void chosen(float x0, float x1, float y, float a) const {
        glow(x0, y - 27, x1, y + 27, kLine, .32f * a);
        glow(x0, y - 28, x1, y - 26, kGreen, .8f * a);
        glow(x0, y + 26, x1, y + 28, kGreen, .8f * a);
    }
    void drop(float x0, float y0, float x1, float y1, Rgb c, float a, float b) const {
        const ImU32 t = colour(c, a), u = colour(c, b);
        dl->AddRectFilledMultiColor(at(x0, y0), at(x1, y1), t, t, u, u);
    }
};
inline float ease(float a, float b, float v) {
    const float x = std::clamp((v - a) / (b - a), 0.f, 1.f);
    return x * x * (3 - 2 * x);
}
inline std::string clock(u32 t) {
    char b[24];
    snprintf(b, sizeof b, "%02u:%02u.%02u", t / 3600, t / 60 % 60, t % 60 * 100 / 60);
    return b;
}

// a window's panel: it opens from its middle line, with the corners marked in `head`
inline void panel(const Canvas& c, float x0, float y0, float x1, float y1, Rgb head, float grown) {
    const float m = (y0 + y1) / 2, half = (y1 - y0) / 2 * grown;
    c.drop(x0, m - half, x1, m + half, {0, 30, 26}, .90f, .74f);
    if (grown > .2f)
        for (float y = m - half + 6; y < m + half; y += 6) c.line(x0, y, x1, y, kLine, .035f, 1);
    c.line(x0, m - half, x1, m - half, kLine, .85f), c.line(x0, m + half, x1, m + half, kLine, .85f);
    c.line(x0, m - half, x0, m + half, kLine, .35f), c.line(x1, m - half, x1, m + half, kLine, .35f);
    for (const float x : {x0, x1})
        for (const float y : {m - half, m + half}) {
            const float sx = x == x0 ? 1.f : -1.f, sy = y < m ? 1.f : -1.f, l = std::min(26.f, half);
            c.line(x, y, x + 26 * sx, y, head, 1, 3), c.line(x, y, x, y + l * sy, head, 1, 3);
        }
}

inline Canvas canvas() {
    const ImGuiIO& io = ImGui::GetIO();
    Canvas c;
    c.dl = ImGui::GetBackgroundDrawList();
    c.font = static_cast<ImFont*>(menuFontHandle());
    if (!c.font) c.font = ImGui::GetFont();
    c.k = std::min(io.DisplaySize.x / 1920, io.DisplaySize.y / 1080);
    c.o = ImVec2((io.DisplaySize.x - 1920 * c.k) / 2, (io.DisplaySize.y - 1080 * c.k) / 2);
    c.all = 1;
    return c;
}
}  // namespace rt::gfx::vrui
