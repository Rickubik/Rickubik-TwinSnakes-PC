// The loading screen, on the
// new base's start (gx_bridge.cpp loadingFrame / precompileShaders) instead of reference implementation's shader bars - the
// user: "even the loading bar when it opens is not here".
//
// THE LOADING SCENE FROM THE DISC'S OWN 3D MODELS. A slim green bar with its percentage; on its
// filled front runs a miniature Snake (the game's model and run, SOCOM in hand), past its end waits a Dock
// soldier facing away. When the load is done Snake closes in behind him, plants his feet and raises the
// gun: "Freeze." The guard gets the '!' and puts his hands up, trembling; the Twin Snakes logo fades in and
// leaves as dust, and the scene fades to black for the game. One 4K sprite per clip frame at 60 a second;
// the sounds are the game's (footsteps, 'Freeze.', the '!', 'Huh!'). loading/loading-scene-v174.bin next to
// the program. Without it: the scene (loading/loading-bar-v172.bin: Snake's GIF run, the guard, the
// hold-up and the logo), else reference implementation's bars.
//
// The old code drew with SDL_Renderer on premultiplied atlases; here the atlases are un-premultiplied at
// load and drawn through ImGui's draw list (straight alpha), which gives the same result: colour (r,g,b) at
// opacity a over the screen.
#include "../os.h"
#include "loading_scene.h"

#include "../runtime.h"
#include "../mods.h"
#include "../settings.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_timer.h>
#include <aurora/imgui.h>
#include <imgui.h>
#include <png.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace rt::gfx {
void bezelPaintSides(ImDrawList* dl, ImVec2 lo, ImVec2 hi);  // (menu.cpp: the 4:3 side art, if chosen)

namespace {

using u32 = uint32_t;
using u64 = uint64_t;

// --- the frame: design units (640x360) into output pixels ------------------------------------------
ImDrawList* s_dl = nullptr;
float s_k = 1.f, s_ox = 0.f, s_oy = 0.f;
ImVec2 s_disp;

u64 nowNs() { return SDL_GetTicksNS(); }
float smooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    t = t < 0.f ? 0.f : t > 1.f ? 1.f : t;
    return t * t * (3.f - 2.f * t);
}
ImU32 col(float r, float g, float b, float a) {
    auto c = [](float v) { return int(std::lround(std::clamp(v, 0.f, 1.f) * 255.f)); };
    return IM_COL32(c(r), c(g), c(b), c(a));
}
float s_rectAlpha = 1.f;  // (the save bar's fade, drawSaveLoadingBar)
void rect(float x, float y, float w, float h, float r, float g, float b, float a) {  // (r,g,b: 0..255)
    a *= s_rectAlpha;
    if (!(w > 0.f) || !(h > 0.f) || !(a > 0.f)) return;
    s_dl->AddRectFilled(ImVec2(s_ox + x * s_k, s_oy + y * s_k), ImVec2(s_ox + (x + w) * s_k, s_oy + (y + h) * s_k),
                        col(r / 255.f, g / 255.f, b / 255.f, std::min(a, 1.f)));
}

// a PNG in memory as straight-alpha RGBA (the atlases are premultiplied)
bool decodePng(const unsigned char* data, size_t n, std::vector<unsigned char>& rgba, u32& w, u32& h) {
    png_image img{};
    img.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&img, data, n)) return false;
    img.format = PNG_FORMAT_RGBA;
    rgba.resize(PNG_IMAGE_SIZE(img));
    if (!png_image_finish_read(&img, nullptr, rgba.data(), 0, nullptr)) {
        png_image_free(&img);
        return false;
    }
    w = img.width;
    h = img.height;
    for (size_t i = 0; i < rgba.size(); i += 4) {
        const unsigned a = rgba[i + 3];
        if (a == 0 || a == 255) continue;
        for (int c = 0; c < 3; c++) rgba[i + c] = (unsigned char)std::min(255u, (rgba[i + c] * 255u + a / 2) / a);
    }
    return true;
}

std::vector<unsigned char> readFile(const std::filesystem::path& p) {
    std::vector<unsigned char> d;
    FILE* f = os::openFile(p, "rb");
    if (!f) return d;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n > 0) {
        d.resize(size_t(n));
        if (fread(d.data(), 1, d.size(), f) != d.size()) d.clear();
    }
    fclose(f);
    return d;
}

u32 le32(const unsigned char* p) { return u32(p[0]) | u32(p[1]) << 8 | u32(p[2]) << 16 | u32(p[3]) << 24; }
unsigned le16(const unsigned char* p) { return unsigned(p[0]) | unsigned(p[1]) << 8; }

std::filesystem::path artDir() {
    const char* base = SDL_GetBasePath();
    const std::string b = base ? base : "";
    return std::filesystem::path(std::u8string(b.begin(), b.end())) / "loading";
}

// --- the bar's pace: the fraction on screen follows the real one, never back --------
bool s_active = false, s_finale = false, s_faded = false, s_done = false;
float s_fraction = 0.f, s_shown = 0.f;
u64 s_begin = 0, s_shownNs = 0, s_finaleNs = 0;
float s_runMs = 0.f;
bool s_runnerMoving = false;
float s_expectMs = 8000.f;
constexpr float kBx0 = 148.f, kBx1 = 492.f, kBy = 292.f, kBh = 5.f;
extern bool s_on174;

std::filesystem::path timesFile() {
    const std::string u = mods::userDir();
    return std::filesystem::path(std::u8string(u.begin(), u.end())) / "loading-times.txt";
}
void timesLoad() {
    s_expectMs = settings::get().customTextures ? 11000.f : 5000.f;
    const auto d = readFile(timesFile());
    float ms = 0.f;
    if (!d.empty() && sscanf(std::string(d.begin(), d.end()).c_str(), "ms=%f", &ms) == 1 && ms >= 1500.f &&
        ms <= 120000.f)
        s_expectMs = ms;
}
void timesSave(float ms) {
    if (ms < 500.f || ms > 120000.f) return;
    const float keep = 0.35f * s_expectMs + 0.65f * ms;  // (weighted toward this start)
    FILE* f = os::openFile(timesFile(), "wb");
    if (!f) return;
    fprintf(f, "ms=%.0f\n", keep);
    fclose(f);
    logf("loading", "load took %.0f ms (the bar expected %.0f ms; next pace %.0f ms)", ms, s_expectMs, keep);
}

// Two progress channels use the same monotonic time-based response. The run
// cycle advances by the distance the startup bar actually traveled.
float advanceProgress(float shown, float target, float dt, float tau) {
    return shown + std::max(0.f, target - shown) * -std::expm1(-dt / tau);
}

// Preserve natural running speed; stop before the midpoint if loading requires a wait.
// The progress bar advances on a timer (the expected
// load time, eased out), held within a few percent of the real load and never faster than Snake runs; Snake runs at his
// natural pace behind its front and, caught up, stops (his stop, then aiming) until it has gone on. MGSTT_LOADING_PACE=0:
// as before.
float s_snakeV = 0.06f;  // Snake's natural running speed (design units a millisecond: load174, from his height)
float s_barRateMs = 0.f;  // the bar's front now (design units a millisecond)
bool s_halfCrossed = false;  // the bar went past its half: no more waiting, so no more stops for Snake
bool newPace() {
    static const bool off = rt::envGet("MGSTT_LOADING_PACE") && !strcmp(rt::envGet("MGSTT_LOADING_PACE"), "0");
    return s_on174 && !off;
}

