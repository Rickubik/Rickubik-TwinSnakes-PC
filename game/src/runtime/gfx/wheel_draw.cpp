// The weapon wheel's look (weapon_wheel.h): cards round a ring, each with the game's own picture of the weapon, its rounds
// and its name, in the codec's green and seen through. It grows out of the middle turning, and goes back into it turning the
// other way; the one pointed at stands out, those he may not have here are dim.
//  - the pictures are the running game's, read from its memory as the wheel opens: line drawings in red or blue on a dark
//    body. The lines become green light, the body dark green glass, both drawn out to four times their size
// All of it by the clock, not by the game's pictures: behind it the game is slow (gx_frames.cpp wheelPicture).
#include "../weapon_wheel.h"

#include "../guest_peek.h"
#include "menu_internal.h"
#include "tex_dump.h"

#include <xxhash.h>
#include <utility>

namespace rt::gfx {
void subtitlesUpscaleMask(const std::vector<u8>& native, u32 width, u32 height,
                          std::vector<u8>& result);  // (subtitles_hd.cpp)

namespace {
constexpr u32 kHeader = 52, kBig = 4;  // the game's record of a weapon's picture: a GXTexObj and its GXTlutObj
constexpr float kTurn = -1.75f;  // radians it turns as it grows
constexpr ImU32 kGreen = IM_COL32(120, 236, 170, 255), kGlow = IM_COL32(206, 255, 224, 255),
                kGlass = IM_COL32(3, 26, 17, 255), kLitGlass = IM_COL32(14, 86, 56, 255);

struct Picture {
    u64 seen = 0;  // of its bytes
    ImTextureID texture = 0;
    float w = 0, h = 0;
};
Picture s_pictures[32];

ImU32 faint(ImU32 c, float a) {
    return (c & ~IM_COL32_A_MASK) | ImU32(std::clamp(a, 0.f, 1.f) * float(c >> IM_COL32_A_SHIFT) + 0.5f)
                                        << IM_COL32_A_SHIFT;
}

// The picture of the weapon in that slot, as the running game has it (another area may have it elsewhere)
void look(int slot) {
    static const u32 icons = gameSym("WeaponIcons");
    if (!icons || slot < 0 || slot >= int(std::size(s_pictures))) return;
    const u32 at = icons + kHeader * u32(slot);
    if (!isMem1(at) || !isMem1(at + kHeader)) return;
    const u32 shape = rd32(at + 8), w = (shape & 1023) + 1, h = (shape >> 10 & 1023) + 1, format = shape >> 20 & 15;
    const u32 from = 0x80000000u | (rd32(at + 12) & 0xFFFFFF) << 5, colours = 0x80000000u | (rd32(at + 36) & 0xFFFFFF)
                                                                                                << 5;
    const u32 tlutFormat = rd32(at + 32) >> 10 & 3, entries = format == 8 ? 16 : format == 9 ? 256 : 0;
    if (w < 16 || h < 16 || w > 256 || h > 256 || (format != 8 && format != 9 && format != 14)) return;
    const u32 bytes = (w + 7) / 8 * 8 * (format == 9 ? (h + 3) / 4 * 4 : (h + 7) / 8 * 4);
    std::vector<u8> pixels(bytes), tlut(entries * 2);
    if (!guestPeek(from, pixels.data(), bytes) || (entries && !guestPeek(colours, tlut.data(), entries * 2))) return;
    const u64 seen = XXH64(pixels.data(), bytes, XXH64(tlut.data(), tlut.size(), shape));
    Picture& p = s_pictures[slot];
    if (p.seen == seen) return;
    p.seen = seen;
    std::vector<u8> rgba;
    if (!texdump::decodeRgba(format, w, h, pixels.data(), tlutFormat, tlut.data(), entries, rgba)) return;
    const u32 n = w * h;
    const auto light = [&](u32 i) { return int(std::max({rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]})); };
    // the lines: what is brighter than the body, up to what most of them have
    std::vector<int> bright;
    for (u32 i = 0; i < n; i++)
        if (rgba[i * 4 + 3] > 128 && light(i) > 84) bright.push_back(light(i));
    int most = 200;
    if (!bright.empty()) {
        std::nth_element(bright.begin(), bright.begin() + bright.size() * 3 / 4, bright.end());
        most = std::max(130, bright[bright.size() * 3 / 4]);
    }
    std::vector<u8> ink(n * 4), body(n * 4), inkBig, bodyBig;
    for (u32 i = 0; i < n; i++) {
        const int a = rgba[i * 4 + 3];
        ink[i * 4 + 3] = u8(std::clamp((light(i) - 78) * 255 / (most - 78), 0, 255) * a / 255);
        body[i * 4 + 3] = u8(a);
    }
    subtitlesUpscaleMask(ink, w, h, inkBig);
    subtitlesUpscaleMask(body, w, h, bodyBig);
    std::vector<u8> out(size_t(n) * kBig * kBig * 4);
    if (inkBig.size() != out.size() || bodyBig.size() != out.size()) return;
    for (size_t i = 0; i < out.size(); i += 4) {
        const float k = float(inkBig[i + 3]) / 255.f, b = float(bodyBig[i + 3]) / 255.f * 0.72f;
        out[i] = u8(10.f + k * 186.f), out[i + 1] = u8(70.f + k * 185.f), out[i + 2] = u8(46.f + k * 172.f);
        out[i + 3] = u8(std::max(k, b) * 255.f);
    }
    p.texture = aurora_imgui_add_texture(w * kBig, h * kBig, out.data());
    p.w = float(w), p.h = float(h);
}

void words(ImDrawList* dl, float px, ImVec2 at, float side, ImU32 colour, const char* text, float tracking) {
    drawText(dl, s_font, px, ImVec2(at.x - textWidth(s_font, px, text, tracking) * side, at.y), colour, text, tracking,
             faint(kGlass, float(colour >> IM_COL32_A_SHIFT) / 340.f));
}

void card(ImDrawList* dl, const wheel::Card& c, bool now, ImVec2 mid, float w, float glow, float a) {
    const float h = w * 0.8f, line = std::max(1.f, w / 110.f), dim = c.may ? 1.f : 0.4f;
    const ImVec2 p0(mid.x - w * 0.5f, mid.y - h * 0.5f), p1(mid.x + w * 0.5f, mid.y + h * 0.5f);
    dl->AddRectFilled(p0, p1, faint(kGlass, a * 0.68f));
    dl->AddRectFilledMultiColor(p0, p1, faint(kLitGlass, a * (0.12f + 0.75f * glow)),
                                faint(kLitGlass, a * (0.12f + 0.75f * glow)),
                                faint(kLitGlass, a * (0.4f + 0.5f * glow)), faint(kLitGlass, a * (0.4f + 0.5f * glow)));
    for (float y = p0.y + line * 2.f; y < p1.y; y += line * 4.f)  // (a screen's lines, as the codec's)
        dl->AddLine(ImVec2(p0.x, y), ImVec2(p1.x, y), faint(kGreen, a * 0.055f), line);
    if (c.slot >= 0 && c.slot < int(std::size(s_pictures)) && s_pictures[c.slot].texture) {
        const Picture& p = s_pictures[c.slot];
        const float k = std::min(w * 0.9f / p.w, h * 0.66f / p.h), pw = p.w * k * 0.5f, ph = p.h * k * 0.5f,
                    y = p0.y + h * 0.38f;
        dl->AddImage(p.texture, ImVec2(mid.x - pw, y - ph), ImVec2(mid.x + pw, y + ph), ImVec2(0, 0), ImVec2(1, 1),
                     IM_COL32(255, 255, 255, int(255.f * a * dim)));
    }
    const float px = w * 0.135f, tr = px * 0.04f, right = p1.x - w * 0.05f;
    if (c.counted) {
        char rounds[24];
        snprintf(rounds, sizeof rounds, "%d/%d", c.ammo, c.most);
        words(dl, px, ImVec2(right, p1.y - px * 2.15f), 1.f, faint(kGlow, a * dim * (c.ammo ? 0.92f : 0.5f)), rounds,
              tr);
    }
    const float name =
        px * std::min(1.f, w * 0.84f / std::max(1.f, textWidth(s_font, px, c.name, tr)));  // (a long one, smaller)
    words(dl, name, ImVec2(right, p1.y - px * 0.68f - name * 0.5f), 1.f, faint(glow > 0.5f ? kGlow : kGreen, a * dim),
          c.name, tr);
    dl->AddRect(p0, p1, faint(glow > 0.5f ? kGlow : kGreen, a * (0.42f + 0.58f * glow) * (c.may ? 1.f : 0.6f)), 0.f, 0,
                line * (1.f + glow));
    if (now)
        dl->AddRectFilled(ImVec2(p0.x, p0.y), ImVec2(p0.x + w * 0.045f, p1.y),
                          faint(kGlow, a * 0.9f));  // (in his hand)
    if (glow > 0.05f) {
        const float out = w * 0.05f * glow;
        brackets(dl, ImVec2(p0.x - out, p0.y - out), ImVec2(p1.x + out, p1.y + out), w * 0.16f, faint(kGlow, a * glow),
                 line * 2.f);
    }
}
}  // namespace

