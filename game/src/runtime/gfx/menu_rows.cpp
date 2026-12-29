// The settings menu: the rows every page is built from.
#include "menu_internal.h"

#include <cstring>
#include <unordered_set>

// ---------------------------------------------------------------------------------------
// rows
// ---------------------------------------------------------------------------------------
// A page is a list of rows: a label on the left, its value from s_valueX. One row is selected
// (the controller's and keyboard's cursor; hovering with a moving mouse selects too) and gets
// this frame's left/right, accept and clear presses.
namespace rt::gfx {
namespace menu_impl {

float s_ui = 1.f;      // size of the UI: the display's height / 1080
// On a phone the display's height is a few centimeters: the UI made for a 1080-line monitor was too
// small to read and to hit. A touch screen under 4 inches tall (its pixels over other platform's
// density) gets a UI up to 1.6 times bigger, and the panel takes the whole screen.
float touchUiBoost(ImVec2 disp) {
    if (const char* e = rt::envGet("MGSTT_MENU_BOOST"))
        return std::clamp(float(atof(e)), 1.f, 2.f);  // (tests: a phone's layout)
    (void)disp;
    return 1.f;
}
float s_valueX = 0.f;  // where values start in a row
RowInput s_in;
int s_row = 0;               // rows drawn so far on this page
bool s_scrollToSel = false;  // the selection moved: bring it into view
const char* s_help = nullptr;  // the selected row's description
float s_rowTallH = 0.f;        // rowBegin: the next row's height when it is taller than a line (0: a line)

void bodyFont(float px) { ImGui::SetWindowFontScale(px / kFontPx); }

// The room a row's label has before the value column (rows draw their labels 20 px in).
float labelRoom() { return s_valueX - (ImGui::GetCursorPosX() + 20.f * s_ui) - 14.f * s_ui; }
// A label longer than its column is drawn smaller, down to this much; what still does not fit is cut.
constexpr float kSmallestLabel = 0.72f;
float labelScale(const char* text) {
    const float room = labelRoom(), w = ImGui::CalcTextSize(text).x;
    return room > 0.f && w > room ? std::max(kSmallestLabel, room / w) : 1.f;
}
bool labelTooLong(const char* text) {
    const float room = labelRoom();
    return room > 0.f && ImGui::CalcTextSize(lang::t(text)).x * kSmallestLabel > room;
}

// A label too long for its column even so ends in "..." at the column's edge instead of running under the
// value (RetroAchievements' long names: "We're on an Express Elevator to Hell, Going Down!"). Whole
// UTF-8 characters are dropped.
const char* fitLabel(const char* text, float scale, std::string& buf) {
    const float room = labelRoom() / scale;
    if (room <= 0.f || ImGui::CalcTextSize(text).x <= room + 0.5f) return text;
    buf = text;
    const float dots = ImGui::CalcTextSize("...").x;
    while (!buf.empty() && ImGui::CalcTextSize(buf.c_str()).x + dots > room) {
        while (!buf.empty() && (static_cast<unsigned char>(buf.back()) & 0xC0) == 0x80) buf.pop_back();
        if (!buf.empty()) buf.pop_back();
    }
    while (!buf.empty() && (buf.back() == ' ' || buf.back() == ',')) buf.pop_back();
    buf += "...";
    return buf.c_str();
}

bool rowBegin(const char* text, const char* help) {
    const int idx = s_row++;
    int& selRow = s_rowSel[s_section];
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetFrameHeight(), padY = ImGui::GetStyle().ItemSpacing.y * 0.5f;
    // s_rowTallH > 0: a taller row (the achievement list's cards) - its highlight, mouse and scrolling take it all
    const ImVec2 a(p.x, p.y - padY),
        b(p.x + ImGui::GetContentRegionAvail().x, s_rowTallH > 0.f ? p.y - padY + s_rowTallH : p.y + h + padY);
    const ImGuiIO& io = ImGui::GetIO();
    if ((io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f) && ImGui::IsWindowHovered() &&
        ImGui::IsMouseHoveringRect(a, b)) {
        selRow = idx;
        s_footSel = -1;
    }
    const bool sel = idx == selRow && s_footSel < 0;
    if (sel) {  // (the highlight: a cyan wash, a thin frame, a bright bar at the left; red in the secret menu)
        dl->AddRectFilled(a, b, s_secret ? IM_COL32(110, 0, 0, 150) : alpha(kHolo, 41));
        dl->AddRect(a, b, s_secret ? IM_COL32(255, 70, 70, 90) : alpha(kAmber, 77), 0.f, 0, 1.f);
        dl->AddRectFilled(a, ImVec2(a.x + 4.f * s_ui, b.y), IM_COL32(220, 30, 30, 242));  // (red, as the pause)
        // (copied: some pages build their descriptions on the fly)
        static std::string helpText;
        helpText = help ? lang::t(help) : "";
        s_help = help ? helpText.c_str() : nullptr;
        if (s_scrollToSel) {
            s_scrollToSel = false;
            if (idx == 0) ImGui::SetScrollY(0.f);  // the page's first heading too
            else ImGui::ScrollToRect(ImGui::GetCurrentWindow(), ImRect(a, b), ImGuiScrollFlags_KeepVisibleEdgeY);
        }
    }
    static std::string fitted;
    const float scale = labelScale(lang::t(text));  // (both measured from the row's start, before the move in)
    const char* label = fitLabel(lang::t(text), scale, fitted);
    if (automatedRun()) {  // (the lab's list of the options: each row as it is chosen, and the names that do not fit)
        static std::string told;
        static std::unordered_set<std::string> cut;
        const std::string now = std::string(kSectionNames[s_section]) + " " + std::to_string(idx) + " | " + text;
        if (sel && told != now) logf("menu", "row: %s | %s", (told = now).c_str(), lang::t(text));
        if (strcmp(label, lang::t(text)) && cut.insert(now).second)
            logf("menu", "row cut short: %s | %s", now.c_str(), label);
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x + 20.f * s_ui, p.y));
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, sel        ? vec(kSelText)
                                         : s_secret ? vec(IM_COL32(240, 196, 196, 255))
                                                    : vec(kText));
    if (scale == 1.f) ImGui::TextUnformatted(label);
    else {  // (smaller, in the middle of the row's height)
        const float px = ImGui::GetFontSize() * scale;
        dl->AddText(ImGui::GetFont(), px, ImVec2(p.x + 20.f * s_ui, p.y + (h - px) * 0.5f),
                    ImGui::GetColorU32(ImGuiCol_Text), label);
        ImGui::Dummy(ImVec2(1.f, ImGui::GetFontSize()));
    }
    ImGui::PopStyleColor();
    ImGui::SameLine(s_valueX);
    return sel;
}

