// The settings menu: the game's menu letters.
#include "detect_mark.h"
#include "menu_internal.h"
#include "../achievements_vr.h"
#include "../weapon_wheel.h"
#include "art_pack.h"
#include "../vr/vr.h"

#include <aurora/dissolve.h>

// --- the game's menu letters ---------------------------------------------------
// The menu font: the capitals of the game's own Options
// screen (mgs_menu_glyphs.h: 14-row cells, nearly two-tone), put into the menu's fonts over the TTF's
// Latin letters, so the whole menu reads in the game's lettering as our port's did. Accented letters
// are the base letter and its mark as that port drew them (acute, grave, circumflex, tilde, cedilla;
// here also the diaeresis and the ring); Japanese and Korean keep the system's CJK fonts. Each glyph
// is drawn at kMgsSs times the font's size with area coverage (sharp straight edges at 4K, slants without stairs),
// and shown at the font's size. MGSTT_TTF_MENU=1: the TTF's letters (no game letters).
namespace rt::gfx {

struct MgsGlyph {
    ImFont* font;
    int rect;
    ImWchar cp;
    unsigned char base, base2, mark;
    bool flip;
    float k;  // atlas pixels per glyph cell pixel
    float y0;  // the rect's top in cell rows (marks above: negative)
    int w, h;  // the rect
    float ss;
};
std::vector<MgsGlyph> s_mgsGlyphs;

int mgsInk(unsigned g, int x, int y) {  // a glyph cell's pixel (0..255); g = character - 32
    if (g >= MGS_PC_FONT_COUNT || x < 0 || y < 0 || x >= mgs_pc_font_width[g] || y >= 14) return 0;
    const int ax = int(g % 16) * MGS_PC_FONT_CELL_W + 1 + x, ay = int(g / 16) * MGS_PC_FONT_CELL_H + 1 + y;
    return mgs_pc_font_alpha[ay * MGS_PC_FONT_ATLAS_W + ax];
}

// the game's glyph(s) and mark for a code point; false: not among its letters (the TTF's stays)
bool mgsMap(unsigned cp, unsigned char& b, unsigned char& b2, unsigned char& mark, bool& flip) {
    b2 = 0;
    mark = 0;
    flip = false;
    if (cp >= 0x20 && cp <= 0x7E) {
        b = static_cast<unsigned char>(cp >= 'a' && cp <= 'z' ? cp - 32 : cp);
        return true;
    }
    switch (cp) {
    case 0xA1:
        b = '!';
        flip = true;
        return true;  // inverted ! and ? (Spanish)
    case 0xBF:
        b = '?';
        flip = true;
        return true;
    case 0xDF: b = b2 = 'S'; return true;  // sharp s: SS, as German writes it in capitals
    case 0x152:
    case 0x153:
        b = 'O';
        b2 = 'E';
        return true;
    case 0x2018:
    case 0x2019: b = '\''; return true;
    case 0x201C:
    case 0x201D: b = '"'; return true;
    case 0x2013:
    case 0x2014: b = '-'; return true;
    case 0xFF:
        b = 'Y';
        mark = 7;
        return true;
    default: break;
    }
    if (cp < 0xC0 || cp > 0xFE) return false;
    // À..þ / à..þ: base letter and mark (1 acute, 2 grave, 3 circumflex, 4 tilde, 5 cedilla, 7 diaeresis, 8 ring)
    static const char kBase[] = "AAAAAA.CEEEEIIII.NOOOOO..UUUUY..";
    static const unsigned char kMark[32] = {2, 1, 3, 4, 7, 8, 0, 5, 2, 1, 3, 7, 2, 1, 3, 7,
                                            0, 4, 2, 1, 3, 4, 7, 0, 0, 2, 1, 3, 7, 1, 0, 0};
    const unsigned u = (cp - 0xC0) & 0x1F;
    if (kBase[u] == '.') return false;
    b = static_cast<unsigned char>(kBase[u]);
    mark = kMark[u];
    return true;
}

float mgsSegDist(float px, float py, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    const float t = l2 > 0.f ? std::clamp(((px - ax) * dx + (py - ay) * dy) / l2, 0.f, 1.f) : 0.f;
    const float ex = px - (ax + t * dx), ey = py - (ay + t * dy);
    return std::sqrt(ex * ex + ey * ey);
}

// The letters' outlines, in cell units: round their cells' ink, with the short steps of a slanted stroke (K, R, V, X, %: two
// or more in a row, of three cells at most) joined through their middles. Drawn cell by cell, those strokes were stairs in
// a title's size; the straight ones, and a lone notch (B, 1, 7), stay as they are.
using MgsOutline = std::vector<std::array<float, 2>>;
const std::vector<MgsOutline>& mgsOutlines(unsigned g) {
    static std::array<std::vector<MgsOutline>, MGS_PC_FONT_COUNT> made;
    static std::array<bool, MGS_PC_FONT_COUNT> done{};
    std::vector<MgsOutline>& out = made[g];
    if (done[g]) return out;
    done[g] = true;
    if (g == 'V' - 32) {  // (its cells are shaded: only a straight stroke fits them)
        out.push_back({{.2f, 2}, {3, 2}, {7.5f, 9.5f}, {12, 2}, {14.8f, 2}, {8.9f, 12}, {6.1f, 12}});
        return out;
    }
    const int w = mgs_pc_font_width[g], h = 14;
    const auto full = [&](int x, int y) { return mgsInk(g, x, y) > 127; };
    using P = std::array<int, 2>;
    std::map<P, std::vector<P>> edges;  // around the ink, always with it on the right
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            if (!full(x, y)) continue;
            if (!full(x, y - 1)) edges[{x, y}].push_back({x + 1, y});
            if (!full(x + 1, y)) edges[{x + 1, y}].push_back({x + 1, y + 1});
            if (!full(x, y + 1)) edges[{x + 1, y + 1}].push_back({x, y + 1});
            if (!full(x - 1, y)) edges[{x, y + 1}].push_back({x, y});
        }
    while (!edges.empty()) {
        std::vector<P> v;
        const P start = edges.begin()->first;
        P at = start, before = start;
        do {
            auto& next = edges[at];
            size_t k = 0;
            if (next.size() > 1) {  // two cells that touch by a corner: apart
                const int dx = at[0] - before[0], dy = at[1] - before[1];
                const auto side = [&](const P& q) { return dx * (q[1] - at[1]) - dy * (q[0] - at[0]); };
                if (side(next[1]) > side(next[0])) k = 1;
            }
            const P to = next[k];
            next.erase(next.begin() + long(k));
            if (next.empty()) edges.erase(at);
            if (v.size() < 2 || (v.back()[0] - v[v.size() - 2][0]) * (at[1] - v.back()[1]) !=
                                    (v.back()[1] - v[v.size() - 2][1]) * (at[0] - v.back()[0]))
                v.push_back(at);
            else v.back() = at;
            before = at, at = to;
        } while (at != start);
        // (corners only: the first and the last may lie along a side)
        std::vector<P> c;
        for (size_t i = 0, n = v.size(); i < n; i++) {
            const P &p = v[(i + n - 1) % n], &q = v[i], &r = v[(i + 1) % n];
            if ((q[0] - p[0]) * (r[1] - q[1]) != (q[1] - p[1]) * (r[0] - q[0])) c.push_back(q);
        }
        const size_t n = c.size();
        if (n < 4) continue;
        const auto dir = [&](size_t i) { return P{c[(i + 1) % n][0] - c[i % n][0], c[(i + 1) % n][1] - c[i % n][1]}; };
        const auto len = [&](size_t i) { const P d = dir(i); return std::abs(d[0]) + std::abs(d[1]); };
        const auto turn = [&](size_t i) { const P a = dir(i + n - 1), b = dir(i); return a[0] * b[1] - a[1] * b[0] > 0; };
        std::vector<char> step(n), stair(n);
        for (size_t i = 0; i < n; i++) step[i] = turn(i) != turn((i + 1) % n) && len(i) <= 3;
        for (size_t i = 0; i < n; i++) stair[i] = step[i] && (step[(i + 1) % n] || step[(i + n - 1) % n]);
        MgsOutline o;
        // (the slant starts and ends half a step into the straight sides next to it)
        const auto along = [&](size_t i, size_t from, float sign, size_t other) {
            const P d = dir(i);
            const float l = float(len(i)), k = std::min(l / 2, len(other) > 1 ? float(len(other)) / 2 : .5f) * sign / l;
            o.push_back({float(c[from][0]) + float(d[0]) * k, float(c[from][1]) + float(d[1]) * k});
        };
        for (size_t i = 0; i < n; i++) {
            const size_t p = (i + n - 1) % n, q = (i + 1) % n;
            if (!stair[i] && !stair[p]) o.push_back({float(c[i][0]), float(c[i][1])});
            if (stair[i]) o.push_back({float(c[i][0] + c[q][0]) / 2, float(c[i][1] + c[q][1]) / 2});
            else if (stair[p]) along(i, i, 1, p);
            if (!stair[i] && stair[q]) along(i, q, -1, q);
        }
        out.push_back(std::move(o));
    }
    return out;
}

// a glyph's letter(s) along one line of the cell (y from its top): where the ink starts and ends, in pairs
void mgsSpans(const MgsGlyph& g, float y, std::vector<float>& at) {
    at.clear();
    const unsigned g1 = g.base - 32u;
    const auto add = [&](unsigned which, float move) {
        for (const MgsOutline& o : mgsOutlines(which))
            for (size_t i = 0; i < o.size(); i++) {
                std::array<float, 2> a = o[i], b = o[(i + 1) % o.size()];
                if (g.flip)
                    for (auto* p : {&a, &b}) *p = {float(mgs_pc_font_width[g1]) - (*p)[0], float(s_mgsCapTop + s_mgsBase) - (*p)[1]};
                if ((a[1] <= y) != (b[1] <= y)) at.push_back(move + a[0] + (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]));
            }
    };
    add(g1, 0);
    if (g.base2) add(g.base2 - 32u, float(mgs_pc_font_advance[g1]));
    std::sort(at.begin(), at.end());
}

// the mark's ink at a point in cell units (x from the glyph's left, y from the cell's top)
float mgsMarkAt(const MgsGlyph& g, float x, float y) {
    const unsigned g1 = g.base - 32u;
    const float w1 = float(mgs_pc_font_width[g1]);
    const float total = g.base2 ? float(mgs_pc_font_advance[g1]) + float(mgs_pc_font_width[g.base2 - 32u]) : w1;
    float ink = 0.f;
    // the marks, in these proportions (h = 14 rows, top = row 2, bottom = row 12)
    const float cx = total * 0.5f, top = 2.f, bot = 12.f, t = 1.54f * 0.5f;
    auto seg = [&](float ax, float ay, float bx, float by) {
        if (mgsSegDist(x, y, ax, ay, bx, by) <= t) ink = 1.f;
    };
    switch (g.mark) {
    case 1: seg(cx - 1.4f, top - 0.98f, cx + 1.96f, top - 4.2f); break;
    case 2: seg(cx + 1.4f, top - 0.98f, cx - 1.96f, top - 4.2f); break;
    case 3:
        seg(cx - 2.8f, top - 0.98f, cx, top - 3.92f);
        seg(cx, top - 3.92f, cx + 2.8f, top - 0.98f);
        break;
    case 4:
        seg(cx - 3.92f, top - 1.4f, cx - 1.26f, top - 3.64f);
        seg(cx - 1.26f, top - 3.64f, cx + 1.26f, top - 1.68f);
        seg(cx + 1.26f, top - 1.68f, cx + 3.92f, top - 3.92f);
        break;
    case 5:
        seg(cx, bot, cx, bot + 1.4f);
        seg(cx, bot + 1.4f, cx + 1.4f, bot + 2.24f);
        seg(cx + 1.4f, bot + 2.24f, cx - 1.12f, bot + 3.64f);
        break;
    case 7:  // two square dots (the font's strokes are two cells wide)
        if (y >= top - 3.4f && y < top - 1.4f && ((x >= cx - 4.f && x < cx - 2.f) || (x >= cx + 2.f && x < cx + 4.f)))
            ink = 1.f;
        break;
    case 8: {
        const float r = std::sqrt((x - cx) * (x - cx) + (y - (top - 2.4f)) * (y - (top - 2.4f)));
        if (std::abs(r - 1.5f) <= 0.6f) ink = 1.f;
        break;
    }
    default: break;
    }
    return ink;
}

// the game's letters into `font` (made at `px`): custom rects now, filled in mgsGlyphsFill after the build
void mgsGlyphsAdd(ImFont* font, float px, float ss) {
    if (!font || envFlag("MGSTT_TTF_MENU")) return;
    ImGuiIO& io = ImGui::GetIO();
    {  // the capitals' rows, from A
        int first = -1, last = -1;
        for (int y = 0; y < 14; y++)
            for (int x = 0; x < mgs_pc_font_width['A' - 32]; x++)
                if (mgsInk('A' - 32, x, y) > 127) {
                    if (first < 0) first = y;
                    last = y;
                }
        if (first >= 0) s_mgsCapTop = first, s_mgsBase = last + 1;
    }
    const float kf = kMgsCap * px / float(s_mgsBase - s_mgsCapTop);  // font pixels per cell pixel
    std::vector<unsigned> cps;
    for (unsigned c = 0x20; c <= 0x7E; c++) cps.push_back(c);
    for (unsigned c = 0xA1; c <= 0xFF; c++) cps.push_back(c);
    for (unsigned c : {0x152u, 0x153u, 0x2013u, 0x2014u, 0x2018u, 0x2019u, 0x201Cu, 0x201Du}) cps.push_back(c);
    for (unsigned cp : cps) {
        MgsGlyph g{};
        if (!mgsMap(cp, g.base, g.base2, g.mark, g.flip)) continue;
        g.font = font;
        g.cp = static_cast<ImWchar>(cp);
        g.k = kf * ss;
        g.ss = ss;
        const unsigned g1 = g.base - 32u;
        const float adv = float(mgs_pc_font_advance[g1]) + (g.base2 ? float(mgs_pc_font_advance[g.base2 - 32u]) : 0.f);
        const float wUnits = (g.base2 ? float(mgs_pc_font_advance[g1]) + float(mgs_pc_font_width[g.base2 - 32u])
                                      : float(mgs_pc_font_width[g1])) +
                             2.f;
        const bool above = g.mark && g.mark != 5;
        g.y0 = above ? -3.6f : 0.f;
        const float y1 = g.mark == 5 ? 16.6f : 14.f;
        g.w = cp == 0x20 ? 1 : int(std::ceil(wUnits * g.k));
        g.h = cp == 0x20 ? 1 : int(std::ceil((y1 - g.y0) * g.k));
        g.rect = io.Fonts->AddCustomRectFontGlyph(font, g.cp, g.w, g.h, adv * kf);
        s_mgsGlyphs.push_back(g);
    }
}