void advanceBar(u64 now) {
    const float dt = s_shownNs && now >= s_shownNs ? std::min(0.10f, float(double(now - s_shownNs) / 1e9)) : 0.f;
    s_shownNs = now;
    if (newPace()) {
        const float previous = s_shown;
        float target = 1.f;
        const float barUnits = kBx1 - kBx0;
        // (never faster than Snake runs, so he keeps up; the finale a little faster, he catches up at its end)
        const float maxRate = (s_finale ? 1.4f : 0.85f) * s_snakeV * 1000.f / barUnits;
        if (!s_finale) {
            const float elapsed = float(double(now - s_begin) / 1e6);
            const float u = std::min(1.f, elapsed / std::max(1500.f, s_expectMs));
            const float timer = 0.96f * (1.f - std::pow(1.f - u, 1.6f));
            target = std::min(0.96f, std::clamp(timer, s_fraction - 0.08f, s_fraction + 0.10f));
            // Permit running pauses only before the progress midpoint.
            // The midpoint is a gate:
            // the bar waits there (Snake's stops happen before it) until what is left of the load fits in one run to the
            // end - both guesses, the learned load time (s_expectMs) and the real progress's own pace, the slower one -,
            // then goes on at Snake's pace without waiting again. MGSTT_LOADING_HALF=0: as before.
            static const bool halfOff =
                rt::envGet("MGSTT_LOADING_HALF") && !strcmp(rt::envGet("MGSTT_LOADING_HALF"), "0");
            if (!halfOff) {
                const float runRest =
                    (0.96f - 0.5f) / maxRate * 1000.f;  // ms of running from the half to the last stretch
                const float byTime = s_expectMs - elapsed;
                const float byPace = s_fraction > 0.05f ? elapsed * (1.f - s_fraction) / s_fraction : 1e9f;
                if (!s_halfCrossed && std::max(byTime, byPace) <= runRest * 0.92f) {
                    s_halfCrossed = true;
                    logf("loading",
                         "the half crossed at %.0f ms (left: %.0f by time, %.0f by pace; the run to the end %.0f)",
                         elapsed, byTime, byPace, runRest);
                }
                target = s_halfCrossed ? 0.96f : std::min(target, 0.5f);
            }
            if (!halfOff && s_halfCrossed) {
                // past the half: a steady run (no easing that would stall it short of the end), as fast as the load
                // seems to need, between 70% and all of the pace (Snake runs along it: never a stop, never slow motion)
                const float left =
                    std::max(1.f, std::max(s_expectMs - elapsed,
                                           s_fraction > 0.05f ? elapsed * (1.f - s_fraction) / s_fraction : 0.f));
                const float rate =
                    std::clamp((0.96f - s_shown) / (left / 1000.f), 0.70f * maxRate, maxRate);  // (a second)
                s_shown = std::min(0.96f, s_shown + rate * dt);
                const float r = dt > 0.f ? (s_shown - previous) * barUnits / (dt * 1000.f) : 0.f;
                s_barRateMs += (r - s_barRateMs) * std::min(1.f, dt / 0.25f);
                return;
            }
        }
        const float step = std::min(std::max(0.f, target - s_shown) * -std::expm1(-dt / 0.35f), maxRate * dt);
        s_shown = std::min(1.f, s_shown + std::max(0.f, step));
        if (s_finale && 1.f - s_shown < 0.002f) s_shown = 1.f;
        const float rate = dt > 0.f ? (s_shown - previous) * barUnits / (dt * 1000.f) : 0.f;
        s_barRateMs += (rate - s_barRateMs) * std::min(1.f, dt / 0.25f);
        return;
    }
    const float target = s_finale ? 1.f : std::min(0.96f, s_fraction);
    const float previous = s_shown;
    s_shown = advanceProgress(previous, target, dt, s_finale ? 0.13f : 0.25f);
    if (s_finale && 1.f - s_shown < 0.005f) s_shown = 1.f;
    const float traveled = s_shown - previous;
    s_runnerMoving = dt > 0.f && traveled >= dt * 0.045f;
    if (s_runnerMoving) s_runMs += traveled * 2600.f;
}

// --- the sprite scene ---------------------------------------------------------------------------
constexpr unsigned kRunFrames = 18;
constexpr float kGlowPad = 4.f;
struct Art172 {
    char name[25];
    float x, y, w, h;
    unsigned ms, scale;
};
enum { A_AIM, A_IDLE, A_IDLE2, A_UP, A_LOGO, A_EX, A_PCT, A_HALO, A_TXTPT, A_TXTEN, A_COUNT };
ImTextureID s_tex172 = 0;
u32 s_aw172 = 0, s_ah172 = 0;
std::vector<Art172> s_spr172;
unsigned s_cycle172 = 0;
int s_run172[kRunFrames], s_rung172[kRunFrames], s_id172[A_COUNT], s_glow172[A_COUNT], s_digit172[10];

int find172(const char* n) {
    for (size_t i = 0; i < s_spr172.size(); i++)
        if (!strcmp(s_spr172[i].name, n)) return int(i);
    return -1;
}
bool load172() {
    const auto d = readFile(artDir() / "loading-bar-v172.bin");
    if (d.size() < 28 || memcmp(d.data(), "MGSLB172", 8) || le32(d.data() + 8) != 2u) return false;
    const u32 aw = le32(d.data() + 12), ah = le32(d.data() + 16), n = le32(d.data() + 20), png = le32(d.data() + 24);
    if (!aw || !ah || aw > 8192 || ah > 8192 || !n || n > 96 || !png || d.size() != 28u + size_t(n) * 40u + png)
        return false;
    s_spr172.resize(n);
    for (u32 i = 0; i < n; i++) {
        const unsigned char* e = d.data() + 28 + size_t(i) * 40;
        Art172& s = s_spr172[i];
        memcpy(s.name, e, 24);
        s.name[24] = 0;
        s.x = float(le16(e + 24)), s.y = float(le16(e + 26)), s.w = float(le16(e + 28)), s.h = float(le16(e + 30));
        s.ms = le16(e + 32), s.scale = le16(e + 34);
        if (!s.w || !s.h || s.x + s.w > aw || s.y + s.h > ah || !s.scale) return false;
    }
    static const char* const names[A_COUNT] = {"aim", "soldier_idle", "soldier_idle2", "soldier_up", "logo",
                                               "ex",  "dp",           "halo",          "txt_pt",     "txt_en"};
    static const int glows[A_COUNT] = {1, 1, 1, 1, 1, 0, 0, 0, 0, 0};
    char nm[32];
    s_cycle172 = 0;
    for (unsigned i = 0; i < kRunFrames; i++) {
        snprintf(nm, sizeof nm, "run_%02u", i);
        s_run172[i] = find172(nm);
        snprintf(nm, sizeof nm, "run_%02u.g", i);
        s_rung172[i] = find172(nm);
        if (s_run172[i] < 0 || s_rung172[i] < 0 || !s_spr172[size_t(s_run172[i])].ms) return false;
        s_cycle172 += s_spr172[size_t(s_run172[i])].ms;
    }
    for (unsigned i = 0; i < A_COUNT; i++) {
        s_id172[i] = find172(names[i]);
        snprintf(nm, sizeof nm, "%s.g", names[i]);
        s_glow172[i] = glows[i] ? find172(nm) : -1;
        if (s_id172[i] < 0 || (glows[i] && s_glow172[i] < 0)) return false;
    }
    for (unsigned i = 0; i < 10; i++) {
        snprintf(nm, sizeof nm, "d%u", i);
        if ((s_digit172[i] = find172(nm)) < 0) return false;
    }
    std::vector<unsigned char> rgba;
    u32 w = 0, h = 0;
    if (!decodePng(d.data() + 28 + size_t(n) * 40, png, rgba, w, h) || w != aw || h != ah) return false;
    s_tex172 = aurora_imgui_add_texture(aw, ah, rgba.data());
    s_aw172 = aw, s_ah172 = ah;
    logf("loading", "sprite scene art %ux%u, %u sprites, run cycle %u ms", aw, ah, n, s_cycle172);
    return s_tex172 != 0;
}
float uw172(int i) { return s_spr172[size_t(i)].w / float(s_spr172[size_t(i)].scale); }
float uh172(int i) { return s_spr172[size_t(i)].h / float(s_spr172[size_t(i)].scale); }
void quad172(int i, float x, float y, float w, float h, float r, float g, float b, float a) {
    if (i < 0 || !(a > 0.f) || !(w > 0.f) || !(h > 0.f)) return;
    const Art172& s = s_spr172[size_t(i)];
    s_dl->AddImage(s_tex172, ImVec2(s_ox + x * s_k, s_oy + y * s_k), ImVec2(s_ox + (x + w) * s_k, s_oy + (y + h) * s_k),
                   ImVec2(s.x / s_aw172, s.y / s_ah172), ImVec2((s.x + s.w) / s_aw172, (s.y + s.h) / s_ah172),
                   col(r, g, b, std::min(a, 1.f)));
}
void figure172(int body, int glow, float x, float baseY, float breathe, float sway, float pulse) {
    const float w = uw172(body), h = uh172(body);
    const float sy = 1.f + breathe, sx = 1.f - 0.35f * breathe;
    const float bx = x + (w - w * sx) / 2.f + sway, by = baseY - h * sy;
    quad172(s_id172[A_HALO], x - w * 0.15f, baseY - 2.2f, w * 1.3f, 4.4f, 40.f / 255.f, 1.f, 120.f / 255.f, 0.22f);
    if (glow >= 0)
        quad172(glow, bx - kGlowPad * sx, by - kGlowPad * sy, uw172(glow) * sx, uh172(glow) * sy, 70.f / 255.f, 1.f,
                140.f / 255.f, 0.10f + 0.08f * pulse);
    quad172(body, bx, by, w * sx, h * sy, 1.f, 1.f, 1.f, 1.f);
}