// a framed box for a value (buttons; the values have none)
void valueFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, bool sel, bool hot) {
    dl->AddRectFilled(a, b,
                      hot ? (s_secret ? IM_COL32(120, 20, 20, 120) : alpha(kHolo, 50))
                          : (s_secret ? IM_COL32(40, 8, 10, 235) : kFrame),
                      0.f);
    const ImU32 edge = s_secret ? IM_COL32(255, 80, 80, 255) : kAmber;  // (the secret menu: red)
    dl->AddRect(a, b, sel ? alpha(edge, 230) : alpha(edge, hot ? 140 : 90), 0.f, 0, 1.f);
}

// the value column's width: from s_valueX to the row's end
float valueWidth() { return std::max(120.f * s_ui, ImGui::GetContentRegionAvail().x - 24.f * s_ui); }

// a value: centred in the value column, cyan arrows either side while
// its row is selected (dim where it cannot go further), smaller where it is long
int s_valueRow = -1;  // the row the last centred value was drawn on (choiceStep's position marks)
ImVec2 s_valueA, s_valueB;
void centredValue(ImDrawList* dl, ImVec2 p, float w, float h, const char* text, bool sel, bool canPrev, bool canNext,
                  ImU32 col) {
    const ImU32 tc = col ? col : (sel ? kSelText : s_secret ? IM_COL32(240, 196, 196, 255) : kText);
    const float room = w - 80.f * s_ui;
    float px = ImGui::GetFontSize();
    const float tw = ImGui::GetFont()->CalcTextSizeA(px, FLT_MAX, 0.f, text).x;
    if (tw > room && tw > 0.f) px *= room / tw;
    const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(px, FLT_MAX, 0.f, text);
    dl->AddText(ImGui::GetFont(), px, ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f), tc, text);
    if (sel) {
        const float ah = h * 0.2f, cy = p.y + h * 0.5f, inset = 14.f * s_ui;
        auto arrow = [&](float x, float dir, bool on) {
            const ImU32 c = on ? (s_secret ? IM_COL32(255, 80, 80, 255) : kAmber) : alpha(kDim, 80);
            dl->AddTriangleFilled(ImVec2(x + dir * ah, cy), ImVec2(x - dir * ah, cy - ah * 1.2f),
                                  ImVec2(x - dir * ah, cy + ah * 1.2f), c);
        };
        arrow(p.x + inset, -1.f, canPrev);
        arrow(p.x + w - inset, +1.f, canNext);
    }
    s_valueRow = s_row - 1;
    s_valueA = p;
    s_valueB = ImVec2(p.x + w, p.y + h);
}

