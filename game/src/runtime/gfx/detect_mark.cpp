// Who is noticing Snake (setting detect_mark, in MODS; off: nothing of it runs): a soft arc around the middle of the
// picture on the side the guard is, as in Metal Gear Solid V. White and thin as he begins to wonder, stronger and wider
// as he makes sure, red once he has seen; it goes softly when he has lost him or forgets.
//
// It is the guards' own sight that says so (guards.cpp hle_GuardSight): nothing here guesses. An arc for each guard, up to
// eight. Where it points: from Snake to the guard on the ground, as the camera of the moment sees it (the camera's record,
// so with the game's cameras and with the camera mod's).
#include "detect_mark.h"

#include "../runtime.h"
#include "../settings.h"
#include "../vr/vr.h"
#include "gx_bridge_internal.h"

#include <imgui.h>

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>

namespace rt::gfx {
namespace {
struct Told {
    u32 who = 0;
    float dx = 0, dz = 0, want = 0;  // want: how strong it is to be
    bool seen = false;
    u64 at = 0;
};
struct Mark {
    u32 who = 0;
    float angle = 0, strong = 0, red = 0, beat = 0;
    float dx = 0, dz = 0;
    u64 told = 0;  // (diagnosis)
};
constexpr size_t kMost = 8;
std::mutex s_mutex;
std::array<Told, 16> s_told;
std::array<Mark, kMost> s_marks;
u64 s_last = 0;

// the picture's right and up on the ground
bool groundOf(float (&right)[2], float (&up)[2]) {
    static const u32 camAt = gameSym("CameraRecord");
    const u8* cam = camAt ? physPtr(camAt & 0x03FFFFFF, 0x3B4) : nullptr;
    if (!cam) return false;
    float v[12];
    for (int i = 0; i < 12; i++) {
        v[i] = gx_impl::asFloat(be32(cam + 0x40 + 4 * i));
        if (!std::isfinite(v[i])) return false;
    }
    right[0] = v[0], right[1] = v[8];
    up[0] = v[1] - v[2],
    up[1] = v[9] - v[10];  // (its up and its ahead: from above the first says it, from behind the other)
    const float r = std::hypot(right[0], right[1]), u = std::hypot(up[0], up[1]);
    if (r < 1e-4f || u < 1e-4f) return false;
    for (float& f : right) f /= r;
    for (float& f : up) f /= u;
    return true;
}
float nearer(float a, float to, float by) { return a < to ? std::min(to, a + by) : std::max(to, a - by); }

// an arc of light around (cx, cy): `half` its half width in radians, soft at its ends and at both edges
void arc(ImDrawList* dl, float cx, float cy, float r, float angle, float half, float thick, float cr, float cg,
         float cb, float a) {
    constexpr int kParts = 40, kBands = 4;
    static constexpr float kAt[kBands + 1] = {-1.f, -.22f, .22f, .55f, 1.7f}, kLit[kBands + 1] = {0, 1, 1, .42f, 0};
    const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
    const auto colour = [&](int i, int b) {
        const float t = float(i) / kParts * 2 - 1, q = 1 - t * t, f = q * q * kLit[b] * a;
        return IM_COL32(int(cr * 255), int(cg * 255), int(cb * 255), int(std::clamp(f, 0.f, 1.f) * 255 + .5f));
    };
    dl->PrimReserve(kParts * kBands * 6, (kParts + 1) * (kBands + 1));
    const auto n = ImDrawIdx(dl->_VtxCurrentIdx);
    for (int i = 0; i < kParts; i++)
        for (int b = 0; b < kBands; b++) {
            const int p = i * (kBands + 1) + b, q = p + kBands + 1;
            for (const int k : {p, q, q + 1, p, q + 1, p + 1}) dl->PrimWriteIdx(ImDrawIdx(n + k));
        }
    for (int i = 0; i <= kParts; i++) {
        const float t = float(i) / kParts * 2 - 1, w = angle + t * half, s = std::sin(w), k = -std::cos(w),
                    slim = 1 - .62f * t * t;
        for (int b = 0; b <= kBands; b++) {
            const float d = r + kAt[b] * thick * slim;
            dl->PrimWriteVtx(ImVec2(cx + s * d, cy + k * d), white, colour(i, b));
        }
    }
}
}  // namespace

void detectArc(ImDrawList* dl, const ImVec2& middle, float r, float angle, float s, float red, float k) {
    const float cr = 1, cg = .97f - .80f * red, cb = .94f - .80f * red, half = .20f + .20f * s,
                thick = (9 + 15 * s) * k;
    arc(dl, middle.x, middle.y, r, angle, half * 1.15f, thick * 2.6f, cr, cg, cb, .20f * s);  // (its glow)
    arc(dl, middle.x, middle.y, r, angle, half, thick, cr, cg, cb, (.30f + .55f * s) * std::min(1.f, s * 3));
}
void detectNote(u32 who, float dx, float dz, int answer, float sure, float far) {
    float want = 0;
    if (answer == 3) want = 1;
    else if (answer == 2) want = sure >= 0 ? .30f + .55f * sure : std::clamp(.80f - .35f * far, .28f, .60f);
    else if (sure > .05f) want = .30f * sure;  // (he has not forgotten yet)
    std::lock_guard lk(s_mutex);
    Told* to = nullptr;
    for (Told& t : s_told) {
        if (t.who == who) {
            to = &t;
            break;
        }
        if (!to || t.at < to->at) to = &t;
    }
    *to = {who, dx, dz, want, answer == 3 && (sure < 0 || sure >= 1), SDL_GetTicks()};
}

void detectDraw() {
    const u64 now = SDL_GetTicks();
    const float dt = s_last ? std::min(.1f, float(now - s_last) / 1000) : 0;
    s_last = now;
    const bool on = settings::get().detectMark && inHand() && !menuOpen();
    std::array<Told, 16> told;
    {
        std::lock_guard lk(s_mutex);
        told = s_told;
    }
    if (on)
        for (const Told& t : told) {  // who has something to say has a mark
            if (!t.who || now - t.at > 250 || t.want <= 0) continue;
            Mark* m = nullptr;
            for (Mark& k : s_marks)
                if (k.who == t.who) m = &k;
            if (!m)
                for (Mark& k : s_marks)
                    if (k.strong <= 0 && (!m || !k.who)) m = &k;
            if (!m) continue;
            if (m->who != t.who) *m = {}, m->who = t.who, m->dx = t.dx, m->dz = t.dz;
        }
    float right[2], up[2];
    const bool seen = on && groundOf(right, up);
    const ImGuiIO& io = ImGui::GetIO();
    const float k = std::min(io.DisplaySize.x / 1920, io.DisplaySize.y / 1080), cx = io.DisplaySize.x / 2,
                cy = io.DisplaySize.y * .51f;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    for (Mark& m : s_marks) {
        if (!m.who) continue;
        const Told* t = nullptr;
        for (const Told& x : told)
            if (x.who == m.who && now - x.at <= 250) t = &x;
        const float want = on && t ? t->want : 0;
        m.strong = nearer(m.strong, want, dt / (want > m.strong ? .22f : .95f));
        m.red = nearer(m.red, on && t && t->seen ? 1.f : 0.f, dt / (t && t->seen ? .14f : .80f));
        if (t && want > 0)
            m.dx += (t->dx - m.dx) * std::min(1.f, dt * 12), m.dz += (t->dz - m.dz) * std::min(1.f, dt * 12);
        if (m.strong <= 0) {
            m = {};
            continue;
        }
        if (!seen) continue;
        m.beat += dt;
        const float x = m.dx * right[0] + m.dz * right[1], y = m.dx * up[0] + m.dz * up[1], angle = std::atan2(x, y);
        const float pulse = 1 - .10f * m.red * (1 + std::sin(m.beat * 11));
        detectArc(dl, ImVec2(cx, cy), 338 * k, angle, std::min(1.f, m.strong * pulse), m.red, k);
        static const bool log = envFlag("MGSTT_GUARD_LOG");
        if (log && now - m.told >= 200)
            m.told = now,
            logf("mark", "guard %08X strong %.2f red %.2f angle %.2f want %.2f", m.who, m.strong, m.red, angle, want);
    }
}
}  // namespace rt::gfx