// the bar (both scenes)
void drawBar(float t, float glow, float wave, bool halo172, float progress = -1.f) {
    const float inner = kBx1 - kBx0, fw = inner * (progress < 0.f ? s_shown : progress);
    if (halo172)
        quad172(s_id172[A_HALO], 320.f - 120.f, kBy - 30.f, 240.f, 36.f, 40.f / 255.f, 1.f, 120.f / 255.f,
                0.06f + 0.04f * wave);
    if (fw > 0.f)
        for (int k = 6; k >= 1; --k)
            rect(kBx0 - k * 0.5f, kBy - k * 0.5f, fw + k * 1.f, kBh + k * 1.f, 40, 255, 120, 0.035f * glow);
    rect(kBx0 - 0.5f, kBy - 0.5f, inner + 1.f, kBh + 1.f, 110, 200, 135, 0.55f);
    rect(kBx0, kBy, inner, kBh, 3, 16, 9, 1.f);
    if (fw > 0.f) {
        rect(kBx0, kBy, fw, kBh, 34 * glow, 190 * glow, 88 * glow, 1.f);
        rect(kBx0, kBy, fw, kBh * 0.38f, 120 * glow, 255 * glow, 150 * glow, 0.45f);
        rect(kBx0, kBy + kBh * 0.70f, fw, kBh * 0.30f, 10, 90, 40, 0.45f);
        const float sweep = kBx0 + std::fmod(t, 1.8f) / 1.8f * (fw + 40.f) - 20.f;  // (a soft sheen)
        for (int k = -8; k <= 8; ++k) {
            float x0 = sweep + float(k), x1 = x0 + 1.f;
            x0 = std::max(x0, kBx0);
            x1 = std::min(x1, kBx0 + fw);
            rect(x0, kBy, x1 - x0, kBh, 190, 255, 200, 0.26f * std::exp(-float(k * k) / 18.f));
        }
        for (int k = 3; k >= 1; --k)
            rect(kBx0 + fw - 0.6f - k * 0.5f, kBy - k * 0.5f, 0.6f + k * 1.f, kBh + k * 1.f, 140, 255, 170, 0.08f);
        rect(kBx0 + fw - 0.6f, kBy - 0.4f, 0.6f, kBh + 0.8f, 235, 255, 240, 1.f);
    }
}

void draw172(u64 now) {
    const float t = float(double(now - s_begin) / 1e9);
    const float wave = std::sin(t * 6.2831853f / 1.1f);
    const float glow = 0.80f + 0.20f * wave, pulse = 0.5f + 0.5f * wave;
    const float fin = s_finale ? float(double(now - s_finaleNs) / 1e6) : -1.f;
    const float fw = (kBx1 - kBx0) * s_shown;
    drawBar(t, glow, wave, true);
    {  // under the bar: the label on the left, the percentage on the right
        int ids[5], n = 0;
        const int p = int(s_shown * 100.f + 1e-4f);
        if (p >= 100) ids[n++] = s_digit172[1];
        if (p >= 10) ids[n++] = s_digit172[(p / 10) % 10];
        ids[n++] = s_digit172[p % 10];
        ids[n++] = s_id172[A_PCT];
        float total = 0.f;
        for (int i = 0; i < n; i++) total += uw172(ids[i]);
        const float ty = kBy + kBh + 4.f, dh = uh172(ids[0]);
        float x = kBx1 - total + 0.7f;
        for (int i = 0; i < n; i++) {
            quad172(ids[i], x, ty, uw172(ids[i]), uh172(ids[i]), 150.f / 255.f * glow, glow, 175.f / 255.f * glow, 1.f);
            x += uw172(ids[i]);
        }
        const int label = s_id172[settings::languageNow() == "pt-br" ? A_TXTPT : A_TXTEN];
        quad172(label, kBx0 - 0.7f, ty + dh - uh172(label) - 0.4f, uw172(label), uh172(label), 150.f / 255.f, 220.f / 255.f,
                170.f / 255.f, 0.78f);
    }
    const float gx = kBx1 + 12.f;
    const bool up = fin >= 450.f;
    const int pose = up ? A_UP : (std::fmod(t, 1.2f) > 0.95f ? A_IDLE2 : A_IDLE);
    const float gb = up ? 0.016f * std::sin(t * 6.2831853f / 1.05f) : 0.008f * std::sin(t * 6.2831853f / 2.2f);
    const float gs = up ? 0.25f * std::sin(t * 6.2831853f * 11.f) : 0.f;
    figure172(s_id172[pose], s_glow172[pose], gx, kBy, gb, gs, pulse);
    if (fin >= 300.f) {
        const int aim = s_id172[A_AIM];
        const float ax = gx - 6.f - uw172(aim);
        figure172(aim, s_glow172[A_AIM], ax, kBy, 0.011f * std::sin((fin - 300.f) * 6.2831853f / 1700.f), 0.f, pulse);
        if (fin < 900.f) {
            const int ex = s_id172[A_EX];
            const float pop = fin < 420.f ? 1.5f - 0.5f * (fin - 300.f) / 120.f : 1.f;
            const float a = fin > 800.f ? (900.f - fin) / 100.f : 1.f;
            const float h = 10.f * pop, w = h * uw172(ex) / uh172(ex);
            const float top = kBy - uh172(s_id172[pose]) * (1.f + gb) - 3.f - h;
            quad172(ex, gx + uw172(s_id172[pose]) / 2.f - w / 2.f, top, w, h, 235.f / 255.f, 40.f / 255.f, 40.f / 255.f,
                    a);
        }
        if (fin >= 700.f) {
            const int lg = s_id172[A_LOGO];
            const float a = smooth(700.f, 1100.f, fin) * (1.f - smooth(1950.f, 2300.f, fin));
            const float lw = uw172(lg), lh = uh172(lg);
            const float lx = 320.f - lw / 2.f, ly = 150.f - lh / 2.f + 6.f * (1.f - smooth(700.f, 1100.f, fin));
            const int lgg = s_glow172[A_LOGO];
            quad172(lgg, lx - kGlowPad, ly - kGlowPad, uw172(lgg), uh172(lgg), 170.f / 255.f, 190.f / 255.f, 1.f,
                    0.16f * a);
            quad172(lg, lx, ly, lw, lh, 1.f, 1.f, 1.f, a);
        }
    } else if (s_runnerMoving) {
        unsigned ms = s_cycle172 ? unsigned(s_runMs) % s_cycle172 : 0u, f = 0;
        while (f + 1u < kRunFrames && ms >= s_spr172[size_t(s_run172[f])].ms) {
            ms -= s_spr172[size_t(s_run172[f])].ms;
            ++f;
        }
        figure172(s_run172[f], s_rung172[f], kBx0 + fw - uw172(s_run172[f]) + 2.f, kBy, 0.f, 0.f, pulse);
    } else {
        const int aim = s_id172[A_AIM];
        figure172(aim, s_glow172[A_AIM], kBx0 + fw - uw172(aim) + 2.f, kBy, 0.f, 0.f, pulse);
    }
    if (fin >= 2250.f) s_dl->AddRectFilled(ImVec2(0, 0), s_disp, col(0, 0, 0, smooth(2250.f, 2600.f, fin)));
    if (fin >= 2600.f) s_done = true;
}