// after the atlas is built: the glyphs' pixels, and their places (the rects are kMgsSs times larger
// than they show; the letters sit on the TTF's baseline)
void mgsGlyphsFill() {
    if (s_mgsGlyphs.empty()) return;
    ImGuiIO& io = ImGui::GetIO();
    unsigned char* pixels = nullptr;
    int tw = 0, th = 0;
    io.Fonts->GetTexDataAsAlpha8(&pixels, &tw, &th);
    if (!pixels) return;
    for (const MgsGlyph& g : s_mgsGlyphs) {
        const ImFontAtlasCustomRect* r = io.Fonts->GetCustomRectByIndex(g.rect);
        if (!r || !r->IsPacked()) continue;
        if (g.cp != 0x20)
            for (int y = 0; y < g.h; y++) {
                std::vector<float> cover(size_t(g.w), 0.f), at;
                for (int sy = 0; sy < 4; sy++) {  // four lines per pixel, each covered exactly
                    const float cy = g.y0 + (float(y) + (float(sy) + 0.5f) * 0.25f) / g.k;
                    std::vector<float> line(size_t(g.w), 0.f);
                    mgsSpans(g, cy, at);
                    for (size_t i = 0; i + 1 < at.size(); i += 2) {
                        const float a = (at[i] + 1.f) * g.k, b = (at[i + 1] + 1.f) * g.k;
                        for (int x = std::max(0, int(a)); x < g.w && float(x) < b; x++)
                            line[size_t(x)] += std::max(0.f, std::min(b, float(x + 1)) - std::max(a, float(x)));
                    }
                    if (g.mark)
                        for (int x = 0; x < g.w; x++) {
                            float mark = 0.f;
                            for (int sx = 0; sx < 4; sx++) mark += mgsMarkAt(g, (float(x) + (float(sx) + 0.5f) * 0.25f) / g.k - 1.f, cy);
                            line[size_t(x)] = std::max(line[size_t(x)], mark / 4.f);
                        }
                    for (int x = 0; x < g.w; x++) cover[size_t(x)] += std::min(1.f, line[size_t(x)]) / 4.f;
                }
                for (int x = 0; x < g.w; x++)
                    pixels[(r->Y + y) * tw + r->X + x] = static_cast<unsigned char>(std::clamp(cover[size_t(x)], 0.f, 1.f) * 255.f + 0.5f);
            }
        ImFontGlyph* glyph = const_cast<ImFontGlyph*>(g.font->FindGlyphNoFallback(g.cp));
        if (!glyph || glyph->U0 != float(r->X) * io.Fonts->TexUvScale.x) continue;  // (not ours)
        const float kf = g.k / g.ss, baseline = std::round(g.font->Ascent);
        glyph->X0 = -kf;
        glyph->X1 = glyph->X0 + float(g.w) / g.ss;
        glyph->Y0 = baseline - (float(s_mgsBase) - g.y0) * kf;
        glyph->Y1 = glyph->Y0 + float(g.h) / g.ss;
    }
    logf("menu", "game letters: %zu glyphs in the menu's fonts (atlas %dx%d)", s_mgsGlyphs.size(), tw, th);
}

void menuImGuiInit(const void*) {
    ImGuiIO& io = ImGui::GetIO();
    // the menu does its own navigation (above); ImGui's would move a second cursor
    io.ConfigFlags &= ~(ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard);
    // Windows' Bahnschrift; on other platform one shipped next to the program (the other platform's
    // share/MGSTT/font.ttf, a condensed DejaVu) or the system's DejaVu / Noto
    std::vector<std::string> fonts;
    if (const char* f = rt::envGet("MGSTT_FONT")) fonts.push_back(f);
#if defined(_WIN32)
    fonts.push_back(lang::t("C:\\Windows\\Fonts\\bahnschrift.ttf"));
    static constexpr const char* kCjkFonts[] = {"C:\\Windows\\Fonts\\YuGothM.ttc", "C:\\Windows\\Fonts\\msgothic.ttc",
                                                "C:\\Windows\\Fonts\\malgun.ttf"};
#else
    if (const char* base = SDL_GetBasePath()) fonts.push_back(std::string(base) + "font.ttf");
    for (const char* f : {"/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed.ttf",
                          "/usr/share/fonts/TTF/DejaVuSansCondensed.ttf",
                          "/usr/share/fonts/dejavu-sans-fonts/DejaVuSansCondensed.ttf",
                          "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
                          "/usr/share/fonts/noto/NotoSans-Regular.ttf",
                          "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
                          "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
                          "/system/fonts/RobotoCondensed-Regular.ttf", "/system/fonts/Roboto-Regular.ttf"})  // (Android)
        fonts.push_back(f);
    static constexpr const char* kCjkFonts[] = {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                                                "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
                                                "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc",
                                                "/system/fonts/NotoSansCJK-Regular.ttc"};
#endif
    for (const std::string& path : fonts) {
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) continue;
        fclose(f);
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        // MGSTT port: the Japanese and Korean texts' glyphs from the system's CJK fonts, merged into each
        static ImVector<ImWchar> cjk;
        if (cjk.empty()) {
            ImFontGlyphRangesBuilder rb;
            lang::cjkGlyphs(rb);
            vraw::letters([&](const char* t) { rb.AddText(t); });
            vrBriefLetters([&](const char* t) { rb.AddText(t); });
            rb.BuildRanges(&cjk);
        }
        auto mergeCjk = [&](float px) {
            for (const char* f : kCjkFonts) {
                FILE* t = fopen(f, "rb");
                if (!t) continue;
                fclose(t);
                ImFontConfig m;
                m.MergeMode = true;
                m.OversampleH = 1;
                io.Fonts->AddFontFromFileTTF(f, px, &m, cjk.Data);
            }
        };
        s_font = io.Fonts->AddFontFromFileTTF(path.c_str(), kFontPx, &cfg);
        if (s_font) mergeCjk(kFontPx);
        s_fontBig = io.Fonts->AddFontFromFileTTF(path.c_str(), kBigPx, &cfg);
        if (s_fontBig) mergeCjk(kBigPx);
        if (s_font && s_fontBig) break;
    }
    if (!s_font) s_font = s_fontBig = io.Fonts->AddFontDefault();
    // the game's letters over the Latin ones, then the atlas built here to draw them in
    mgsGlyphsAdd(s_font, kFontPx, 2.f);
    if (s_fontBig != s_font) mgsGlyphsAdd(s_fontBig, kBigPx, 1.f);
    if (!s_mgsGlyphs.empty()) {
        io.Fonts->Build();
        mgsGlyphsFill();
    }
    applyStyle();
}

static bool titleKonamiKey(const SDL_Event& e) {
    if (!titleAwaitingStart() || menuOpen() || e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        s_konamiKeys = {};
        return false;
    }
    if (e.type != SDL_EVENT_KEY_DOWN || e.key.repeat || (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)))
        return false;
    char token = '\0';
    switch (e.key.scancode) {
    case SDL_SCANCODE_UP: token = 'u'; break;
    case SDL_SCANCODE_DOWN: token = 'd'; break;
    case SDL_SCANCODE_LEFT: token = 'l'; break;
    case SDL_SCANCODE_RIGHT: token = 'r'; break;
    case SDL_SCANCODE_B: token = 'b'; break;
    case SDL_SCANCODE_A: token = 'a'; break;
    default: return false;
    }
    const bool accepted = s_konamiKeys.press(token);
    static const bool trace = envFlag("MGSTT_KONAMI_TRACE");
    if (trace) logf("konami", "keyboard %c: %u/10", token, accepted ? 10 : s_konamiKeys.matched);
    if (!accepted) return false;
    s_usingPad = false;
    setOpen(true);
    secretOpen();
    return true;
}

static void titleKonamiPollPads() {
    if (!titleAwaitingStart() || menuOpen() || s_launcher) {
        s_konamiKeys = {};
        s_konamiPads.clear();
        return;
    }
    input::JoystickAccess access;
    if (!access) return;
    static constexpr SDL_GamepadButton buttons[] = {SDL_GAMEPAD_BUTTON_DPAD_UP,   SDL_GAMEPAD_BUTTON_DPAD_DOWN,
                                                    SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
                                                    SDL_GAMEPAD_BUTTON_EAST,      SDL_GAMEPAD_BUTTON_SOUTH};
    static constexpr char tokens[] = "udlrba";
    static const bool trace = envFlag("MGSTT_KONAMI_TRACE");
    for (auto& [id, state] : s_konamiPads) state.seen = false;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    bool accepted = false;
    for (int i = 0; ids && i < count && !accepted; ++i) {
        SDL_Gamepad* pad = SDL_GetGamepadFromID(ids[i]);
        if (!pad) continue;
        unsigned held = 0;
        for (unsigned j = 0; j < std::size(buttons); ++j)
            if (SDL_GetGamepadButton(pad, buttons[j])) held |= 1u << j;
        auto [it, first] = s_konamiPads.try_emplace(ids[i]);
        KonamiPad& state = it->second;
        const unsigned pressed = first ? 0 : held & ~state.held;
        state.held = held;
        state.seen = true;
        if (pressed & (pressed - 1)) {
            state.code = {};
            if (trace) logf("konami", "gamepad %u: overlapping presses, progress reset", unsigned(ids[i]));
            continue;
        }
        for (unsigned j = 0; j < std::size(buttons); ++j) {
            if (!(pressed & (1u << j))) continue;
            accepted = state.code.press(tokens[j]);
            if (trace)
                logf("konami", "gamepad %u %c: %u/10", unsigned(ids[i]), tokens[j], accepted ? 10 : state.code.matched);
        }
    }
    SDL_free(ids);
    std::erase_if(s_konamiPads, [](const auto& entry) { return !entry.second.seen; });
    if (accepted) {
        s_usingPad = true;
        setOpen(true);
        secretOpen();
    }
}

// The pause menu (F1, a tap of Back, Back + Start) opens in play, in the story's cutscenes and over the
// codec - not at boot, on the title and its menus (n_*: title, card, game over...), in the pre-intro (demo50a), in the
// credits (ending), over the save list or the main menu. The Konami code (secret menu) and the Options' PC SETTINGS
// row are not this. MGSTT_PAUSE_ANYWHERE=1: anywhere, as before.
bool pauseMayOpen() {
    static const bool anywhere = envFlag("MGSTT_PAUSE_ANYWHERE");
    if (anywhere || s_open) return true;
    const std::string st = currentStage();
    const char* why = st.empty() || st == "init" ? "booting"
                      : gameInTitle()            ? "the title and its menus"
                      : st == "demo50a"          ? "the pre-intro"
                      : st == "ending"           ? "the credits"
                      : cardListShown()          ? "the save list"
                      : titleMenuUp()            ? "the main menu"
                                                 : nullptr;
    if (!why) return true;
    static u64 toldTb = 0;
    if (tbNow() - toldTb > kTbClock) {
        toldTb = tbNow();
        logf("menu", "pause: not here (%s, stage %s)", why, st.empty() ? "-" : st.c_str());
    }
    return false;
}