// ON / OFF switch (the word, centred, cyan when on)
bool onOff(const char* id, bool& v, bool sel) {
    const float w = valueWidth(), h = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(id);
    const bool clicked = ImGui::InvisibleButton("##onoff", ImVec2(w, h));
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 onCol = s_secret ? IM_COL32(255, 110, 110, 255) : kAmber;
    centredValue(
        dl, p, w, h, v ? lang::t("ON") : lang::t("OFF"), sel, v, !v,
        v ? (sel ? kSelText : onCol)
          : (s_secret ? (sel ? IM_COL32(240, 196, 196, 255) : IM_COL32(150, 105, 105, 255)) : (sel ? kText : kDim)));
    if (clicked) v = !v;
    return clicked;
}

bool toggleRow(const char* text, bool& v, const char* help) {
    const bool sel = rowBegin(text, help);
    bool changed = onOff(text, v, sel);
    if (sel && (s_in.accept || s_in.dxFirst != 0)) {  // (held: once)
        v = !v;
        changed = true;
    }
    return changed;
}

// a value another setting holds: the row in grey, without arrows; it can be selected, and its description says why
void lockedRow(const char* text, const char* value, const char* help) {
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha,
                        ImGui::GetStyle().Alpha * 0.45f);  // (the label; the frame is drawn as ever)
    rowBegin(text, help);
    ImGui::PopStyleVar();
    const float w = valueWidth(), h = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, h));
    centredValue(ImGui::GetWindowDrawList(), p, w, h, lang::t(value), false, false, false, alpha(kDim, 130));
}

// a value with arrows either side: the mouse clicks one half, the controller presses left/right.
// Returns the step clicked (-1 / +1, 0 none).
int selector(const char* id, const char* text, bool canPrev, bool canNext, bool sel) {
    text = lang::t(text);
    const float w = valueWidth(), h = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(id);
    const bool clicked = ImGui::InvisibleButton("##selector", ImVec2(w, h));
    ImGui::PopID();
    centredValue(ImGui::GetWindowDrawList(), p, w, h, text, sel, canPrev, canNext, 0);
    if (!clicked) return 0;
    return ImGui::GetIO().MousePos.x < p.x + w * 0.5f ? -1 : +1;
}