// --- the scene from the game's models ------------------------------------------------------------
constexpr unsigned kQMax = 100;
constexpr float kFps = 0.06f;  // (clip frames per millisecond)
constexpr float kGx = 528.f, kXStop = kGx - 30.28f, kSlide = 7.2f, kLogoAlpha = 0.80f;
struct Spr174 {
    char name[25];
    float x, y, w, h, ax, ay, scale;
};
struct Snd174 {
    char name[21];
    unsigned ch;
    const int16_t* pcm;
    u32 frames;
};
struct Voice {
    const Snd174* s;
    u32 pos, delay;
    float gl, gr;
};
enum { Q_RUN, Q_STOPA, Q_STOPB, Q_AIM, Q_IDLE, Q_UP, Q_HOLD, Q_COUNT };
const char* const kQPre[Q_COUNT] = {"sr", "sa", "sb", "sm", "gi", "gu", "gh"};
const unsigned kQLen[Q_COUNT] = {40u, 12u, 12u, 100u, 70u, 14u, 22u};
enum { X_LOGO, X_LOGOG, X_EX, X_PCT, X_HALO, X_COUNT };
const char* const kXName[X_COUNT] = {"logo", "logo.g", "ex", "dp", "halo"};
enum { S_FREEZE, S_ALERT, S_HUH, S_SNAP, S_COUNT };
const char* const kSName[S_COUNT] = {"freeze", "alert", "huh", "snap"};

std::vector<unsigned char> s_file174;
std::vector<Spr174> s_spr174;
std::vector<Snd174> s_snd174;
int s_q[Q_COUNT][kQMax], s_x[X_COUNT], s_d[10], s_s[S_COUNT], s_step[16];
unsigned s_stepN = 0, s_stepLast = 0;
u32 s_aw174 = 0, s_ah174 = 0;
bool s_on174 = false;
// Snake's own state between the bar's moves (newPace): where he is, running / stopping / aiming
enum { SN_RUN, SN_STOP, SN_AIM };
int s_snMode = SN_AIM, s_snStopQ = 0;
float s_snX = -1.f, s_snT = 0.f, s_snX0 = 0.f, s_lastWallMs = -1.f;
ImTextureID s_tex174 = 0;
std::thread s_loader;
std::atomic<int> s_pngState{0};  // 1 decoding, 2 decoded, 3 failed
std::vector<unsigned char> s_pic174;
SDL_AudioStream* s_audio = nullptr;
std::mutex s_voiceMutex;
Voice s_voice[16];
float s_vol = 1.f;
float s_prevRun = -1.f;
int s_plan = 0, s_planQ = 0, s_fired = 0;
float s_planT0 = 0, s_planWallMs = 0, s_planTc = 0, s_planX0 = 0, s_tc = 0;

int findSpr(const char* n) {
    for (size_t i = 0; i < s_spr174.size(); i++)
        if (!strcmp(s_spr174[i].name, n)) return int(i);
    return -1;
}
int findSnd(const char* n) {
    for (size_t i = 0; i < s_snd174.size(); i++)
        if (!strcmp(s_snd174[i].name, n)) return int(i);
    return -1;
}

void SDLCALL audioCb(void*, SDL_AudioStream* st, int additional, int) {
    float buf[2 * 256];
    std::lock_guard<std::mutex> lk(s_voiceMutex);
    while (additional >= 8) {
        int frames = std::min(additional / 8, 256);
        memset(buf, 0, size_t(frames) * 8u);
        for (Voice& o : s_voice)
            for (int i = 0; o.s && i < frames; ++i) {
                if (o.delay) {
                    --o.delay;
                    continue;
                }
                if (o.pos >= o.s->frames) {
                    o.s = nullptr;
                    break;
                }
                const int16_t* p = o.s->pcm + size_t(o.pos) * o.s->ch;
                const float l = p[0] / 32768.f, r = o.s->ch == 2u ? p[1] / 32768.f : l;
                buf[2 * i] += l * o.gl;
                buf[2 * i + 1] += r * o.gr;
                ++o.pos;
            }
        for (int i = 0; i < 2 * frames; ++i) buf[i] = std::clamp(buf[i], -1.f, 1.f);
        SDL_PutAudioStreamData(st, buf, frames * 8);
        additional -= frames * 8;
    }
}

void play(int i, float g, float pan) {
    if (i < 0 || !s_audio) return;
    g *= s_vol;
    std::lock_guard<std::mutex> lk(s_voiceMutex);
    for (Voice& o : s_voice)
        if (!o.s) {
            o.pos = 0;
            o.delay = 0;
            o.gl = g * (pan > 0.f ? 1.f - pan : 1.f);
            o.gr = g * (pan < 0.f ? 1.f + pan : 1.f);
            o.s = &s_snd174[size_t(i)];
            break;
        }
}
void stepSound(float x, float g) {
    if (!s_stepN) return;
    unsigned k = unsigned(nowNs() / 1000u) % s_stepN;
    if (k == s_stepLast && s_stepN > 1u) k = (k + 1u) % s_stepN;
    s_stepLast = k;
    play(s_step[k], g, (x - 320.f) / 320.f * 0.5f);
}

bool load174() {
    s_file174 = readFile(artDir() / "loading-scene-v174.bin");
    const auto& d = s_file174;
    if (d.size() < 48 || memcmp(d.data(), "MGSLD174", 8) || le32(d.data() + 8) != 1u) return false;
    s_aw174 = le32(d.data() + 12), s_ah174 = le32(d.data() + 16);
    const u32 n = le32(d.data() + 20), png = le32(d.data() + 24), ns = le32(d.data() + 28), pcm = le32(d.data() + 32);
    const u32 pad = (4u - (48u + n * 40u + png) % 4u) % 4u;
    if (!s_aw174 || !s_ah174 || s_aw174 > 8192 || s_ah174 > 8192 || !n || n > 512 || !png || ns > 32 ||
        le32(d.data() + 36) != 48000u || d.size() != 48u + size_t(n) * 40u + png + pad + size_t(ns) * 32u + pcm)
        return false;
    s_spr174.resize(n);
    for (u32 i = 0; i < n; i++) {
        const unsigned char* e = d.data() + 48 + size_t(i) * 40;
        Spr174& s = s_spr174[i];
        memcpy(s.name, e, 24);
        s.name[24] = 0;
        s.x = float(le16(e + 24)), s.y = float(le16(e + 26)), s.w = float(le16(e + 28)), s.h = float(le16(e + 30));
        s.ax = float(int16_t(le16(e + 32))) / 4.f, s.ay = float(int16_t(le16(e + 34))) / 4.f,
        s.scale = float(le16(e + 36));
        if (!s.w || !s.h || s.x + s.w > s_aw174 || s.y + s.h > s_ah174 || !(s.scale > 0.f)) return false;
    }
    const unsigned char* table = d.data() + 48 + size_t(n) * 40 + png + pad;
    const unsigned char* pcm0 = table + size_t(ns) * 32;
    s_snd174.resize(ns);
    for (u32 i = 0; i < ns; i++) {
        const unsigned char* e = table + size_t(i) * 32;
        Snd174& s = s_snd174[i];
        const u32 at = le32(e + 24), frames = le32(e + 28);
        memcpy(s.name, e, 20);
        s.name[20] = 0;
        s.ch = le16(e + 20);
        if ((s.ch != 1u && s.ch != 2u) || !frames || at % 4u || u64(at) + u64(frames) * s.ch * 2u > pcm) return false;
        s.pcm = reinterpret_cast<const int16_t*>(pcm0 + at);
        s.frames = frames;
    }
    char nm[32];
    for (unsigned q = 0; q < Q_COUNT; q++)
        for (unsigned k = 0; k < kQLen[q]; k++) {
            snprintf(nm, sizeof nm, "%s%02u", kQPre[q], k);
            if ((s_q[q][k] = findSpr(nm)) < 0) return false;
        }
    for (unsigned i = 0; i < X_COUNT; i++)
        if ((s_x[i] = findSpr(kXName[i])) < 0) return false;
    for (unsigned i = 0; i < 10; i++) {
        snprintf(nm, sizeof nm, "d%u", i);
        if ((s_d[i] = findSpr(nm)) < 0) return false;
    }
    for (unsigned i = 0; i < S_COUNT; i++) s_s[i] = findSnd(kSName[i]);
    {
        const Spr174& r = s_spr174[size_t(s_q[Q_RUN][0])];
        const float height = r.ay / r.scale;
        if (height > 4.f && height < 200.f) s_snakeV = 1.7f * height / (2000.f / 3.f);
        logf("loading", "Snake %.1f units tall: runs %.3f units/ms (the bar %.1f s at his pace)", height, s_snakeV,
             (kBx1 - kBx0) / s_snakeV / 1000.f);
    }
    for (s_stepN = 0; s_stepN < 16u; ++s_stepN) {
        snprintf(nm, sizeof nm, "step%02u", s_stepN);
        if ((s_step[s_stepN] = findSnd(nm)) < 0) break;
    }
    // the atlas decodes on a thread (the bar draws meanwhile); the sounds play on a stream of the scene's own
    s_pngState = 1;
    const unsigned char* pngData = d.data() + 48 + size_t(n) * 40;
    s_loader = std::thread([pngData, png] {
        u32 w = 0, h = 0;
        std::vector<unsigned char> rgba;
        if (decodePng(pngData, png, rgba, w, h) && w == s_aw174 && h == s_ah174) {
            s_pic174 = std::move(rgba);
            s_pngState = 2;
        } else s_pngState = 3;
    });
    const settings::Settings& st = settings::get();
    if (ns && !rt::envGet("MGSTT_NO_AUDIO") && st.volume > 0) {
        s_vol = float(st.volume) / 100.f;
        const SDL_AudioSpec spec = {SDL_AUDIO_F32, 2, 48000};
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) &&
            (s_audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, audioCb, nullptr)) !=
                nullptr)
            SDL_ResumeAudioStreamDevice(s_audio);
    }
    logf("loading", "model scene %ux%u, %u sprites, %u sounds (%u steps), sound %s", s_aw174, s_ah174, n, ns, s_stepN,
         s_audio ? "on" : "off");
    return true;
}