void menuEvent(const void* p) {
    const SDL_Event& e = *static_cast<const SDL_Event*>(p);
    if (((e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER)) ||
         (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_START)) &&
        bootRemakeSkipRequest())
        return;
    if (touchEditing()) return;  // Arrange controls takes the back key (gfx/touch.cpp)
    if (rebindingNow()) return;  // rebinding takes these
    if (s_launcher) {  // no opening or closing: Esc only leaves the folder browser / the disc page
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_ESCAPE && !s_textEditing) menuStepBack();
        return;
    }
    if (titleKonamiKey(e)) return;
    if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
        if (e.key.key == SDLK_F8 && !s_open && realtimeCodecToggleView()) return;
        if (e.key.key == SDLK_F1 || e.key.key == SDLK_AC_BACK) {  // (AC_BACK: other platform's back button / gesture)
            logf("menu", "F1: %s", s_open ? "close" : "open");
            s_usingPad = false;
            if (!s_open) s_padDevice = false;  // Controls shows the keyboard's
            if ((!s_open && pauseMayOpen()) || (s_open && settingsMayLeave(true))) setOpen(!s_open);
        } else if (e.key.key == SDLK_ESCAPE && s_open && s_prompt) {  // (the unsaved question - Esc stays)
            s_prompt = 0;
        } else if (e.key.key == SDLK_ESCAPE && s_open && !s_textEditing) {
            if (!menuStepBack() &&
                settingsMayLeave(!(!s_pause && s_fromPause))) {  // (the folder browser / the disc page: back a step)
                if (!s_pause && s_fromPause) {  // (back to the pause menu)
                    s_pause = true;
                    s_secret = false;
                    if (s_section >= SectionCount) s_section = Graphics;
                } else {
                    logf("menu", "Esc: close");
                    setOpen(false);
                }
            }
        }
    } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        // Back toggles the menu when it is let go with nothing else pressed meanwhile: Back + RB
        // and the other hotkeys hold it too
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) {
            s_backDown = true;
            s_backChord = false;
        } else if (s_backDown) {
            s_backChord = true;
            // Back + Start: this menu (in the MGS2 button layout a tap of Back is the codec)
            if (e.gbutton.button == SDL_GAMEPAD_BUTTON_START && (!automatedRun() || rt::envGet("MGSTT_HOTKEY_TEST"))) {
                logf("menu", "controller Back + Start: %s", s_open ? "close" : "open");
                s_usingPad = true;
                if (!s_open) s_padDevice = aurora::pad::port_controller(0) != 0;
                if ((!s_open && pauseMayOpen()) || (s_open && settingsMayLeave(true))) {
                    setOpen(!s_open);
                    // (issue #7) the optional art missing: opened on its row, to download it
                    // (past the pause menu, as its SETTINGS row goes: B steps back to it)
                    if (s_open && (!artCoversHere() || !artBoxHere())) {
                        s_section = Game;
                        s_artFocus = true;
                        if (s_pause) {
                            s_pause = false;
                            s_fromPause = true;
                            s_scrollToSel = true;
                        }
                    }
                }
            }
        }
    } else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && s_backDown && e.gaxis.value > 16000 &&
               (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
        s_backChord = true;
    } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP && e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) {
        const bool toggle = s_backDown && !s_backChord && (!automatedRun() || rt::envGet("MGSTT_HOTKEY_TEST"));
        s_backDown = false;
        // a tap of Back opens our pause menu, as the - in every
        // layout; the MGS2 layout's codec (its View) is the pause menu's CODEC row. View bound to another of the
        // layout's actions (CONTROLS): input.cpp plays that action instead
        if (toggle && !s_open && !s_launcher && (input::padActionButtons() & (1u << SDL_GAMEPAD_BUTTON_BACK)) &&
            gameInPlay()) {
        } else if (toggle) {
            logf("menu", "controller Back: %s", s_open ? "close" : "open");
            s_usingPad = true;
            if (!s_open) s_padDevice = aurora::pad::port_controller(0) != 0;  // Controls shows the controller's
            if ((!s_open && pauseMayOpen()) || (s_open && settingsMayLeave(true))) setOpen(!s_open);
        }
    }
}

void toast(const std::string& text, double seconds) {
    s_toast = lang::t(text);
    s_toastTb = tbNow();
    s_toastSecs = std::max(seconds, 1.0);
}

// The aspect Aurora renders at: the setting's, or the window's (-1) up to settings::kMaxAspect -
// a wider window gets a fixed 48:9 frame with bars at the sides.
static float s_appliedAspect = 0.f;

static float displayAspect() {
    const float a = settings::aspectValue(settings::get().aspect);
    if (a > 0.f) return std::min(a, settings::kMaxAspect);
    int w = 0, h = 0;
    if (SDL_Window* win = aurora_get_window()) SDL_GetWindowSizeInPixels(win, &w, &h);
    return w > 0 && h > 0 && float(w) / float(h) > settings::kMaxAspect ? settings::kMaxAspect : -1.f;
}

static void applyDisplayAspect() {
    const float a = displayAspect();
    if (a == s_appliedAspect) return;  // (AuroraSetDisplayAspect drains the GX worker)
    s_appliedAspect = a;
    AuroraSetDisplayAspect(a);
}

// ubershaders (Aurora patch 0021): MGSTT_UBER=0/1/2 (off, hybrid, every draw: testing) overrides
int uberShaderMode() {
    static const char* uberEnv = rt::envGet("MGSTT_UBER");
    return uberEnv ? atoi(uberEnv) : settings::get().ubershaders ? 1 : 0;
}

// Aurora's letterbox fill: an XFB shorter than the frame is shown at the frame's full height.
// Widescreen: always (letterboxed cinematics fill the screen). 4:3: only slightly short ones.
// The Twin Snakes shows 448 of 480 lines, drawn with a 4:3 projection (on a TV they filled the
// visible height); with bars above and below its 4:3 picture was squashed by 448/480 (the dock's
// CALL box 39 px tall in 4:3, 41 in widescreen; the Konami logo 145 against 154). Clearly
// letterboxed frames keep their bars at 4:3.
void applyLetterboxFill() {
    const u32 lines = xfbLines();
    const bool fill = settings::get().aspect != settings::Aspect::R4_3 || (lines != 0 && lines * 100 >= 480 * 85);
    static int last = -1;
    if (int(fill) == last) return;
    last = fill;
    AuroraSetLetterboxFill(fill);
}

// The touch controls' PAUSE holds the whole game (gx_bridge.cpp pauseLoop): the picture dimmed and a card
// in the menus' look; a touch, a button or a key goes on.
void pausedCard() {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx || !ctx->WithinFrameScope) return;
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float ui = std::clamp(disp.y / 1080.f, 0.6f, 3.f) * touchUiBoost(disp);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilled(ImVec2(0, 0), disp, IM_COL32(0, 6, 3, 150));
    const float w = std::min(disp.x * 0.8f, 720.f * ui), h = 190.f * ui;
    const ImVec2 a((disp.x - w) * 0.5f, (disp.y - h) * 0.5f), b(a.x + w, a.y + h);
    panel(dl, a, b, 24.f * ui, kPanelTop, kPanelBottom, alpha(kGold, 200), 1.5f * ui);
    brackets(dl, a, b, 30.f * ui, kAmber, 2.f * ui);
    const float px = 56.f * ui, tr = 12.f * ui;
    drawText(dl, s_fontBig, px, ImVec2(disp.x * 0.5f - textWidth(s_fontBig, px, "PAUSED", tr) * 0.5f, a.y + 36.f * ui),
             kGold, "PAUSED", tr);
    const char* sub = "TOUCH THE SCREEN OR PRESS A BUTTON TO GO ON";
    const float spx = 20.f * ui, str = 2.f * ui;
    drawText(dl, s_font, spx, ImVec2(disp.x * 0.5f - textWidth(s_font, spx, sub, str) * 0.5f, b.y - 56.f * ui), kHolo,
             sub, str);
}

// The display the window is on, as the system has it now: its peak in nits, 0 without HDR (1000 when it does not say)
static float hdrDisplayPeak() {
    SDL_Window* w = aurora_get_window();
    const SDL_PropertiesID p = w ? SDL_GetWindowProperties(w) : 0;
    if (!p || !SDL_GetBooleanProperty(p, SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN, false)) return 0.f;
    const float peak = 80.f * SDL_GetFloatProperty(p, SDL_PROP_WINDOW_SDR_WHITE_LEVEL_FLOAT, 1.f) *
                       SDL_GetFloatProperty(p, SDL_PROP_WINDOW_HDR_HEADROOM_FLOAT, 1.f);
    return peak > 300.f ? peak : 1000.f;
}
bool menu_impl::hdrDisplay() { return aurora_hdr_supported() && hdrDisplayPeak() > 0.f; }
static void applyHdr() {
    static bool was = false;
    const settings::Settings& s = settings::get();
    const float display = s.hdr && aurora_hdr_supported() ? hdrDisplayPeak() : 0.f;
    const bool on = display > 0.f;
    const float peak = on && s.hdrPeak ? float(s.hdrPeak) : display;
    aurora_set_hdr(on, float(s.hdrPaperWhite), peak, float(s.hdrHighlights) / 100.f);
    if (on != was) logf("display", "HDR %s (white %d nits, peak %.0f)", on ? "on" : "off", s.hdrPaperWhite, peak);
    was = on;
}

// Frame generation (BETA): only where the generated picture gets a display refresh of its own - V-Sync on, and the
// display at least 1.9x the game's rate (60 on 120 Hz, 144, 165...). Checked again with each display change.
// MGSTT_FRAMEGEN=1 forces it on, 0 off (tests).
static void applyFrameGeneration() {
    const settings::Settings& s = settings::get();
    float hz = 0.f;
    if (SDL_Window* w = aurora_get_window())
        if (const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(w))) hz = m->refresh_rate;
    const int fps = settings::appliedFps(s.fps);
    bool on = s.frameGen && s.vsync && hz >= 1.9f * float(fps);
    if (const char* e = std::getenv("MGSTT_FRAMEGEN"); e && *e) on = e[0] != '0';
    static int was = -1;
    if (int(on) != was) {
        aurora_set_frame_generation(on);
        logf("display", "frame generation %s (setting %d, V-Sync %d, display %.2f Hz, game %d fps)", on ? "on" : "off",
             int(s.frameGen), int(s.vsync), double(hz), fps);
        was = on;
    }
}

static int s_upscaledHeight = 0;  // the window's height the upscaler's scale was worked out from; 0 without it

void applyDisplaySettings() {
    const settings::Settings& s = settings::get();
    static int vsyncApplied = -1;  // (Aurora started with the setting: gx_bridge.cpp)
    if (vsyncApplied < 0) vsyncApplied = s.vsync;
    if (int(s.vsync) != vsyncApplied) {
        vsyncApplied = s.vsync;
        aurora_enable_vsync(s.vsync);
        logf("display", "V-Sync %s", s.vsync ? "on" : "off");
    }
    {
        float scale = settings::resolutionScale(s.resolution);
        // 8x (BETA): the API has 1 or 4 samples only, so 4x MSAA on a picture with twice
        // the pixels (1.41x the lines), scaled down: 8 samples per screen pixel
        int ww = 0, wh = 0;
        if (SDL_Window* w = aurora_get_window()) SDL_GetWindowSizeInPixels(w, &ww, &wh);
        s_upscaledHeight = s.upscaler ? wh : 0;
        if (s.upscaler) {
            scale = std::max((wh > 0 ? float(wh) : 1080.f) / 480.f / settings::upscalerRatio(s.upscaler), 1.f);
        } else if (s.msaa >= 8 || s.msaa == 2) {  // (2x = the same supersampling without MSAA)
            const float base = scale > 0.f ? scale : (wh > 0 ? float(wh) / 480.f : 2.25f);
            scale = std::min(base * 1.41421356f, 9.f);
        }
        VISetFrameBufferScale(scale);
        applyHdr();
        aurora_set_resampler_sharpness(float(s.upscalerSharpness) / 100.f);
        aurora_set_resampler(s.upscaler ? SAMPLER_FSR1 : SAMPLER_BILINEAR);
    }
    applyFrameGeneration();
    applyDisplayAspect();
    AuroraSetUberShaders(uberShaderMode());
    AuroraSetForcedAnisotropy(u16(s.anisotropy));  // (Aurora patch 0030)
    AuroraSetColorCorrection(float(s.crtGamma) / 100.f);  // (Aurora patches 0054, 0057)
    applyLetterboxFill();
    if (SDL_Window* w = aurora_get_window()) {
        const bool full = (SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN) != 0;
        if (full != settings::fullscreenNow()) SDL_SetWindowFullscreen(w, settings::fullscreenNow());
    }
    if (!cinematicSkip()) viSetRate(settings::appliedFps(s.fps));  // (a skip sets it back when it ends)
}

// Before the game starts, every pipeline in the cache is built (gx_bridge.cpp precompileShaders);
// frames of its own show how far it got.
void drawShaderProgress(u32 done, u32 total, u64 texDone, u64 texTotal, u64 texBytes) {
    if (!GImGui || !GImGui->WithinFrameScope) return;  // (no UI frame before the first XFB exists)
    {  // the loading scene, when its art is there (loading_scene.cpp)
        const float shaders = total ? float(done) / float(total) : 1.f;
        // (side by side: the load is as far as the one further behind)
        const float f = texTotal ? std::min(shaders, float(double(texDone) / double(texTotal))) : shaders;
        // back to the main menu from the pause menu: no loading scene, black until the title screen
        // (the loading scene now, up to 60% here and over the boot's skip after it -
        // loadingSceneBackToTitle; MGSTT_TITLE_RETURN_OLD=1 black as before)
        if (loadingSceneTitleReturn() && loadingSceneDraw(0.6f * f)) return;
        if (bootToTitle()) {
            ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(0, 0), ImGui::GetIO().DisplaySize,
                                                          IM_COL32(0, 0, 0, 255));
            return;
        }
        if (loadingSceneDraw(f)) return;
    }
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float ui = std::clamp(disp.y / 1080.f, 0.6f, 3.f);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilled(ImVec2(0, 0), disp, IM_COL32(0, 0, 0, 255));
    const float cx = disp.x * 0.5f, cy = disp.y * 0.5f;
    const bool textures = texTotal != 0;
    const char* title = textures ? lang::t("PREPARING SHADERS AND TEXTURES") : lang::t("PREPARING SHADERS");
    const float tpx = 38.f * ui, track = 5.f * ui;
    const float top = textures ? cy - 120.f * ui : cy - 80.f * ui;
    drawText(dl, s_fontBig, tpx, ImVec2(cx - textWidth(s_fontBig, tpx, title, track) * 0.5f, top), kGold, title, track);
    const float w = std::min(disp.x * 0.5f, 720.f * ui), h = 8.f * ui;
    const float px = 22.f * ui;
    // one bar with its caption under it
    const auto bar = [&](float y, float f, const char* caption) {
        const ImVec2 a(cx - w * 0.5f, y - h * 0.5f), b(cx + w * 0.5f, y + h * 0.5f);
        dl->AddRectFilled(a, b, IM_COL32(40, 70, 75, 255), h * 0.5f);
        f = std::clamp(f, 0.f, 1.f);
        if (f > 0.f) dl->AddRectFilled(a, ImVec2(a.x + w * f, b.y), kAmber, h * 0.5f);
        drawText(dl, s_font, px, ImVec2(cx - textWidth(s_font, px, caption) * 0.5f, b.y + 14.f * ui), kText, caption);
        return b.y;
    };
    char line[96];
    snprintf(line, sizeof line, lang::t("Shaders  %u / %u"), done, total);
    float y = textures ? cy - 40.f * ui : cy;
    float below = bar(y, total ? float(done) / float(total) : 1.f, line);
    if (textures) {
        snprintf(line, sizeof line, lang::t("Textures  %llu / %llu  (%.1f GiB)"), (unsigned long long)texDone,
                 (unsigned long long)texTotal, double(texBytes) / double(1ull << 30));
        below = bar(cy + 50.f * ui, float(texDone) / float(texTotal), line);
    }
    const char* note =
        textures ? lang::t("Shaders the game has used on this PC compile and the texture pack loads into memory.")
                 : lang::t("Every shader the game has used on this PC is compiled before it starts.");
    const char* note2 = lang::t("Shaders take long only after a graphics driver update.");
    const float npx = 19.f * ui;
    drawText(dl, s_font, npx, ImVec2(cx - textWidth(s_font, npx, note) * 0.5f, below + 66.f * ui), kDim, note);
    drawText(dl, s_font, npx, ImVec2(cx - textWidth(s_font, npx, note2) * 0.5f, below + 92.f * ui), kDim, note2);
}

