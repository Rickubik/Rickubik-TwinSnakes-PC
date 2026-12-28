// The window a VR mission ends with (vr/vr_core.cpp keeps it) and the curtain between the missions' screens, drawn by the
// port over the picture: thin lines and the menu's letters at the window's own resolution.
//
// Cleared: the time, the best one, and the three rows of the disc's. Failed: what for, RETRY (already chosen) and EXIT.
// The curtain: from the choice until the next room or the missions' list is all there, a dark screen of falling data, so
// that nothing of what is taken apart and put together meanwhile is seen.
// Everything is placed in 1920x1080, in the middle of the window; the curtain goes on to its sides.
#include "../runtime.h"
#include "../settings.h"
#include "../vr/vr.h"
#include "lang.h"
#include "vr_canvas.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace rt::gfx {
using namespace vrui;
namespace {
float hash(int n) {
    const float s = std::sin(float(n) * 12.9898f) * 43758.547f;
    return s - std::floor(s);
}
struct Text {
    const char *en, *key;  // the key in the languages' table: the same words are said otherwise elsewhere
};
constexpr Text kRows[3] = {{"NEXT MISSION", "NEXT MISSION"}, {"RETRY", "RETRY (VR MISSION)"}, {"EXIT", "EXIT (VR MISSION)"}};
constexpr const char* kWhy[5] = {"YOU WERE SEEN", "YOU FELL", "YOU HARMED A SOLDIER", "TIME IS UP", "THE RULE WAS BROKEN"};

vr::EndLook s_look;  // as last seen: it closes with what it said
u64 s_since = 0, s_curtainSince = 0, s_last = 0;
bool s_on = false, s_curtain = false;
float s_open = 0, s_bar = 0, s_down = 0;  // 0..1: the window, the curtain; the bar's place, in rows

void window(Canvas& c, float t) {
    const vr::EndLook& e = s_look;
    const Rgb head = e.won ? kGreen : kRed;
    const int rows = e.next ? 3 : 2, first = 3 - rows;
    const float x0 = 560, x1 = 1360, h = e.won ? 560.f : 440.f, y0 = 540 - h / 2, y1 = y0 + h;
    c.all = s_open;
    // the picture behind steps back; the panel opens from its middle line
    c.dl->AddRectFilled(ImVec2(0, 0), ImGui::GetIO().DisplaySize, IM_COL32(0, 6, 6, int(150 * s_open)));
    panel(c, x0, y0, x1, y1, head, s_on ? ease(0, 260, t) : 1);
    const float words = s_on ? ease(200, 420, t) : 1;
    if (words <= 0) return;
    const char* title = e.won ? "MISSION COMPLETE" : "MISSION FAILED";
    std::string said = lang::t(title);
    float size = 66;
    if (const float w = c.width(said, size); w > x1 - x0 - 80) size *= (x1 - x0 - 80) / w;
    c.text(said, 960, y0 + 74, size, head, words);
    const float run = s_on ? ease(260, 620, t) : 1, ly = y0 + 128;
    c.fade(960 - 340 * run, ly, 960, ly + 2, head, 0, .9f * words), c.fade(960, ly, 960 + 340 * run, ly + 2, head, .9f * words, 0);
    float y = y0 + 172;
    if (e.won) {
        const auto value = [&](u32 v) { return v == ~0u ? std::string("--") : e.score ? std::to_string(v) : clock(v); };
        // the time counts up to what it was
        const float in = s_on ? ease(380, 1080, t) : 1;
        // (a name to the left, its number to the right, never one over the other)
        const auto row = [&](const std::string& name, const std::string& number, float at, Rgb colour) {
            const float left = x0 + 84, right = x1 - 84, room = right - left - c.width(number, 42) - 36;
            c.text(name, left, at, std::min(34.f, 34 * room / std::max(1.f, c.width(name, 34))), kGrey, words, -1);
            c.text(number, right, at, 42, colour, words, 1);
        };
        row(lang::t(e.score ? "SCORE" : "TIME (VR MISSION)"), value(u32(float(e.now) * in + .5f)), y, kWhite);
        row(lang::t("BEST (VR MISSION)"), value(e.best), y + 56, e.record ? kGold : kWhite);
        if (e.record && in >= 1) c.text(lang::t("NEW RECORD"), 960, y + 108, 30, kGold, words * (.72f + .28f * std::sin(t * .006f)));
        y += 162;
    } else {
        c.text(lang::t(kWhy[std::clamp(e.why, 0, 4)]), 960, y + 2, 34, kWhite, words);
        y += 74;
    }
    const float step = 62, by = y + (s_bar + .5f) * step;
    c.fade(x0 + 60, by - 27, 960, by + 27, kLine, 0, .32f * words), c.fade(960, by - 27, x1 - 60, by + 27, kLine, .32f * words, 0);
    c.fade(x0 + 60, by - 28, 960, by - 26, kGreen, 0, .8f * words), c.fade(960, by - 28, x1 - 60, by - 26, kGreen, .8f * words, 0);
    c.fade(x0 + 60, by + 26, 960, by + 28, kGreen, 0, .8f * words), c.fade(960, by + 26, x1 - 60, by + 28, kGreen, .8f * words, 0);
    const bool english = settings::languageNow() == "en";
    for (int i = first; i < 3; i++) {
        const bool here = i == e.row;
        c.text(english ? kRows[i].en : lang::t(kRows[i].key), 960, y + (float(i - first) + .5f) * step, 42, here ? kGreen : kGrey, words);
    }
}

void curtain(Canvas& c, u64 now) {
    const ImVec2 all = ImGui::GetIO().DisplaySize;
    c.all = s_down;
    c.dl->AddRectFilled(ImVec2(0, 0), all, IM_COL32(1, 7, 8, int(255 * s_down)));
    const float side = c.o.x / c.k, w = 1920 + 2 * side, t = float(now % 3600000) / 1000;
    // the floor's lines, coming nearer
    const float sky = 610;
    for (int i = 0; i < 14; i++) {
        const float z = std::fmod(float(i) + t * 1.2f, 14.f) / 14, y = sky + (1080 - sky) * z * z;
        c.line(-side, y, 1920 + side, y, kLine, .05f + .20f * z, 1.2f);
    }
    for (int i = -22; i <= 22; i++) c.line(960 + float(i) * 34, sky, 960 + float(i) * 260, 1080, kLine, .10f, 1.2f);
    c.drop(-side, sky - 2, 1920 + side, sky + 90, {1, 7, 8}, 1, 0);
    // the data: a head and what trails behind it
    const int columns = int(w / 26);
    for (int i = 0; i < columns; i++) {
        const float a = hash(i), b = hash(i + 517), x = -side + (float(i) + .5f) * 26, len = 120 + 300 * b;
        const float y = std::fmod(a * 1700 + t * (260 + 520 * b), 1080 + len + 200) - 100, near = .18f + .55f * hash(i + 99);
        c.drop(x, y - len, x + 2, y, kLine, 0, near * .75f);
        c.box(x - 1, y - 3, x + 3, y + 5, {200, 255, 225}, near);
        for (int j = 1; j < 7; j++)
            if (hash(i * 31 + j + int(t * 6 + a * 9)) > .45f) c.box(x - 4, y - float(j) * 22, x + 6, y - float(j) * 22 + 2, kGreen, near * (1 - float(j) / 7));
    }
    // and that something is going on
    if (now - s_curtainSince > 900) {
        const float in = ease(900, 1300, float(now - s_curtainSince)), q = std::fmod(t, 1.6f) / 1.6f;
        c.line(760, 960, 1160, 960, kLine, .30f * in, 2);
        const float x = 760 + 400 * q;
        c.fade(std::max(760.f, x - 120), 958, x, 962, kGreen, 0, in);
    }
}

}  // namespace

