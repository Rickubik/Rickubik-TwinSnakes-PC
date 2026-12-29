// The VR Missions' title screen in HD, on the pattern of the PSX title (psx_title.cpp): the disc's own pictures enlarged
// (the mod's folder title-hd, made by the converter from the player's disc), drawn and moved here over the layout of this
// game's kind that shows the same as it is on the disc (vr_menu.cpp). That one stays under it, keeps the keys and the
// sounds, and is what is seen with the HD textures off or without the pictures.
//
// The circuits go by to the left at the disc's pace, far back in the dark, with two larger echoes of them and a light that
// runs along; before them, as on the PSX title, frames and columns of thin lines, drawn here at the window's own
// resolution as all the words are. The Ninja comes out of the dark, his picture's edges gone; the title comes in line by
// line. Half a minute without a key and his visor opens, from the chin up; a key shuts it.
// Everything is placed in 1920x1080, in the middle of the window; the circuits go on to its sides.
#include "../runtime.h"
#include "../settings.h"
#include "../vr/vr.h"
#include "lang.h"
#include "png_file.h"
#include "vr_canvas.h"

#include <aurora/imgui.h>
#include <imgui.h>

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace rt::gfx {
namespace {

enum Pic { kBg, kShut, kOpen, kEye, kMgs, kTwin, kLine, kVr, kPics };
constexpr const char* kFiles[kPics] = {"bg", "closed", "open", "eye", "mgs", "twin", "line", "vr"};
constexpr int kBlends[] = {AURORA_IMGUI_BLEND_PREMULTIPLIED, AURORA_IMGUI_BLEND_ADD};
constexpr int kOver = kBlends[0], kAdd = kBlends[1];

struct Tex {
    int w = 0, h = 0;
    std::vector<unsigned char> rgba;
    ImTextureID gpu = 0;
};
struct Art {
    Tex t[kPics];
    bool uploaded = false;
};
std::unique_ptr<Art> s_art;
std::atomic<int> s_load{0};  // 0 not yet, 1 reading, 2 ready, 3 not there

std::filesystem::path path(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

// his picture is a lit window with him in it: its light goes out towards the edges, and he fades below
void intoTheDark(Tex& t) {
    for (int y = 0; y < t.h; y++)
        for (int x = 0; x < t.w; x++) {
            const float u = (float(x) + .5f) / float(t.w) * 2 - 1, v = (float(y) + .5f) / float(t.h) * 2 - 1.02f;
            const float far = std::sqrt(u * u * 1.22f + (v < 0 ? v * v * 1.10f : v * v * .74f)),
                        q = std::clamp((1.02f - far) / .56f, 0.f, 1.f);
            const float f = q * q * (3 - 2 * q);
            unsigned char* p = &t.rgba[(size_t(y) * size_t(t.w) + size_t(x)) * 4];
            for (int i = 0; i < 4; i++)
                p[i] =
                    static_cast<unsigned char>(float(p[i]) * f + .5f);  // (its colours are already times its strength)
        }
}

void loader(const std::string& folder) {
    auto art = std::make_unique<Art>();
    const auto dir = path(folder) / "title-hd";
    for (int i = 0; i < kPics; i++) {
        Tex& t = art->t[i];
        const std::string file = std::string(kFiles[i]) + ".png";
        if (readPng(dir / file, t.rgba, t.w, t.h)) {
            if (i == kShut || i == kOpen) intoTheDark(t);
            continue;
        }
        logf("vr", "title in HD: no %s: the disc's own", file.c_str());
        s_load = 3;
        return;
    }
    s_art = std::move(art);
    s_load = 2;
}

// --- drawing ------------------------------------------------------------------------------
struct Canvas {
    ImDrawList* dl;
    ImVec2 o;
    float k;
    int blend = 0;
    float all = 1;
} d;

ImU32 shade(float r, float g, float b, float a) {
    const auto u = [](float x) { return int(std::clamp(x, 0.f, 1.f) * 255 + .5f); };
    return IM_COL32(u(r), u(g), u(b), u(a));
}
struct Tint {
    float r = 1, g = 1, b = 1;
};

// a piece of a picture, its four corners' strengths apart (0 left top, then with the clock)
void piece(const Tex& t, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
           const float (&f)[4], Tint c, int blend) {
    if (x1 <= x0 || y1 <= y0) return;
    if (blend != d.blend)
        d.dl->AddCallback(aurora_imgui_blend_callback(), reinterpret_cast<void*>(intptr_t(blend))), d.blend = blend;
    ImU32 col[4];
    for (int i = 0; i < 4; i++) {
        const float s = f[i] * d.all;
        col[i] = shade(c.r * s, c.g * s, c.b * s, s);
    }
    d.dl->PushTextureID(t.gpu);
    d.dl->PrimReserve(6, 4);
    const auto n = ImDrawIdx(d.dl->_VtxCurrentIdx);
    for (int i : {0, 1, 2, 0, 2, 3}) d.dl->PrimWriteIdx(ImDrawIdx(n + i));
    const ImVec2 at[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, uv[4] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
    for (int i = 0; i < 4; i++) d.dl->PrimWriteVtx(ImVec2(d.o.x + at[i].x * d.k, d.o.y + at[i].y * d.k), uv[i], col[i]);
    d.dl->PopTextureID();
}
void whole(const Tex& t, float cx, float cy, float f, Tint c = {}, float scale = 1, int blend = kOver, float from = 0,
           float to = 1) {
    const float w = t.w * scale, h = t.h * scale, x = cx - w / 2, y = cy - h / 2;
    if (f > 0) piece(t, x + w * from, y, x + w * to, y + h, from, 0, to, 1, {f, f, f, f}, c, blend);
}

float ease(float a, float b, float v) {
    const float x = std::clamp((v - a) / (b - a), 0.f, 1.f);
    return x * x * (3 - 2 * x);
}

// the circuits over the whole window: `x` how far they have gone, `scale` 1 as high as the picture; `light` where the
// light that runs along is (a part of the width, outside: none)
void circuits(const Tex& t, float x, float scale, float f, int blend, float side, float light = -9) {
    const float w = t.w * scale, h = t.h * scale, y = 540 - h / 2;
    float at = -side - std::fmod(x, w);
    if (at > -side) at -= w;
    const float v0 = std::max(0.f, -y / h), v1 = std::min(1.f, (1080 - y) / h);
    for (; at < 1920 + side; at += w) {
        if (light < -8) {
            piece(t, at, y + v0 * h, at + w, y + v1 * h, 0, v0, 1, v1, {f, f, f, f}, {}, blend);
            continue;
        }
        constexpr int kStrips = 24;
        const float whole_ = 1920 + 2 * side;
        const auto lit = [&](float px) {
            const float q = ((px + side) / whole_ - light) / .11f;
            return f * std::exp(-q * q);
        };
        for (int i = 0; i < kStrips; i++) {
            const float u0 = float(i) / kStrips, u1 = float(i + 1) / kStrips, a = lit(at + u0 * w),
                        b = lit(at + u1 * w);
            if (a + b > .01f)
                piece(t, at + u0 * w, y + v0 * h, at + u1 * w, y + v1 * h, u0, v0, u1, v1, {a, b, b, a},
                      {.75f, 1, .85f}, blend);
        }
    }
}

// --- the screen ---------------------------------------------------------------------------
constexpr float kFaceY = 640, kEyeX = 57.f / 116, kEyeY = 86.f / 180;  // (the eye: in the disc's picture)
constexpr float kPromptY = 866, kSeat = 66;
// the disc's own colours: the red of its prompt, the pale yellow of its letters, the green of its circuits
constexpr vrui::Rgb kRed{232, 62, 54}, kPale{226, 236, 190}, kLines{118, 196, 150}, kDim{124, 150, 128};
// (drawn with ImGui's own blending again)
vrui::Canvas plain(float a) {
    if (d.blend) d.dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr), d.blend = 0;
    vrui::Canvas c = vrui::canvas();
    c.all = a;
    return c;
}
// words with their light around them
void glowing(const vrui::Canvas& c, const std::string& s, float y, float size, vrui::Rgb k, float a, float glow) {
    for (int i = 0; i < 8 && glow > 0; i++) {
        const float r = i < 4 ? 2.5f : 5.f, t = float(i) * .785398f + (i < 4 ? 0 : .39f);
        const ImVec2 w = c.font->CalcTextSizeA(size * c.k, 1e6f, 0, s.c_str());
        c.dl->AddText(c.font, size * c.k,
                      ImVec2(c.o.x + (960 + r * std::cos(t) * 1.4f) * c.k - w.x / 2,
                             c.o.y + (y + r * std::sin(t) * 1.4f) * c.k - w.y / 2),
                      c.colour(k, a * glow * (i < 4 ? .16f : .09f)), s.c_str());
    }
    c.text(s, 960, y, size, k, a);
}

// The frames that go by before the circuits: brackets, boxes with a few words in them, bars, dotted columns. `x` how far
// they have gone, `scale` their size, `f` their strength
struct Frame {
    enum Kind { Corner, Box, Bars, Dots, Words, Rule } kind;
    float x, y, w, h;
    const char* says;
};
constexpr float kFramesWide = 2360;
constexpr Frame kFrames[] = {
    {Frame::Corner, 60, 70, 150, 120, nullptr},
    {Frame::Words, 236, 96, 0, 0, "ATTGC\nTGGTC\nATGCA"},
    {Frame::Box, 120, 540, 250, 84, "VR 01 - 15"},
    {Frame::Dots, 96, 660, 0, 210, nullptr},
    {Frame::Rule, 20, 470, 420, 0, nullptr},
    {Frame::Bars, 420, 256, 146, 190, nullptr},
    {Frame::Corner, 390, 960, 180, -210, nullptr},
    {Frame::Words, 640, 620, 0, 0, "SOCOM\nC4\nFA-MAS\nGRENADE\nCLAYMORE\nNIKITA\nPSG1\nSTINGER"},
    {Frame::Rule, 600, 140, 300, 0, nullptr},
    {Frame::Corner, 990, 90, -170, 150, nullptr},
    {Frame::Words, 1030, 860, 0, 0, "GGCAT\nCATGA"},
    {Frame::Box, 1240, 470, 210, 74, "SNEAKING"},
    {Frame::Dots, 1500, 250, 0, 300, nullptr},
    {Frame::Rule, 1260, 730, 540, 0, nullptr},
    {Frame::Corner, 1560, 930, 260, -300, nullptr},
    {Frame::Words, 1640, 180, 0, 0, "genome\nfoxhound\nshadow moses\n2005"},
    {Frame::Bars, 1860, 640, 120, 150, nullptr},
    {Frame::Box, 1890, 300, 270, 92, "TIME ATTACK"},
    {Frame::Words, 2090, 820, 0, 0, "PRACTICE\nVS. 12\nMYSTERY\nPUZZLE"},
    {Frame::Corner, 2260, 520, -140, -180, nullptr}};
void frames(const vrui::Canvas& c, float gone, float scale, float f, float side) {
    const float wide = kFramesWide * scale;
    float at = -side - std::fmod(gone, wide);
    const auto X = [&](float x) { return at + x * scale; };
    const auto Y = [&](float y) { return 540 + (y - 540) * scale; };
    const float w = 1.6f * std::sqrt(scale);
    for (; at < 1920 + side; at += wide)
        for (const Frame& r : kFrames) {
            const float x = X(r.x), y = Y(r.y), l = std::min(x, X(r.x + r.w)) - 260 * scale,
                        m = std::max(x, X(r.x + r.w)) + 260 * scale;
            if (m < -side || l > 1920 + side) continue;
            switch (r.kind) {
            case Frame::Corner:
                c.line(x, y, X(r.x + r.w), y, kLines, f, w), c.line(x, y, x, Y(r.y + r.h), kLines, f, w);
                break;
            case Frame::Rule:
                c.line(x, y, X(r.x + r.w), y, kLines, .5f * f, w),
                    c.line(x, y - 5 * scale, x, y + 5 * scale, kLines, f, w);
                break;
            case Frame::Box:
                c.dl->AddRect(c.at(x, y), c.at(X(r.x + r.w), Y(r.y + r.h)), c.colour(kLines, f), 0, 0,
                              std::max(1.f, w * c.k));
                c.text(r.says, X(r.x + r.w / 2), Y(r.y + r.h / 2), 19 * scale, kLines, .85f * f);
                break;
            case Frame::Bars:
                for (float by = 0; by < r.h; by += 9)
                    c.box(x, Y(r.y + by), X(r.x + r.w), Y(r.y + by) + 4.5f * scale, kLines,
                          .30f * f * (1 - .6f * by / r.h));
                break;
            case Frame::Dots:
                for (float by = 0; by < r.h; by += 22)
                    c.box(x, Y(r.y + by), x + 5 * scale, Y(r.y + by) + 11 * scale, kLines, .8f * f);
                break;
            case Frame::Words: {
                float line = y;
                for (std::string_view left = r.says; !left.empty(); line += 21 * scale) {
                    const size_t end = left.find('\n');
                    c.text(std::string(left.substr(0, end)), x, line, 16 * scale, kLines, .7f * f, -1);
                    left = end == std::string_view::npos ? std::string_view() : left.substr(end + 1);
                }
                break;
            }
            }
        }
}

// (their keys in the table end so: vr_select.cpp)
std::string say(const char* word) {
    std::string said = lang::t(std::string(word) + " (VR MISSION)");
    if (const size_t at = said.rfind(" (VR MISSION)"); at != std::string::npos) said.resize(at);
    return said;
}
std::string rights(const vrui::Canvas& c) {
    return (c.font->FindGlyphNoFallback(0xA9) ? std::string("\xC2\xA9") : std::string("(C) ")) +
           "1987 1999 KONAMI ALL RIGHTS RESERVED";
}

struct Clock {
    int state = 0, wheel = 0;
    u64 opened = 0, since = 0, last = 0;  // ms
    float visor = 0;  // 0 shut .. 1 open
    float seat = 0;  // the wheel's place
    float gone = 0;  // the picture's strength as it left
} c;

float strength(u64 now) {
    const float t = float(now - c.since);
    if (c.state == vr::kTitleLeaves) return 1 - ease(0, 330, t);
    return 1;
}

void compose(const Art& a, u64 now, float side) {
    const float t = float(now - c.opened), s = float(now - c.since);
    d.all = strength(now) * ease(0, 160, t);
    const Tex* p = a.t;
    // the circuits, their echoes and the light
    const float gone = float(now % 3600000) * .1446f, in = ease(120, 800, t);
    circuits(p[kBg], gone, 1, .34f * in, kOver, side);
    circuits(p[kBg], gone * 1.7f + 700, 1.9f, .10f * in, kAdd, side);
    circuits(p[kBg], gone, 1, .60f * in, kAdd, side, std::fmod(float(now % 3600000), 5200.f) / 5200.f * 1.5f - .25f);
    {
        const vrui::Canvas c = plain(d.all);
        frames(c, gone * 2.4f + 900, 1.75f, .13f * in, side), frames(c, gone * 1.35f, 1, .60f * in, side);
        // darker towards the edges, and behind the title and the words
        constexpr vrui::Rgb kNight{0, 5, 5};
        c.drop(-side, 0, 1920 + side, 420, kNight, .78f, 0), c.drop(-side, 700, 1920 + side, 1080, kNight, 0, .90f);
        c.fade(-side, 0, 330, 1080, kNight, .72f, 0), c.fade(1590, 0, 1920 + side, 1080, kNight, 0, .72f);
    }
    // the Ninja: a flash first, as on the disc
    const Tex &shut = p[kShut], &open = p[kOpen];
    const float w = float(shut.w), h = float(shut.h), x0 = 960 - w / 2, y0 = kFaceY - h / 2, there = ease(700, 1050, t);
    whole(shut, 960, kFaceY, .92f * there, {0, 0, 0}, 1.16f);  // (its shadow)
    whole(shut, 960, kFaceY, there);
    if (c.visor > 0) {
        constexpr int kStrips = 40;
        constexpr float kSoft = .22f;
        const float edge = (1 + kSoft) * (1 - c.visor);  // from the chin up
        const auto seen = [&](float v) { return ease(edge - kSoft, edge, v) * there; };
        for (int i = 0; i < kStrips; i++) {
            const float v0 = float(i) / kStrips, v1 = float(i + 1) / kStrips, f0 = seen(v0), f1 = seen(v1);
            if (f0 + f1 > 0)
                piece(open, x0, y0 + v0 * h, x0 + w, y0 + v1 * h, 0, v0, 1, v1, {f0, f0, f1, f1}, {}, kOver);
        }
        if (const float glow = std::min(c.visor, 1 - c.visor) * 1.6f; glow > .01f)
            for (int i = 0; i < kStrips; i++) {
                const float v0 = float(i) / kStrips, v1 = float(i + 1) / kStrips;
                const auto lit = [&](float v) {
                    const float q = (v - edge + kSoft / 2) / .05f;
                    return glow * std::exp(-q * q);
                };
                piece(open, x0, y0 + v0 * h, x0 + w, y0 + v1 * h, 0, v0, 1, v1, {lit(v0), lit(v0), lit(v1), lit(v1)},
                      {.55f, 1, .75f}, kAdd);
            }
    }
    {
        const float shown = 1 - ease(.30f, .62f, c.visor), beat = .34f + .20f * std::sin(float(now % 100000) * .0021f) +
                                                                  .06f * std::sin(float(now % 100000) * .0133f);
        whole(p[kEye], x0 + kEyeX * w, y0 + kEyeY * h, beat * shown * there, {}, 1, kAdd);
    }
    if (const float flash = ease(520, 700, t) * (1 - ease(700, 1150, t)); flash > 0 && settings::get().menuFlashes)
        whole(shut, 960, kFaceY, flash * 1.4f, {4, 6, 5}, 1, kAdd);
    // the title's three lines
    whole(p[kMgs], 960, 16 + p[kMgs].h / 2.f, ease(850, 1450, t), {}, 1.05f - .05f * ease(850, 1500, t));
    {
        const Tex &twin = p[kTwin], &line = p[kLine];
        const float cy = 251 + twin.h / 2.f, drawn = ease(1100, 1600, t), full = ease(1450, 1850, t);
        whole(line, 958, cy, (1 - full) * drawn, {}, 1, kAdd, 0, std::max(.001f, drawn));
        whole(twin, 956, cy, full);
        if (drawn > 0 && drawn < 1)
            whole(p[kEye], 958 - line.w / 2.f + drawn * line.w, cy, .9f, {.25f, 2.2f, 4.f}, .55f, kAdd);
        // now and then a light goes over it
        const float run = std::fmod(std::max(0.f, t - 3000), 7000.f) / 900;
        if (t > 3000 && run < 1.3f) {
            constexpr int kStrips = 32;
            const auto lit = [&](float u) {
                const float q = (u - run + .15f) / .07f;
                return .55f * std::exp(-q * q);
            };
            for (int i = 0; i < kStrips; i++) {
                const float u0 = float(i) / kStrips, u1 = float(i + 1) / kStrips, x = 956 - twin.w / 2.f;
                if (lit(u0) + lit(u1) > .01f)
                    piece(twin, x + u0 * twin.w, cy - twin.h / 2.f, x + u1 * twin.w, cy + twin.h / 2.f, u0, 0, u1, 1,
                          {lit(u0), lit(u1), lit(u1), lit(u0)}, {.8f, 1, .8f}, kAdd);
            }
        }
        const float word = ease(1650, 2200, t);
        whole(p[kVr], 960, 467, word > 0 ? 1.f : 0.f, {}, 1, kOver, 0, std::max(.001f, word));
        if (word > 0 && word < 1)
            whole(p[kEye], 960 - p[kVr].w / 2.f + word * p[kVr].w, 467, .8f, {.25f, 2.2f, 4.f}, .35f, kAdd);
    }
    const vrui::Canvas c2 = plain(d.all);
    c2.text(rights(c2), 960, 1022, 27, kPale, ease(1900, 2300, t) * .92f);
    // PRESS START, or the wheel
    const float ready = ease(2100, 2480, t);
    if (c.state <= vr::kTitlePress) {
        const float beat = t > 2480 ? .62f + .38f * std::cos((t - 2480) * 6.2831853f / 1600) : 1;
        glowing(c2, say("PRESS START"), kPromptY, 52, kRed, ready * std::max(.24f, beat), 1);
        return;
    }
    if (s < 420 && c.state == vr::kTitleWheel) {  // it was pressed: the word opens out
        const float q = s / 420;
        glowing(c2, say("PRESS START"), kPromptY, 52, kRed, 1 - ease(0, 170, s), 1);
        c2.text(say("PRESS START"), 960, kPromptY, 52 * (1 + .30f * q), kRed, .6f * (1 - q) * (1 - q));
        const float far = 700 * ease(0, 420, s), f = (1 - q) * (1 - q);  // (a line of light opens under it)
        c2.fade(960 - far, kPromptY - 1.5f, 960, kPromptY + 1.5f, kRed, 0, f),
            c2.fade(960, kPromptY - 1.5f, 960 + far, kPromptY + 1.5f, kRed, f, 0);
    }
    const float on = c.state == vr::kTitleWheel ? ease(60, 260, s) : 1;
    for (int k = 0; k < 3; k++) {
        float off = std::fmod(float(k) - c.seat + 4.5f, 3.f) - 1.5f;
        const float away = std::fabs(off);
        float f = away <= 1 ? 1 - .66f * away : std::max(0.f, .34f * (1.5f - away) * 2);
        vrui::Rgb q = kPale;
        if (c.state == vr::kTitleChosen || c.state == vr::kTitleLeaves) {
            const float went = c.state == vr::kTitleChosen ? s : 1000;
            if (k == c.wheel) f = 1 - ease(400, 620, went), q = int(went / 100) % 2 ? kPale : kRed;
            else f *= 1 - ease(0, 133, went);
        }
        static constexpr const char* kWords[] = {"VR TRAINING", "EXTRA", "OPTIONS"};
        const std::string word = say(kWords[k]);
        glowing(c2, word, kPromptY + off * kSeat, 50 - 9 * std::min(1.f, away), away < .5f ? q : kDim, f * on,
                std::max(0.f, 1 - 2 * away));
        if (k == c.wheel && away < 1) {  // the thin marks at its sides
            const float half = c2.width(word, 50) / 2 + 38 + 26 * away, m = f * on * (1 - away), h = 22;
            for (const float x : {-1.f, 1.f}) {
                c2.line(960 + x * half, kPromptY - h, 960 + x * half, kPromptY + h, q, m, 2.4f);
                c2.line(960 + x * half, kPromptY - h, 960 + x * (half - 13), kPromptY - h, q, m, 2.4f),
                    c2.line(960 + x * half, kPromptY + h, 960 + x * (half - 13), kPromptY + h, q, m, 2.4f);
            }
        }
    }
}

void step(const vr::TitleLook& now, u64 ms) {
    const float dt = c.last ? std::min(100.f, float(ms - c.last)) : 0;
    c.last = ms;
    if (now.state != c.state) {
        const bool fresh = c.state == vr::kTitleOff || (now.state == vr::kTitleComes && c.state == vr::kTitleLeaves);
        if (fresh) c = {}, c.opened = ms, c.last = ms, c.seat = float(now.wheel);
        if (now.state >= vr::kTitleWheel)
            c.opened = std::min(c.opened, ms - 2500);  // (START before the title was all there)
        c.state = now.state, c.since = ms;
        if (now.state == vr::kTitleWheel) c.seat = float(now.wheel);
    }
    const bool opens = now.idle >= 30 * 60 && (now.state == vr::kTitlePress || now.state == vr::kTitleWheel);
    c.visor = std::clamp(c.visor + (opens ? dt / 2800 : -dt / 900), 0.f, 1.f);
    c.wheel = now.wheel;
    float to = std::fmod(float(now.wheel) - c.seat + 4.5f, 3.f) - 1.5f;
    const float by = dt / 133;
    c.seat = std::fabs(to) <= by ? float(now.wheel) : c.seat + (to > 0 ? by : -by);
}

}  // namespace

// the disc's own circuits alone, over the whole window: behind the selection screen (vr_select.cpp); false: not read
bool vrCircuitsDraw(float strength, float covers) {
    if (s_load.load() != 2 || !s_art->uploaded || covers <= 0) return false;
    const ImGuiIO& io = ImGui::GetIO();
    const Canvas before = d;
    d = {};
    d.dl = ImGui::GetBackgroundDrawList();
    d.k = std::min(io.DisplaySize.x / 1920, io.DisplaySize.y / 1080);
    d.o = ImVec2((io.DisplaySize.x - 1920 * d.k) / 2, (io.DisplaySize.y - 1080 * d.k) / 2);
    d.all = covers;
    const float side = d.o.x / d.k, gone = float(SDL_GetTicks() % 3600000) * .1446f;
    d.dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, int(covers * 255)));
    const Tex& bg = s_art->t[kBg];
    circuits(bg, gone, 1, strength, kOver, side);
    circuits(bg, gone * 1.7f + 700, 1.9f, .22f * strength, kAdd, side);
    circuits(bg, gone, 1, 1.2f * strength, kAdd, side,
             std::fmod(float(SDL_GetTicks() % 3600000), 5200.f) / 5200.f * 1.5f - .25f);
    if (d.blend) d.dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
    d = before;
    return true;
}