// the codec's and the
// map's opening, in the pause menu's look: a dark veil and fine scan lines fading away while a teal light runs down the
// screen once (0.38 s). The codec: as it comes up (codecShown); the map: when the pause menu's MAP row asked for it.
// MGSTT_UI_TRANSITIONS=0: none.
void screenTransitionDraw() {
    static const bool on = !rt::envGet("MGSTT_UI_TRANSITIONS") || atoi(rt::envGet("MGSTT_UI_TRANSITIONS")) != 0;
    static bool codecWas = false;
    static double at = -100.0;
    const bool codec = codecShown();
    // (a call that opens in the game has no codec screen to open: no transition)
    if (codec && !codecWas && !realtimeCodecHudActive()) at = ImGui::GetTime();
    codecWas = codec;
    if (s_mapTransitionAt > at) at = s_mapTransitionAt;
    const float e = float(ImGui::GetTime() - at) / 0.38f;
    if (!on || e < 0.f || e >= 1.f) return;
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const float fade = (1.f - e) * (1.f - e);
    fg->AddRectFilled(ImVec2(0, 0), d, IM_COL32(0, 8, 10, int(170.f * fade)));
    const float step = std::max(3.f, d.y / 240.f);
    for (float y = 0.f; y < d.y; y += step)
        fg->AddRectFilled(ImVec2(0, y), ImVec2(d.x, y + 1.f), IM_COL32(120, 200, 200, int(34.f * fade)));
    const float ly = d.y * std::min(1.f, e * 1.15f), glow = d.y * 0.06f;
    const int la = int(200.f * (1.f - e));
    fg->AddRectFilledMultiColor(ImVec2(0, ly - glow), ImVec2(d.x, ly), IM_COL32(90, 210, 200, 0),
                                IM_COL32(90, 210, 200, 0), IM_COL32(90, 210, 200, la / 3),
                                IM_COL32(90, 210, 200, la / 3));
    fg->AddRectFilled(ImVec2(0, ly), ImVec2(d.x, ly + std::max(1.5f, d.y / 540.f)), IM_COL32(200, 255, 250, la));
    // (the pause menu's red: two short marks at the line's ends)
    fg->AddRectFilled(ImVec2(0, ly - 1.f), ImVec2(d.x * 0.04f, ly + 2.f), IM_COL32(220, 30, 30, la));
    fg->AddRectFilled(ImVec2(d.x * 0.96f, ly - 1.f), ImVec2(d.x, ly + 2.f), IM_COL32(220, 30, 30, la));
}

// the build's name (bin/build-tag.txt, written by
// from the game's own glyphs), small and faint at the bottom right, on the title stage and over the port's menu only -
// never in play. Off unless MGSTT_BUILD_MARK=1 (a HIDDEN mark, not a visible one).
void drawBuildMark(float ui) {
    static std::string tag;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        if (rt::envGet("MGSTT_BUILD_MARK") && atoi(rt::envGet("MGSTT_BUILD_MARK")) == 1)
            if (const char* base = SDL_GetBasePath())
                if (FILE* f = fopen((std::string(base) + "build-tag.txt").c_str(), "rb")) {
                    char buf[64] = {};
                    const size_t n = fread(buf, 1, sizeof buf - 1, f);
                    fclose(f);
                    tag.assign(buf, n);
                    while (!tag.empty() && (tag.back() == '\n' || tag.back() == '\r' || tag.back() == ' '))
                        tag.pop_back();
                }
    }
    if (tag.empty() || !(gameInTitle() || s_open)) return;
    const ImGuiIO& io = ImGui::GetIO();
    const float px = 15.f * ui;
    const float w = textWidth(s_font, px, tag.c_str());
    drawText(ImGui::GetForegroundDrawList(), s_font, px,
             ImVec2(io.DisplaySize.x - w - 12.f * ui, io.DisplaySize.y - px - 8.f * ui), IM_COL32(200, 200, 200, 110),
             tag.c_str());
}

// the launcher's preset reached the game only at the menu's first frame
// (9.3 s), after the file mods were read at 1.6 s: on the first start with ORIGINAL GAMECUBE the PSX boot (intro-4k)
// still played. Right after filemods::init the preset's settings and mods go in; menuDraw still applies the whole
// preset once (textures, colour) as before. MGSTT_APPLY_PRESET_EARLY=0: only at the menu.
void launcherPresetEarly() {
    presetMigrate(settings::get());
    const char* a = rt::envGet("MGSTT_APPLY_PRESET");
    const char* e = rt::envGet("MGSTT_APPLY_PRESET_EARLY");
    if (!settings::g_applyPresetOnce || (a && *a == '0') || (e && *e == '0')) return;
    presetOnce(settings::get(), settings::g_applyPresetOnce, true);
    logf("menu", "launcher preset %d: its settings and mods before the boot", settings::g_applyPresetOnce);
}

