// The VR Missions' selection screen, EXTRA and OPTIONS (vr/vr_select.cpp keeps them), drawn by the port over the picture:
// the way that led here, the page's lines with what is cleared, open and still shut, what the one chosen asks for and its
// three records, and how much of the whole is done. Behind it the backdrop chosen (world_paint.h), or the disc's own
// circuits (vr_title.cpp). A page slides away as the next one comes, to the side it is on.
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
char buttonShown(char gamecube, float (&rgb)[3]);  // button_icons.cpp
bool vrCircuitsDraw(float strength, float covers);  // vr_title.cpp

namespace {
using vr::RowState;
using Look = vr::SelectLook;

constexpr float kLeft = 140, kNames = 206, kListTo = 1000, kTop = 262, kListHigh = 660;
constexpr float kPanel0 = 1100, kPanel1 = 1780;
constexpr Rgb kShut{84, 100, 96}, kDark{0, 8, 10};

Look s_look, s_was;  // the page shown, and the one that goes
u64 s_turned = 0, s_last = 0, s_refusedAt = 0, s_savedAt = 0, s_chosenAt = 0;
float s_in = 0, s_bar = 0, s_percent = 0;
bool s_on = false;

// the words are kept apart from the menu's own by this end of their keys
std::string say(const std::string& word) {
    if (word.empty()) return word;
    constexpr const char* kEnd = " (VR MISSION)";
    if (int level = 0; sscanf(word.c_str(), "LEVEL %d", &level) == 1) {
        char b[64];
        std::string form = lang::t(std::string("LEVEL %02d") + kEnd);
        if (const size_t at = form.find(kEnd); at != std::string::npos) form.resize(at);
        snprintf(b, sizeof b, form.c_str(), level);
        return b;
    }
    std::string said = lang::t(word + kEnd);
    if (const size_t at = said.rfind(kEnd); at != std::string::npos) said.resize(at);
    return said;
}
void fit(const Canvas& c, const std::string& s, float x, float y, float size, float wide, Rgb k, float a,
         int side = 0) {
    if (const float w = c.width(s, size); w > wide) size *= wide / w;
    c.text(s, x, y, size, k, a, side);
}
Rgb mix(Rgb a, Rgb b, float f) {
    const auto m = [&](int x, int y) { return int(float(x) + float(y - x) * f + .5f); };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b)};
}

// --- the small signs --------------------------------------------------------------------------
void sign(const Canvas& c, RowState s, float x, float y, float r, float a) {
    const float w = 2.2f;
    if (s == RowState::Done) {
        c.line(x - r * .8f, y, x - r * .2f, y + r * .65f, kGreen, a, w + .6f),
            c.line(x - r * .2f, y + r * .65f, x + r, y - r * .75f, kGreen, a, w + .6f);
    } else if (s == RowState::Open) {
        c.line(x - r * .7f, y, x, y - r * .7f, kLine, a, w), c.line(x, y - r * .7f, x + r * .7f, y, kLine, a, w);
        c.line(x + r * .7f, y, x, y + r * .7f, kLine, a, w), c.line(x, y + r * .7f, x - r * .7f, y, kLine, a, w);
    } else {
        c.dl->AddRect(c.at(x - r * .62f, y - r * .1f), c.at(x + r * .62f, y + r * .8f), c.colour(kShut, a), 2 * c.k, 0,
                      std::max(1.f, w * c.k));
        c.dl->PathArcTo(c.at(x, y - r * .12f), r * .42f * c.k, 3.14159f, 6.28319f, 14);
        c.dl->PathStroke(c.colour(kShut, a), 0, std::max(1.f, w * c.k));
    }
}
void button(const Canvas& c, char which, float x, float y, float r, float a) {
    float rgb[3];
    const char face = buttonShown(which, rgb);
    const Rgb k{int(rgb[0] * 255), int(rgb[1] * 255), int(rgb[2] * 255)};
    c.dl->AddCircleFilled(c.at(x, y), r * c.k, c.colour({6, 18, 18}, .85f * a), 40);
    c.dl->AddCircle(c.at(x, y), r * c.k, c.colour(k, .95f * a), 40, std::max(1.f, 2 * c.k));
    const float q = r * .46f, w = 2.6f;
    switch (face) {
    case 'x': c.line(x - q, y - q, x + q, y + q, k, a, w), c.line(x - q, y + q, x + q, y - q, k, a, w); break;
    case 'o': c.dl->AddCircle(c.at(x, y), q * 1.1f * c.k, c.colour(k, a), 32, std::max(1.f, w * c.k)); break;
    case 's':
        c.dl->AddRect(c.at(x - q, y - q), c.at(x + q, y + q), c.colour(k, a), 0, 0, std::max(1.f, w * c.k));
        break;
    case 't':
        c.dl->AddTriangle(c.at(x, y - q * 1.15f), c.at(x + q * 1.1f, y + q * .8f), c.at(x - q * 1.1f, y + q * .8f),
                          c.colour(k, a), std::max(1.f, w * c.k));
        break;
    default: c.text(std::string(1, face), x, y, r * 1.45f, k, a); break;
    }
}
// a thin bar filled so far
void gauge(const Canvas& c, float x0, float x1, float y, float part, Rgb k, float a, float high = 5) {
    c.box(x0, y - high / 2, x1, y + high / 2, {20, 54, 46}, .85f * a);
    const float to = x0 + (x1 - x0) * std::clamp(part, 0.f, 1.f);
    if (to > x0 + .5f)
        c.fade(x0, y - high / 2, to, y + high / 2, k, .55f * a, a),
            c.box(to - 2, y - high / 2 - 3, to + 1, y + high / 2 + 3, kWhite, .9f * a);
}