void poll174() {
    if (s_tex174 || !s_on174) return;
    const int st = s_pngState.load();
    if (st == 3) {
        logf("loading", "model scene atlas did not decode: the sprite scene");
        s_on174 = false;
        return;
    }
    if (st != 2) return;
    if (s_loader.joinable()) s_loader.join();
    s_tex174 = aurora_imgui_add_texture(s_aw174, s_ah174, s_pic174.data());
    std::vector<unsigned char>().swap(s_pic174);
    if (!s_tex174) s_on174 = false;
    else logf("loading", "model scene atlas on the GPU at %.0f ms", double(nowNs() - s_begin) / 1e6);
}

float sw174(int i) { return s_spr174[size_t(i)].w / s_spr174[size_t(i)].scale; }
float sh174(int i) { return s_spr174[size_t(i)].h / s_spr174[size_t(i)].scale; }
void spr174(int i, float x, float y, float a) {  // (its anchor at x, y)
    if (i < 0 || !(a > 0.f)) return;
    const Spr174& s = s_spr174[size_t(i)];
    const float u = s_k / s.scale;
    const float x0 = s_ox + x * s_k - s.ax * u, y0 = s_oy + y * s_k - s.ay * u;
    s_dl->AddImage(s_tex174, ImVec2(x0, y0), ImVec2(x0 + s.w * u, y0 + s.h * u), ImVec2(s.x / s_aw174, s.y / s_ah174),
                   ImVec2((s.x + s.w) / s_aw174, (s.y + s.h) / s_ah174), col(1, 1, 1, std::min(a, 1.f)));
}
void box174(int i, float x, float y, float w, float h, float r, float g, float b, float a) {
    if (i < 0 || !(a > 0.f) || !(w > 0.f) || !(h > 0.f)) return;
    const Spr174& s = s_spr174[size_t(i)];
    s_dl->AddImage(s_tex174, ImVec2(s_ox + x * s_k, s_oy + y * s_k), ImVec2(s_ox + (x + w) * s_k, s_oy + (y + h) * s_k),
                   ImVec2(s.x / s_aw174, s.y / s_ah174), ImVec2((s.x + s.w) / s_aw174, (s.y + s.h) / s_ah174),
                   col(r, g, b, std::min(a, 1.f)));
}
u32 hash174(u32 x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
// the logo leaving as dust: 1.25-unit grains blown right and up by a ragged wave (p: 0..1.22)
void snap174(int lg, float lx, float ly, float p, float a) {
    const Spr174& s = s_spr174[size_t(lg)];
    const float lw = sw174(lg), lh = sh174(lg), G = 1.25f;
    const int nx = int(std::ceil(lw / G)), ny = int(std::ceil(lh / G));
    const float tw = 1.f / float(s_aw174), th = 1.f / float(s_ah174);
    s_dl->PushTextureID(s_tex174);
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const float cx = float(i) * G, cy = float(j) * G;
            const float cx1 = std::min(float(i + 1) * G, lw), cy1 = std::min(float(j + 1) * G, lh);
            const float cw = cx1 - cx, ch = cy1 - cy;
            const u32 h = hash174(u32(j * 4099 + i) * 2654435761u + 174u);
            const float r1 = float(h & 1023u) / 1023.f, r2 = float((h >> 10) & 1023u) / 1023.f,
                        r3 = float((h >> 20) & 1023u) / 1023.f;
            const float start = 0.62f * (cx + cw * 0.5f) / lw + 0.22f * r1 - 0.05f * cy / lh;
            const float u = (p - start) / 0.38f;
            if (u >= 1.f) continue;
            float al = a, dust = 0.f, x0, x1, y0, y1;
            if (u > 0.f) {
                const float e = u * u;
                const float dx = (34.f + 70.f * r2) * e + 3.5f * std::sin(u * 7.f + r3 * 6.2831853f) * u;
                const float dy = -(10.f + 34.f * r3) * e - 7.f * u;
                const float sc = 1.f - 0.55f * u;
                al = a * (1.f - u) * (1.f - u);
                dust = std::min(1.f, u * 2.5f);
                const float mx = lx + cx + cw * 0.5f + dx, my = ly + cy + ch * 0.5f + dy, hw = cw * 0.5f * sc,
                            hh = ch * 0.5f * sc;
                x0 = s_ox + (mx - hw) * s_k, x1 = s_ox + (mx + hw) * s_k, y0 = s_oy + (my - hh) * s_k,
                y1 = s_oy + (my + hh) * s_k;
            } else {
                x0 = s_ox + (lx + cx) * s_k, x1 = s_ox + (lx + cx1) * s_k, y0 = s_oy + (ly + cy) * s_k,
                y1 = s_oy + (ly + cy1) * s_k;
            }
            if (!(al > 0.f)) continue;
            const float u0 = (s.x + cx * s.scale) * tw, u1 = (s.x + cx1 * s.scale) * tw;
            const float v0 = (s.y + cy * s.scale) * th, v1 = (s.y + cy1 * s.scale) * th;
            const ImU32 c = col(1.f - 0.20f * dust, 1.f - 0.30f * dust, 1.f - 0.42f * dust, al);
            s_dl->PrimReserve(6, 4);
            s_dl->PrimRectUV(ImVec2(x0, y0), ImVec2(x1, y1), ImVec2(u0, v0), ImVec2(u1, v1), c);
        }
    s_dl->PopTextureID();
}