void menuDraw() {
    static bool iconSet = false;  // (the program icon chosen, once the window is up)
    if (!iconSet) {
        iconSet = true;
        iconApply(settings::get().icon, false);
    }
    // the launcher's preset (apply_preset=N, one shot): the whole preset, as the menu's own
    // PRESET row does; MGSTT_APPLY_PRESET=0: only the launcher's keys (, preset shown as written)
    {
        static const bool allow = [] {
            const char* e = rt::envGet("MGSTT_APPLY_PRESET");
            return !(e && *e == '0');
        }();
        if (settings::g_applyPresetOnce) {
            const int p = settings::g_applyPresetOnce;
            settings::g_applyPresetOnce = 0;
            if (allow) {
                presetOnce(settings::get(), p, false);
                settings::save();
                logf("menu", "launcher preset %d applied", p);
            }
        }
    }
    // widescreen: the game's cameras take the aspect the frame is rendered at (so they also cull
    // for it); 4:3 restores the original
    applyDisplayAspect();  // match window: a resize may cross the 48:9 limit
    aurora_dissolve_keep(gameInTitle());  // (the title's screens change into one another softly: aurora_dissolve)
    {
        u32 w = 0, h = 0;
        AuroraGetRenderSize(&w, &h);
        if (s_appliedAspect > 0.f) setGameAspect(s_appliedAspect);
        else if (w && h) setGameAspect(std::min(double(w) / double(h), double(settings::kMaxAspect)));
    }
    settings::Settings& s = settings::get();
    modsPoll();
    updatePoll();
    filemods::voicesWanted();  // (the PSX voices' switches, heard from the next call or line on)
    // button prompts follow the bindings (a controller connected, a rebind): checked twice a second
    {
        static u64 lastIconsTb = 0;
        const u64 now = tbNow();
        if (now - lastIconsTb >= kTbClock / 2) {
            // (reads controller names from SDL: not while the input thread updates the controllers)
            if (input::JoystickAccess joy; joy) {
                lastIconsTb = now;
                buttonIconsUpdate();
                promptTextUpdate();  // (the MGS2 layout's "PRESS START BUTTON TO EXIT")
            }
        }
    }
    // volume: (volume / 100)^2 roughly follows loudness; silent in the background if asked
    {
        SDL_Window* win = aurora_get_window();
        const bool focused = !win || (SDL_GetWindowFlags(win) & SDL_WINDOW_INPUT_FOCUS) != 0;
        const float v = float(std::clamp(s.volume, 0, 100)) / 100.f;
        audio::setGain(!s.backgroundAudio && !focused ? 0.f : v * v);
    }
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx || !ctx->WithinFrameScope) return;
    // MGSTT_MENU_AT=<seconds> / MGSTT_MENU_CLOSE_AT=<seconds> (tests): the menu opened, then closed, at those times
    {
        static const double openAt = rt::envGet("MGSTT_MENU_AT") ? atof(rt::envGet("MGSTT_MENU_AT")) : -1.0;
        static const double closeAt =
            rt::envGet("MGSTT_MENU_CLOSE_AT") ? atof(rt::envGet("MGSTT_MENU_CLOSE_AT")) : -1.0;
        static const u64 t0 = tbNow();
        static bool opened = false, closed = false;
        const double t = double(tbNow() - t0) / double(kTbClock);
        if (openAt >= 0.0 && !opened && t >= openAt) {
            opened = true;
            logf("menu", "test: menu opened");
            setOpen(true);
        }
        if (closeAt >= 0.0 && opened && !closed && t >= closeAt) {
            closed = true;
            logf("menu", "test: menu closed");
            setOpen(false);
        }
    }
    titleKonamiPollPads();
    {  // the secret menu's leaving (secretOutro, on the foreground)
        static bool wasSecret = false;
        static float outroT0 = -10.f;
        const bool secretNow = s_open && s_secret;
        const float now = float(double(SDL_GetTicks()) / 1000.0);
        const bool closed = wasSecret && !secretNow;
        if (closed) outroT0 = now;
        wasSecret = secretNow;
        secretOutro(now, outroT0);
        caseMusicFrame(caseViewerActive(), ImGui::GetIO().DeltaTime);
        secretAudioFrame(secretNow, closed, now);  // (its music, the TV switching off, the game's music given back)
    }
    intro4kDraw();  // (the 4K intro,
    psxTitleDraw();  //  the PSX title screen,
    vrTitleDraw();   //  the VR Missions' own in HD,
    vrSelectDraw();  //  their selection screen,
    vrPauseDraw();   //  their pause,
    vrHudDraw();     //  the words over a mission,
    vrBriefDraw();   //  its orders,
    vrEndDraw();     //  their ending and the curtain between their screens,
    detectDraw();    //  the guards' notice,
    wheelDraw();     //  the weapon wheel,
    psxGameOverDraw();  //  the PSX Game Over, under this port's windows)
    screenTransitionDraw();  // (the codec's and the map's opening)
    if (static const char* caseAt = rt::envGet("MGSTT_CASE_AT"); caseAt) {  // (test: the case viewer at that time)
        static bool done = false;
        static const u64 t0 = SDL_GetTicks();
        if (!done && SDL_GetTicks() - t0 >= u64(atof(caseAt) * 1000.0)) {
            done = true;
            caseViewerOpen();
        }
    }
    if (caseViewerActive()) {  // (the game case in 3D, over everything while it is open)
        caseViewerDraw();
        return;
    }
    if (s_wantSettings.exchange(false) && !s_open && !s_launcher) {  // from the game's Options screen, or the VR Missions'
        setOpen(true);
        s_pause = false;
        s_fromPause = false;
        const char* const page = s_wantPage.exchange(nullptr);
        s_coverNativeOptions = !page;
        for (int i = 0; page && i < SectionCount; i++)
            if (!strcmp(kSectionNames[i], page)) s_section = i;
        if (s_section >= SectionCount) s_section = Graphics;
        logf("menu", "opened from the game's Options screen (PC SETTINGS)");
    }
    static bool testOpen = envFlag("MGSTT_MENU");  // screenshots of the menu in automated runs
    if (testOpen) {
        testOpen = false;
        setOpen(true);
        s_pause = envFlag("MGSTT_MENU_PAUSE");
        if (envFlag("MGSTT_MENU_SECRET")) secretOpen();  // (the secret menu, for screenshots)
        if (const char* sec = rt::envGet("MGSTT_MENU_SECTION")) s_section = std::clamp(atoi(sec), 0, SectionCount - 1);
        if (const char* row = rt::envGet("MGSTT_MENU_ROW")) s_rowSel[s_section] = std::max(0, atoi(row));
        s_usingPad = envFlag("MGSTT_MENU_PAD");
        s_padDevice = envFlag("MGSTT_MENU_PAD");  // (the Controls page shows the controller)
        // MGSTT_MENU_PAD=ps: a PlayStation controller's button names in the hints (automated runs
        // read no controllers in the menu)
        if (const char* v = rt::envGet("MGSTT_MENU_PAD"); v && !strcmp(v, "ps")) {
            s_padType = SDL_GAMEPAD_TYPE_PS5;
            s_padPsPressed = true;
        }
    }

    // presented frames per second (half-second window)
    s_fpsFrames++;
    const u64 now = tbNow();
    if (now - s_fpsTb >= kTbClock / 2) {
        s_fps = s_fpsTb ? float(double(s_fpsFrames) * double(kTbClock) / double(now - s_fpsTb)) : 0.f;
        s_fpsFrames = 0;
        s_fpsTb = now;
    }
    const ImGuiIO& io = ImGui::GetIO();
    const float ui = std::clamp(io.DisplaySize.y / 1080.f, 0.6f, 3.f);
    const float t = float(double(SDL_GetTicks()) / 1000.0);
    drawBuildMark(ui);
    bezelDraw(s, io.DisplaySize);  // (before the menu, which dims it)
    // the HUD only while the call is live (before its first voice the original screen: the tuner,
    // the ring); MGSTT_CODEC_HUD_PREVIEW=1 with the live Codec off: the old preview over the paused call
    if (!s_open && (codecCenteredWordsShown() ||
                    (codecHudPreviewVisible() &&
                     (realtimeCodecHudLayout() || (!realtimeCodecEnabled() && codecHudPreviewEnabled())))))
        codecHudDraw(s.subtitles == 1);
    // The call a chase stopped rings again: the game's own CALL, where the game has it (its picture is the codec's, which
    // waits), and the button that answers it when it is the player's to answer
    if (!s_open && realtimeCodecRings() && realtimeCodecRingLit()) {
        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        const float H = std::min(io.DisplaySize.y, io.DisplaySize.x * 9.f / 16.f);
        const float cx = io.DisplaySize.x * 0.5f, top = (io.DisplaySize.y - H) * 0.5f;
        const auto line = [&](const char* text, float px, float y, ImU32 color, float track) {
            drawText(bg, s_font, px, ImVec2(cx - textWidth(s_font, px, text, track) * 0.5f, y), color, text, track);
        };
        const float w = 0.119f * H, y0 = top + 0.263f * H, y1 = top + 0.309f * H;
        line(lang::t("CODEC"), 0.026f * H, top + 0.231f * H, IM_COL32(232, 240, 236, 255), 1.5f * ui);
        bg->AddRectFilled(ImVec2(cx - w, y0), ImVec2(cx + w, y1), IM_COL32(92, 252, 184, 255));
        line("CALL", 0.036f * H, y0 + 0.005f * H, IM_COL32(10, 40, 32, 255), 3.f * ui);
        if (realtimeCodecRingWaits())
            line((std::string(lang::t("Press ")) + codecKeyName()).c_str(), 0.024f * H, y1 + 0.010f * H,
                 IM_COL32(232, 240, 236, 255), 1.f * ui);
    }
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    drawTitleExit(fg, io.DisplaySize, s.aspect);
    loadingSceneBackToTitle(cinematicSkip());  // (back to the main menu, the loading scene)
    if (!s_open && modernList(false)) drawSaveLoadingBar();
    drawStageTransition();  // (a loaded save's way into its stage)
    // The memory card list (hle_memory_card.cpp): what the port writes on it, in the list's own colour. The commands of ours
    // come and go with the screen (0.25 s), not on / off, and name the controller's buttons whenever one is connected, as
    // the game's own do under the list (a touch of the mouse made the keyboard "the last device"). MGSTT_CARD_HINT_KBM=1:
    // the last device used.
    constexpr float kCardHintX0 = 0.222f, kCardHintX1 = 0.934f, kCardHintY = 0.857f;  // (parts of the picture)
    static float hintA = 0.f;
    static const bool hintKbm = envFlag("MGSTT_CARD_HINT_KBM");
    {
        const float target = cardListShown() && !s_open ? 1.f : 0.f;
        hintA =
            target > hintA ? std::min(1.f, hintA + io.DeltaTime / 0.25f) : std::max(0.f, hintA - io.DeltaTime / 0.2f);
    }
    // At the native resolution the title's
    // own screen copy (its snakes' background) stops ~2% short of the picture's foot and the last lines show a shifted
    // piece of it; a TV's overscan hid them on the GameCube. Those lines are black here, on the title only.
    // MGSTT_TITLE_FOOT_COVER=0: shown as they are.
    {
        static const bool footOff =
            rt::envGet("MGSTT_TITLE_FOOT_COVER") && atoi(rt::envGet("MGSTT_TITLE_FOOT_COVER")) == 0;
        if (!footOff && gameInTitle() && s.resolution == settings::Resolution::X1) {
            const float aspectV = s.aspect == settings::Aspect::R4_3 ? 4.f / 3.f : 16.f / 9.f;
            const float W = std::min(io.DisplaySize.x, io.DisplaySize.y * aspectV), picH = W / aspectV;
            const float x0 = (io.DisplaySize.x - W) * 0.5f, bottom = (io.DisplaySize.y + picH) * 0.5f;
            ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(x0, bottom - picH * 0.022f), ImVec2(x0 + W, bottom),
                                                          IM_COL32(0, 0, 0, 255));
        }
    }
    if (const unsigned dev = s_open ? 0u : cardDevRows()) {
        // The marks follow the PICTURE, as the rows do: its width and height inside the window, the list's units at 4/3 of
        // its height (at 16:9 their spacing was 42 px against the rows' 56 px, starting at row 01), and each its own row:
        // where it is and how much of it shows. MGSTT_CARD_DEV_WINDOW=1: placed by the window as before.
        static const bool byWindow = envFlag("MGSTT_CARD_DEV_WINDOW");
        const float aspectV = s.aspect == settings::Aspect::R4_3 ? 4.f / 3.f : 16.f / 9.f;
        const float W = std::min(io.DisplaySize.x, io.DisplaySize.y * aspectV);
        const float picH = W / aspectV, picTop = byWindow ? 0.f : (io.DisplaySize.y - picH) * 0.5f;
        const float H = byWindow ? io.DisplaySize.y : picH * 4.f / 3.f;
        const float x0 = (io.DisplaySize.x - W) * 0.5f;
        const float tagFont = 0.012f * H, tagH = 0.022f * H, tagPad = 0.0045f * H;
        const float textW = textWidth(s_font, tagFont, "DEV", 0.35f);
        const float tagW = std::max(0.042f * H, textW + tagPad * 2.f);
        // The date occupies the right column and the label ends well before the progress count: the clear strip between
        const float tagX = x0 + 0.48f * W, tagRadius = tagH * 0.18f;
        const float tagTextH = s_font ? s_font->CalcTextSizeA(tagFont, FLT_MAX, 0.f, "DEV").y : tagFont;
        const bool prism = cardGlassProbe() && !envFlag("MGSTT_CARD_PRISM_OFF");
        for (unsigned row = 0; row < 10; ++row) {
            const float shown = dev & (1u << row) ? cardDevRowPart(row) : 0.f;
            if (shown <= 0.f) continue;
            const ImVec2 a(tagX + cardDevRowX(row) * H / 512.f,
                           picTop + H * (byWindow ? 0.339f : 0.214f) + cardDevRowY(row) * H / 512.f - tagH * 0.5f);
            const ImVec2 b(a.x + tagW, a.y + tagH);
            if (prism) {
                const float hue = float(cardTitleHuePhase()) / 512.f;
                const float phase = float(SDL_GetTicks() % 3600) / 3600.f;
                const float shine = 0.5f + 0.5f * std::sin(6.2831853f * (phase + 0.035f * row + hue));
                const float power = shown * (row == cardDevSelected() ? 1.f : 0.83f);
                auto col = [&](int r, int g, int b, int a) { return IM_COL32(r, g, b, int(a * power)); };
                fg->AddRect(ImVec2(a.x - 1.8f * ui, a.y - 1.5f * ui), ImVec2(b.x + 1.8f * ui, b.y + 1.5f * ui),
                            col(82, 110, 235, 40), tagRadius + 2.f * ui, 0, 2.f * ui);
                fg->AddRectFilled(a, b, col(5, 13, 29, 233), tagRadius);
                const float pad = 1.4f * ui;
                fg->AddRectFilledMultiColor(ImVec2(a.x + pad, a.y + pad), ImVec2(b.x - pad, b.y - pad),
                                            col(46, 173, 219, 170), col(110, 54, 224, 165), col(21, 36, 84, 150),
                                            col(10, 89, 114, 155));
                fg->AddRect(a, b, col(87, 190, 229, 235), tagRadius, 0, 1.f * ui);
                fg->AddLine(ImVec2(a.x + tagRadius, a.y + 1.f * ui),
                            ImVec2(a.x + tagW * (0.35f + 0.5f * shine), a.y + 1.f * ui), col(213, 247, 255, 190),
                            1.1f * ui);
                fg->AddLine(ImVec2(b.x - tagW * (0.18f + 0.35f * shine), b.y - 1.f * ui),
                            ImVec2(b.x - tagRadius, b.y - 1.f * ui), col(202, 121, 255, 215), 1.1f * ui);
            } else {
                fg->AddRectFilled(a, b, IM_COL32(4, 22, 26, int(190.f * shown)), tagRadius);
                fg->AddRect(a, b, IM_COL32(74, 160, 166, int(145.f * shown)), tagRadius, 0, 1.0f * ui);
                fg->AddRectFilled(a, ImVec2(a.x + 1.5f * ui, b.y), IM_COL32(104, 215, 220, int(205.f * shown)),
                                  tagRadius);
            }
            drawText(fg, s_font, tagFont, ImVec2(a.x + (tagW - textW) * 0.5f, a.y + (tagH - tagTextH) * 0.5f),
                     IM_COL32(161, 220, 222, int(255.f * shown)), "DEV", 0.35f);
        }
    }
    // The list's other commands, a second line under the game's own ("<arrows> = SCROLL  Button A = OK  Button B = EXIT"):
    // the buttons that turn its pages and the one that deletes a save. They stood in the picture's top corners, far from
    // the list, where nobody looked for them. The names are the controller layout's in use (LB / RB, L1 / R1)
    if (hintA > 0.f && !s_open) {
        const bool pad = (SDL_HasGamepad() || input::padAvailable()) && (!hintKbm || !input::kbmPromptsInUse());
        const bool ps = s.buttonPrompts == settings::ButtonPrompts::PlayStation ||
                        (s.buttonPrompts == settings::ButtonPrompts::Auto && input::port1PlayStation());
        const float aspectV = s.aspect == settings::Aspect::R4_3 ? 4.f / 3.f : 16.f / 9.f;
        const float W = std::min(io.DisplaySize.x, io.DisplaySize.y * aspectV), picH = W / aspectV;
        const float picX = (io.DisplaySize.x - W) * 0.5f, picY = (io.DisplaySize.y - picH) * 0.5f;
        const float px = 0.026f * picH, track = 1.2f * ui, y = picY + kCardHintY * picH;
        const ImU32 color = IM_COL32(168, 196, 196, int(255.f * hintA));
        char hint[96];
        snprintf(hint, sizeof hint, "%s = %s", pad ? (ps ? "L1 / R1" : "LB / RB") : "PGUP / PGDN", lang::t("PAGE"));
        drawText(fg, s_font, px, ImVec2(picX + kCardHintX0 * W, y), color, hint, track);
        // from the right edge of the frame back
        float x = picX + kCardHintX1 * W;
        const auto command = [&](bool duplicate) {
            const std::string text = std::string(pad ? (ps ? "" : (duplicate ? "Y" : "X")) : (duplicate ? "INS" : "DEL")) +
                                     " = " + lang::t(duplicate ? "DUPLICATE SAVE" : "DELETE SAVE");
            const float r = px * 0.34f, mark = pad && ps ? 2.f * r + 3.f * ui : 0.f;
            x -= textWidth(s_font, px, text.c_str(), track) + mark;
            if (mark > 0.f) {  // (the square, the triangle)
                const float cx = x + r, cy = y + px * 0.42f;
                if (duplicate)
                    fg->AddTriangle(ImVec2(cx, cy - r), ImVec2(cx - r, cy + r), ImVec2(cx + r, cy + r), color,
                                    std::max(1.f, ui));
                else fg->AddRect(ImVec2(cx - r, cy - r), ImVec2(cx + r, cy + r), color, 0.f, 0, std::max(1.f, ui));
            }
            drawText(fg, s_font, px, ImVec2(x + mark, y), color, text.c_str(), track);
            x -= 0.03f * picH;
        };
        if (cardDeleteAvailable() && !cardDeletePrompt()) {
            command(false);
            if (cardDuplicateAvailable()) command(true);
        }
    }
    if (!s_open && cardDeletePrompt()) {
        const int phase = cardDeletePrompt();
        const float k = std::min(io.DisplaySize.x / 1280.f, io.DisplaySize.y / 720.f);
        const ImVec2 o((io.DisplaySize.x - 1280.f * k) * 0.5f, (io.DisplaySize.y - 720.f * k) * 0.5f);
        auto P = [&](float x, float y) { return ImVec2(o.x + x * k, o.y + y * k); };
        auto center = [&](float y, float px, const char* value, ImU32 color) {
            if (oldWidth(px, value) > 620.f) px *= 620.f / oldWidth(px, value);
            oldText(fg, k, o, 640.f - oldWidth(px, value) * 0.5f, y, px, value, color);
        };
        fg->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 140));
        fg->AddRectFilled(P(290, 236), P(990, 450), IM_COL32(0, 10, 14, 255));
        fg->AddRectFilled(P(290, 236), P(990, 239), IM_COL32(100, 204, 211, 230));
        fg->AddRect(P(290, 236), P(990, 450), IM_COL32(163, 215, 232, 240), 0, 0, std::max(1.f, k));
        const bool duplicate = cardDuplicatePrompt();
        center(270, 24,
               lang::t(duplicate ? (phase == 3 ? "SAVE NOT DUPLICATED" : "DUPLICATE SELECTED SAVE?")
                                 : (phase == 3 ? "SAVE NOT DELETED" : "DELETE SELECTED SAVE?")),
               IM_COL32(214, 240, 242, 255));
        if (phase == 3) {
            center(320, 18, lang::t("THE CARD WAS NOT CHANGED."), IM_COL32(177, 231, 239, 255));
            center(382, 24, "OK", IM_COL32(232, 248, 250, 255));
        } else {
            char rowLabel[16];
            snprintf(rowLabel, sizeof rowLabel, "[%02d]", cardDeleteRow());
            center(302, 18, rowLabel, IM_COL32(177, 231, 239, 255));
            center(332, 18, lang::t("A BACKUP WILL BE KEPT."), IM_COL32(177, 231, 239, 255));
            const char *yes = lang::t("YES"), *no = lang::t("NO");
            const float yw = oldWidth(24, yes), nw = oldWidth(24, no), yx = 550 - yw * 0.5f, nx = 730 - nw * 0.5f;
            const bool confirm = phase == 2;
            const auto a = confirm ? P(yx - 16, 375) : P(nx - 16, 375),
                       b = confirm ? P(yx + yw + 16, 415) : P(nx + nw + 16, 415);
            fg->AddRectFilled(a, b, IM_COL32(100, 204, 211, 61));
            fg->AddRect(a, b, IM_COL32(135, 226, 235, 204), 0, 0, std::max(1.f, k));
            oldText(fg, k, o, yx, 382, 24, yes, confirm ? IM_COL32(232, 248, 250, 255) : IM_COL32(95, 132, 137, 255));
            oldText(fg, k, o, nx, 382, 24, no, !confirm ? IM_COL32(232, 248, 250, 255) : IM_COL32(95, 132, 137, 255));
        }
    }
    drawInputOverlay(ui);
    // (HDR turned on or off in the system, or the window moved to another display)
    if (static u64 next = 0; settings::get().hdr && SDL_GetTicks() >= next) {
        next = SDL_GetTicks() + 500;
        applyHdr();
    }
    // (frame generation: the window on another display, or the display's rate changed)
    if (static u64 next = 0; settings::get().frameGen && SDL_GetTicks() >= next) {
        next = SDL_GetTicks() + 1000;
        applyFrameGeneration();
    }
    if (s_upscaledHeight) {  // (the window has another size: the game's picture follows it)
        int ww = 0, wh = 0;
        if (SDL_Window* w = aurora_get_window()) SDL_GetWindowSizeInPixels(w, &ww, &wh);
        if (wh > 0 && wh != s_upscaledHeight) applyDisplaySettings();
    }
    float fpsBottom = 0.f;  // (the debug overlay goes under the counter when both are at the left)
    // the counter in the look of our panels (glass with
    // the red edge, menu.cpp's PC SETTINGS): the rate big, coloured by how close it is to 60 (green from 58, amber from
    // 45, red under), "FPS" small beside it, the frame time under it, and the last ~2 s of the rate as a line with the
    // 60 mark. MGSTT_FPS_CLASSIC=1: the old dark box.
    static const bool fpsClassic = rt::envGet("MGSTT_FPS_CLASSIC") && atoi(rt::envGet("MGSTT_FPS_CLASSIC")) == 1;
    if (s.showFps && !s_open && !fpsClassic) {
        static float rate[96] = {};
        static int rateAt = 0;
        rate[rateAt] = s_fps;
        rateAt = (rateAt + 1) % 96;
        const float big = 30.f * ui, small = 13.f * ui, pad = 9.f * ui, track = 1.5f * ui;
        char num[16], ms[24];
        if (s_fps > 0.f) {
            snprintf(num, sizeof num, "%.0f", s_fps);
            snprintf(ms, sizeof ms, "%.1f MS", 1000.f / s_fps);
        } else {
            snprintf(num, sizeof num, "--");
            snprintf(ms, sizeof ms, "--.- MS");
        }
        const ImU32 tone = s_fps >= 57.5f  ? IM_COL32(120, 235, 170, 255)
                           : s_fps >= 45.f ? IM_COL32(255, 196, 90, 255)
                                           : IM_COL32(255, 86, 86, 255);
        const float numW = textWidth(s_font, big, num, track), fpsW = textWidth(s_font, small, "FPS", track);
        const float graphW = 96.f * ui, graphH = 16.f * ui;
        const float w =
            std::max({numW + 6.f * ui + fpsW, textWidth(s_font, small, ms, track), graphW}) + pad * 2.f + 4.f * ui;
        const float h = pad + big + 4.f * ui + small + 6.f * ui + graphH + pad;
        float picX0 = 0.f, picX1 = io.DisplaySize.x;
        if (s.aspect == settings::Aspect::R4_3) {
            const float picW = std::min(io.DisplaySize.x, io.DisplaySize.y * 4.f / 3.f);
            picX0 = (io.DisplaySize.x - picW) * 0.5f;
            picX1 = picX0 + picW;
        }
        const float m = 12.f * ui, r = 6.f * ui;
        const ImVec2 a(s.fpsCorner == 1 ? picX0 + m : picX1 - m - w, m), b(a.x + w, a.y + h);
        fg->AddRectFilled(a, b, IM_COL32(10, 14, 18, 178), r);  // the glass
        fg->AddRectFilledMultiColor(ImVec2(a.x + 1.f, a.y + 1.f), ImVec2(b.x - 1.f, a.y + h * 0.45f),
                                    IM_COL32(255, 255, 255, 18), IM_COL32(255, 255, 255, 18),
                                    IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0));
        fg->AddRect(a, b, IM_COL32(150, 190, 200, 60), r, 0, 1.f * ui);  // its rim
        const float edgeX = s.fpsCorner == 1 ? b.x - 3.f * ui : a.x;  // the red edge, inner side
        fg->AddRectFilled(ImVec2(edgeX, a.y + r), ImVec2(edgeX + 3.f * ui, b.y - r), IM_COL32(220, 40, 40, 230));
        const float x = a.x + pad + (s.fpsCorner == 1 ? 0.f : 4.f * ui);
        drawText(fg, s_font, big, ImVec2(x, a.y + pad), tone, num, track);
        drawText(fg, s_font, small, ImVec2(x + numW + 6.f * ui, a.y + pad + big - small - 2.f * ui),
                 IM_COL32(200, 215, 220, 230), "FPS", track);
        drawText(fg, s_font, small, ImVec2(x, a.y + pad + big + 4.f * ui), IM_COL32(170, 190, 196, 230), ms, track);
        // the last ~2 s: 0..70 fps, the 60 line dotted
        const float gx = x, gy = a.y + pad + big + 4.f * ui + small + 6.f * ui, gw = w - (gx - a.x) - pad;
        const auto yOf = [&](float f) { return gy + graphH - std::clamp(f, 0.f, 70.f) / 70.f * graphH; };
        for (float dx = 0.f; dx < gw; dx += 4.f * ui)
            fg->AddLine(ImVec2(gx + dx, yOf(60.f)), ImVec2(gx + std::min(gw, dx + 2.f * ui), yOf(60.f)),
                        IM_COL32(255, 255, 255, 60), 1.f);
        ImVec2 pts[96];
        for (int i = 0; i < 96; i++) pts[i] = ImVec2(gx + gw * float(i) / 95.f, yOf(rate[(rateAt + i) % 96]));
        fg->AddPolyline(pts, 96, tone, 0, 1.5f * ui);
        if (s.fpsCorner == 1) fpsBottom = b.y + 4.f * ui;
    } else if (s.showFps && !s_open) {
        // our port's counter (sdl_video.c draw_fps_hud): a dark box at the picture's top right (or
        // left), the frames per second in white and each frame's time under them in grey
        char l1[32], l2[32];
        if (s_fps > 0.f) {
            snprintf(l1, sizeof l1, "FPS %.1f", s_fps);
            snprintf(l2, sizeof l2, "%.1f MS", 1000.f / s_fps);
        } else {
            snprintf(l1, sizeof l1, "FPS --.-");
            snprintf(l2, sizeof l2, "--.- MS");
        }
        const float px = 20.f * ui, lh = px * 1.25f, pad = 8.f * ui, track = 1.5f * ui;
        const float w = std::max(textWidth(s_font, px, l1, track), textWidth(s_font, px, l2, track)) + pad * 2.f;
        // the picture's corner: inside the 4:3 picture when it has sides (bars or side art), else the screen's
        float picX0 = 0.f, picX1 = io.DisplaySize.x;
        if (s.aspect == settings::Aspect::R4_3) {
            const float picW = std::min(io.DisplaySize.x, io.DisplaySize.y * 4.f / 3.f);
            picX0 = (io.DisplaySize.x - picW) * 0.5f;
            picX1 = picX0 + picW;
        }
        const float m = 10.f * ui;
        const ImVec2 a(s.fpsCorner == 1 ? picX0 + m : picX1 - m - w, m), b(a.x + w, a.y + lh * 2.f + pad * 1.2f);
        fg->AddRectFilled(a, b, IM_COL32(0, 0, 0, 184));
        drawText(fg, s_font, px, ImVec2(a.x + pad, a.y + pad * 0.6f), IM_COL32(255, 255, 255, 255), l1, track);
        drawText(fg, s_font, px, ImVec2(a.x + pad, a.y + pad * 0.6f + lh), IM_COL32(208, 216, 224, 255), l2, track);
        if (s.fpsCorner == 1) fpsBottom = b.y + 4.f * ui;
    }
    // the secret menu's debug overlay: frame times with a graph, the stage, the renderer
    {
        static float hist[120] = {};
        static int histAt = 0;
        hist[histAt] = io.DeltaTime * 1000.f;
        histAt = (histAt + 1) % 120;
        if (s.debugMode && !s_open) {
            const float px = 16.f * ui, lh = px * 1.35f;
            const float x0 = 14.f * ui, y0 = std::max(12.f * ui, fpsBottom + 6.f * ui), w = 330.f * ui;
            const std::string stage = stagearea::current();
            const char* area = stage.empty() ? "" : stagearea::name(stage);
            float worst = 0.f;
            for (float v : hist) worst = std::max(worst, v);
            char l1[64], l2[96], l3[96], l4[64];
            snprintf(l1, sizeof l1, "%.0f FPS  %.1f MS  (MAX %.1f)", s_fps, s_fps > 0.f ? 1000.f / s_fps : 0.f, worst);
            snprintf(l2, sizeof l2, "STAGE %s%s%s", stage.empty() ? "-" : stage.c_str(), *area ? "  " : "", area);
            snprintf(l3, sizeof l3, "%s  %s", settings::resolutionName(s.resolution),
                     s.msaa >= 8   ? "8x MSAA (BETA)"
                     : s.msaa >= 4 ? "4x MSAA"
                     : s.msaa == 2 ? "2x SSAA"
                                   : "NO MSAA");
            snprintf(l4, sizeof l4, "API %s", s.backend == 1 ? "DIRECT3D 12" : s.backend == 2 ? "VULKAN" : "AUTOMATIC");
            const float gh = 44.f * ui, h = lh * 5.f + gh + 14.f * ui;
            fg->AddRectFilled(ImVec2(x0 - 8.f * ui, y0 - 6.f * ui), ImVec2(x0 + w, y0 + h), IM_COL32(16, 3, 5, 200));
            fg->AddRect(ImVec2(x0 - 8.f * ui, y0 - 6.f * ui), ImVec2(x0 + w, y0 + h), IM_COL32(255, 60, 60, 150), 0.f,
                        0, 1.f);
            drawText(fg, s_font, px, ImVec2(x0, y0), IM_COL32(255, 90, 90, 255), "DEBUG", 2.f * ui);
            const char* lines[] = {l1, l2, l3, l4};
            for (int i = 0; i < 4; i++)
                drawText(fg, s_font, px, ImVec2(x0, y0 + lh * float(i + 1)), IM_COL32(255, 220, 220, 255), lines[i],
                         1.f * ui, 0);
            // the last 120 frames: 16.7 ms at the middle line
            const float gy = y0 + lh * 5.f + 4.f * ui, gw = w - 14.f * ui;
            fg->AddLine(ImVec2(x0, gy + gh * 0.5f), ImVec2(x0 + gw, gy + gh * 0.5f), IM_COL32(255, 255, 255, 50), 1.f);
            for (int i = 0; i < 120; i++) {
                const float v = hist[(histAt + i) % 120];
                const float bh = std::min(gh, v / 33.3f * gh);
                const float bx = x0 + gw * float(i) / 120.f;
                fg->AddRectFilled(ImVec2(bx, gy + gh - bh), ImVec2(bx + gw / 120.f, gy + gh),
                                  v > 17.5f ? IM_COL32(255, 70, 70, 220) : IM_COL32(120, 230, 160, 200));
            }
        }
    }
    // save state messages: 2.5 s at the top (or as long as asked), fading out over the last half second
    if (!s_toast.empty()) {
        const double age = double(now - s_toastTb) / double(kTbClock);
        if (age < s_toastSecs) {
            const float a = age < s_toastSecs - 0.5 ? 1.f : float((s_toastSecs - age) / 0.5);
            const float px = 24.f * ui;
            const float tw = textWidth(s_font, px, s_toast.c_str(), 3.f * ui);
            // (under the touch controls' top row while they show)
            float y = touchShown() ? 0.24f * std::min(io.DisplaySize.x, io.DisplaySize.y) : 64.f * ui;
            // (under the achievement toasts while they take the top: "0 of 20 unlocked" came at the same second as the
            // software renderer's notice and covered it; it stays there until this message ends, so it does not jump)
            static double s_lowTb = 0;
            if (s.raToastPos < 3 && !ra::popups().empty()) s_lowTb = double(s_toastTb);
            if (s_lowTb == double(s_toastTb)) y = std::max(y, 0.42f * io.DisplaySize.y);
            const ImVec2 c(io.DisplaySize.x * 0.5f, y);
            const ImVec2 pa(c.x - tw * 0.5f - 22.f * ui, c.y - px * 0.5f - 12.f * ui),
                pb(c.x + tw * 0.5f + 22.f * ui, c.y + px * 0.5f + 12.f * ui);
            panel(fg, pa, pb, 10.f * ui, alpha(IM_COL32(6, 20, 12, 255), int(225 * a)),
                  alpha(IM_COL32(2, 7, 4, 255), int(235 * a)), alpha(kGold, int(200 * a)), 1.5f * ui);
            drawText(fg, s_font, px, ImVec2(c.x - tw * 0.5f, c.y - px * 0.55f), alpha(kGold, int(255 * a)),
                     s_toast.c_str(), 3.f * ui);
        } else {
            s_toast.clear();
        }
    }

    // the toast: slides in from its edge (a little overshoot), the badge pops in with a ring burst and sparks, a light sweep
    // crosses the glass, the time left drains along its foot; gold for an unlock (its points in a chip), red otherwise.
    // Corner: settings ra_toast_pos (0 across from the FPS counter). The chosen sound plays as an unlock comes in.
    // MGSTT_RA_POPUP_CLASSIC=1: the box.
    static const bool raClassic = envFlag("MGSTT_RA_POPUP_CLASSIC");
    if (!raClassic) {
        auto& list = ra::popups();
        if (s.achievements) achSoundsPreload();
        {  // MGSTT_RA_TOAST_TEST=<s>: an unlock's toast at that second, the port's first badge (the look, no game needed)
            static const char* e = rt::envGet("MGSTT_RA_TOAST_TEST");
            if (e && SDL_GetTicks() >= u64(atof(e) * 1000.0)) {
                e = nullptr;
                ra::Popup p;
                p.title = lang::t("ACHIEVEMENT UNLOCKED");
                p.text =
                    "Instru\303\247\303\265es\nAssista ao briefing da miss\303\243o antes de partir para Shadow Moses.";
                p.badgeUrl = "mgstt:badge/18";
                p.unlock = true;
                p.kind = 1;
                p.points = 5;
                list.push_back(p);
            }
        }
        const double secs = double(now) / double(kTbClock);
        const ImVec2 disp = io.DisplaySize;
        float picX0 = 0.f, picX1 = disp.x;
        if (s.aspect == settings::Aspect::R4_3) {
            const float picW = std::min(disp.x, disp.y * 4.f / 3.f);
            picX0 = (disp.x - picW) * 0.5f;
            picX1 = picX0 + picW;
        }
        int corner = std::clamp(s.raToastPos, 0, 4);
        const bool fpsLeft = s.showFps && s.fpsCorner == 1, fpsRight = s.showFps && s.fpsCorner != 1;
        if (corner == 0) corner = fpsRight ? 1 : 2;
        const bool left = corner == 1 || corner == 3, bottom = corner >= 3;
        const float m = 14.f * ui;
        float y = m;
        if (!bottom && ((left && fpsLeft) || (!left && fpsRight)) && !s_open) y += 96.f * ui;  // (under the counter)
        float yb = disp.y - m;
        int shown = 0;
        auto easeOutBack = [](float x) {
            x = std::clamp(x, 0.f, 1.f);
            const float c1 = 1.70158f, c3 = c1 + 1.f;
            return 1.f + c3 * (x - 1.f) * (x - 1.f) * (x - 1.f) + c1 * (x - 1.f) * (x - 1.f);
        };
        auto easeOut = [](float x) {
            x = std::clamp(x, 0.f, 1.f);
            return 1.f - (1.f - x) * (1.f - x) * (1.f - x);
        };
        for (auto it = list.begin(); it != list.end() && shown < 3; shown++) {
            if (it->shownAt < 0) {
                it->shownAt = secs;
                if (it->unlock) achSoundPlay(s.raSound);
            }
            const double kShow = it->unlock ? 6.0 : 4.5;
            const float age = float(secs - it->shownAt);
            if (age > kShow) {
                it = list.erase(it);
                continue;
            }
            const float kIn = 0.45f, kOut = 0.45f;
            const float outK = std::clamp((age - float(kShow - kOut)) / kOut, 0.f, 1.f);
            const float a = std::min(std::clamp(age / 0.18f, 0.f, 1.f), 1.f - outK);
            // an unlock in the Codec's green; leaderboards and the set complete in gold; the rest red
            const bool goldKind = it->kind == 2 || it->kind == 3;
            const ImU32 accent = it->unlock ? IM_COL32(96, 240, 150, 255)
                                 : goldKind ? IM_COL32(255, 196, 84, 255)
                                            : IM_COL32(230, 52, 52, 255);
            const ImU32 accent2 = it->unlock ? IM_COL32(210, 255, 225, 255)
                                  : goldKind ? IM_COL32(255, 236, 170, 255)
                                             : IM_COL32(255, 140, 140, 255);
            // the text: its title (small, the accent), then the name (bright), then the rest (dim)
            std::vector<std::string> lines;
            for (size_t p0 = 0; p0 <= it->text.size();) {
                const size_t nl = it->text.find('\n', p0);
                lines.push_back(it->text.substr(p0, nl == std::string::npos ? std::string::npos : nl - p0));
                if (nl == std::string::npos) break;
                p0 = nl + 1;
            }
            const float tpx = 15.f * ui, npx = 22.f * ui, dpx = 16.f * ui, badge = 76.f * ui, pad = 14.f * ui;
            void* tex = ra::image(it->badgeUrl);
            const bool hasBadge = !it->badgeUrl.empty() || it->unlock;
            const float textX = pad + (hasBadge ? badge + pad * 1.3f : 6.f * ui);
            float tw = textWidth(s_font, tpx, it->title.c_str(), 2.5f * ui);
            for (size_t i = 0; i < lines.size(); i++)
                tw = std::max(tw, textWidth(s_font, i == 0 ? npx : dpx, lines[i].c_str(), i == 0 ? 1.2f * ui : 0.f));
            const float chipW = it->unlock && it->points ? 64.f * ui : 0.f;
            const float W = std::clamp(textX + tw + pad * 1.6f + chipW, 440.f * ui,
                                       std::max(440.f * ui, std::min(disp.x * 0.46f, 760.f * ui)));
            size_t nameLines = 1;  // (the wrapped lines of the name: they keep its size)
            {  // (a long line was cut with "...") the lines wrapped at words to the box, 4 at most
                const float wrapW = W - textX - pad - chipW - 6.f * ui;
                std::vector<std::string> wrapped;
                for (size_t i = 0; i < lines.size(); i++) {
                    const float px = i == 0 ? npx : dpx, tr = i == 0 ? 1.2f * ui : 0.f;
                    const std::string& L = lines[i];
                    std::string cur;
                    for (size_t p0 = 0; p0 <= L.size();) {
                        const size_t sp = L.find(' ', p0);
                        const std::string word = L.substr(p0, sp == std::string::npos ? std::string::npos : sp - p0);
                        const std::string trial = cur.empty() ? word : cur + " " + word;
                        if (textWidth(s_font, px, word.c_str(), tr) > wrapW) {  // (Japanese has no spaces: between its letters)
                            if (!cur.empty()) wrapped.push_back(cur);
                            std::vector<std::string> part = wrapText(word, px, wrapW, tr);
                            cur = part.empty() ? "" : part.back();
                            if (!part.empty()) wrapped.insert(wrapped.end(), part.begin(), part.end() - 1);
                        } else if (!cur.empty() && textWidth(s_font, px, trial.c_str(), tr) > wrapW) {
                            wrapped.push_back(cur);
                            cur = word;
                        } else {
                            cur = trial;
                        }
                        if (sp == std::string::npos) break;
                        p0 = sp + 1;
                    }
                    wrapped.push_back(cur);
                    if (i == 0) nameLines = wrapped.size();
                }
                if (wrapped.size() > 4) wrapped.resize(4);
                lines = wrapped;
                nameLines = std::min(nameLines, lines.size());
            }
            const float textH = tpx + 8.f * ui + float(nameLines) * (npx + 6.f * ui) +
                                float(lines.size() - nameLines) * (dpx + 4.f * ui);
            const float H = std::max(badge, textH) + pad * 2.f + 4.f * ui;
            // in from its edge with a little overshoot; out the same way
            const float inK = easeOutBack(age / kIn), off = (1.f - inK) + easeOut(outK) * 1.1f;
            const float dx = off * (W + m + 30.f * ui) * (left ? -1.f : 1.f);
            const float x0 = (left ? picX0 + m : picX1 - m - W) + dx;
            const float top = bottom ? yb - H : y;
            const ImVec2 pa(x0, top), pb(x0 + W, top + H);
            const float r = 9.f * ui;
            // shadow, glass, the accent's glow from the badge's side, the sheen, the rims
            for (int k = 3; k >= 1; k--)
                fg->AddRectFilled(ImVec2(pa.x - k * 3.f * ui, pa.y - k * 2.f * ui + 4.f * ui),
                                  ImVec2(pb.x + k * 3.f * ui, pb.y + k * 3.f * ui + 4.f * ui),
                                  IM_COL32(0, 0, 0, int(26 * a)), r + k * 3.f * ui);
            fg->AddRectFilled(pa, pb, alpha(IM_COL32(7, 11, 15, 255), int(236 * a)), r);
            {
                const ImU32 g0 = alpha(accent, int(46 * a)), g1 = alpha(accent, 0);
                const ImVec2 ga(pa.x + 1.f, pa.y + 1.f), gb(pb.x - 1.f, pb.y - 1.f);
                if (left) fg->AddRectFilledMultiColor(ga, ImVec2(ga.x + W * 0.55f, gb.y), g0, g1, g1, g0);
                else fg->AddRectFilledMultiColor(ImVec2(gb.x - W * 0.55f, ga.y), gb, g1, g0, g0, g1);
            }
            fg->AddRectFilledMultiColor(ImVec2(pa.x + 1.f, pa.y + 1.f), ImVec2(pb.x - 1.f, pa.y + H * 0.42f),
                                        alpha(IM_COL32_WHITE, int(16 * a)), alpha(IM_COL32_WHITE, int(16 * a)),
                                        IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0));
            for (float sy = pa.y + 2.f; sy < pb.y - 2.f; sy += 3.f * ui)  // (a fine scanline, the Codec's)
                fg->AddLine(ImVec2(pa.x + 2.f, sy), ImVec2(pb.x - 2.f, sy), alpha(IM_COL32_WHITE, int(5 * a)), 1.f);
            fg->AddRect(pa, pb, alpha(accent, int(150 * a)), r, 0, 1.6f * ui);
            fg->AddRect(ImVec2(pa.x + 2.f * ui, pa.y + 2.f * ui), ImVec2(pb.x - 2.f * ui, pb.y - 2.f * ui),
                        alpha(IM_COL32_WHITE, int(18 * a)), r - 2.f * ui, 0, 1.f);
            const float edgeX =
                left ? pb.x - 4.f * ui : pa.x;  // (the accent's bar on the inner side, as the counter's)
            fg->AddRectFilled(ImVec2(edgeX, pa.y + r), ImVec2(edgeX + 4.f * ui, pb.y - r), alpha(accent, int(235 * a)));
            // a light sweeping across, once
            fg->PushClipRect(pa, pb, true);
            if (age > 0.45f && age < 1.5f) {
                const float k = (age - 0.45f) / 1.05f, sx = pa.x - W * 0.3f + k * W * 1.6f, sw = 60.f * ui;
                const ImVec2 q[4] = {ImVec2(sx, pb.y), ImVec2(sx + sw, pb.y), ImVec2(sx + sw + H * 0.6f, pa.y),
                                     ImVec2(sx + H * 0.6f, pa.y)};
                fg->AddQuadFilled(q[0], q[1], q[2], q[3], alpha(IM_COL32_WHITE, int(30 * a)));
            }
            fg->PopClipRect();
            // the badge: pops in, a ring bursting out of it, a pulse after, sparks for an unlock
            if (hasBadge) {
                const ImVec2 bc(pa.x + pad + badge * 0.5f, pa.y + H * 0.5f);
                const float pop = easeOutBack((age - 0.12f) / 0.5f), half = badge * 0.5f * std::max(0.f, pop);
                const float burst = std::clamp((age - 0.3f) / 0.8f, 0.f, 1.f);
                if (burst > 0.f && burst < 1.f) {
                    fg->AddCircle(bc, badge * (0.55f + 0.9f * burst), alpha(accent, int(200 * (1.f - burst) * a)), 40,
                                  2.5f * ui * (1.f - burst) + 1.f);
                    fg->AddCircle(bc, badge * (0.45f + 0.6f * burst), alpha(accent2, int(120 * (1.f - burst) * a)), 40,
                                  1.5f * ui);
                }
                const float pulse = 0.5f + 0.5f * std::sin(age * 5.f);
                for (int k = 3; k >= 1; k--)
                    fg->AddRect(ImVec2(bc.x - half - k * 2.f * ui, bc.y - half - k * 2.f * ui),
                                ImVec2(bc.x + half + k * 2.f * ui, bc.y + half + k * 2.f * ui),
                                alpha(accent, int((22 + 18 * pulse) * a / float(k))), 6.f * ui + k * 2.f * ui, 0,
                                2.f * ui);
                fg->AddRectFilled(ImVec2(bc.x - half, bc.y - half), ImVec2(bc.x + half, bc.y + half),
                                  alpha(IM_COL32(4, 6, 8, 255), int(255 * a)), 6.f * ui);
                if (tex && half > 1.f)
                    fg->AddImageRounded(ImTextureID(uintptr_t(tex)),
                                        ImVec2(bc.x - half + 2.f * ui, bc.y - half + 2.f * ui),
                                        ImVec2(bc.x + half - 2.f * ui, bc.y + half - 2.f * ui), ImVec2(0, 0),
                                        ImVec2(1, 1), alpha(IM_COL32_WHITE, int(255 * a)), 5.f * ui);
                if (half > 1.f)
                    fg->AddRect(ImVec2(bc.x - half, bc.y - half), ImVec2(bc.x + half, bc.y + half),
                                alpha(accent2, int(220 * a)), 6.f * ui, 0, 2.f * ui);
                if (it->unlock && age > 0.08f && age < 1.4f) {  // MGS's alert: the red "!" jumps up over the badge
                    const float k = (age - 0.08f) / 1.32f, rise = easeOutBack(std::min(1.f, k * 4.f));
                    const float fade = k < 0.75f ? 1.f : 1.f - (k - 0.75f) / 0.25f;
                    const float ex = bc.x + badge * 0.44f, ey = bc.y - badge * 0.02f - 10.f * ui * rise, eh = 30.f * ui;
                    const ImU32 red = alpha(IM_COL32(235, 30, 30, 255), int(255 * fade * a));
                    const ImU32 rim = alpha(IM_COL32(255, 235, 235, 255), int(255 * fade * a));
                    const ImVec2 q[4] = {ImVec2(ex - 4.5f * ui, ey - eh), ImVec2(ex + 4.5f * ui, ey - eh),
                                         ImVec2(ex + 2.5f * ui, ey - 10.f * ui),
                                         ImVec2(ex - 2.5f * ui, ey - 10.f * ui)};
                    fg->AddQuadFilled(q[0], q[1], q[2], q[3], rim);
                    fg->AddQuadFilled(ImVec2(q[0].x + 1.5f * ui, q[0].y + 1.5f * ui),
                                      ImVec2(q[1].x - 1.5f * ui, q[1].y + 1.5f * ui),
                                      ImVec2(q[2].x - 1.f * ui, q[2].y - 1.f * ui),
                                      ImVec2(q[3].x + 1.f * ui, q[3].y - 1.f * ui), red);
                    fg->AddCircleFilled(ImVec2(ex, ey - 3.5f * ui), 4.f * ui, rim);
                    fg->AddCircleFilled(ImVec2(ex, ey - 3.5f * ui), 2.6f * ui, red);
                }
                if (it->unlock && age > 0.3f && age < 1.8f) {
                    const float k = (age - 0.3f) / 1.5f;
                    for (int i = 0; i < 10; i++) {
                        const float ang = float(i) * 0.6283f + 0.3f, d = badge * (0.55f + 0.75f * easeOut(k));
                        const ImVec2 sp(bc.x + std::cos(ang) * d, bc.y + std::sin(ang) * d * 0.8f);
                        fg->AddCircleFilled(sp, (2.2f - 1.6f * k) * ui,
                                            alpha(i % 2 ? accent : accent2, int(230 * (1.f - k) * a)));
                    }
                }
            }
            // the text
            const float tx = pa.x + textX + (left ? 0.f : 4.f * ui);
            const float maxW = W - textX - pad - chipW - 6.f * ui;
            auto fit = [&](const std::string& in, float px, float track) {
                if (textWidth(s_font, px, in.c_str(), track) <= maxW) return in;
                std::string t = in;
                while (!t.empty() && textWidth(s_font, px, (t + "...").c_str(), track) > maxW) t.pop_back();
                return t + "...";
            };
            float ty = pa.y + pad + std::max(0.f, (H - pad * 2.f - textH) * 0.5f);
            drawText(fg, s_font, tpx, ImVec2(tx, ty), alpha(accent, int(255 * a)),
                     fit(it->title, tpx, 2.5f * ui).c_str(), 2.5f * ui);
            ty += tpx + 8.f * ui;
            for (size_t i = 0; i < lines.size(); i++) {
                const bool name = i < nameLines;
                const float px = name ? npx : dpx;
                drawText(fg, s_font, px, ImVec2(tx, ty),
                         alpha(name ? IM_COL32(250, 252, 255, 255) : IM_COL32(170, 196, 204, 255), int(255 * a)),
                         fit(lines[i], px, name ? 1.2f * ui : 0.f).c_str(), name ? 1.2f * ui : 0.f);
                ty += px + (name ? 6.f : 4.f) * ui;
            }
            // the points' chip
            if (chipW > 0.f) {
                char pts[16];
                snprintf(pts, sizeof pts, "+%u", it->points);
                const float cpx = 18.f * ui, cw = textWidth(s_font, cpx, pts, 1.f * ui) + 18.f * ui,
                            ch = cpx + 10.f * ui;
                const float cx1 = (left ? pb.x - 10.f * ui : pb.x - 8.f * ui) - 4.f * ui, cy0 = pa.y + pad - 2.f * ui;
                const ImVec2 ca(cx1 - cw, cy0), cb(cx1, cy0 + ch);
                fg->AddRectFilled(ca, cb, alpha(accent, int(235 * a)), ch * 0.5f);
                fg->AddRectFilledMultiColor(ImVec2(ca.x + 2.f, ca.y + 1.f), ImVec2(cb.x - 2.f, ca.y + ch * 0.5f),
                                            alpha(IM_COL32_WHITE, int(60 * a)), alpha(IM_COL32_WHITE, int(60 * a)),
                                            IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0));
                drawText(fg, s_font, cpx, ImVec2(ca.x + 9.f * ui, ca.y + 5.f * ui),
                         alpha(IM_COL32(4, 26, 12, 255), int(255 * a)), pts, 1.f * ui);
            }
            // the time left
            const float left01 = 1.f - std::clamp(age / float(kShow), 0.f, 1.f);
            fg->AddRectFilled(ImVec2(pa.x + r, pb.y - 3.f * ui),
                              ImVec2(pa.x + r + (W - 2.f * r) * left01, pb.y - 1.5f * ui), alpha(accent, int(170 * a)));
            if (bottom) yb = pa.y - 10.f * ui;
            else y = pb.y + 10.f * ui;
            ++it;
        }
    }
    // RetroAchievements pop-ups: top right, stacked, 5 s each (only the first few at a time)
    if (raClassic) {
        auto& list = ra::popups();
        const double secs = double(now) / double(kTbClock);
        constexpr double kShow = 5.0;
        float y = 18.f * ui;
        int shown = 0;
        for (auto it = list.begin(); it != list.end() && shown < 3; shown++) {
            if (it->shownAt < 0) it->shownAt = secs;
            const double age = secs - it->shownAt;
            if (age > kShow) {
                it = list.erase(it);
                continue;
            }
            const float a = float(std::min({1.0, age / 0.25, (kShow - age) / 0.5}));
            const float px = 19.f * ui, tpx = 16.f * ui, badge = 64.f * ui, padIn = 12.f * ui;
            // the text: a title line, then the text's lines (split at '\n')
            std::vector<std::string> lines;
            for (size_t p0 = 0; p0 <= it->text.size();) {
                const size_t nl = it->text.find('\n', p0);
                lines.push_back(it->text.substr(p0, nl == std::string::npos ? std::string::npos : nl - p0));
                if (nl == std::string::npos) break;
                p0 = nl + 1;
            }
            float tw = textWidth(s_font, tpx, it->title.c_str(), 2.f * ui);
            for (const auto& l : lines) tw = std::max(tw, textWidth(s_font, px, l.c_str(), 0.f));
            void* tex = ra::image(it->badgeUrl);
            const float textX = it->badgeUrl.empty() ? padIn : padIn * 2.f + badge;
            const float w = std::min(textX + tw + padIn * 1.5f, io.DisplaySize.x * 0.6f);
            const float h = std::max(badge, tpx + 6.f * ui + float(lines.size()) * (px + 4.f * ui)) + padIn * 2.f;
            const float slide = (1.f - std::min(1.f, float(age / 0.25))) * 40.f * ui;
            const ImVec2 pa(io.DisplaySize.x - w - 18.f * ui + slide, y), pb(pa.x + w, y + h);
            static const bool oldLook = envFlag("MGSTT_RA_POPUP_CLASSIC");  // (the old green box)
            if (oldLook) {
                panel(fg, pa, pb, 10.f * ui, alpha(IM_COL32(6, 20, 12, 255), int(230 * a)),
                      alpha(IM_COL32(2, 7, 4, 255), int(240 * a)), alpha(kGold, int(200 * a)), 1.5f * ui);
            } else {  // (our look, as the FPS counter's and the pause's - dark glass, a red edge)
                const float r = 10.f * ui;
                fg->AddRectFilled(pa, pb, alpha(IM_COL32(10, 14, 18, 255), int(215 * a)), r);
                fg->AddRectFilledMultiColor(
                    ImVec2(pa.x + 1.f, pa.y + 1.f), ImVec2(pb.x - 1.f, pa.y + (pb.y - pa.y) * 0.45f),
                    alpha(IM_COL32(255, 255, 255, 255), int(18 * a)), alpha(IM_COL32(255, 255, 255, 255), int(18 * a)),
                    IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0));
                fg->AddRect(pa, pb, alpha(IM_COL32(150, 190, 200, 255), int(60 * a)), r, 0, 1.f * ui);
                fg->AddRectFilled(ImVec2(pa.x, pa.y + r), ImVec2(pa.x + 3.f * ui, pb.y - r),
                                  alpha(IM_COL32(220, 40, 40, 255), int(230 * a)));
            }
            if (tex)
                fg->AddImage(ImTextureID(uintptr_t(tex)), ImVec2(pa.x + padIn, pa.y + padIn),
                             ImVec2(pa.x + padIn + badge, pa.y + padIn + badge), ImVec2(0, 0), ImVec2(1, 1),
                             alpha(IM_COL32_WHITE, int(255 * a)));
            float ty = pa.y + padIn;
            drawText(fg, s_font, tpx, ImVec2(pa.x + textX, ty), alpha(kAmber, int(255 * a)), it->title.c_str(),
                     2.f * ui);
            ty += tpx + 6.f * ui;
            for (size_t i = 0; i < lines.size(); i++) {
                drawText(fg, s_font, px, ImVec2(pa.x + textX, ty), alpha(i == 0 ? kGold : kText, int(255 * a)),
                         lines[i].c_str(), 0.f);
                ty += px + 4.f * ui;
            }
            y = pb.y + 10.f * ui;
            ++it;
        }
    }
    menuNavScript();
    theaterOverlay(t);
    theaterPage(t);
    {  // MGSTT_EXIT_TEST=<seconds>: the exit dialog in automated runs (screenshots)
        static const char* e = rt::envGet("MGSTT_EXIT_TEST");
        if (e && SDL_GetTicks() >= u64(atof(e) * 1000.0)) {
            e = nullptr;
            s_exitWanted = true;
        }
    }
    if (s_exitWanted.exchange(false)) {  // the window closed
        if (s_exitOpen) {
            logf("menu", "exit dialog: closed again, quitting");
            quitToDesktop();
        }
        s_exitOpen = true;
        s_exitSel = 1;
        s_navFresh = true;
        if (!psxSePlay(0)) alertPlay();
        logf("menu", "exit dialog: open (the window was closed)");
    }
    if (s_exitOpen) {
        if (!drawExit()) {
            s_exitOpen = false;
            s_navFresh = true;
            logf("menu", "exit dialog: cancelled, back to the game");
        }
    } else if (s_open && discPreviewActive()) {  // (the disc change preview over the menu: any press ends it)
        const ImGuiKey stops[] = {
            ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceLeft, ImGuiKey_GamepadFaceUp,
            ImGuiKey_GamepadStart,    ImGuiKey_GamepadBack,      ImGuiKey_Escape,          ImGuiKey_Enter,
            ImGuiKey_Space,           ImGuiKey_Backspace,        ImGuiKey_MouseLeft};
        bool any = false;
        for (ImGuiKey k : stops) any = any || ImGui::IsKeyPressed(k, false);
        if (any && ImGui::GetFrameCount() - s_previewFrame > 10) {  // (not the A that started it)
            discPreviewStop();
            s_navFresh = true;
        }
    } else if (s_open && !drawMenu(s, t)) {
        logf("menu", "controller B: close");
        setOpen(false);
    }
    if (s_resumeAsked) {  // (the pause menu's Return to the game)
        s_resumeAsked = false;
        if (s_open && settingsMayLeave(true)) {
            logf("menu", "resume");
            setOpen(false);
        }
    }
    if (s_open) bindSelfTest();
    padSelfTest();
    padBindSelfTest();
}

