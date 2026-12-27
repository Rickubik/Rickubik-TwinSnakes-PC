// The VR Missions' title screen in HD, on the pattern of the PSX title (psx_title.cpp): the disc's own pictures enlarged
// (the mod's folder title-hd, made by the converter from the player's disc), drawn and moved here over the layout of this
// game's kind that shows the same as it is on the disc (vr_menu.cpp). That one stays under it, keeps the keys and the
// sounds, and is what is seen with the HD textures off or without the pictures.
//
// The circuits go by to the left at the disc's pace, with two larger echoes of them and a light that runs along; the
// title comes in line by line. Half a minute without a key and the Ninja's visor opens, from the chin up; a key shuts it.
// Everything is placed in 1920x1080, in the middle of the window; the circuits go on to its sides.
#include "../runtime.h"
#include "../settings.h"
#include "../vr/vr.h"
#include "png_file.h"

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

enum Pic { kBg, kShut, kOpen, kEye, kMgs, kTwin, kLine, kVr, kRights, kPrompt, kWord0, kWord1, kWord2, kPics };
constexpr const char* kFiles[kPics] = {"bg", "closed", "open", "eye", "mgs", "twin", "line", "vr", "rights", "press", "w0", "w1", "w2"};
constexpr int kBlends[] = {AURORA_IMGUI_BLEND_PREMULTIPLIED, AURORA_IMGUI_BLEND_ADD};
constexpr int kOver = kBlends[0], kAdd = kBlends[1];

struct Tex {
    int w = 0, h = 0;
    std::vector<unsigned char> rgba;
    ImTextureID gpu = 0;
};
struct Art {
    Tex t[kPics];
    std::string lang;
    bool uploaded = false;
};
std::unique_ptr<Art> s_art;
std::atomic<int> s_load{0};  // 0 not yet, 1 reading, 2 ready, 3 not there