// menu_letters.cpp, each frame, under the port's own windows
void vrEndDraw() {
    const u64 now = SDL_GetTicks();
    const vr::EndLook look = vr::endLook();
    const bool down = vr::curtainOn();
    const float dt = s_last ? std::min(100.f, float(now - s_last)) : 0;
    s_last = now;
    if (look.on != s_on) s_on = look.on, s_since = now, s_bar = float(look.row - (look.next ? 0 : 1));
    if (look.on) s_look = look;
    if (down != s_curtain) s_curtain = down, s_curtainSince = now;
    s_open = std::clamp(s_open + (s_on ? dt / 220 : -dt / 200), 0.f, 1.f);
    s_down = std::clamp(s_down + (s_curtain ? dt / 240 : -dt / 420), 0.f, 1.f);
    if (const float white = s_down < 1 ? vr::showWhite() : 0; white > 0) {  // he comes into the room
        const ImVec2 all = ImGui::GetIO().DisplaySize;
        ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, all, IM_COL32(236, 246, 255, int(white * 255 + .5f)));
    }
    if (s_open <= 0 && s_down <= 0) return;
    const float to = float(s_look.row - (s_look.next ? 0 : 1));
    s_bar += (to - s_bar) * std::min(1.f, dt / 55);
    Canvas c = canvas();
    if (s_open > 0) window(c, float(now - s_since));
    if (s_down > 0) curtain(c, now);
}

}  // namespace rt::gfx