// the chosen side art in the sides of a screen-shaped rectangle (the loading scene's 4:3 frame)
void bezelPaintSides(ImDrawList* dl, ImVec2 lo, ImVec2 hi) {
    const settings::Settings& s = settings::get();
    if (s.bezel > 0 && s.aspect == settings::Aspect::R4_3)
        bezelPaint(dl, s.bezel, lo, hi, float(SDL_GetTicks()) / 1000.f);
}

bool titleExitQuad(int labelAlpha, const std::vector<unsigned char>*& pixels, int& w, int& h, float quad[4],
                   float uv[4], float& alpha) {
    return titleExitQuadImpl(labelAlpha, pixels, w, h, quad, uv, alpha);
}

// the FOX HOUND mark as a white mask (its luminance as alpha), for the GX bridge's own draws: the in-game save list's
// background, drawn into the game's picture under the rows (the same picture as the settings' watermark)
bool foxhoundMask(std::vector<unsigned char>& rgba, int& w, int& h) {
    if (!readPng(uiReferenceDir() / "foxhound.png", rgba, w, h)) return false;
    for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
        const unsigned luminance = (54u * rgba[i] + 183u * rgba[i + 1] + 19u * rgba[i + 2]) / 256u;
        rgba[i + 3] = static_cast<unsigned char>(rgba[i + 3] * luminance / 255u);
        rgba[i] = rgba[i + 1] = rgba[i + 2] = 255;
    }
    return w > 0 && h > 0;
}

}  // namespace rt::gfx