void draw174(u64 now) {
    poll174();
    const float t = float(double(now - s_begin) / 1e9);
    const float wallMs = t * 1000.f;
    float run = s_plan ? s_planT0 + std::max(0.f, wallMs - s_planWallMs) : s_runMs;
    const float wave = std::sin(t * 6.2831853f / 1.1f), glow = 0.80f + 0.20f * wave;
    const float fin = s_finale ? float(double(now - s_finaleNs) / 1e6) : -1.f;
    const float dustStart = 1050.f, fadeStart = 1750.f, endMs = 2150.f;
    const float fw = (kBx1 - kBx0) * s_shown;
    drawBar(t, glow, wave, false);
    if (!s_tex174) {  // (the figures wait for the atlas)
        s_prevRun = -1.f;
        if (s_finale && fin > 3000.f) s_done = true;
        return;
    }
    {  // the percentage under the bar's end
        int ids[5], n = 0;
        const int p = int(s_shown * 100.f + 1e-4f);
        if (p >= 100) ids[n++] = s_d[1];
        if (p >= 10) ids[n++] = s_d[(p / 10) % 10];
        ids[n++] = s_d[p % 10];
        ids[n++] = s_x[X_PCT];
        float total = 0.f;
        for (int i = 0; i < n; i++) total += sw174(ids[i]);
        float x = kBx1 - total + 0.7f;
        for (int i = 0; i < n; i++) {
            box174(ids[i], x, kBy + kBh + 4.f, sw174(ids[i]), sh174(ids[i]), 150.f / 255.f * glow, glow,
                   175.f / 255.f * glow, 1.f);
            x += sw174(ids[i]);
        }
    }
    // Snake: on the bar's front while it loads; at the end run on to the next foot strike, plant, aim
    const float T = 2000.f / 3.f, c16 = 16.f / kFps, c36 = 36.f / kFps;
    // (newPace) Snake between the bar's moves: runs at his pace behind its front, stops at a foot strike when the next
    // one would take him past it, aims while it goes on, runs again once it is well ahead
    const bool pace = newPace();
    bool paceMoving = false;
    float paceX = 0.f;
    int paceSn = -1;
    if (pace && !s_plan) {
        const float dtMs = s_lastWallMs >= 0.f ? std::clamp(wallMs - s_lastWallMs, 0.f, 100.f) : 0.f;
        const float goal = kBx0 + fw - 8.f;
        const bool toEnd = fin >= 0.f && s_shown >= 1.f;  // (the finale: on to the guard, no stop)
        if (s_snX < 0.f) s_snX = goal;
        if (s_snMode == SN_AIM) {
            s_snT += dtMs;
            const float lead = std::max(24.f, s_snakeV * T * 0.9f);
            if (toEnd || s_halfCrossed || (goal - s_snX > lead && s_snT > 350.f)) {  // (past the half, on at once)
                s_snMode = SN_RUN;
                s_runMs = std::ceil(s_runMs / T) * T;  // (from the cycle's start)
            }
        }
        if (s_snMode == SN_RUN) {
            const float before = s_runMs;
            // past the half Snake never stops: behind the front he runs at his pace, at it he runs with it (the
            // steps follow his speed, between 70% and 100% of it: no sliding, no slow motion)
            float v = s_snakeV;
            if (s_halfCrossed && !toEnd && s_snX >= goal - 4.f) v = std::clamp(s_barRateMs, 0.70f * s_snakeV, s_snakeV);
            s_runMs += dtMs * v / s_snakeV;
            s_snX += v * dtMs;
            if (toEnd) s_snX = std::min(s_snX, kBx1 - 8.f);
            else if (s_halfCrossed) s_snX = std::min(s_snX, goal + 2.f);
            else
                for (int c = 0; c < 2 && s_snMode == SN_RUN; ++c) {  // a foot strike: stop here?
                    const float ct = c ? c36 : c16;
                    const float last = ct + std::floor((s_runMs - ct) / T) * T;
                    if (last <= before || last > s_runMs) continue;
                    const float ahead = goal + std::max(0.f, s_barRateMs) * T * 0.5f;
                    if (s_snX + s_snakeV * T * 0.5f + kSlide > ahead) {
                        s_snMode = SN_STOP;
                        s_snStopQ = c ? Q_STOPB : Q_STOPA;
                        s_snT = 0.f;
                        s_snX0 = s_snX;
                    }
                }
        } else if (s_snMode == SN_STOP) {
            s_snT += dtMs;
            if (s_snT * kFps >= 12.f) {
                s_snX = s_snX0 + kSlide;
                s_snMode = toEnd ? SN_RUN : SN_AIM;
                s_snT = 0.f;
                if (toEnd) s_runMs = std::ceil(s_runMs / T) * T;
            }
        }
        run = s_runMs;
        if (s_snMode == SN_RUN) {
            paceMoving = true;
            paceX = s_snX;
            paceSn = s_q[Q_RUN][unsigned(run * kFps) % 40u];
        } else if (s_snMode == SN_STOP) {
            const float u = s_snT * kFps, e = std::min(1.f, u / 12.f);
            paceX = s_snX0 + kSlide * (1.f - (1.f - e) * (1.f - e));
            paceSn = s_q[s_snStopQ][std::min(11, int(u))];
        } else {
            paceX = s_snX;
            paceSn = s_q[Q_AIM][unsigned(s_snT * kFps) % 100u];
        }
        if (toEnd && s_snMode == SN_RUN && s_snX >= kBx1 - 8.f - 0.5f) {  // at the bar's end: the hold-up (as before)
            float best = 1e30f;
            for (int c = 0; c < 2; ++c) {
                const float ct = c ? c36 : c16;
                const float tc =
                    ct + std::ceil((run + std::max(90.f, (kXStop - kSlide - s_snX) / s_snakeV * 0.9f) - ct) / T) * T;
                if (tc < best) {
                    best = tc;
                    s_planQ = c ? Q_STOPB : Q_STOPA;
                }
            }
            s_plan = 1;
            s_planT0 = run;
            s_planWallMs = wallMs;
            s_planTc = best;
            s_planX0 = s_snX;
            s_tc = fin + (best - run);
        }
    }
    s_lastWallMs = wallMs;
    if (!pace && fin >= 0.f && s_shown >= 1.f && !s_plan) {
        float best = 1e30f;
        for (int c = 0; c < 2; ++c) {
            const float ct = c ? c36 : c16;
            const float tc = ct + std::ceil((run + 90.f - ct) / T) * T;
            if (tc < best) {
                best = tc;
                s_planQ = c ? Q_STOPB : Q_STOPA;
            }
        }
        s_plan = 1;
        s_planT0 = run;
        s_planWallMs = wallMs;
        s_planTc = best;
        s_planX0 = kBx1 - 8.f;
        s_tc = fin + (best - run);
    }
    int sn;
    float sx;
    const bool moving = s_plan ? run < s_planTc : pace ? paceMoving : s_runnerMoving;
    if (pace && !s_plan) {
        sn = paceSn;
        sx = paceX;
        if (moving && s_prevRun >= 0.f)
            for (int c = 0; c < 2; ++c) {
                const float ct = c ? c36 : c16;
                const float last = ct + std::floor((run - ct) / T) * T;
                if (last > s_prevRun && run - last < 80.f) stepSound(sx, 1.f);
            }
    } else if (!moving && !s_plan) {
        sn = s_q[Q_AIM][0];
        sx = kBx0 + fw - 8.f;
    } else if (!s_plan || run < s_planTc) {
        sn = s_q[Q_RUN][unsigned(run * kFps) % 40u];
        sx = s_plan ? s_planX0 + (kXStop - kSlide - s_planX0) * (run - s_planT0) / (s_planTc - s_planT0)
                    : kBx0 + fw - 8.f;
        if (s_prevRun >= 0.f)
            for (int c = 0; c < 2; ++c) {
                const float ct = c ? c36 : c16;
                const float last = ct + std::floor((run - ct) / T) * T;
                if (last > s_prevRun && run - last < 80.f) stepSound(sx, 1.f);
            }
    } else {
        const float u = (run - s_planTc) * kFps;
        if (u < 12.f) {
            const float e = u / 12.f;
            sn = s_q[s_planQ][int(u)];
            sx = kXStop - kSlide * (1.f - e) * (1.f - e);
        } else {
            sn = s_q[Q_AIM][unsigned(u - 12.f) % 100u];
            sx = kXStop;
        }
    }
    s_prevRun = moving ? run : -1.f;
    const float tc = s_plan ? fin - s_tc : -1e9f;
    float fade = 1.f;
    if (s_plan) {
        if (tc >= 140.f && !(s_fired & 1)) s_fired |= 1, stepSound(sx, 0.7f);
        if (tc >= 100.f && !(s_fired & 2)) s_fired |= 2, play(s_s[S_FREEZE], 1.f, (sx - 320.f) / 640.f);
        if (tc >= 420.f && !(s_fired & 4)) s_fired |= 4, play(s_s[S_ALERT], 1.f, 0.f);
        if (tc >= 480.f && !(s_fired & 8)) s_fired |= 8, play(s_s[S_HUH], 1.f, (kGx - 320.f) / 640.f);
        if (tc >= dustStart && !(s_fired & 16)) s_fired |= 16, play(s_s[S_SNAP], 1.f, 0.f);
        fade = 1.f - smooth(fadeStart, endMs, tc);
        if (tc >= endMs) s_done = true;
    }
    const int halo = s_x[X_HALO];
    box174(halo, sx - 9.f, kBy - 1.8f, 18.f, 3.6f, 40.f / 255.f, 1.f, 120.f / 255.f, 0.24f * fade);
    box174(halo, kGx - 7.f, kBy - 1.8f, 14.f, 3.6f, 40.f / 255.f, 1.f, 120.f / 255.f, 0.24f * fade);
    const float gu = tc - 420.f;  // the guard: waiting; from 'Freeze.' hands up, trembling
    int gs;
    if (gu < 0.f) gs = s_q[Q_IDLE][unsigned((pace ? wallMs : run) * kFps) % 70u];
    else if (gu * kFps < 14.f) gs = s_q[Q_UP][int(gu * kFps)];
    else gs = s_q[Q_HOLD][unsigned(gu * kFps - 14.f) % 22u];
    spr174(gs, kGx, kBy, fade);
    spr174(sn, sx, kBy, fade);
    if (gu >= 0.f && gu < 700.f) {  // his '!', popping
        const int ex = s_x[X_EX], up = s_q[Q_HOLD][0];
        const float pop = gu < 120.f ? 1.5f - 0.5f * gu / 120.f : 1.f, a = gu > 600.f ? (700.f - gu) / 100.f : 1.f;
        const float h = 10.f * pop, w = h * sw174(ex) / sh174(ex);
        const float top = kBy - s_spr174[size_t(up)].ay / s_spr174[size_t(up)].scale - 2.f - h;
        box174(ex, kGx + 1.f - w / 2.f, top, w, h, 235.f / 255.f, 40.f / 255.f, 40.f / 255.f, a);
    }
    if (tc >= 650.f) {  // the logo: in, then dust
        const int lg = s_x[X_LOGO], lgg = s_x[X_LOGOG];
        const float a = kLogoAlpha * smooth(650.f, 1000.f, tc);
        const float lw = sw174(lg), lh = sh174(lg);
        const float lx = 320.f - lw / 2.f, ly = 150.f - lh / 2.f + 6.f * (1.f - a / kLogoAlpha);
        const float p = tc >= dustStart ? (tc - dustStart) / (endMs - dustStart) * 1.22f : 0.f;
        box174(lgg, lx - kGlowPad, ly - kGlowPad, sw174(lgg), sh174(lgg), 170.f / 255.f, 190.f / 255.f, 1.f,
               0.16f * a * (1.f - smooth(0.f, 0.6f, p)));
        if (p <= 0.f) box174(lg, lx, ly, lw, lh, 1.f, 1.f, 1.f, a);
        else if (p < 1.22f) snap174(lg, lx, ly, p, a);
    }
    if (fade < 1.f) s_dl->AddRectFilled(ImVec2(0, 0), s_disp, col(0, 0, 0, 1.f - fade));
}