// --- the page ---------------------------------------------------------------------------------
float stepOf(size_t rows) { return std::min(66.f, kListHigh / float(std::max<size_t>(rows, 1))); }

void lines(const Canvas& c, const Look& s, float a, float x, float t, bool here) {
    const float step = stepOf(s.rows.size()), size = std::min(40.f, step * .74f);
    for (size_t i = 0; i < s.rows.size(); i++) {
        const Look::Row& r = s.rows[i];
        const float in = here ? ease(70 + 13 * float(i), 270 + 13 * float(i), t) : 1,
                    at = x + (here ? 34 * (1 - in) * float(s.way) : 0);
        const float y = kTop + (float(i) + .5f) * step,
                    near = here         ? std::max(0.f, 1 - std::fabs(s_bar - float(i)))
                           : i == s.row ? 1.f
                                        : 0.f,
                    f = a * in;
        const Rgb usual = r.state == RowState::Shut ? kShut : r.state == RowState::Done ? Rgb{118, 206, 156} : kGrey;
        const Rgb k = mix(usual, r.state == RowState::Shut ? Rgb{136, 150, 146} : kWhite, near);
        const bool signs =
            s.kind == Look::List || s.kind == Look::Records || (s.kind == Look::People && r.state == RowState::Done);
        if (signs) sign(c, r.state, at + kLeft + 26, y, 11, f);
        const bool right = r.all || r.bar >= 0 || !r.value.empty();
        fit(c, say(r.name), at + (s.kind == Look::Options ? kLeft + 30 : kNames), y, size,
            s.kind == Look::Options ? 470
            : right                 ? 500
                                    : 760,
            k, f, -1);
        if (r.bar >= 0) {
            gauge(c, at + 700, at + 868, y, float(r.bar) / 100, near > .5f ? kGreen : kLine, f);
            c.text(std::to_string(r.bar), at + 1004, y, size * .84f, k, f, 1);
        } else if (!r.value.empty()) {
            fit(c, say(r.value), at + 836, y, size * .84f, 286, mix(kLine, kGreen, near), f);
        } else if (r.all && s.kind == Look::Records) {
            gauge(c, at + 700, at + 872, y, float(r.won) / float(r.all), near > .5f ? kGreen : kLine, f);
            c.text(std::to_string(r.won) + " / " + std::to_string(r.all), at + 990, y, size * .74f, k, f, 1);
        } else if (r.all)
            c.text(std::to_string(r.won) + " / " + std::to_string(r.all), at + 976, y, size * .74f,
                   r.won == r.all ? kGreen : k, f * .9f, 1);
        // (left and right change it)
        if (s.kind == Look::Options && near > .5f && (r.bar >= 0 || !r.value.empty())) {
            const float x0 = at + 680, x1 = r.bar >= 0 ? at + 888 : at + 992, q = 7,
                        beat = 2 * std::sin(float(SDL_GetTicks() % 100000) * .006f);
            c.line(x0 - beat, y - q, x0 - q - beat, y, kGreen, f, 2.4f),
                c.line(x0 - q - beat, y, x0 - beat, y + q, kGreen, f, 2.4f);
            c.line(x1 + beat, y - q, x1 + q + beat, y, kGreen, f, 2.4f),
                c.line(x1 + q + beat, y, x1 + beat, y + q, kGreen, f, 2.4f);
        }
    }
}
void heading(const Canvas& c, const Look& s, float a, float x) {
    if (s.path.empty()) return;
    std::string way;
    for (size_t i = 0; i + 1 < s.path.size(); i++) way += (i ? "   /   " : "") + say(s.path[i]);
    if (!way.empty()) fit(c, way, kLeft + x, 92, 25, 1000, kGrey, a, -1);
    fit(c, say(s.path.back()), kLeft + x - 2, 150, 64, 1000, kGreen, a, -1);
}
void cursor(const Canvas& c, const Look& s, float a, u64 now) {
    const float step = stepOf(s.rows.size()),
                shake = now - s_refusedAt < 260
                            ? 9 * std::sin(float(now - s_refusedAt) * .075f) * (1 - float(now - s_refusedAt) / 260)
                            : 0;
    const float y = kTop + (s_bar + .5f) * step, half = step * .46f, x0 = kLeft - 18 + shake, x1 = kListTo + 20 + shake;
    const bool shut = s.row < s.rows.size() && s.rows[s.row].state == RowState::Shut;
    const Rgb k = shut ? Rgb{150, 96, 84} : kLine, edge = shut ? Rgb{214, 120, 96} : kGreen;
    float lit = .30f;
    if (now - s_chosenAt < 420 && s_chosenAt) lit += .45f * (1 - float(now - s_chosenAt) / 420);
    c.fade(x0, y - half, x1, y + half, k, lit * a, 0);
    c.fade(x0, y - half - 1, x1, y - half + 1, edge, .85f * a, 0),
        c.fade(x0, y + half - 1, x1, y + half + 1, edge, .85f * a, 0);
    c.box(x0 - 5, y - half, x0, y + half, edge, a);
    // a light that goes along it now and then
    if (const float run = float(now % 3400) / 1100; run < 1) {
        const float x = x0 + (x1 - x0) * run, f = .20f * a * std::sin(run * 3.14159f);
        c.fade(std::max(x0, x - 120), y - half + 1, x, y + half - 1, kGreen, 0, f),
            c.fade(x, y - half + 1, std::min(x1, x + 40), y + half - 1, kGreen, f, 0);
    }
}