// menu_letters.cpp, each frame, under the port's own windows
void vrTitleDraw() {
    const vr::TitleLook look = vr::titleLook();
    static const bool wanted = !rt::envGet("MGSTT_VR_TITLE_HD") || atoi(rt::envGet("MGSTT_VR_TITLE_HD")) != 0;
    if (!look.menu || !wanted || !settings::get().customTextures) {
        c = {};
        return;
    }
    if (s_load.load() == 0) {
        s_load = 1;
        std::thread(loader, vr::folder()).detach();
    }
    if (look.state == vr::kTitleOff || s_load.load() != 2) {
        c = {};
        return;
    }
    Art& a = *s_art;
    if (!a.uploaded) {
        for (Tex& t : a.t) t.gpu = aurora_imgui_add_texture(u32(t.w), u32(t.h), t.rgba.data()), t.rgba = {};
        a.uploaded = true;
    }
    const u64 now = SDL_GetTicks();
    step(look, now);
    const ImGuiIO& io = ImGui::GetIO();
    d = {};
    d.dl = ImGui::GetBackgroundDrawList();
    d.k = std::min(io.DisplaySize.x / 1920, io.DisplaySize.y / 1080);
    d.o = ImVec2((io.DisplaySize.x - 1920 * d.k) / 2, (io.DisplaySize.y - 1080 * d.k) / 2);
    const float side = d.o.x / d.k;
    const float dark = strength(now) * ease(0, 160, float(now - c.opened));
    d.dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, int(dark * 255)));
    d.dl->PushClipRect(ImVec2(0, d.o.y), ImVec2(io.DisplaySize.x, d.o.y + 1080 * d.k), true);
    compose(a, now, side);
    if (d.blend) d.dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
    d.dl->PopClipRect();
}

}  // namespace rt::gfx