void wheelDraw() {
    const wheel::Look& l = wheel::look();
    static float glow[wheel::kPlaces];
    static bool there = false;
    static u64 last = 0;
    if (l.size <= 0.f || !l.count) {
        there = false;
        return;
    }
    const u64 now = SDL_GetTicksNS();
    const float dt = there ? float(std::min<u64>(now - last, 100000000)) * 1e-9f : 0.f;
    last = now;
    if (!std::exchange(there, true)) {
        std::fill(std::begin(glow), std::end(glow), 0.f);
        for (int i = 0; i < l.count; i++) look(l.cards[i].slot);
    }
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const float tall = std::min(size.y, size.x * 0.75f), rest = 1.f - l.size, e = 1.f - rest * rest * rest,
                a = std::min(1.f, l.size * 1.7f);
    const ImVec2 mid(size.x * 0.5f, size.y * 0.5f);
    // as wide as so many cards need, no wider than the picture has room for
    const float ring = tall * (l.count > 12   ? 0.365f
                               : l.count > 10 ? 0.35f
                               : l.count > 8  ? 0.325f
                               : l.count > 6  ? 0.295f
                                              : 0.26f);
    const float w = std::min(tall * 0.185f, 2.f * 3.14159265f * ring / float(std::max(l.count, 3)) * 0.93f);
    const float grown = 0.22f + 0.78f * e, turn = kTurn * (1.f - e), r = ring * grown;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    dl->AddRectFilled(ImVec2(0, 0), size, faint(kGlass, a * 0.26f));
    // the middle: what is pointed at, or what he has
    const float hub = std::max(tall * 0.085f, r - w * 0.62f * grown);
    const int shown = l.lit >= 0 ? l.lit : l.now;
    dl->AddCircleFilled(mid, hub, faint(kGlass, a * 0.6f), 72);
    dl->AddCircle(mid, hub, faint(kGreen, a * 0.55f), 72, std::max(1.f, tall / 720.f));
    dl->AddCircle(mid, hub * 0.955f, faint(kGreen, a * 0.18f), 72, std::max(1.f, tall / 1080.f));
    for (int i = 0; i < l.count; i++) {
        const float at = 2.f * 3.14159265f * (float(i) + 0.5f) / float(l.count) + turn;
        const ImVec2 way(std::sin(at), -std::cos(at));
        dl->AddLine(ImVec2(mid.x + way.x * hub * 0.9f, mid.y + way.y * hub * 0.9f),
                    ImVec2(mid.x + way.x * hub, mid.y + way.y * hub), faint(kGreen, a * 0.5f),
                    std::max(1.f, tall / 900.f));
        glow[i] += std::clamp((i == l.lit ? 1.f : 0.f) - glow[i], -dt / 0.09f, dt / 0.06f);
    }
    if (l.lit >= 0) {
        const float at = 2.f * 3.14159265f * float(l.lit) / float(l.count) + turn, wide = 0.13f;
        const auto on = [&](float angle, float out) {
            return ImVec2(mid.x + std::sin(angle) * hub * out, mid.y - std::cos(angle) * hub * out);
        };
        dl->AddTriangleFilled(on(at, 0.93f), on(at + wide, 0.79f), on(at - wide, 0.79f), faint(kGlow, a * 0.95f));
    }
    if (shown >= 0 && e > 0.7f) {
        const wheel::Card& c = l.cards[shown];
        const float px = std::min(tall * 0.042f, hub * 0.32f),
                    seen = a * (c.may ? 1.f : 0.45f) * (l.lit >= 0 ? 1.f : 0.6f), tr = px * 0.06f;
        const float fits = std::min(1.f, hub * 1.6f / std::max(1.f, textWidth(s_font, px, c.name, tr)));
        words(dl, px * fits, ImVec2(mid.x, mid.y - px * (c.counted ? 1.f : 0.5f)), 0.5f, faint(kGlow, seen), c.name,
              tr * fits);
        if (c.counted) {
            char rounds[24];
            snprintf(rounds, sizeof rounds, "%d / %d", c.ammo, c.most);
            words(dl, px * 0.78f, ImVec2(mid.x, mid.y + px * 0.16f), 0.5f, faint(kGreen, seen), rounds, tr);
        }
    }
    // the cards, the one pointed at over the others
    for (int over = 0; over < 2; over++)
        for (int i = 0; i < l.count; i++) {
            if ((i == l.lit) != (over == 1)) continue;
            const float at = 2.f * 3.14159265f * float(i) / float(l.count) + turn, g = glow[i];
            card(dl, l.cards[i], i == l.now,
                 ImVec2(mid.x + std::sin(at) * r * (1.f + 0.035f * g), mid.y - std::cos(at) * r * (1.f + 0.035f * g)),
                 w * grown * (1.f + 0.14f * g), g, a);
        }
}
}  // namespace rt::gfx
