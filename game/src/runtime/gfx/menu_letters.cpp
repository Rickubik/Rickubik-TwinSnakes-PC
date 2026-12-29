// The settings menu: the game's menu letters.
#include "menu_letters_internal.h"

namespace rt::gfx {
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

}  // namespace rt::gfx