// --- what is said of the line chosen ----------------------------------------------------------
void panel(const Canvas& c, float y0, float y1, float a) {
    c.drop(kPanel0, y0, kPanel1, y1, {0, 26, 24}, .80f * a, .58f * a);
    c.line(kPanel0, y0, kPanel1, y0, kLine, .55f * a), c.line(kPanel0, y1, kPanel1, y1, kLine, .55f * a);
    c.line(kPanel0, y0, kPanel0, y1, kLine, .20f * a), c.line(kPanel1, y0, kPanel1, y1, kLine, .20f * a);
    for (const float x : {kPanel0, kPanel1})
        for (const float y : {y0, y1})
            c.line(x, y, x + (x == kPanel0 ? 24.f : -24.f), y, kGreen, a, 3),
                c.line(x, y, x, y + (y == y0 ? 24.f : -24.f), kGreen, a, 3);
}
constexpr const char* kOptionSays[] = {"The whole of the sound.",
                                       "The missions' songs and the game's.",
                                       "Shots, steps, alerts and the menus.",
                                       "The controller's.",
                                       "What moves behind these screens and around the rooms.",
                                       "One by one: each opens the next, as on the disc. All open: no order.",
                                       "The buttons of the controller and the keyboard.",
                                       "The picture's size, its shape and its edges.",
                                       ""};
