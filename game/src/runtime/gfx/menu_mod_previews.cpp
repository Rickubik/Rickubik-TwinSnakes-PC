// MODS > GAMEPLAY AND INTERFACE: its switches (each on its own, kept in settings.ini) and, under them, a small
// moving picture of what the one chosen does, on or off as it is set at that moment.
#include "detect_mark.h"
#include "menu_internal.h"

#include <cmath>

namespace rt::gfx {
namespace menu_impl {
namespace {
enum Which { kDetect, kCones, kItems, kThrow, kClaymore, kOutline, kSaveList, kLoadList };

struct Stage {  // a picture of 640x200
    ImDrawList* dl;
    ImVec2 o;
    float k, wide;
    ImVec2 at(float x, float y) const { return {o.x + x * k, o.y + y * k}; }
    void line(float x0, float y0, float x1, float y1, ImU32 c, float w = 1) const {
        dl->AddLine(at(x0, y0), at(x1, y1), c, std::max(1.f, w * k));
    }
    void box(float x0, float y0, float x1, float y1, ImU32 c) const { dl->AddRectFilled(at(x0, y0), at(x1, y1), c); }
    void man(float x, float y, float way, ImU32 c) const {  // from above: his shoulders and the way he looks
        const float s = std::sin(way), t = std::cos(way);
        dl->AddCircleFilled(at(x, y), 7 * k, c, 24);
        dl->AddTriangleFilled(at(x + s * 15, y + t * 15), at(x + t * 5, y - s * 5), at(x - t * 5, y + s * 5), c);
    }
};
constexpr ImU32 kFloor = IM_COL32(70, 110, 120, 38), kWall = IM_COL32(74, 92, 100, 255),
                kWallTop = IM_COL32(128, 150, 156, 255);
constexpr ImU32 kSnakes = IM_COL32(120, 214, 236, 255), kGuards = IM_COL32(222, 196, 120, 255);
float part(float a, float b, float v) { return std::clamp((v - a) / (b - a), 0.f, 1.f); }

void ground(const Stage& p) {
    for (float x = 0; x <= p.wide; x += 32) p.line(x, 0, x, 200, kFloor);
    for (float y = 4; y <= 200; y += 32) p.line(0, y, p.wide, y, kFloor);
}

void detect(const Stage& p, float t, bool on) {
    ground(p);
    const float cx = p.wide / 2, cy = 108, q = std::fmod(t, 7.f), way = .55f * std::sin(t * .5f) + .9f;
    const float gx = cx + 200 * std::sin(way), gy = cy - 86 * std::cos(way);
    p.man(cx, cy, 3.1f + .3f * std::sin(t * .7f), kSnakes);
    p.man(gx, gy, std::atan2(cx - gx, cy - gy) + (q < 1 || q > 5.6f ? 1.4f : 0.f), kGuards);
    if (!on) return;
    const float strong = q < 1      ? 0
                         : q < 5.2f ? .3f + .7f * part(1, 3.4f, q)
                                    : 1 - part(5.2f, 6.4f, q),
                red = part(3.3f, 3.6f, q) * (1 - part(5.2f, 6.f, q));
    if (strong > 0) detectArc(p.dl, p.at(cx, cy), 62 * p.k, std::atan2(gx - cx, cy - gy), strong, red, .62f * p.k);
}

void cones(const Stage& p, float t, bool on) {
    ground(p);
    const float cx = p.wide / 2, top = 14, half = .36f, far = 172;
    const float bx0 = cx + 30, by0 = 92, bx1 = cx + 92, by1 = 128;  // a crate in its way
    const float turn = .62f * std::sin(t * .8f), sx = cx - 96 + 40 * std::sin(t * .33f), sy = 128;
    const float to = std::atan2(sx - cx, sy - top), d = std::hypot(sx - cx, sy - top);
    const bool in = std::fabs(to - turn) < half && d < far;
    static float lit = 0;
    lit += ((in ? 1.f : 0.f) - lit) * std::min(1.f, ImGui::GetIO().DeltaTime * 6);
    if (on) {
        constexpr int kRays = 72;
        const auto reach = [&](float a) {
            const float s = std::sin(a), c = std::cos(a);
            float r = far;
            for (float w = 8; w < far; w += 3)
                if (const float x = cx + s * w, y = top + c * w; x > bx0 && x < bx1 && y > by0 && y < by1) {
                    r = w;
                    break;
                }
            return r;
        };
        const auto edge = [&](int i) {
            const float q = float(i) / kRays * 2 - 1;
            return 1 - std::pow(std::fabs(q), 4.f);
        };
        for (int i = 0; i < kRays; i++) {
            const float a0 = turn - half + 2 * half * float(i) / kRays,
                        a1 = turn - half + 2 * half * float(i + 1) / kRays, f0 = edge(i), f1 = edge(i + 1);
            const float r0 = reach(a0), r1 = reach(a1), strong = 92 + 90 * lit;
            const auto c = [&](float f, float r) {
                return IM_COL32(255, int(58 - 20 * lit), int(44 - 16 * lit), int(strong * f * (1 - .78f * r / far)));
            };
            const ImVec2 u = ImGui::GetFontTexUvWhitePixel();
            p.dl->PrimReserve(6, 4);
            const auto n = ImDrawIdx(p.dl->_VtxCurrentIdx);
            for (const int k : {0, 1, 2, 0, 2, 3}) p.dl->PrimWriteIdx(ImDrawIdx(n + k));
            p.dl->PrimWriteVtx(p.at(cx + std::sin(a0) * 8, top + std::cos(a0) * 8), u, c(f0, 0));
            p.dl->PrimWriteVtx(p.at(cx + std::sin(a0) * r0, top + std::cos(a0) * r0), u, c(f0, r0));
            p.dl->PrimWriteVtx(p.at(cx + std::sin(a1) * r1, top + std::cos(a1) * r1), u, c(f1, r1));
            p.dl->PrimWriteVtx(p.at(cx + std::sin(a1) * 8, top + std::cos(a1) * 8), u, c(f1, 0));
        }
    }
    p.box(0, 0, p.wide, 8, kWall), p.line(0, 8, p.wide, 8, kWallTop);
    p.box(bx0, by0, bx1, by1, kWall), p.dl->AddRect(p.at(bx0, by0), p.at(bx1, by1), kWallTop);
    const float s = std::sin(turn), c = std::cos(turn);
    p.dl->AddQuadFilled(p.at(cx - c * 6, top + s * 6), p.at(cx + c * 6, top - s * 6),
                        p.at(cx + c * 6 + s * 20, top - s * 6 + c * 20),
                        p.at(cx - c * 6 + s * 20, top + s * 6 + c * 20), IM_COL32(150, 160, 164, 255));
    p.man(sx, sy, std::cos(t * .33f) > 0 ? 1.57f : -1.57f, kSnakes);
}

// what lies there to be taken, one of them behind a wall as he goes by
void items(const Stage& p, float t, bool on) {
    ground(p);
    const float cx = p.wide / 2, sx = cx - 170 + std::fmod(t * 34, 340.f), beat = .5f + .5f * std::sin(t * 3.5f);
    constexpr float kAt[3][2] = {{-120, 62}, {28, 44}, {150, 78}};
    constexpr float kWallX = 6, kWallY = 74, kWide = 60, kDeep = 16;
    for (const auto& i : kAt) {
        const float x = cx + i[0], y = i[1];
        p.box(x - 6, y - 5, x + 6, y + 5, IM_COL32(150, 160, 150, 255));
        // seen from where he is: the way there does not cross the wall
        const float k = (kWallY + kDeep / 2 - y) / (150 - y), over = x + (sx - x) * k - (cx + kWallX);
        if (!on || (y < kWallY && over > 0 && over < kWide)) continue;
        p.dl->AddCircleFilled(p.at(x, y), (15 + 2 * beat) * p.k, IM_COL32(120, 220, 255, int(26 + 20 * beat)), 32);
        p.dl->AddCircle(p.at(x, y), (15 + 2 * beat) * p.k, IM_COL32(150, 235, 255, int(110 + 90 * beat)), 32,
                        1.6f * p.k);
    }
    p.box(cx + kWallX, kWallY, cx + kWallX + kWide, kWallY + kDeep, kWall);
    p.dl->AddRect(p.at(cx + kWallX, kWallY), p.at(cx + kWallX + kWide, kWallY + kDeep), kWallTop);
    p.man(sx, 150, 1.57f, kSnakes);
}

// from the side: the grenade held harder and harder, let go, and where it was said to come down
void throwing(const Stage& p, float t, bool on) {
    p.box(0, 168, p.wide, 200, kWall), p.line(0, 168, p.wide, 168, kWallTop);
    const float q = std::fmod(t, 5.f), x0 = p.wide / 2 - 190, y0 = 118;
    const int hard = std::min(int(std::min(q, 2.4f) / .8f), 2);
    const float vx = 62.f + 36 * float(hard), vy = 86.f + 14 * float(hard), fall = 150;
    const auto way = [&](float s, bool& down) {  // one flight and a short second one
        const float land = (vy + std::sqrt(vy * vy + 2 * fall * (164 - y0))) / fall;
        down = s > land;
        if (!down) return ImVec2(x0 + vx * s, y0 - vy * s + fall * s * s / 2);
        const float r = std::min(s - land, .7f), up = fall * .7f / 2;
        return ImVec2(x0 + vx * land + vx * .34f * r, 164 - up * r + fall * r * r / 2);
    };
    bool down = false;
    p.dl->AddCircleFilled(p.at(x0 - 16, 104), 8 * p.k, kSnakes, 24);
    p.box(x0 - 23, 114, x0 - 9, 168, kSnakes);
    p.line(x0 - 14, 120, x0, y0, kSnakes, 5);
    if (on && q < 2.6f) {
        for (float s = .06f; s < 3; s += .07f) {
            const ImVec2 at = way(s, down);
            p.dl->AddCircleFilled(p.at(at.x, at.y), (down ? 1.6f : 2.2f) * p.k,
                                  IM_COL32(190, 255, 216, down ? 90 : 190), 12);
        }
        const float land = (vy + std::sqrt(vy * vy + 2 * fall * (164 - y0))) / fall;
        const ImVec2 first = way(land, down), last = way(9, down);
        p.dl->AddEllipse(p.at(first.x, 168), ImVec2(17 * p.k, 5 * p.k), IM_COL32(190, 255, 216, 220), 0, 0, 1.8f * p.k);
        p.dl->AddEllipse(p.at(last.x, 168), ImVec2(23 * p.k, 6 * p.k), IM_COL32(255, 216, 128, 190), 0, 0, 1.6f * p.k);
    }
    const ImVec2 at = q < 2.6f ? ImVec2(x0, y0) : way(q - 2.6f, down);
    p.dl->AddCircleFilled(p.at(at.x, at.y), 4 * p.k, IM_COL32(150, 176, 120, 255), 16);
}

void claymore(const Stage& p, float t, bool on) {
    ground(p);
    const float cx = p.wide / 2 - 40 + 30 * std::sin(t * .5f), cy = 112, way = 1.57f + .5f * std::sin(t * .7f);
    const float s = std::sin(way), c = std::cos(way);
    const auto of = [&](float side, float ahead) { return p.at(cx + s * ahead + c * side, cy + c * ahead - s * side); };
    if (on) {
        const ImVec2 u = ImGui::GetFontTexUvWhitePixel(), at[4] = {of(-24, 44), of(24, 44), of(24, 140), of(-24, 140)};
        p.dl->PrimReserve(6, 4);
        const auto n = ImDrawIdx(p.dl->_VtxCurrentIdx);
        for (const int k : {0, 1, 2, 0, 2, 3}) p.dl->PrimWriteIdx(ImDrawIdx(n + k));
        for (int k = 0; k < 4; k++) p.dl->PrimWriteVtx(at[k], u, IM_COL32(255, 140, 64, k < 2 ? 88 : 14));
        p.dl->AddPolyline(at, 4, IM_COL32(255, 160, 80, 150), ImDrawFlags_Closed, 1.5f * p.k);
        p.dl->AddLine(of(-8, 34), of(8, 34), IM_COL32(206, 255, 218, 255), 4 * p.k);
        p.dl->AddTriangleFilled(of(-5, 42), of(5, 42), of(0, 52), IM_COL32(206, 255, 218, 230));
    }
    p.man(cx, cy, way, kSnakes);
}

// from the side: he crawls under a table
void outline(const Stage& p, float t, bool on) {
    p.box(0, 168, p.wide, 200, kWall), p.line(0, 168, p.wide, 168, kWallTop);
    const float cx = p.wide / 2, x = cx - 190 + std::fmod(t * 40, 380.f), y = 154, l = cx - 74, r = cx + 74;
    const auto him = [&](float grow, ImU32 c) {
        p.dl->AddLine(p.at(x - 44, y + 4), p.at(x + 22, y), c, (15 + grow) * p.k);
        p.dl->AddCircleFilled(p.at(x - 44, y + 4), (7.5f + grow / 2) * p.k, c, 20);
        p.dl->AddCircleFilled(p.at(x + 32, y - 4), (9 + grow / 2) * p.k, c, 24);
    };
    him(0, kSnakes);
    p.box(l, 96, r, 168, IM_COL32(58, 74, 82, 255));
    if (on) {
        p.dl->PushClipRect(p.at(l, 96), p.at(r, 168), true);
        him(3, IM_COL32(150, 235, 255, 230)), him(0, IM_COL32(46, 74, 86, 255));
        p.dl->PopClipRect();
    }
    p.dl->AddRect(p.at(l, 96), p.at(r, 168), kWallTop), p.box(l - 8, 90, r + 8, 98, kWallTop);
}

void list(const Stage& p, float t, bool modern, bool save) {
    const float x0 = p.wide / 2 - 210, x1 = p.wide / 2 + 210;
    const int rows = modern ? 10 : 7;
    if (modern) {
        for (int i = 0; i < 26; i++) {  // (what moves behind it)
            const float y = std::fmod(float(i) * 37 + t * 14, 220.f) - 10;
            p.line(0, y + 16 * std::sin(float(i)), p.wide, y - 10, IM_COL32(60, 190, 130, 22), 1.5f);
        }
        p.dl->AddRectFilled(p.at(x0, 6), p.at(x1, 194), IM_COL32(16, 52, 52, 176), 4 * p.k);
        p.dl->AddRect(p.at(x0, 6), p.at(x1, 194), IM_COL32(130, 226, 206, 150), 4 * p.k);
    } else {
        p.box(0, 0, p.wide, 200, IM_COL32(4, 10, 10, 255));
        p.dl->AddRect(p.at(x0, 6), p.at(x1, 194), IM_COL32(96, 130, 130, 160));
    }
    const float step = 170.f / float(rows),
                cur = modern ? std::fmod(t * 1.1f, float(rows)) : std::floor(std::fmod(t * 1.1f, float(rows)));
    static const int page0 = 0;
    const int page = page0 + (modern ? int(t * 1.1f / float(rows)) % 4 : 0);
    const float slide = modern ? 1 - part(0, .35f, std::fmod(t * 1.1f, float(rows)) / 1.1f) : 0;
    const float at = modern ? std::floor(cur) + part(.75f, 1.f, cur - std::floor(cur)) : cur;
    p.box(x0 + 8, 14 + at * step, x1 - 8, 14 + at * step + step - 2,
          modern ? IM_COL32(110, 230, 200, 74) : IM_COL32(90, 120, 120, 130));
    for (int i = 0; i < rows; i++) {
        const float y = 14 + (float(i) + .5f) * step, dx = 60 * slide, a = 1 - .8f * slide,
                    h = std::min(6.f, step * .3f);
        const ImU32 c = IM_COL32(170, 214, 208, int(200 * a));
        p.box(x0 + 20 + dx, y - h / 2, x0 + 44 + dx, y + h / 2, c);
        p.box(x0 + 60 + dx, y - h / 2, x0 + 60 + dx + 120 + 50 * std::fabs(std::sin(float(i * 7 + page * 3))),
              y + h / 2, c);
        p.box(x1 - 92 + dx * .5f, y - h / 2, x1 - 20 + dx * .5f, y + h / 2, IM_COL32(130, 170, 166, int(170 * a)));
    }
    if (modern)
        for (int i = 0; i < 4; i++)
            p.box(p.wide / 2 - 34 + float(i) * 18, 186, p.wide / 2 - 22 + float(i) * 18, 189,
                  i == page ? IM_COL32(180, 255, 226, 255) : IM_COL32(100, 140, 136, 150));
    (void)save;
}
}  // namespace

void modsPlayRows(settings::Settings& s) {
    heading(lang::t("GAMEPLAY AND INTERFACE"));
    static int shown = kDetect;
    const auto row = [&](int which, const char* text, bool& v, const char* help) {
        const int at = s_row;
        const bool turned = toggleRow(text, v, help);
        if (s_rowSel[s_section] == at && s_footSel < 0) shown = which;
        return turned;
    };
    if (row(kDetect, lang::t("MGSV detection mark"), s.detectMark,
            lang::t(
                "Says from where a guard is noticing Snake: white, stronger as he makes sure, red once he has seen him. It follows the "
                "guards' own sight and changes nothing of it.")))
        s_changed = true;
    if (row(kCones, lang::t("Security cameras' view"), s.cameraCones,
            lang::t(
                "What each security camera sees, in soft red on the floor: it turns with the camera, stops at the walls and grows stronger "
                "with Snake in it.")))
        s_changed = true;
    if (row(kItems, lang::t("Item lights"), s.itemLights,
            lang::t(
                "With the camera mod's cameras: a soft light and a ring on the items there to be taken, where the camera sees them. Nothing "
                "shows through walls, it fades with the distance, and how items are taken does not change.")))
        s_changed = true;
    if (row(kThrow, lang::t("Throw guide"), s.throwGuide,
            lang::t(
                "While a grenade (chaff and stun too) or an empty magazine is held ready: the way it will go, a circle where it first comes "
                "down and one where it comes to rest. Each throw has a little luck in the game, and the circles are as wide as that. The "
                "throw itself does not change.")))
        s_changed = true;
    if (row(kClaymore, lang::t("Claymore guide"), s.claymoreGuide,
            lang::t(
                "With a claymore in hand: where it will lie, which way it faces and the area that sets it off. Laying it, taking it back "
                "and the blast do not change.")))
        s_changed = true;
    if (row(kOutline, lang::t("Snake's outline"), s.snakeOutline,
            lang::t(
                "With the camera mod's cameras: Snake's own outline where something stands between him and the camera, as under tables and "
                "vehicles. His alone: guards and items stay hidden.")))
        s_changed = true;
    bool save = modernList(true), load = modernList(false);
    if (row(kSaveList, lang::t("Modern SAVE menu"), save,
            lang::t(
                "The list Snake saves by: the modern one (glass, ten a page, page buttons, delete) or the game's original. Takes effect the "
                "next time it opens.")))
        modernListSet(s.modsOff, true, save), s.preset = 0, s_changed = true;
    if (row(kLoadList, lang::t("Modern LOAD menu"), load,
            lang::t(
                "LOAD GAME's list: the modern one (over the title, glass, ten a page, page buttons, delete) or the game's original. Takes "
                "effect the next time it opens.")))
        modernListSet(s.modsOff, false, load), s.preset = 0, s_changed = true;
    if (!load) {
        bool snakes = saveMenuSnakesOwn();
        if (toggleRow(
                lang::t("Original LOAD menu over the snakes"), snakes,
                lang::t(
                    "With the modern LOAD menu off: the original list over the title's animated snakes and glass. Off: over black, as in "
                    "the original.")))
            saveMenuSnakesSet(s.modsOff, snakes), s.preset = 0, s_changed = true;
    }

    ImGui::Dummy(ImVec2(0, 4 * s_ui));
    const float w = ImGui::GetContentRegionAvail().x, h = std::min(w / 3.2f, 200 * s_ui);
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + w, a.y + h);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, IM_COL32(3, 12, 14, 235));
    dl->PushClipRect(a, b, true);
    const Stage p{dl, a, h / 200, w * 200 / h};
    const float t = float(SDL_GetTicks() % 3600000) / 1000;
    struct Shown {
        const char* name;
        bool on;
    };
    const Shown now = shown == kDetect     ? Shown{"MGSV detection mark", s.detectMark}
                      : shown == kCones    ? Shown{"Security cameras' view", s.cameraCones}
                      : shown == kItems    ? Shown{"Item lights", s.itemLights}
                      : shown == kThrow    ? Shown{"Throw guide", s.throwGuide}
                      : shown == kClaymore ? Shown{"Claymore guide", s.claymoreGuide}
                      : shown == kOutline  ? Shown{"Snake's outline", s.snakeOutline}
                      : shown == kSaveList ? Shown{"Modern SAVE menu", save}
                                           : Shown{"Modern LOAD menu", load};
    switch (shown) {
    case kDetect: detect(p, t, now.on); break;
    case kCones: cones(p, t, now.on); break;
    case kItems: items(p, t, now.on); break;
    case kThrow: throwing(p, t, now.on); break;
    case kClaymore: claymore(p, t, now.on); break;
    case kOutline: outline(p, t, now.on); break;
    default: list(p, t, now.on, shown == kSaveList);
    }
    dl->PopClipRect();
    dl->AddRect(a, b, alpha(kHolo, 90));
    const std::string says =
        std::string(lang::t("SHOWN HERE")) + "  " + lang::t(now.name) + "  " + lang::t(now.on ? "ON" : "OFF");
    dl->AddText(s_font, 15 * s_ui, ImVec2(a.x + 10 * s_ui, b.y - 22 * s_ui), IM_COL32(190, 226, 222, 220),
                says.c_str());
    ImGui::Dummy(ImVec2(w, h));
}
}  // namespace menu_impl
}  // namespace rt::gfx