// one of `n` choices: left/right step (stopping at the ends), A goes round. Three or more: marks
// under the value say where it sits in its list
int choiceStep(int cur, int n, int clickStep, bool sel) {
    int next = std::clamp(cur + clickStep + (sel ? s_in.dx : 0), 0, n - 1);
    if (sel && s_in.accept) next = (cur + 1) % n;
    if (n >= 3 && n <= 16 && s_valueRow == s_row - 1) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float pw = (n >= 13  ? 10.f
                          : n >= 4 ? 14.f
                                   : 20.f) *
                         s_ui,
                    gap = (n >= 13 ? 4.f : 6.f) * s_ui, total = float(n) * pw + float(n - 1) * gap;
        const float x0 = (s_valueA.x + s_valueB.x - total) * 0.5f, y = s_valueB.y - 3.f * s_ui;
        for (int i = 0; i < n; i++)
            dl->AddRectFilled(ImVec2(x0 + float(i) * (pw + gap), y),
                              ImVec2(x0 + float(i) * (pw + gap) + pw, y + 2.f * s_ui),
                              i == cur ? (s_secret ? IM_COL32(255, 80, 80, 255) : kAmber)
                                       : (s_secret ? IM_COL32(80, 30, 30, 255) : IM_COL32(45, 70, 76, 255)));
        s_valueRow = -1;
    }
    return next;
}

// the aspect ratios in the menu's order, narrowest to widest, then Match window (the stored
// numbers have 48:9 after Match window: it came later)
bool aspectRow(const char* text, settings::Aspect& value, const char* help) {
    using settings::Aspect;
    static constexpr Aspect kOrder[] = {Aspect::R4_3,  Aspect::R16_9, Aspect::R16_10, Aspect::R21_9,
                                        Aspect::R32_9, Aspect::R48_9, Aspect::Window};
    constexpr int n = int(sizeof kOrder / sizeof kOrder[0]);
    int cur = 0;
    for (int i = 0; i < n; i++)
        if (kOrder[i] == value) cur = i;
    const bool sel = rowBegin(text, help);
    const int next = choiceStep(cur, n, selector(text, settings::aspectName(value), cur > 0, cur < n - 1, sel), sel);
    if (next == cur) return false;
    value = kOrder[next];
    return true;
}

// 30 or 60 (settings.h kFpsChoices): the game's
// own cadence, the retrace stays at 60 (above 60 the game ran too fast: no high frame rate mode)
bool fpsRow(const char* text, int& fps, const char* help) {
    const bool sel = rowBegin(text, help);
    constexpr int n = int(std::size(settings::kFpsChoices));
    int cur = 0;
    for (int i = 0; i < n; i++)
        if (settings::kFpsChoices[i] == fps) cur = i;
    char buf[16];
    snprintf(buf, sizeof buf, lang::t("%d FPS"), fps);
    // the 30 is the game's own rate
    const char* label = fps == 30 ? lang::t("Game native") : buf;
    const int next = choiceStep(cur, n, selector(text, label, cur > 0, cur < n - 1, sel), sel);
    if (settings::kFpsChoices[next] == fps) return false;
    fps = settings::kFpsChoices[next];
    return true;
}

// 0..100: a bar the mouse drags, left/right step 5
// The Controls page's stick meter: port 1's control stick as it is (dot), the deadzone (shaded)
// and what the game gets after the deadzone and sensitivity (gold), to tune both by eye.
const char* stickCurveLabel(settings::StickCurve c) {
    switch (c) {
    case settings::StickCurve::Linear: return "Linear";
    case settings::StickCurve::GameCube: return "GameCube";
    default: return lang::t("Smooth");
    }
}

// a drawing's text, smaller where the panel is too narrow for it (4:3)
float textFitted(ImDrawList* dl, float x, float cy, float right, ImU32 col, const char* text) {
    const float w = ImGui::CalcTextSize(text).x, room = right - x;
    const float px = ImGui::GetFontSize() * (w > room && room > 0.f ? std::max(0.6f, room / w) : 1.f);
    dl->AddText(ImGui::GetFont(), px, ImVec2(x, cy - px * 0.5f), col, text);
    return x + w * px / ImGui::GetFontSize();
}