std::filesystem::path path(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

void loader(std::string folder, std::string lang) {
    auto art = std::make_unique<Art>();
    art->lang = lang;
    const auto dir = path(folder) / "title-hd";
    for (int i = 0; i < kPics; i++) {
        Tex& t = art->t[i];
        const std::string file = std::string(kFiles[i]) + ".png";
        const bool word = i >= kPrompt;
        if (readPng(word ? dir / lang / file : dir / file, t.rgba, t.w, t.h) || (word && readPng(dir / "en" / file, t.rgba, t.w, t.h))) continue;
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
void piece(const Tex& t, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, const float (&f)[4], Tint c, int blend) {
    if (x1 <= x0 || y1 <= y0) return;
    if (blend != d.blend) d.dl->AddCallback(aurora_imgui_blend_callback(), reinterpret_cast<void*>(intptr_t(blend))), d.blend = blend;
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
void whole(const Tex& t, float cx, float cy, float f, Tint c = {}, float scale = 1, int blend = kOver, float from = 0, float to = 1) {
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
            const float u0 = float(i) / kStrips, u1 = float(i + 1) / kStrips, a = lit(at + u0 * w), b = lit(at + u1 * w);
            if (a + b > .01f) piece(t, at + u0 * w, y + v0 * h, at + u1 * w, y + v1 * h, u0, v0, u1, v1, {a, b, b, a}, {.75f, 1, .85f}, blend);
        }
    }
}

// --- the screen ---------------------------------------------------------------------------
constexpr float kFaceY = 670, kEyeX = 57.f / 116, kEyeY = 86.f / 180;  // (the eye: in the disc's picture)
constexpr float kPromptY = 872, kSeat = 74;
constexpr Tint kRed{1, .27f, .25f}, kGrey{.80f, .86f, .78f};

struct Clock {
    int state = 0, wheel = 0;
    u64 opened = 0, since = 0, last = 0;  // ms
    float visor = 0;                      // 0 shut .. 1 open
    float seat = 0;                       // the wheel's place
    float gone = 0;                       // the picture's strength as it left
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
    circuits(p[kBg], gone, 1, .66f * in, kOver, side);
    circuits(p[kBg], gone * 1.7f + 700, 1.9f, .15f * in, kAdd, side);
    circuits(p[kBg], gone * 2.6f + 300, 3.1f, .07f * in, kAdd, side);
    circuits(p[kBg], gone, 1, .85f * in, kAdd, side, std::fmod(float(now % 3600000), 5200.f) / 5200.f * 1.5f - .25f);
    // the Ninja: a flash first, as on the disc
    const Tex &shut = p[kShut], &open = p[kOpen];
    const float w = float(shut.w), h = float(shut.h), x0 = 960 - w / 2, y0 = kFaceY - h / 2, there = ease(700, 1050, t);
    whole(shut, 960, kFaceY, .80f * there, {0, 0, 0}, 1.10f);  // (its shadow)
    whole(shut, 960, kFaceY, there);
    if (c.visor > 0) {
        constexpr int kStrips = 40;
        constexpr float kSoft = .22f;
        const float edge = (1 + kSoft) * (1 - c.visor);  // from the chin up
        const auto seen = [&](float v) { return ease(edge - kSoft, edge, v) * there; };
        for (int i = 0; i < kStrips; i++) {
            const float v0 = float(i) / kStrips, v1 = float(i + 1) / kStrips, f0 = seen(v0), f1 = seen(v1);
            if (f0 + f1 > 0) piece(open, x0, y0 + v0 * h, x0 + w, y0 + v1 * h, 0, v0, 1, v1, {f0, f0, f1, f1}, {}, kOver);
        }
        if (const float glow = std::min(c.visor, 1 - c.visor) * 1.6f; glow > .01f)
            for (int i = 0; i < kStrips; i++) {
                const float v0 = float(i) / kStrips, v1 = float(i + 1) / kStrips;
                const auto lit = [&](float v) { const float q = (v - edge + kSoft / 2) / .05f; return glow * std::exp(-q * q); };
                piece(open, x0, y0 + v0 * h, x0 + w, y0 + v1 * h, 0, v0, 1, v1, {lit(v0), lit(v0), lit(v1), lit(v1)}, {.55f, 1, .75f}, kAdd);
            }
    }
    {
        const float shown = 1 - ease(.30f, .62f, c.visor), beat = .34f + .20f * std::sin(float(now % 100000) * .0021f) + .06f * std::sin(float(now % 100000) * .0133f);
        whole(p[kEye], x0 + kEyeX * w, y0 + kEyeY * h, beat * shown * there, {}, 1, kAdd);
    }
    if (const float flash = ease(520, 700, t) * (1 - ease(700, 1150, t)); flash > 0 && settings::get().menuFlashes) whole(shut, 960, kFaceY, flash * 1.4f, {4, 6, 5}, 1, kAdd);
    // the title's three lines
    whole(p[kMgs], 960, 16 + p[kMgs].h / 2.f, ease(850, 1450, t), {}, 1.05f - .05f * ease(850, 1500, t));
    {
        const Tex &twin = p[kTwin], &line = p[kLine];
        const float cy = 251 + twin.h / 2.f, drawn = ease(1100, 1600, t), full = ease(1450, 1850, t);
        whole(line, 958, cy, (1 - full) * drawn, {}, 1, kAdd, 0, std::max(.001f, drawn));
        whole(twin, 956, cy, full);
        if (drawn > 0 && drawn < 1) whole(p[kEye], 958 - line.w / 2.f + drawn * line.w, cy, .9f, {.25f, 2.2f, 4.f}, .55f, kAdd);
        // now and then a light goes over it
        const float run = std::fmod(std::max(0.f, t - 3000), 7000.f) / 900;
        if (t > 3000 && run < 1.3f) {
            constexpr int kStrips = 32;
            const auto lit = [&](float u) { const float q = (u - run + .15f) / .07f; return .55f * std::exp(-q * q); };
            for (int i = 0; i < kStrips; i++) {
                const float u0 = float(i) / kStrips, u1 = float(i + 1) / kStrips, x = 956 - twin.w / 2.f;
                if (lit(u0) + lit(u1) > .01f) piece(twin, x + u0 * twin.w, cy - twin.h / 2.f, x + u1 * twin.w, cy + twin.h / 2.f, u0, 0, u1, 1, {lit(u0), lit(u1), lit(u1), lit(u0)}, {.8f, 1, .8f}, kAdd);
            }
        }
        const float word = ease(1650, 2200, t);
        whole(p[kVr], 960, 467, word > 0 ? 1.f : 0.f, {}, 1, kOver, 0, std::max(.001f, word));
        if (word > 0 && word < 1) whole(p[kEye], 960 - p[kVr].w / 2.f + word * p[kVr].w, 467, .8f, {.25f, 2.2f, 4.f}, .35f, kAdd);
    }
    whole(p[kRights], 960, 1020, ease(1900, 2300, t) * .95f);
    // PRESS START, or the wheel
    const float ready = ease(2100, 2480, t);
    if (c.state <= vr::kTitlePress) {
        const float beat = t > 2480 ? .62f + .38f * std::cos((t - 2480) * 6.2831853f / 1600) : 1;
        whole(p[kPrompt], 960, kPromptY, ready * std::max(.24f, beat), kRed);
        return;
    }
    if (s < 420 && c.state == vr::kTitleWheel) {  // it was pressed: the word opens out
        const float q = s / 420;
        whole(p[kPrompt], 960, kPromptY, 1 - ease(0, 170, s), kRed);
        whole(p[kPrompt], 960, kPromptY, .8f * (1 - q) * (1 - q), kRed, 1 + .22f * q, kAdd);
    }
    const float on = c.state == vr::kTitleWheel ? ease(60, 260, s) : 1;
    for (int k = 0; k < 3; k++) {
        float off = std::fmod(float(k) - c.seat + 4.5f, 3.f) - 1.5f;
        const float away = std::fabs(off);
        float f = away <= 1 ? 1 - .66f * away : std::max(0.f, .34f * (1.5f - away) * 2);
        Tint q = kGrey;
        if (c.state == vr::kTitleChosen || c.state == vr::kTitleLeaves) {
            const float went = c.state == vr::kTitleChosen ? s : 1000;
            if (k == c.wheel) f = 1 - ease(400, 620, went), q = int(went / 100) % 2 ? kGrey : kRed;
            else f *= 1 - ease(0, 133, went);
        }
        whole(p[kWord0 + k], 960, kPromptY + off * kSeat, f * on, q);
    }
}

void step(const vr::TitleLook& now, u64 ms) {
    const float dt = c.last ? std::min(100.f, float(ms - c.last)) : 0;
    c.last = ms;
    if (now.state != c.state) {
        const bool fresh = c.state == vr::kTitleOff || (now.state == vr::kTitleComes && c.state == vr::kTitleLeaves);
        if (fresh) c = {}, c.opened = ms, c.last = ms, c.seat = float(now.wheel);
        if (now.state >= vr::kTitleWheel) c.opened = std::min(c.opened, ms - 2500);  // (START before the title was all there)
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

// menu_letters.cpp, each frame, under the port's own windows
void vrTitleDraw() {
    const vr::TitleLook look = vr::titleLook();
    static const bool wanted = !rt::envGet("MGSTT_VR_TITLE_HD") || atoi(rt::envGet("MGSTT_VR_TITLE_HD")) != 0;
    if (!look.menu || !wanted || !settings::get().customTextures) {
        c = {};
        return;
    }
    const std::string lang = settings::languageNow();
    if (s_load.load() == 2 && s_art->lang != lang && look.state == vr::kTitleOff) s_load = 0;  // (the few megabytes of the other stay with the pictures' library)
    if (s_load.load() == 0) {
        s_load = 1;
        std::thread(loader, vr::folder(), lang.empty() ? std::string("en") : lang).detach();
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
