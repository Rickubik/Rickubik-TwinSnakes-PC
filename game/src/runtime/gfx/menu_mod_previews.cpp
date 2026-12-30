// MODS > GAMEPLAY AND INTERFACE: its switches (each on its own, kept in settings.ini) and, under them, a small
// moving picture of what the one chosen does, on or off as it is set at that moment.
#include "../field_colours.h"
#include "../pickup_look.h"
#include "detect_mark.h"
#include "menu_internal.h"

#include <cmath>

namespace rt::gfx {
namespace menu_impl {
namespace {
enum Which { kDetect, kCones, kThrow, kClaymore, kOutline, kPickup, kGlow, kStill, kSaveList, kLoadList };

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
struct Look {  // as it is set: how strongly and in which colour (field_colours.h)
    FieldTint tint;
    int percent;
    ImU32 of(float base, float shown = 1) const { return of(tint, base, shown); }
    ImU32 of(FieldTint t, float base, float shown) const {
        return ImGui::ColorConvertFloat4ToU32(ImVec4(t.r, t.g, t.b, fieldAlpha(base, percent) * shown));
    }
};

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

void cones(const Stage& p, float t, bool on, const Look& look) {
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
            const float r0 = reach(a0), r1 = reach(a1);
            const FieldTint tint = fieldDeeper(look.tint, .4f * lit);
            const auto c = [&](float f, float r) { return look.of(tint, .36f + .35f * lit, f * (1 - .78f * r / far)); };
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

// from the side: the grenade held harder and harder, let go, and where it was said to come down
void throwing(const Stage& p, float t, bool on, const Look& look) {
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
            p.dl->AddCircleFilled(p.at(at.x, at.y), (down ? 1.6f : 2.2f) * p.k, look.of(down ? .35f : .75f), 12);
        }
        const float land = (vy + std::sqrt(vy * vy + 2 * fall * (164 - y0))) / fall;
        const ImVec2 first = way(land, down), last = way(9, down);
        p.dl->AddEllipse(p.at(first.x, 168), ImVec2(17 * p.k, 5 * p.k), look.of(.85f), 0, 0, 1.8f * p.k);
        p.dl->AddEllipse(p.at(last.x, 168), ImVec2(23 * p.k, 6 * p.k), look.of(.6f), 0, 0, 1.6f * p.k);
    }
    const ImVec2 at = q < 2.6f ? ImVec2(x0, y0) : way(q - 2.6f, down);
    p.dl->AddCircleFilled(p.at(at.x, at.y), 4 * p.k, IM_COL32(150, 176, 120, 255), 16);
}

// carried about, laid, and he goes on without it
void claymore(const Stage& p, float t, bool on, const Look& look) {
    ground(p);
    const float q = std::fmod(t, 8.f), held = std::min(q, 4.f), away = part(4.4f, 7.6f, q);
    const float cx = p.wide / 2 - 40 + 30 * std::sin(held * .5f), cy = 112, way = 1.57f + .5f * std::sin(held * .7f);
    const float s = std::sin(way), c = std::cos(way);
    const auto of = [&](float side, float ahead) { return p.at(cx + s * ahead + c * side, cy + c * ahead - s * side); };
    if (q > 4) p.dl->AddLine(of(-8, 34), of(8, 34), IM_COL32(128, 140, 110, 255), 5 * p.k);
    if (on) {
        const ImVec2 u = ImGui::GetFontTexUvWhitePixel(), at[4] = {of(-24, 44), of(24, 44), of(24, 140), of(-24, 140)};
        p.dl->PrimReserve(6, 4);
        const auto n = ImDrawIdx(p.dl->_VtxCurrentIdx);
        for (const int k : {0, 1, 2, 0, 2, 3}) p.dl->PrimWriteIdx(ImDrawIdx(n + k));
        for (int k = 0; k < 4; k++) p.dl->PrimWriteVtx(at[k], u, look.of(k < 2 ? .34f : .05f));
        p.dl->AddPolyline(at, 4, look.of(.6f), ImDrawFlags_Closed, 1.5f * p.k);
        const FieldTint pale = fieldPaler(look.tint, .5f);
        p.dl->AddLine(of(-8, 34), of(8, 34), look.of(pale, .9f, 1), 4 * p.k);
        p.dl->AddTriangleFilled(of(-5, 42), of(5, 42), of(0, 52), look.of(pale, .85f, 1));
    }
    p.man(cx - 150 * away, cy + 26 * away, q < 4.4f ? way : -1.4f, kSnakes);
}

// from the side: a ration on the floor as he goes by, higher or not, its light, its turning, its shadow where it lies
void pickup(const Stage& p, float t, bool higher, bool glows, bool still) {
    p.box(0, 168, p.wide, 200, kWall), p.line(0, 168, p.wide, 168, kWallTop);
    const float x = p.wide / 2 + 60, turn = still ? 0.f : t * 1.9f, wide = 15 + 3 * std::fabs(std::cos(turn));
    static float up = 0;
    up += ((higher ? 26.f : 0.f) - up) * std::min(1.f, ImGui::GetIO().DeltaTime * 6);
    const float y = 154 - up, light = glows ? pickupGlow(double(t)) / kPickupGlow : 0.f;
    const auto lit = [&](int r, int g, int b) {
        const int more = int(70 * light);
        return IM_COL32(std::min(r + more, 255), std::min(g + more, 255), std::min(b + more, 255), 255);
    };
    p.dl->AddEllipseFilled(p.at(x, 171), ImVec2(17 * p.k, 3 * p.k), IM_COL32(0, 0, 0, 110));
    p.box(x - wide, y - 6, x + wide, y + 6, lit(150, 132, 62));
    p.dl->AddEllipseFilled(p.at(x, y - 6), ImVec2(wide * p.k, 4 * p.k), lit(184, 166, 88));
    if (const float s = std::sin(turn); std::cos(turn) > 0)  // (its label, as it comes round)
        p.box(x + s * wide - 6, y - 3, x + s * wide + 6, y + 3, lit(96, 140, 70));
    const float sx = p.wide / 2 - 190 + std::fmod(t * 30, 190.f);
    p.dl->AddCircleFilled(p.at(sx, 88), 8 * p.k, kSnakes, 24);
    p.box(sx - 7, 98, sx + 7, 134, kSnakes);
    const float step = 9 * std::sin(t * 6);
    p.line(sx, 132, sx + step, 168, kSnakes, 6), p.line(sx, 132, sx - step, 168, kSnakes, 6);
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
    // of one that is on: how strongly it is painted, and in which colour
    const auto look = [&](int which, int& percent, int& colour) {
        const int at = s_row;
        if (percentRow(lang::t("Opacity"), percent,
                       lang::t("How strongly it is painted. 0: nothing of it is seen. 100: all but solid."), 0, 100, 5))
            s_changed = true;
        const char* text = lang::t("Colour");
        const int cur = std::clamp(colour, 0, kFieldColours - 1);
        const bool sel = rowBegin(text, lang::t("The colour it is painted in."));
        const int next =
            choiceStep(cur, kFieldColours,
                       selector(text, lang::t(kFieldColourNames[cur]), cur > 0, cur < kFieldColours - 1, sel), sel);
        if (next != cur) colour = next, s_changed = true;
        if (s_rowSel[s_section] >= at && s_rowSel[s_section] < s_row && s_footSel < 0) shown = which;
    };
    if (row(kDetect, lang::t("MGSV detection mark"), s.detectMark,
            lang::t(
                "Says from where a guard is noticing Snake: white, stronger as he makes sure, red once he has seen him. It follows the "
                "guards' own sight and changes nothing of it.")))
        s_changed = true;
    if (row(kCones, lang::t("Security cameras' view"), s.cameraCones,
            lang::t(
                "What each security camera sees, painted on the floor: it turns with the camera, stops at the walls and grows stronger "
                "with Snake in it. One switched off, jammed or destroyed has none.")))
        s_changed = true;
    if (s.cameraCones) look(kCones, s.cameraConesOpacity, s.cameraConesColour);
    if (row(kThrow, lang::t("Throw guide"), s.throwGuide,
            lang::t(
                "While a grenade (chaff and stun too) or an empty magazine is held ready: the way it will go, a circle where it first comes "
                "down and one where it comes to rest. Each throw has a little luck in the game, and the circles are as wide as that. The "
                "throw itself does not change.")))
        s_changed = true;
    if (s.throwGuide) look(kThrow, s.throwGuideOpacity, s.throwGuideColour);
    if (row(kClaymore, lang::t("Claymore guide"), s.claymoreGuide,
            lang::t(
                "With a claymore in hand: where it will lie, which way it faces and the area that sets it off. Those Snake has laid keep "
                "theirs until they go off or are taken back; the enemy's are never shown. Laying it, taking it back and the blast do not "
                "change.")))
        s_changed = true;
    if (s.claymoreGuide) look(kClaymore, s.claymoreGuideOpacity, s.claymoreGuideColour);
    if ((s.cameraCones || s.throwGuide || s.claymoreGuide) &&
        buttonRow(lang::t("Restore defaults"), lang::t("RESTORE"),
                  lang::t("The cameras' view, the throw guide and the claymore guide back to 30% and to their own "
                          "colours: red, white and yellow. Their switches stay as they are."))) {
        const settings::Settings own;
        s.cameraConesOpacity = own.cameraConesOpacity, s.cameraConesColour = own.cameraConesColour;
        s.throwGuideOpacity = own.throwGuideOpacity, s.throwGuideColour = own.throwGuideColour;
        s.claymoreGuideOpacity = own.claymoreGuideOpacity, s.claymoreGuideColour = own.claymoreGuideColour;
        s_changed = true;
    }
    if (row(kPickup, lang::t("Modern pickups"), s.modernPickups,
            lang::t(
                "With the camera mod's cameras: the items there to be taken are shown higher off the floor, so that they can be seen from "
                "behind Snake. Only the picture of them: where they are and how they are taken does not change.")))
        s_changed = true;
    if (row(kGlow, lang::t("Pickup glow"), s.pickupPulse,
            lang::t(
                "With the camera mod's cameras: the light of the items themselves slowly rises and falls, a little. Nothing is drawn "
                "around them or on the floor.")))
        s_changed = true;
    if (row(kStill, lang::t("Static pickups"), s.staticPickups,
            lang::t(
                "With the camera mod's cameras: the items there to be taken stand still instead of turning round.")))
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
                      : shown == kThrow    ? Shown{"Throw guide", s.throwGuide}
                      : shown == kClaymore ? Shown{"Claymore guide", s.claymoreGuide}
                      : shown == kPickup   ? Shown{"Modern pickups", s.modernPickups}
                      : shown == kGlow     ? Shown{"Pickup glow", s.pickupPulse}
                      : shown == kStill    ? Shown{"Static pickups", s.staticPickups}
                      : shown == kOutline  ? Shown{"Snake's outline", s.snakeOutline}
                      : shown == kSaveList ? Shown{"Modern SAVE menu", save}
                                           : Shown{"Modern LOAD menu", load};
    switch (shown) {
    case kDetect: detect(p, t, now.on); break;
    case kCones: cones(p, t, now.on, {fieldTint(s.cameraConesColour), s.cameraConesOpacity}); break;
    case kThrow: throwing(p, t, now.on, {fieldTint(s.throwGuideColour), s.throwGuideOpacity}); break;
    case kClaymore: claymore(p, t, now.on, {fieldTint(s.claymoreGuideColour), s.claymoreGuideOpacity}); break;
    case kPickup:
    case kGlow:
    case kStill: pickup(p, t, s.modernPickups, s.pickupPulse, s.staticPickups); break;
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