void wrapped(const Canvas& c, const std::string& s, float x, float y, float size, float wide, Rgb k, float a) {
    c.dl->AddText(c.font, size * c.k, c.at(x, y), c.colour(k, a), s.c_str(), nullptr, wide * c.k);
}
void about(const Canvas& c, const Look& s, float a) {
    if (s.row >= s.rows.size()) return;
    const Look::Row& r = s.rows[s.row];
    const float x0 = kPanel0 + 44, x1 = kPanel1 - 44;
    const auto head = [&](float y0, const std::string& state, Rgb k) {
        const float room = state.empty() ? 0 : c.width(state, 25) + 30;
        fit(c, say(r.name), x0, y0 + 56, 42, x1 - x0 - room, kWhite, a, -1);
        if (!state.empty()) c.text(state, x1, y0 + 58, 25, k, a, 1);
        c.fade(x0, y0 + 95, x1, y0 + 97, kLine, .8f * a, .05f * a);
    };
    const auto stateOf = [&] {
        return say(r.state == RowState::Done ? "DONE" : r.state == RowState::Shut ? "LOCKED" : "OPEN");
    };
    const Rgb stateIn = r.state == RowState::Done ? kGreen : r.state == RowState::Shut ? kRed : kGold;
    std::string why;
    if (s.needs > 0) {
        char b[160];
        snprintf(b, sizeof b, lang::t("Opens once %d%% of all the missions are cleared."), s.needs);
        why = b;
    } else if (s.needs < 0) why = lang::t("Opens once the missions before it are cleared.");
    if (s.level) {
        const float y1 =
            kTop + 372 + 38 * float(s.aims.size() + 1 + (s.limit != 0) + (s.soldiers != 0) + (s.targets != 0));
        panel(c, kTop, y1, a), head(kTop, stateOf(), stateIn);
        float y = kTop + 128;
        for (const std::string& t : s.aims) {
            c.box(x0 + 2, y - 4, x0 + 10, y + 4, kGold, a);
            fit(c, say(t), x0 + 28, y, 27, x1 - x0 - 28, kWhite, a, -1), y += 38;
        }
        y += 16;
        const auto pair = [&](const char* name, const std::string& v) {
            fit(c, say(name), x0, y, 25, 300, kGrey, a, -1), c.text(v, x1, y, 28, kWhite, a, 1), y += 38;
        };
        pair("WEAPON", say(s.weapon));
        if (s.limit) pair("TIME LIMIT", clock(s.limit));
        if (s.soldiers) pair("SOLDIERS", std::to_string(s.soldiers));
        if (s.targets) pair("TARGETS", std::to_string(s.targets));
        y = y1 - 190;
        c.fade(x0, y - 22, x1, y - 20, kLine, .6f * a, .05f * a);
        c.text(say(s.match ? "BEST SCORES" : "RECORDS"), x0, y + 4, 26, kGreen, a, -1);
        for (int i = 0; i < 3; i++) {
            const float at = y + 46 + 42 * float(i);
            c.text(std::to_string(i + 1), x0 + 8, at, 26, i ? kGrey : kGold, a, -1);
            const bool none = s.best[i] == ~0u;
            c.text(none      ? "--"
                   : s.match ? std::to_string(s.best[i])
                             : clock(s.best[i]),
                   x1, at, 30,
                   none ? kShut
                   : i  ? kWhite
                        : kGold,
                   a, 1);
        }
        if (!why.empty()) wrapped(c, why, x0, y1 + 18, 25, x1 - x0, kRed, a);
        return;
    }
    if (s.kind == Look::Options) {
        const char* say2 = s.row < std::size(kOptionSays) ? kOptionSays[s.row] : "";
        if (*say2)
            panel(c, kTop, kTop + 250, a), head(kTop, "", kWhite),
                wrapped(c, lang::t(say2), x0, kTop + 124, 27, x1 - x0, kGrey, a);
        return;
    }
    if (s.kind == Look::People) {
        panel(c, kTop, kTop + 210, a), head(kTop, r.state == RowState::Done ? say("PLAYS NOW") : "", kGreen);
        wrapped(c, lang::t("His own moves, his own records."), x0, kTop + 124, 27, x1 - x0, kGrey, a);
        return;
    }
    if (!r.all) return;
    const float high = why.empty() ? 0 : c.font->CalcTextSizeA(25 * c.k, 1e6f, (x1 - x0) * c.k, why.c_str()).y / c.k,
                y1 = kTop + 230 + (high ? high + 14 : 0);
    panel(c, kTop, y1, a), head(kTop, stateOf(), stateIn);
    c.text(say("CLEARED"), x0, kTop + 136, 27, kGrey, a, -1),
        c.text(std::to_string(r.won) + " / " + std::to_string(r.all), x1, kTop + 136, 34, kWhite, a, 1);
    gauge(c, x0, x1, kTop + 178, float(r.won) / float(r.all), kGreen, a, 7);
    if (!why.empty()) wrapped(c, why, x0, kTop + 214, 25, x1 - x0, kRed, a);
}