bool s_tried = false;
bool s_have172 = false;

}  // namespace

void loadingSceneBegin() {
    if (s_tried) return;
    s_tried = true;
    if (rt::envGet("MGSTT_LOADING_SCENE") && !strcmp(rt::envGet("MGSTT_LOADING_SCENE"), "0")) return;
    s_begin = s_shownNs = nowNs();
    s_fraction = s_shown = 0.f;
    timesLoad();
    s_on174 = load174();
    if (!s_on174) {
        s_file174.clear();
        s_have172 = load172();
    }
    s_active = s_on174 || s_have172;
    if (!s_active) logf("loading", "no loading art in %s: reference loading bars", artDir().string().c_str());
}

bool loadingSceneDraw(float fraction) {
    if (!s_active) return false;
    if (fraction > s_fraction) s_fraction = std::min(fraction, 1.f);
    s_dl = ImGui::GetForegroundDrawList();
    s_disp = ImGui::GetIO().DisplaySize;
    s_dl->AddRectFilled(ImVec2(0, 0), s_disp, IM_COL32(0, 0, 0, 255));
    // in 4:3 the scene sits in the game's 4:3 picture and the side art fills the sides, as in the game
    ImVec2 lo(0, 0), hi = s_disp;
    if (settings::get().aspect == settings::Aspect::R4_3) {
        const float pw = std::min(s_disp.x, s_disp.y * 4.f / 3.f);
        lo.x = (s_disp.x - pw) * 0.5f;
        hi.x = lo.x + pw;
        bezelPaintSides(s_dl, ImVec2(0, 0), s_disp);
    }
    const float fw = hi.x - lo.x, fh = hi.y - lo.y;
    s_k = std::min(fw / 640.f, fh / 360.f);
    s_ox = lo.x + (fw - 640.f * s_k) / 2.f;
    s_oy = lo.y + (fh - 360.f * s_k) / 2.f;
    const u64 now = nowNs();
    advanceBar(now);
    if (!s_faded) {
        if (s_on174) draw174(now);
        else draw172(now);
    } else s_dl->AddRectFilled(ImVec2(0, 0), s_disp, IM_COL32(0, 0, 0, 255));
    return true;
}

bool discChangeVideoActive();  // (intro4k.cpp)

// Regression: the load indicator must not remain visible after gameplay starts.
// Previously it advanced per card-screen phase (27, 68, 95%) and stayed at 95% until the stage was in play
// (or 15 s): over the black of the stage's load, over the disc change's animation (76-84 s) and into
// the stage's first pictures. Now it moves on its own clock: from the save's read it heads for 92%, slowing as it nears
// but never standing still; when the list leaves (phase 3) it runs to 100% and fades
// out in 0.35 s - none of it over the black, the disc change's animation or the stage. MGSTT_SAVE_BAR_OLD=1: as before.
void drawSaveLoadingBar() {
    static const bool oldBar = rt::envGet("MGSTT_SAVE_BAR_OLD") && atoi(rt::envGet("MGSTT_SAVE_BAR_OLD")) != 0;
    static float shown = 0.f, alpha = 0.f;
    static u64 last = 0, fullAt = 0;
    static unsigned was = 0;
    const unsigned phase = saveLoadingPhase();
    extern bool s_stageTransition;  // (the stage transition's own bar instead)
    if (phase == 0 || phase > 3 || (!oldBar && discChangeVideoActive()) || s_stageTransition) {
        shown = alpha = 0.f;
        last = fullAt = 0;
        was = 0;
        return;
    }
    const u64 now = nowNs();
    const float dt = last && now >= last ? std::min(0.1f, float(double(now - last) / 1e9)) : 0.f;
    last = now;
    if (oldBar) {
        constexpr float progress[] = {0.f, 0.27f, 0.68f, 0.95f};
        shown = advanceProgress(shown, progress[phase], dt, 0.09f);
        alpha = 1.f;
    } else {
        if (!was) shown = 0.f, alpha = 1.f, fullAt = 0;
        if (phase < 3) {
            shown = advanceProgress(shown, 0.92f, dt, phase == 1 ? 2.5f : 1.6f);
        } else {
            shown = advanceProgress(shown, 1.f, dt, 0.07f);
            if (1.f - shown < 0.01f) {
                shown = 1.f;
                if (!fullAt) fullAt = now;
            }
            if (fullAt) alpha = std::max(0.f, 1.f - float(double(now - fullAt) / 0.35e9));
        }
    }
    was = phase;
    if (alpha <= 0.f) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    s_dl = ImGui::GetForegroundDrawList();
    s_k = std::min(display.x / 640.f, display.y / 360.f);
    s_ox = (display.x - 640.f * s_k) * 0.5f;
    s_oy = (display.y - 360.f * s_k) * 0.5f + 37.f * s_k;
    const float time = float(SDL_GetTicks() % 60000u) / 1000.f;
    const float pulse = 0.5f + 0.5f * std::sin(time * 4.f);
    // The existing bar is drawn beneath the game's own mission log.
    s_rectAlpha = alpha;
    drawBar(time, 0.85f + 0.15f * pulse, pulse, false, shown);
    s_rectAlpha = 1.f;
}