// port 1's control stick (the controller's left stick) or C-stick (its right one): where it is, the
// deadzone, and what the game gets - the rate for the control stick, the
// fraction of its range for the C-stick
void stickMeter(bool mainStick) {
    static float sx[2] = {}, sy[2] = {};
    static bool pads[2] = {};
    const int k = mainStick ? 0 : 1;
    float& rx = sx[k];
    float& ry = sy[k];
    bool& pad = pads[k];
    if (input::JoystickAccess joy; joy) {  // (else the last reading: the input thread is scanning)
        const auto src = aurora::pad::port_controller(0);
        SDL_Gamepad* g = src ? SDL_GetGamepadFromID(aurora::input::gamepad_for_source(src)) : nullptr;
        pad = g != nullptr;
        if (g) {
            rx = float(SDL_GetGamepadAxis(g, mainStick ? SDL_GAMEPAD_AXIS_LEFTX : SDL_GAMEPAD_AXIS_RIGHTX)) / 32767.f;
            ry = float(SDL_GetGamepadAxis(g, mainStick ? SDL_GAMEPAD_AXIS_LEFTY : SDL_GAMEPAD_AXIS_RIGHTY)) / 32767.f;
        }
    }
    if (static const char* test = rt::envGet("MGSTT_STICK_METER_TEST"); test) {  // "x,y[,cx,cy]" (screenshots)
        float v[4] = {};
        const int n = sscanf(test, "%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3]);
        if (n >= 2 * (k + 1)) {
            pad = true;
            rx = v[2 * k];
            ry = v[2 * k + 1];
        }
    }
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float r = 54.f * s_ui, size = 2.f * r + 16.f * s_ui;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c(p.x + s_valueX + r + 8.f * s_ui, p.y + size * 0.5f);
    if (!pad) {
        dl->AddText(ImVec2(p.x + 18.f * s_ui, p.y), kDim,
                    mainStick ? lang::t("Connect a controller to see its control stick here.")
                              : lang::t("Connect a controller to see its C-stick here."));
        ImGui::Dummy(ImVec2(0.f, ImGui::GetFrameHeight()));
        return;
    }
    const auto& st = settings::get();
    const float dz = float(mainStick ? st.stickDeadzone : st.cStickDeadzone) / 100.f;
    // the dot: the rate the stick gives the game (0..1 of its maximum), or
    // the C-stick's fraction of its range
    float ox = 0.f, oy = 0.f;
    s8 gx = 0, gy = 0;
    if (mainStick) input::mainStickToGame(rx, ry, gx, gy, &ox, &oy);
    else input::cStickToGame(rx, ry, gx, gy, &ox, &oy);
    auto at = [&](float x, float y) {
        const float m = std::sqrt(x * x + y * y), k = m > 1.05f ? 1.05f / m : 1.f;  // (a keyboard's diagonal)
        return ImVec2(c.x + x * k * r, c.y + y * k * r);
    };
    dl->AddCircleFilled(c, r, IM_COL32(8, 26, 16, 220), 64);
    dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), alpha(kDim, 50), 1.f);
    dl->AddLine(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y + r), alpha(kDim, 50), 1.f);
    dl->AddCircle(c, r, alpha(kGold, 110), 64, 1.5f);
    if (dz > 0.f) {
        dl->AddCircleFilled(c, r * dz, alpha(kAmber, 45), 48);
        dl->AddCircle(c, r * dz, alpha(kAmber, 150), 48, 1.f);
    }
    dl->AddLine(c, at(ox, oy), alpha(kGold, 140), 2.f * s_ui);
    dl->AddCircleFilled(at(rx, ry), 4.f * s_ui, kText, 16);
    dl->AddCircleFilled(at(ox, oy), 6.f * s_ui, kGold, 16);
    char buf[96];
    if (mainStick)
        snprintf(buf, sizeof buf, lang::t("STICK %3.0f%%   TURN %3.0f%%   PITCH %3.0f%%"),
                 std::min(1.f, std::sqrt(rx * rx + ry * ry)) * 100.f, std::fabs(ox) * 100.f, std::fabs(oy) * 100.f);
    else
        snprintf(buf, sizeof buf, lang::t("STICK %3.0f%%   TO THE GAME %3.0f%%"),
                 std::min(1.f, std::sqrt(rx * rx + ry * ry)) * 100.f,
                 std::min(1.f, std::sqrt(ox * ox + oy * oy)) * 100.f);
    textFitted(dl, c.x + r + 24.f * s_ui, c.y,
               ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x - 10.f * s_ui, kDim, buf);
    ImGui::Dummy(ImVec2(0.f, size));
}