void foot(const Canvas& c, const Look& s, float a, u64 now) {
    c.fade(kLeft, 962, 1780, 963.5f, kLine, .55f * a, .10f * a);
    fit(c, say("TOTAL PROGRESS"), kLeft, 998, 24, 330, kGrey, a, -1);
    char b[16];
    snprintf(b, sizeof b, "%d %%", int(s_percent + .5f));
    c.text(b, kLeft + 450, 997, 30, s.percent >= 100 ? kGold : kGreen, a, 1);
    gauge(c, kLeft, kLeft + 450, 1026, s_percent / 100, s.percent >= 100 ? kGold : kGreen, a, 4);
    c.text(say("PLAYER"), kLeft + 530, 998, 24, kGrey, a, -1),
        fit(c, say(s.who), kLeft + 530, 1027, 27, 330, kWhite, a, -1);
    if (now - s_savedAt < 1800 && s_savedAt) {
        const float t = float(now - s_savedAt), f = ease(0, 120, t) * (1 - ease(1400, 1800, t));
        c.text(say("SAVED"), 1440, 930, 30, kGold, f * a);
    }
    // the buttons, from the right
    if (input::kbmPromptsInUse()) return;
    float x = kPanel1;
    for (const auto& [which, word] : {std::pair{'Y', "BACKGROUND"}, std::pair{'B', "BACK"}, std::pair{'A', "CHOOSE"}}) {
        const std::string t = say(word);
        x -= c.width(t, 25);
        c.text(t, x, 1012, 25, kWhite, .85f * a, -1);
        x -= 32;
        button(c, which, x, 1012, 17, a);
        x -= 52;
    }
}
}  // namespace

// menu_letters.cpp, each frame, after the title and under the port's own windows
void vrSelectDraw() {
    const u64 now = SDL_GetTicks();
    const Look look = vr::selectLook();
    const float dt = s_last ? std::min(100.f, float(now - s_last)) : 0;
    s_last = now;
    const bool stays = look.on && !look.leaves;
    if (look.on && !s_on)
        s_was = {}, s_turned = now, s_bar = float(look.row), s_percent = float(look.percent), s_look = look,
        s_refusedAt = s_savedAt = s_chosenAt = 0;
    s_on = look.on;
    if (look.on) {
        if (look.turns != s_look.turns) s_was = s_look, s_turned = now, s_bar = float(look.row);
        if (look.refused != s_look.refused) s_refusedAt = now;
        if (look.saved != s_look.saved) s_savedAt = now;
        if (look.going && !s_look.going) s_chosenAt = now;
        if (look.turns == s_look.turns && std::abs(int(look.row) - int(s_look.row)) > 1)
            s_bar = float(look.row);  // (from the last to the first)
        s_look = look;
    }
    s_in = std::clamp(s_in + (stays ? dt / 320 : -dt / 220), 0.f, 1.f);
    if (!look.on && s_in > 0) s_in = 0;  // (its backdrop is gone)
    if (s_in <= 0) return;
    s_bar += (float(s_look.row) - s_bar) * std::min(1.f, dt / 48);
    s_percent += (float(s_look.percent) - s_percent) * std::min(1.f, dt / 220);
    Canvas c = canvas();
    const float side = c.o.x / c.k, a = s_in * s_in * (3 - 2 * s_in);
    if (s_look.discs) vrCircuitsDraw(.40f, a);
    c.all = a;
    // the picture steps back where the words are
    c.fade(-side, 0, 1060, 1080, kDark, .74f, .34f), c.fade(1060, 0, 1920 + side, 1080, kDark, .34f, .50f);
    c.drop(-side, 0, 1920 + side, 210, kDark, .55f, 0), c.drop(-side, 900, 1920 + side, 1080, kDark, 0, .75f);
    const float t = float(now - s_turned), go = 1 - ease(0, 150, t), way = float(s_look.way);
    const float run = ease(0, 420, t);
    c.fade(kLeft, 199, kLeft + (kPanel1 - kLeft) * run, 201, kGreen, .9f, .15f);
    if (go > 0 && !s_was.rows.empty()) {
        c.all = a * go;
        lines(c, s_was, 1, -70 * way * (1 - go), 0, false), heading(c, s_was, 1, -40 * way * (1 - go));
    }
    c.all = a;
    heading(c, s_look, ease(60, 260, t), 40 * way * (1 - ease(60, 260, t)));
    cursor(c, s_look, ease(90, 240, t), now);
    lines(c, s_look, 1, 0, t, true);
    about(c, s_look, ease(120, 300, t));
    foot(c, s_look, 1, now);
}

}  // namespace rt::gfx