// (with or without the diary; not the
// boot's loading scene) A save loaded over the title: once the title's scene stops being drawn (the game has left
// the card screen and the diary for the stage) the picture fades to black in 0.25 s and a Codec-green bar - signal
// segments, a sweep, scan lines - runs until the stage is in play; then all of it fades out in 0.35 s. It is drawn
// only with the frames the game shows; 12 s at most. MGSTT_STAGE_TRANSITION=0: none.
bool s_stageTransition = false;
void drawStageTransition() {
    static const bool on = !rt::envGet("MGSTT_STAGE_TRANSITION") || atoi(rt::envGet("MGSTT_STAGE_TRANSITION")) != 0;
    static u64 start = 0, playAt = 0;
    static bool armed = false;
    if (!on) return;
    const u64 now = nowNs();
    const u32 vi = viRetraceCount();
    if (!start) {
        // armed while a save loads over the title; it starts at the stage's first frame in play (the game goes from
        // the card screen / diary to the stage within a few frames: 0.44 s on the USA disc, no picture between)
        if (gameInTitle() && saveLoadingPhase() >= 2) armed = true;
        if (!armed || gameInTitle() || !gameInPlay()) return;
        start = now, playAt = 0, armed = false;
        s_stageTransition = true;
        logf("loading", "stage transition: the stage is in play (VI %u), black and bar", vi);
    }
    const float t = float(double(now - start) / 1e9);
    // black at once (the stage's first, loading frames are covered), the bar while it loads, then the stage fades in
    if (!playAt && t >= 1.1f) playAt = now;
    float alpha = 1.f;
    float out = 1.f;
    if (playAt) out = std::max(0.f, 1.f - float(double(now - playAt) / 1e9) / 0.4f);
    if (t > 8.f || !gameInPlay()) out = std::min(out, t > 8.f ? 0.f : out);
    if (out <= 0.f) {
        logf("loading", "stage transition: done in %.0f ms", double(now - start) / 1e6);
        start = 0;
        s_stageTransition = false;
        return;
    }
    alpha *= out;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    dl->AddRectFilled(ImVec2(0, 0), d, IM_COL32(0, 0, 0, int(255 * alpha)));
    // the bar comes in after the fade, in the Codec's green
    const float barA = alpha * std::clamp((t - 0.05f) / 0.15f, 0.f, 1.f);
    if (barA <= 0.f) return;
    const float k = std::min(d.x / 640.f, d.y / 360.f);
    const float w = 220.f * k, h = 7.f * k;
    const float x0 = (d.x - w) * 0.5f, y0 = d.y * 0.5f + 70.f * k;
    auto col = [&](int r, int g, int b, float a) {
        return IM_COL32(r, g, b, int(255.f * std::clamp(a, 0.f, 1.f) * barA));
    };
    // frame: the Codec's thin double line
    dl->AddRect(ImVec2(x0 - 3.f * k, y0 - 3.f * k), ImVec2(x0 + w + 3.f * k, y0 + h + 3.f * k),
                col(60, 255, 140, 0.55f), 0.f, 0, std::max(1.f, 0.8f * k));
    dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), col(0, 40, 20, 0.85f));
    // progress: eases toward 90% while the stage loads, 100% once it is in play
    const float target = playAt ? 1.f : std::min(1.f, t / 1.05f);
    static float shown = 0.f;
    if (t < 0.02f) shown = 0.f;
    shown += (target - shown) * 0.25f;
    const int segs = 22;
    const float gap = 1.5f * k, sw = (w - gap * (segs - 1)) / segs;
    const float sweep = std::fmod(t * 1.6f, 1.4f) - 0.2f;  // a bright band running left to right
    for (int i = 0; i < segs; i++) {
        const float sx = x0 + i * (sw + gap);
        const float u = (i + 0.5f) / segs;
        if (u > shown) {
            dl->AddRectFilled(ImVec2(sx, y0 + 1.f * k), ImVec2(sx + sw, y0 + h - 1.f * k), col(30, 110, 60, 0.25f));
            continue;
        }
        const float glow = std::max(0.f, 1.f - std::fabs(u - sweep) * 6.f);
        dl->AddRectFilled(ImVec2(sx, y0 + 1.f * k), ImVec2(sx + sw, y0 + h - 1.f * k),
                          col(int(60 + 150 * glow), 255, int(140 + 90 * glow), 0.9f));
    }
    // scan lines over the bar, as on the Codec's screen
    for (float sy = y0 - 3.f * k; sy < y0 + h + 3.f * k; sy += 2.f * k)
        dl->AddLine(ImVec2(x0 - 3.f * k, sy), ImVec2(x0 + w + 3.f * k, sy), col(0, 0, 0, 0.18f),
                    std::max(1.f, 0.5f * k));
}

bool loadingSceneActive() { return s_active; }

// The return relaunches
// the game (main.cpp restartGame, MGSTT_BOOT_TO_TITLE=1). It was black from the window's first frame to the title:
// 1.8 s of loading, then the scene's finale waiting 7 s for an end only drawing it gives, then ~3.7 s of the boot's
// Previously the hidden skip left the screen blank for 16.7 s. Now this scene shows from the first frame, the game
// starts as soon as it is loaded (no finale), and the scene stays up over the hidden skip (gx_bridge
// titleReturnPresent gives it pictures when the game makes none) until the title screen is shown; it holds 0.4 s
// more (the title's art loads then) and fades out in 0.5 s, its own sound with it. MGSTT_TITLE_RETURN_OLD=1: as before.
bool loadingSceneTitleReturn() {
    static const bool old = rt::envGet("MGSTT_TITLE_RETURN_OLD") && atoi(rt::envGet("MGSTT_TITLE_RETURN_OLD")) != 0;
    return bootToTitle() && !old;
}

void loadingSceneBackToTitle(bool skipping) {
    static u64 skipFrom = 0, shownAt = 0;
    static bool sawSkip = false;
    if (!s_active || !loadingSceneTitleReturn()) return;
    // (the game's first frames come before the boot's skip begins: not the title yet)
    if (skipping) sawSkip = true;
    else if (!sawSkip) skipping = true;
    const u64 now = nowNs();
    if (!skipFrom) skipFrom = now;
    float alpha = 1.f;
    if (skipping) {
        shownAt = 0;
        // (the skip takes ~4 s: the bar heads for 96% meanwhile)
        s_fraction = std::max(s_fraction, std::min(0.96f, 0.6f + 0.36f * float(double(now - skipFrom) / 4e9)));
    } else {
        if (!shownAt) {
            shownAt = now;
            logf("loading",
                 "back to the main menu: the title is shown, %.0f ms after the window opened; the scene "
                 "fades out",
                 double(now - s_begin) / 1e6);
        }
        s_fraction = 1.f;
        const float t = float(double(now - shownAt) / 1e9);
        alpha = std::clamp(1.f - (t - 0.4f) / 0.5f, 0.f, 1.f);
    }
    if (alpha <= 0.f) {
        loadingSceneEnd();
        return;
    }
    s_vol = std::min(s_vol, alpha * float(settings::get().volume) / 100.f);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const int v0 = dl->VtxBuffer.Size;
    loadingSceneDraw(s_fraction);
    if (alpha < 1.f)
        for (int i = v0; i < dl->VtxBuffer.Size; i++) {
            ImU32& c = dl->VtxBuffer[i].col;
            const ImU32 a = ImU32(float((c >> IM_COL32_A_SHIFT) & 0xFFu) * alpha + 0.5f);
            c = (c & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
        }
}

void loadingSceneFinale(void (*frame)()) {
    if (!s_active || s_finale) return;
    timesSave(float(double(nowNs() - s_begin) / 1e6));
    if (s_on174) {  // (the atlas may still be decoding: up to 3 s for it)
        const u64 w0 = nowNs();
        while (!s_tex174 && s_on174 && nowNs() - w0 < 3000000000ull) {
            frame();
            SDL_Delay(4);
        }
    }
    s_fraction = 1.f;
    s_finale = true;
    s_finaleNs = nowNs();
    while (!s_done && nowNs() - s_finaleNs < 7000000000ull) {
        frame();
        SDL_Delay(1);
    }
    s_faded = true;
    logf("loading", "finale %.0f ms (%s)", double(nowNs() - s_finaleNs) / 1e6,
         s_on174 ? "model scene: Snake holds the guard up from behind, 'Freeze.'; the logo leaves as dust"
                 : "sprite scene: the hold-up and the logo");
}

void loadingSceneEnd() {
    if (!s_active) return;
    s_active = false;
    if (s_loader.joinable()) s_loader.join();
    if (s_audio) {
        SDL_DestroyAudioStream(s_audio);
        s_audio = nullptr;
    }
    logf("loading", "done in %.0f ms; the game takes the window", double(nowNs() - s_begin) / 1e6);
}

}  // namespace rt::gfx