// Port 1's triggers, like Dolphin's controller page: how far each is pulled, where it clicks (the
// tick), the click lighting up, and what the game gets
// (its PADClamp reads 30 and less as nothing and 170 as all: (v - 30) / 140).
void triggerMeter() {
    static input::TriggerView v{};
    static bool pad = false;
    static u64 lastTb = 0;
    if (const u64 now = tbNow(); now - lastTb > kTbClock / 120) {  // (read once a frame at most)
        lastTb = now;
        input::TriggerView n{};
        const int got = input::port1Triggers(n);
        if (got > 0) v = n;
        if (got >= 0) pad = got > 0;  // (-1: the input thread is scanning - the last reading)
    }
    if (static const char* test = rt::envGet("MGSTT_TRIGGER_METER_TEST"); test) {  // "l,r" travel (screenshots)
        float l = 0.f, r = 0.f;
        if (sscanf(test, "%f,%f", &l, &r) == 2) {
            pad = true;
            const float t[2] = {l, r};
            for (int i = 0; i < 2; i++) {
                v.travel[i] = t[i];
                v.clickAt[i] = 0.95f;
                v.click[i] = v.clickAt[i] > 0.f && t[i] >= v.clickAt[i];
                const float full = v.clickAt[i] > 0.f ? v.clickAt[i] : 1.f;
                v.analog[i] = v.click[i]      ? 180
                              : t[i] <= 0.04f ? 0
                                              : u8(std::lround(30.f + (t[i] - 0.04f) / (full - 0.04f) * 140.f));
            }
        }
    }
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!pad) {
        dl->AddText(ImVec2(p0.x + 18.f * s_ui, p0.y), kDim, lang::t("Connect a controller to see its triggers here."));
        ImGui::Dummy(ImVec2(0.f, ImGui::GetFrameHeight()));
        return;
    }
    const char* tag = lang::t("CLICK");
    char widest[64];
    snprintf(widest, sizeof widest, lang::t("%3.0f%%   GAME %3.0f%%"), 100.f, 100.f);
    // (the bar gives way where the panel is narrow: its numbers and the click's box stay whole)
    const float right = p0.x + ImGui::GetContentRegionAvail().x - 8.f * s_ui;
    const float w =
        std::clamp(right - (p0.x + s_valueX) - ImGui::CalcTextSize(widest).x - ImGui::CalcTextSize(tag).x - 40.f * s_ui,
                   90.f * s_ui, 300.f * s_ui);
    const float h = ImGui::GetFrameHeight(), gap = 6.f * s_ui;
    static const char* const kNames[2] = {"L trigger (items)", "R trigger (weapons)"};
    for (int i = 0; i < 2; i++) {
        const ImVec2 p(p0.x, p0.y + float(i) * (h + gap));
        const float cy = p.y + h * 0.5f;
        textFitted(dl, p.x + 18.f * s_ui, cy, p.x + s_valueX - 6.f * s_ui, kText, lang::t(kNames[i]));
        const float x0 = p.x + s_valueX + 14.f * s_ui, x1 = p.x + s_valueX + w - 14.f * s_ui;
        const float th = 12.f * s_ui, t = std::clamp(v.travel[i], 0.f, 1.f), fx = x0 + (x1 - x0) * t;
        dl->AddRectFilled(ImVec2(x0, cy - th * 0.5f), ImVec2(x1, cy + th * 0.5f), IM_COL32(40, 70, 75, 255), th * 0.3f);
        if (t > 0.f) {
            const ImU32 a = v.click[i] ? IM_COL32(255, 120, 60, 255) : alpha(kAmber, 200);
            const ImU32 b = v.click[i] ? IM_COL32(255, 70, 40, 255) : kGold;
            dl->AddRectFilledMultiColor(ImVec2(x0, cy - th * 0.5f), ImVec2(fx, cy + th * 0.5f), a, b, b, a);
        }
        if (v.clickAt[i] > 0.f) {  // where the click is
            const float cx = x0 + (x1 - x0) * v.clickAt[i];
            dl->AddLine(ImVec2(cx, cy - th * 1.1f), ImVec2(cx, cy + th * 1.1f), alpha(kText, 200), 2.f * s_ui);
        }
        dl->AddRect(ImVec2(x0, cy - th * 0.5f), ImVec2(x1, cy + th * 0.5f), alpha(kGold, 90), th * 0.3f, 0, 1.f);
        const float game = std::clamp((float(v.analog[i]) - 30.f) / 140.f, 0.f, 1.f);
        char buf[64];
        snprintf(buf, sizeof buf, lang::t("%3.0f%%   GAME %3.0f%%"), t * 100.f, game * 100.f);
        const float tx = p.x + s_valueX + w + 10.f * s_ui;
        dl->AddText(ImVec2(tx, cy - ImGui::GetFontSize() * 0.5f), kDim, buf);
        // the click (from the trigger, or LB / RB with the option)
        const ImVec2 ts = ImGui::CalcTextSize(tag);
        const float bx = tx + ImGui::CalcTextSize(buf).x + 14.f * s_ui, pad2 = 6.f * s_ui;
        const ImVec2 b0(bx, cy - ts.y * 0.5f - 2.f * s_ui), b1(bx + ts.x + 2.f * pad2, cy + ts.y * 0.5f + 2.f * s_ui);
        if (v.click[i]) dl->AddRectFilled(b0, b1, IM_COL32(255, 90, 50, 230), 3.f * s_ui);
        dl->AddRect(b0, b1, v.click[i] ? IM_COL32(255, 160, 120, 255) : alpha(kDim, 90), 3.f * s_ui, 0, 1.f);
        dl->AddText(ImVec2(bx + pad2, cy - ts.y * 0.5f), v.click[i] ? IM_COL32(255, 255, 255, 255) : alpha(kDim, 140),
                    tag);
    }
    ImGui::Dummy(ImVec2(0.f, 2.f * h + gap));
}

