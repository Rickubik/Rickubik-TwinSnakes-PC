// The buttons being pressed, shown over the picture (settings input_overlay: off, at the top or at the
// bottom, between the game's own gauges and item boxes). The controller is drawn whole, as it is held: the
// triggers by how far they are pulled, the sticks by where they point. With the keyboard and mouse it is
// the caps of the keys bound to an action that are down. What is shown is the player's own input, before any
// layout turns it into the game's buttons.
#include "menu_internal.h"

namespace rt::gfx {
namespace menu_impl {
namespace {

constexpr ImU32 kGlass = IM_COL32(10, 14, 18, 178), kRim = IM_COL32(150, 190, 200, 60);
constexpr ImU32 kIdle = IM_COL32(150, 178, 186, 110), kIdleText = IM_COL32(190, 208, 214, 170);
constexpr ImU32 kDown = IM_COL32(226, 248, 250, 255), kDownText = IM_COL32(10, 16, 20, 255);

struct Pen {
    ImDrawList* dl;
    ImVec2 origin;
    float k;  // pixels per unit

    ImVec2 at(float x, float y) const { return ImVec2(origin.x + x * k, origin.y + y * k); }
    float line() const { return std::max(1.f, 1.2f * k); }

    void label(float cx, float cy, float size, const char* text, ImU32 color) const {
        const float px = size * k;
        drawText(dl, s_font, px, ImVec2(at(cx, cy).x - textWidth(s_font, px, text) * 0.5f, at(cx, cy).y - px * 0.5f), color,
                 text);
    }
    void round(float cx, float cy, float r, bool down) const {
        if (down) dl->AddCircleFilled(at(cx, cy), r * k, kDown, 24);
        else dl->AddCircle(at(cx, cy), r * k, kIdle, 24, line());
    }
    void box(float x, float y, float w, float h, bool down) const {
        if (down) dl->AddRectFilled(at(x, y), at(x + w, y + h), kDown, 2.f * k);
        else dl->AddRect(at(x, y), at(x + w, y + h), kIdle, 2.f * k, 0, line());
    }
    void boxLabel(float x, float y, float w, float h, const char* text, bool down) const {
        box(x, y, w, h, down);
        label(x + w * 0.5f, y + h * 0.5f, 9.f, text, down ? kDownText : kIdleText);
    }
};

// A PlayStation face button's symbol; n: south, east, west, north
void faceSymbol(const Pen& p, float cx, float cy, int n, ImU32 color) {
    const float r = 3.6f;
    const float t = std::max(1.f, 1.4f * p.k);
    switch (n) {
    case 0:
        p.dl->AddLine(p.at(cx - r, cy - r), p.at(cx + r, cy + r), color, t);
        p.dl->AddLine(p.at(cx + r, cy - r), p.at(cx - r, cy + r), color, t);
        break;
    case 1: p.dl->AddCircle(p.at(cx, cy), r * p.k, color, 20, t); break;
    case 2: p.dl->AddRect(p.at(cx - r, cy - r), p.at(cx + r, cy + r), color, 0.f, 0, t); break;
    default: p.dl->AddTriangle(p.at(cx, cy - r), p.at(cx + r, cy + r), p.at(cx - r, cy + r), color, t); break;
    }
}

constexpr float kPadW = 226.f, kPadH = 82.f;

void drawPad(const Pen& p, const input::HeldInputs& in, bool ps) {
    const auto down = [&](int button) { return (in.buttons >> button & 1) != 0; };
    // triggers and shoulders
    for (int i = 0; i < 2; i++) {
        const float x = i ? kPadW - 48.f : 10.f;
        const float pull = std::clamp(in.travel[i], 0.f, 1.f);
        const bool pressed = down(i ? input::kPadRightTrigger : input::kPadLeftTrigger);
        p.dl->AddRect(p.at(x, 7), p.at(x + 38, 20), kIdle, 2.f * p.k, 0, p.line());
        if (pull > 0.02f) p.dl->AddRectFilled(p.at(x, 7), p.at(x + 38 * pull, 20), pressed ? kDown : kIdle, 2.f * p.k);
        p.label(x + 19, 13.5f, 9.f, i ? (ps ? "R2" : "RT") : (ps ? "L2" : "LT"), pressed ? kDownText : kIdleText);
        p.boxLabel(i ? x - 34 : x + 42, 7, 30, 13, i ? (ps ? "R1" : "RB") : (ps ? "L1" : "LB"),
                   down(i ? SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER : SDL_GAMEPAD_BUTTON_LEFT_SHOULDER));
    }
    // sticks: where they point, filled while clicked
    for (int i = 0; i < 2; i++) {
        const float cx = i ? 144.f : 34.f, cy = 51.f, reach = 11.f;
        p.round(cx, cy, 19.f, false);
        const float x = std::clamp(in.stick[i * 2], -1.f, 1.f), y = std::clamp(in.stick[i * 2 + 1], -1.f, 1.f);
        const bool click = down(i ? SDL_GAMEPAD_BUTTON_RIGHT_STICK : SDL_GAMEPAD_BUTTON_LEFT_STICK);
        const bool moved = x * x + y * y > 0.04f;
        p.dl->AddCircleFilled(p.at(cx + x * reach, cy - y * reach), 7.f * p.k, click || moved ? kDown : kIdle, 20);
        if (click) p.round(cx, cy, 19.f, false), p.dl->AddCircle(p.at(cx, cy), 21.5f * p.k, kDown, 28, p.line());
    }
    // the d-pad
    const float dx = 82.f, dy = 51.f, a = 9.f;
    p.box(dx - a * 0.5f, dy - a * 1.6f, a, a * 1.1f, down(SDL_GAMEPAD_BUTTON_DPAD_UP));
    p.box(dx - a * 0.5f, dy + a * 0.5f, a, a * 1.1f, down(SDL_GAMEPAD_BUTTON_DPAD_DOWN));
    p.box(dx - a * 1.6f, dy - a * 0.5f, a * 1.1f, a, down(SDL_GAMEPAD_BUTTON_DPAD_LEFT));
    p.box(dx + a * 0.5f, dy - a * 0.5f, a * 1.1f, a, down(SDL_GAMEPAD_BUTTON_DPAD_RIGHT));
    // Back / View and Start / Menu
    p.box(104, 33, 9, 6, down(SDL_GAMEPAD_BUTTON_BACK));
    p.box(116, 33, 9, 6, down(SDL_GAMEPAD_BUTTON_START));
    // the face buttons
    static constexpr struct {
        int button;
        float x, y;
        const char* name;
    } kFaces[] = {{SDL_GAMEPAD_BUTTON_SOUTH, 0, 13, "A"},
                  {SDL_GAMEPAD_BUTTON_EAST, 13, 0, "B"},
                  {SDL_GAMEPAD_BUTTON_WEST, -13, 0, "X"},
                  {SDL_GAMEPAD_BUTTON_NORTH, 0, -13, "Y"}};
    for (int i = 0; i < 4; i++) {
        const float cx = 195.f + kFaces[i].x, cy = 51.f + kFaces[i].y;
        const bool on = down(kFaces[i].button);
        p.round(cx, cy, 7.5f, on);
        if (ps) faceSymbol(p, cx, cy, i, on ? kDownText : kIdleText);
        else p.label(cx, cy, 9.f, kFaces[i].name, on ? kDownText : kIdleText);
    }
}

}  // namespace

void drawInputOverlay(float ui) {
    const settings::Settings& s = settings::get();
    if (!s.inputOverlay || s_open) return;
    static constexpr float kSizes[] = {0.75f, 1.f, 1.4f};
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float k = ui * kSizes[std::clamp(s.inputOverlaySize, 0, 2)], margin = 12.f * ui;
    input::HeldInputs in;
    input::heldInputs(in);
    if (!in.pad && in.keys.empty()) return;

    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float capH = 24.f, gap = 5.f, inset = 8.f, text = 13.f;
    float w = kPadW, h = kPadH;
    if (!in.pad) {
        w = inset * 2.f - gap, h = capH + inset * 2.f;
        for (const auto& key : in.keys)
            w += std::max(capH, textWidth(s_font, text * k, key.c_str()) / k + 12.f) + gap;
    }
    const ImVec2 a((screen.x - w * k) * 0.5f, s.inputOverlay == 1 ? margin : screen.y - margin - h * k);
    const ImVec2 b(a.x + w * k, a.y + h * k);
    dl->AddRectFilled(a, b, kGlass, 6.f * k);
    dl->AddRect(a, b, kRim, 6.f * k, 0, std::max(1.f, k));
    const Pen pen{dl, a, k};
    if (in.pad) {
        const bool ps = s.buttonPrompts == settings::ButtonPrompts::PlayStation ||
                        (s.buttonPrompts == settings::ButtonPrompts::Auto && input::port1PlayStation());
        drawPad(pen, in, ps);
        return;
    }
    float x = inset;
    for (const auto& key : in.keys) {
        const float cap = std::max(capH, textWidth(s_font, text * k, key.c_str()) / k + 12.f);
        pen.box(x, inset, cap, capH, true);
        pen.label(x + cap * 0.5f, inset + capH * 0.5f, text, key.c_str(), kDownText);
        x += cap + gap;
    }
}

}  // namespace menu_impl
}  // namespace rt::gfx