// a bar from lo to hi percent (steps of `step` from the controller / keys, any value by mouse)
bool percentRow(const char* text, int& v, const char* help, int lo, int hi, int step) {
    const bool sel = rowBegin(text, help);
    const float w = valueWidth() - 100.f * s_ui, h = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(text);
    ImGui::InvisibleButton("##bar", ImVec2(w, h));
    const bool active = ImGui::IsItemActive(), hot = ImGui::IsItemHovered();
    ImGui::PopID();
    const float x0 = p.x + 14.f * s_ui, x1 = p.x + w - 14.f * s_ui, cy = p.y + h * 0.5f;
    int nv = v;
    if (active)
        nv = lo + int(std::lround(std::clamp((ImGui::GetIO().MousePos.x - x0) / (x1 - x0), 0.f, 1.f) * float(hi - lo)));
    if (sel && s_in.dx > 0) nv = std::min(hi, lo + ((v - lo) / step + 1) * step);
    if (sel && s_in.dx < 0) nv = std::max(lo, lo + ((v - lo + step - 1) / step - 1) * step);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    valueFrame(dl, p, ImVec2(p.x + w, p.y + h), sel, hot || active);
    const float th = 6.f * s_ui, fx = x0 + (x1 - x0) * float(nv - lo) / float(hi - lo);
    dl->AddRectFilled(ImVec2(x0, cy - th * 0.5f), ImVec2(x1, cy + th * 0.5f), IM_COL32(40, 70, 75, 255), th * 0.5f);
    for (int i = 1; i < 10; i++) {
        const float x = x0 + (x1 - x0) * float(i) / 10.f;
        dl->AddLine(ImVec2(x, cy - th * 1.4f), ImVec2(x, cy + th * 1.4f), alpha(kDim, 60), 1.f);
    }
    if (nv > lo)
        dl->AddRectFilledMultiColor(ImVec2(x0, cy - th * 0.5f), ImVec2(fx, cy + th * 0.5f), alpha(kAmber, 200), kGold,
                                    kGold, alpha(kAmber, 200));
    dl->AddCircleFilled(ImVec2(fx, cy), th * 1.5f, sel || active ? kGold : kText, 16);
    dl->AddCircle(ImVec2(fx, cy), th * 2.4f, alpha(kAmber, sel ? 160 : 60), 20, 1.f);
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, sel ? vec(kGold) : vec(kText));
    ImGui::Text("%d%%", nv);
    ImGui::PopStyleColor();
    if (nv == v) return false;
    v = nv;
    return true;
}

// gyro sensitivity: percent in steps of 10
bool gyroSpeedRow(const char* text, int& v, const char* help) {
    const bool sel = rowBegin(text, help);
    char buf[16];
    snprintf(buf, sizeof buf, "%d%%", v);
    int step = selector(text, buf, v > settings::kGyroSpeedMin, v < settings::kGyroSpeedMax, sel);
    if (sel) step += s_in.dx;
    const int nv = std::clamp(v + step * 10, settings::kGyroSpeedMin, settings::kGyroSpeedMax);
    if (nv == v) return false;
    v = nv;
    return true;
}

// a button with a caption; true when pressed (click or A)
bool buttonRow(const char* text, const char* caption, const char* help, ImU32 captionCol) {
    caption = lang::t(caption);
    const bool sel = rowBegin(text, help);
    const float w = valueWidth(), h = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(text);
    const bool clicked = ImGui::InvisibleButton("##button", ImVec2(w, h));
    const bool hot = ImGui::IsItemHovered();
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    valueFrame(dl, p, ImVec2(p.x + w, p.y + h), sel, hot);
    const ImVec2 ts = ImGui::CalcTextSize(caption);
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f),
                sel ? kGold : captionCol, caption);
    return clicked || (sel && s_in.accept);
}

// a heading (the colours): a short cyan bar, the name in cyan, a rule after it
void heading(const char* text) {
    ImGui::Dummy(ImVec2(0, 6.f * s_ui));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float px = 20.f * s_ui;
    // the section's mark in the pause menu's red
    dl->AddRectFilled(ImVec2(p0.x, p0.y + px * 0.05f), ImVec2(p0.x + 4.f * s_ui, p0.y + px * 0.85f),
                      s_secret ? IM_COL32(230, 40, 40, 255) : IM_COL32(210, 30, 30, 240));
    const ImVec2 p(p0.x + 14.f * s_ui, p0.y);
    drawText(dl, s_font, px, p, s_secret ? IM_COL32(255, 110, 110, 255) : kHolo, text, 2.f * s_ui);
    const float w = textWidth(s_font, px, text, 2.f * s_ui) + 14.f * s_ui;
    const float y = p.y + px * 0.45f;
    dl->AddLine(ImVec2(p0.x + w + 12.f * s_ui, y), ImVec2(p0.x + ImGui::GetContentRegionAvail().x, y), kLine, 1.f);
    ImGui::Dummy(ImVec2(0, px + 4.f * s_ui));
}

}  // namespace menu_impl
}  // namespace rt::gfx
