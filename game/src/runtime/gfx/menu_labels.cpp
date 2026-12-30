// The menus' labels in HD with accents one can read.
//
// The title menu and the Options screen draw each label (NOVO JOGO, VIBRAÇÃO, ESTÉREO...) from a small C8
// texture of its own, 14 rows per line: the capitals take rows 1-10 and an accent gets the one row above them
// (a tilde is a 7-pixel squiggle, an acute 3 pixels; a cedilla 2 rows below). Drawn about 4.5 times larger
// At 4K, undersampled accents make them read as VIBRACAO, OPCOES.
// Each label is read and drawn
// again, four times finer, and registered through Aurora's replacement registry above any pack
// (prompt_text.cpp does the same for button prompts):
//  - read: each run of columns in the capitals' rows is compared with the game's own Options letters
//    (mgs_menu_glyphs.h, the font the menu uses); a run that matches is that letter; the pixels above or
//    below it are its accent (one blob of 5+ columns: a tilde, or a circumflex when symmetric; two blobs: a
//    diaeresis; a short one: an acute, a grave when left of the middle; below: a cedilla);
//  - drawn: the capitals 86% as tall (rows 2.5-11.1), the accents redrawn in the 2 rows freed above them; a
//    run that is not a letter (the "ª" of "1ª") keeps its own pixels, stretched the same way.
// With PT-BR (the lang-pt-br mod's labels, C8) every label of this font is drawn so (the screen stays even).
// The European disc keeps its menus' labels in English in all its languages (CMPR, hard-edged, the HD pack
// redraws them): there only the one below is drawn. Japanese and Korean menus use other letters.
//
// The Options screen's SCREEN ADJUSTMENT (POSIÇÃO DA TELA; the picture's place on a TV) becomes PC SETTINGS
// (CONFIGURAÇÕES DO PC), where A on it opens this port's menu (hle_game.cpp
// hle_OptionsUpdate), its help line is ours (hle_MsgGet).
#include "../ctx.h"
#include "strokes.h"
#include "../runtime.h"
#include "../settings.h"
#include "mgs_menu_glyphs.h"
#include "png_file.h"
#include "tex_dump.h"

#include <dolphin/gx/GXEnum.h>
#include <dolphin/gx/GXStruct.h>
#include <aurora/texture.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

#include <xxhash.h>

namespace rt::gfx {
namespace {

constexpr int kScale = 4;                     // the new label: 4 times the game's (the HD pack's labels too)
constexpr float kTop = 2.5f, kBase = 11.1f;   // the capitals' rows in a 14-row line when accents get room
constexpr int kBand = 14;

int s_capTop = -1, s_capH = 0;  // the font's capitals: first row, rows (from A)

int fontInk(unsigned g, int x, int y) {  // g = character - 32
    if (g >= MGS_PC_FONT_COUNT || x < 0 || y < 0 || x >= mgs_pc_font_width[g] || y >= 14) return 0;
    const int ax = int(g % 16) * MGS_PC_FONT_CELL_W + 1 + x, ay = int(g / 16) * MGS_PC_FONT_CELL_H + 1 + y;
    return mgs_pc_font_alpha[ay * MGS_PC_FONT_ATLAS_W + ax];
}

void fontRows() {
    if (s_capTop >= 0) return;
    int first = -1, last = -1;
    for (int y = 0; y < 14; y++)
        for (int x = 0; x < mgs_pc_font_width['A' - 32]; x++)
            if (fontInk('A' - 32, x, y) > 127) {
                if (first < 0) first = y;
                last = y;
            }
    s_capTop = first < 0 ? 0 : first;
    s_capH = first < 0 ? 10 : last - first + 1;
}

// À..ÿ: the base letter and its mark (1 acute, 2 grave, 3 circumflex, 4 tilde, 5 cedilla, 7 diaeresis, 8 ring)
bool decompose(unsigned cp, char& base, int& mark) {
    mark = 0;
    if (cp < 0x80) {
        base = char(cp >= 'a' && cp <= 'z' ? cp - 32 : cp);
        return true;
    }
    if (cp == 0xAA) {  // ª
        base = 'A';
        return true;
    }
    if (cp < 0xC0 || cp > 0xFF) return false;
    static const char kBaseCh[] = "AAAAAA.CEEEEIIII.NOOOOO..UUUUY..";
    static const unsigned char kMark[32] = {2, 1, 3, 4, 7, 8, 0, 5, 2, 1, 3, 7, 2, 1, 3, 7,
                                            0, 4, 2, 1, 3, 4, 7, 0, 0, 2, 1, 3, 7, 1, 0, 0};
    const unsigned u = (cp - 0xC0) & 0x1F;
    if (kBaseCh[u] == '.') return false;
    base = kBaseCh[u];
    mark = kMark[u];
    return true;
}

std::vector<unsigned> utf8(const char* s) {
    std::vector<unsigned> out;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p;) {
        unsigned c = *p++;
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more) c &= 0x3F >> more;
        while (more-- && (*p & 0xC0) == 0x80) c = (c << 6) | (*p++ & 0x3F);
        out.push_back(c);
    }
    return out;
}

// one letter (or a run that is none) in a line of the texture
struct Glyph {
    int x0 = 0, w = 0;
    int ch = 0;    // ASCII, 0xAA (ª), 0 = not a letter (its own pixels)
    int mark = 0;  // as decompose
};
struct Line {
    int y0 = 0, r0 = 0, r1 = 0;  // the band's first row; the capitals' rows (absolute)
    std::vector<Glyph> glyphs;
    std::string text;  // the letters without their marks, spaces between words
    bool any = false;
    int gap = 2;  // columns between letters (2 in the PT-BR labels, 3 in the European disc's)
    int rightGap = -1;  // >= 0: the text ends this many columns before the texture's right edge (right-aligned)
};

// the Options screen's values (right column): their redrawn words end where the game's ended
bool isOptionValue(const std::string& en) {
    static const char* const kValues[] = {"ON",      "OFF",     "YES",       "NO",     "TYPE 1",  "TYPE 2",  "TYPE 3",
                                          "STEREO",  "MONO",    "HOLD DOWN", "TOGGLE", "NORMAL",  "REVERSE", "GROUP",
                                          "UNEQUIP", "ENGLISH", "FRENCH",    "GERMAN", "ITALIAN", "SPANISH"};
    for (const char* v : kValues)
        if (en == v) return true;
    return false;
}

// Right-align the translated Options value labels.
// Brazilian translation's value labels (its own C8 pictures) end at different columns of their textures (3
// columns before the edge in most, 15 in TIPO 2, 37 in PT BR and SEGURAR) and the game puts each texture's right edge in
// one column: the words are moved to end 3 columns before it, as the others do. (Not the middle column's ALTERNAR /
// MOVIMENTO: those are names.) MGSTT_PT_VALUES_RIGHT=0: as the translation drew them.
// Hide the redundant Options SUBTITLES row: its label in every language and the
// values only it shows (the subtitles' language on the European disc), drawn empty; the cursor steps over the row
// (hle_game.cpp hle_OptionsUpdate). MGSTT_OPT_SUB_ROW=1: as the game has it.
bool isSubRowText(const std::string& t) {
    static const char* const kTexts[] = {"SUBTITLES",  "LEGENDAS",    "SOUS TITRES", "SOUS-TITRES", "SOUSTITRES",
                                         "UNTERTITEL", "SOTTOTITOLI", "SUBTITULOS",  "ENGLISH",     "FRENCH",
                                         "GERMAN",     "ITALIAN",     "SPANISH",     "PT BR",       "INGLES"};
    for (const char* v : kTexts)
        if (t == v) return true;
    return false;
}
// Right-align the SOUND row's DOLBY PRO LOGIC II value: its words end well before
// its texture's edge - moved to end where the other values end, in every language (it is a name: never translated)
bool isDolbyValue(const std::string& t) { return t.rfind("DOLBY", 0) == 0; }
std::mutex s_hiddenMutex;
std::unordered_set<std::string> s_hiddenNames;  // (the SUBTITLES row's textures: gx_bridge.cpp leaves their draws out)

bool isPtOptionValue(const std::string& pt) {
    static const char* const kValues[] = {"SIM",    "NAO",       "TIPO 1",  "TIPO 2",    "TIPO 3",  "ESTEREO",
                                          "MONO",   "SEGURAR",   "NORMAL",  "INVERTIDO", "INVERSO", "GRUPOS",
                                          "GRUPO",  "REMOVER",   "PT BR",   "INGLES",    "LIGADO",  "DESLIGADO",
                                          "LIGADA", "DESLIGADA", "DIFICIL", "SURROUND"};
    for (const char* v : kValues)
        if (pt == v) return true;
    return false;
}

// a mark's ink at (x, y), the line's rows (0-14); cx the letter's middle; top / base the capitals' rows
float markInk(int mark, float cx, float top, float base, float x, float y) {
    const float hi = 0.3f, lo = top - 0.4f, r = 0.42f;  // the room above the capitals
    auto seg = [&](float ax, float ay, float bx, float by) { return strokeDistance(x, y, ax, ay, bx, by) <= r; };
    switch (mark) {
    case 1: return seg(cx - 1.2f, lo, cx + 1.4f, hi) ? 1.f : 0.f;
    case 2: return seg(cx + 1.2f, lo, cx - 1.4f, hi) ? 1.f : 0.f;
    case 3: return (seg(cx - 2.5f, lo, cx, hi) || seg(cx, hi, cx + 2.5f, lo)) ? 1.f : 0.f;
    case 4:
        return (seg(cx - 3.5f, lo - 0.1f, cx - 1.2f, hi + 0.15f) || seg(cx - 1.2f, hi + 0.15f, cx + 1.2f, lo - 0.15f) ||
                seg(cx + 1.2f, lo - 0.15f, cx + 3.5f, hi + 0.1f))
                   ? 1.f
                   : 0.f;
    case 5: {
        const float b = base;
        return (seg(cx, b, cx, b + 0.85f) || seg(cx, b + 0.85f, cx + 1.1f, b + 1.5f) ||
                seg(cx + 1.1f, b + 1.5f, cx - 1.f, b + 2.4f))
                   ? 1.f
                   : 0.f;
    }
    case 7:
        return (y >= hi + 0.1f && y < lo && ((x >= cx - 4.f && x < cx - 2.f) || (x >= cx + 2.f && x < cx + 4.f))) ? 1.f
                                                                                                                  : 0.f;
    case 8: {
        const float my = (hi + lo) * 0.5f, rad = (lo - hi) * 0.5f - 0.1f;
        const float d = std::sqrt((x - cx) * (x - cx) + (y - my) * (y - my));
        return std::abs(d - rad) <= 0.3f ? 1.f : 0.f;
    }
    default: return 0.f;
    }
}

// --- reading ---------------------------------------------------------------------------------------------

struct Tex {
    int w = 0, h = 0;
    std::vector<u8> a;  // alpha
    int at(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0 : a[size_t(y) * w + x]; }
};

// best letter for a run of columns [x0, x0 + w) whose capitals start at row r0: its character or 0
double s_tolerance = 0.07;  // (CMPR's hard edges differ more from the font's smoothed ones)
int matchLetter(const Tex& t, int x0, int w, int r0) {
    int best = 0;
    double bestErr = 1e30;
    for (unsigned ch = 0x21; ch <= 0x5F; ch++) {
        const unsigned g = ch - 32;
        if (mgs_pc_font_width[g] != w) continue;
        for (int dy = -1; dy <= 1; dy++) {
            double err = 0.;
            for (int y = 0; y < s_capH; y++)
                for (int x = 0; x < w; x++) err += std::abs(t.at(x0 + x, r0 + y + dy) - fontInk(g, x, s_capTop + y));
            // (letters before digits and signs: O and 0, S and 5 are drawn the same)
            if (!(ch >= 'A' && ch <= 'Z')) err += 64.;
            if (err < bestErr) {
                bestErr = err;
                best = int(ch);
            }
        }
    }
    return (bestErr - 64.) / (double(w) * s_capH * 255.) < s_tolerance ? best : 0;
}

bool readLine(const Tex& t, int y0, Line& L) {
    L.y0 = y0;
    int rowInk[kBand] = {}, most = 0;
    for (int y = 0; y < kBand; y++) {
        for (int x = 0; x < t.w; x++) rowInk[y] += t.at(x, y0 + y) > 128;
        most = std::max(most, rowInk[y]);
    }
    if (most == 0) return true;  // an empty line
    L.any = true;
    int r0 = -1, r1 = -1;
    for (int y = 0; y < kBand; y++)
        if (rowInk[y] * 4 >= most) {
            if (r0 < 0) r0 = y;
            r1 = y;
        }
    if (r1 - r0 + 1 != s_capH) return false;
    L.r0 = y0 + r0;
    L.r1 = y0 + r1;
    // runs of columns with ink in the capitals' rows
    std::vector<std::pair<int, int>> runs;
    for (int x = 0; x < t.w;) {
        auto inked = [&](int cx) {
            for (int y = L.r0; y <= L.r1; y++)
                if (t.at(cx, y) > 40) return true;
            return false;
        };
        if (!inked(x)) {
            x++;
            continue;
        }
        const int s = x;
        while (x < t.w && inked(x)) x++;
        runs.push_back({s, x - s});
    }
    int inkCols = 0, letterCols = 0, prevEnd = -1;
    for (const auto& [x0, w] : runs) {
        Glyph g;
        g.x0 = x0;
        g.w = w;
        g.ch = matchLetter(t, x0, w, L.r0);
        inkCols += w;
        if (g.ch) {
            letterCols += w;
            // its mark: ink above or below the capitals, over its columns
            std::vector<int> prof;
            int below = 0;
            for (int x = x0 - 1; x <= x0 + w; x++) {
                int s = 0;
                for (int y = y0; y < L.r0; y++) s += t.at(x, y);
                prof.push_back(s);
                for (int y = L.r1 + 1; y < y0 + kBand; y++) below += t.at(x, y) > 40;
            }
            // (blobs: columns with ink, a one-column gap bridged - a tilde's faint middle; a diaeresis's dots
            // are apart by more)
            int blobs = 0, bw = 0, first = -1, last = -1, gap = 99;
            double sum = 0., mx = 0.;
            for (int i = 0; i < int(prof.size()); i++) {
                const bool on = prof[i] > 20;
                if (on && gap > 1) blobs++;
                gap = on ? 0 : gap + 1;
                if (on) {
                    bw++;
                    if (first < 0) first = i;
                    last = i;
                }
                sum += prof[i];
                mx += double(prof[i]) * (x0 - 1 + i);
            }
            // marks only where our languages have them: above vowels, N and Y; a cedilla under C
            const bool vowel = strchr("AEIOUNY", g.ch) != nullptr;
            if (!vowel) blobs = 0;
            if (blobs >= 2) g.mark = 7;
            else if (blobs == 1 && last - first + 1 >= 5) {
                double asym = 0.;
                for (int i = first; i <= last; i++) asym += std::abs(prof[i] - prof[first + last - i]);
                g.mark = asym > 0.3 * sum ? 4 : 3;
            } else if (blobs == 1) {
                const double c = mx / std::max(1., sum), mid = x0 + (w - 1) * 0.5;
                g.mark = c >= mid - 0.5 ? 1 : 2;
            } else if (below > 0 && g.ch == 'C') {
                g.mark = 5;
            }
            (void)bw;
        } else {
            // a small run in the upper half of the capitals: the ordinal ª of "1ª"
            int lowest = -1;
            for (int y = L.r0; y <= L.r1; y++)
                for (int x = x0; x < x0 + w; x++)
                    if (t.at(x, y) > 40) lowest = y;
            if (w >= 5 && w <= 12 && lowest >= 0 && lowest <= L.r0 + 5) g.ch = 0xAA;
        }
        if (prevEnd >= 0 && x0 - prevEnd >= 6) L.text += ' ';
        L.text += g.ch == 0xAA ? 'A' : g.ch ? char(g.ch) : '?';
        prevEnd = x0 + w;
        L.glyphs.push_back(g);
    }
    {
        int n = 0, sum = 0;
        for (size_t i = 1; i < L.glyphs.size(); i++) {
            const int d = L.glyphs[i].x0 - (L.glyphs[i - 1].x0 + L.glyphs[i - 1].w);
            if (d < 6) n++, sum += d;
        }
        if (n) L.gap = (sum + n / 2) / n;
    }
    return letterCols * 4 >= inkCols * 3 && letterCols > 0;
}

// --- drawing ---------------------------------------------------------------------------------------------

struct Out {
    int w, h;  // the new picture
    std::vector<u8> rgba;
    void put(int x, int y, float a) {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0.f) return;
        u8* p = &rgba[(size_t(y) * w + x) * 4];
        p[0] = p[1] = p[2] = 255;
        p[3] = std::max<u8>(p[3], u8(std::clamp(a, 0.f, 1.f) * 255.f + 0.5f));
    }
};

// a letter of the font in the box [gx, gx + gw * k) x [top, base) of line y0 (k: horizontal squeeze)
void drawLetter(Out& o, int y0, int ch, float gx, float k, float top, float base) {
    const unsigned g = unsigned(ch) - 32;
    const int gw = mgs_pc_font_width[g];
    const int px0 = int(std::floor(gx * kScale)), px1 = int(std::ceil((gx + gw * k) * kScale));
    const int py0 = int(std::floor((y0 + top) * kScale)), py1 = int(std::ceil((y0 + base) * kScale));
    for (int py = py0; py < py1; py++)
        for (int px = px0; px < px1; px++) {
            float sum = 0.f;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 2; sx++) {
                    const float x = (px + (sx + 0.5f) * 0.5f) / kScale, y = (py + (sy + 0.5f) * 0.25f) / kScale - y0;
                    if (y < top || y >= base) continue;
                    const int fx = int(std::floor((x - gx) / k));
                    const int fy = s_capTop + int(std::floor((y - top) / (base - top) * s_capH));
                    sum += fontInk(g, fx, fy) / 255.f;
                }
            o.put(px, py, sum / 8.f);
        }
}

// the small ª: an A half as tall at the top of the capitals, a bar under it
void drawOrdinal(Out& o, int y0, float gx, float gw, float top, float base) {
    const float h = (base - top) * 0.5f, k = gw / float(mgs_pc_font_width['A' - 32]);
    drawLetter(o, y0, 'A', gx, k, top, top + h);
    const float by = top + (base - top) * 0.62f;
    for (int py = int((y0 + by) * kScale); py < int((y0 + by + 0.9f) * kScale); py++)
        for (int px = int(gx * kScale); px < int((gx + gw) * kScale); px++) o.put(px, py, 1.f);
}

void drawMark(Out& o, int y0, int mark, float cx, float top, float base) {
    if (!mark) return;
    const int px0 = int((cx - 4.5f) * kScale), px1 = int((cx + 4.5f) * kScale);
    const int py0 = int(y0 * kScale), py1 = int((y0 + kBand) * kScale);
    for (int py = py0; py < py1; py++)
        for (int px = px0; px < px1; px++) {
            float sum = 0.f;
            for (int sy = 0; sy < 3; sy++)
                for (int sx = 0; sx < 3; sx++)
                    sum += markInk(mark, cx, top, base, (px + (sx + 0.5f) / 3.f) / kScale,
                                   (py + (sy + 0.5f) / 3.f) / kScale - y0);
            o.put(px, py, sum / 9.f);
        }
}

// a run that is no letter: its own pixels, its rows stretched as the capitals' are
void drawRaw(Out& o, const Tex& t, const Line& L, const Glyph& g, float top, float base) {
    const float r0 = float(L.r0 - L.y0), r1 = float(L.r1 - L.y0 + 1);
    for (int py = L.y0 * kScale; py < (L.y0 + kBand) * kScale; py++) {
        const float y = (py + 0.5f) / kScale - L.y0;
        float sy;
        if (y < top) sy = y / top * r0;
        else if (y < base) sy = r0 + (y - top) / (base - top) * (r1 - r0);
        else sy = r1 + (y - base) / (kBand - base) * (kBand - r1);
        for (int px = g.x0 * kScale; px < (g.x0 + g.w) * kScale; px++)
            o.put(px, py, t.at(px / kScale, L.y0 + int(sy)) / 255.f);
    }
}

void drawLine(Out& o, const Tex& t, const Line& L, bool room) {
    const float top = room ? kTop : float(L.r0 - L.y0), base = room ? kBase : float(L.r1 - L.y0 + 1);
    for (const Glyph& g : L.glyphs) {
        if (g.ch == 0xAA) drawOrdinal(o, L.y0, float(g.x0), float(g.w), top, base);
        else if (g.ch) {
            drawLetter(o, L.y0, g.ch, float(g.x0), 1.f, top, base);
            drawMark(o, L.y0, g.mark, g.x0 + g.w * 0.5f, top, base);
        } else drawRaw(o, t, L, g, top, base);
    }
}

// a text of ours in the line (PC SETTINGS): from the first letter's column, squeezed to fit the texture
void drawText(Out& o, const Line& L, int texW, const char* text, bool room) {
    const float top = room ? kTop : float(L.r0 - L.y0), base = room ? kBase : float(L.r1 - L.y0 + 1);
    const int x0 = L.glyphs.empty() ? 2 : L.glyphs.front().x0;
    struct C {
        char base;
        int mark;
    };
    std::vector<C> cs;
    for (unsigned cp : utf8(text)) {
        C c{};
        if (decompose(cp, c.base, c.mark)) cs.push_back(c);
    }
    float total = 0.f;
    for (size_t i = 0; i < cs.size(); i++) {
        total += cs[i].base == ' ' ? 7.f : float(mgs_pc_font_width[cs[i].base - 32]);
        if (i + 1 < cs.size()) total += float(L.gap);
    }
    const float room_ = float(texW - x0 - (L.rightGap >= 0 ? L.rightGap : 2));
    const float k = total > room_ ? room_ / total : 1.f;
    float x = float(x0);
    if (L.rightGap >= 0) x = std::max(float(x0), float(texW - L.rightGap) - total * k);
    for (const C& c : cs) {
        if (c.base == ' ') {
            x += (7.f + L.gap) * k;
            continue;
        }
        const int gw = mgs_pc_font_width[c.base - 32];
        drawLetter(o, L.y0, c.base, x, k, top, base);
        drawMark(o, L.y0, c.mark, x + gw * k * 0.5f, top, base);
        x += (gw + L.gap) * k;
    }
}

// SCREEN ADJUSTMENT in the game's languages (letters without marks) -> PC SETTINGS in the chosen one
bool isScreenAdjust(const std::string& t) {
    static const char* const kNames[] = {"POSICAO DA TELA",    "SCREEN ADJUSTMENT",       "SCREEN POSITION",
                                         "AJUSTE DE PANTALLA", "POSICION DE LA PANTALLA", "AJUSTEMENT ECRAN",
                                         "REGLAGE ECRAN",      "POSITION ECRAN",          "BILDSCHIRMPOSITION",
                                         "BILDEINSTELLUNG",    "POSIZIONE SCHERMO",       "REGOLAZIONE SCHERMO"};
    for (const char* n : kNames)
        if (t == n) return true;
    return false;
}
const char* pcSettingsText(const std::string& lang, bool english) {
    if (english) return "PC SETTINGS";  // (the rest of the screen is English: the European disc's labels)
    if (lang == "pt-br") return "CONFIGURAÇÕES DO PC";
    if (lang == "fr") return "RÉGLAGES DU PC";
    if (lang == "de") return "PC-EINSTELLUNGEN";
    if (lang == "it") return "IMPOSTAZIONI PC";
    if (lang == "es") return "CONFIGURACIÓN DEL PC";
    return "PC SETTINGS";
}

// The European disc's menu labels (English in all its languages) in the chosen one - every text
// in every language, translated where the game has none. Keys: the label as readLine reads it (capitals, no marks).
// The HD pack's redraws of these labels are the PT-BR translation's (NOVO JOGO over NEW GAME...), so without this
// every language read Portuguese labels next to English values.
struct LabelTr {
    const char *en, *fr, *de, *it, *es;
};
constexpr LabelTr kLabelTr[] = {
    // title menu
    {"NEW GAME", "NOUVELLE PARTIE", "NEUES SPIEL", "NUOVA PARTITA", "NUEVA PARTIDA"},
    {"LOAD GAME", "CHARGER", "LADEN", "CARICA", "CARGAR"},
    {"OPTIONS", "OPTIONS", "OPTIONEN", "OPZIONI", "OPCIONES"},
    {"BRIEFING", "BRIEFING", "BRIEFING", "BRIEFING", "INFORME"},
    {"SPECIAL", "SPÉCIAL", "SPEZIAL", "SPECIALE", "ESPECIAL"},
    {"EXIT", "QUITTER", "BEENDEN", "ESCI", "SALIR"},
    // Options
    {"RUMBLE", "VIBRATION", "VIBRATION", "VIBRAZIONE", "VIBRACIÓN"},
    {"RADAR TYPE", "TYPE DE RADAR", "RADARTYP", "TIPO DI RADAR", "TIPO DE RADAR"},
    {"BLOOD", "SANG", "BLUT", "SANGUE", "SANGRE"},
    {"SOUND", "SON", "TON", "AUDIO", "SONIDO"},
    {"SUBTITLES", "SOUS-TITRES", "UNTERTITEL", "SOTTOTITOLI", "SUBTÍTULOS"},
    {"1ST PERSON VIEW", "VUE SUBJECTIVE", "EGO-PERSPEKTIVE", "VISUALE SOGG.", "VISTA SUBJETIVA"},
    {"SWITCH", "ACTIVATION", "UMSCHALTEN", "ATTIVAZIONE", "ACTIVACIÓN"},
    {"MOTION", "MOUVEMENT", "BEWEGUNG", "MOVIMENTO", "MOVIMIENTO"},
    {"ITEM WINDOW", "FENÊTRE OBJETS", "INVENTAR", "FINESTRA OGGETTI", "VENTANA OBJETOS"},
    {"QUICK CHANGE", "CHANGEMENT RAPIDE", "SCHNELLWECHSEL", "CAMBIO RAPIDO", "CAMBIO RÁPIDO"},
    {"SCREEN BRIGHTNESS", "LUMINOSITÉ", "HELLIGKEIT", "LUMINOSITÀ", "BRILLO"},
    {"ON", "OUI", "AN", "SÌ", "SÍ"},
    {"OFF", "NON", "AUS", "NO", "NO"},
    {"TYPE 1", "TYPE 1", "TYP 1", "TIPO 1", "TIPO 1"},
    {"TYPE 2", "TYPE 2", "TYP 2", "TIPO 2", "TIPO 2"},
    {"TYPE 3", "TYPE 3", "TYP 3", "TIPO 3", "TIPO 3"},
    {"STEREO", "STÉRÉO", "STEREO", "STEREO", "ESTÉREO"},
    {"MONO", "MONO", "MONO", "MONO", "MONO"},
    {"HOLD DOWN", "MAINTENIR", "HALTEN", "TIENI PREMUTO", "MANTENER"},
    {"TOGGLE", "BASCULER", "UMSCHALTEN", "ALTERNA", "ALTERNAR"},
    {"NORMAL", "NORMAL", "NORMAL", "NORMALE", "NORMAL"},
    {"REVERSE", "INVERSÉ", "UMGEKEHRT", "INVERTITO", "INVERTIDO"},
    {"GROUP", "GROUPE", "GRUPPE", "GRUPPO", "GRUPO"},
    {"UNEQUIP", "DÉSÉQUIPER", "ABLEGEN", "RIMUOVI", "DESEQUIPAR"},
    {"ENGLISH", "ANGLAIS", "ENGLISCH", "INGLESE", "INGLÉS"},
    {"FRENCH", "FRANÇAIS", "FRANZÖSISCH", "FRANCESE", "FRANCÉS"},
    {"GERMAN", "ALLEMAND", "DEUTSCH", "TEDESCO", "ALEMÁN"},
    {"ITALIAN", "ITALIEN", "ITALIENISCH", "ITALIANO", "ITALIANO"},
    {"SPANISH", "ESPAGNOL", "SPANISCH", "SPAGNOLO", "ESPAÑOL"},
    // difficulty
    {"VERY EASY", "TRÈS FACILE", "SEHR LEICHT", "MOLTO FACILE", "MUY FÁCIL"},
    {"EASY", "FACILE", "LEICHT", "FACILE", "FÁCIL"},
    {"HARD", "DIFFICILE", "SCHWER", "DIFFICILE", "DIFÍCIL"},
    {"EXTREME", "EXTRÊME", "EXTREM", "ESTREMO", "EXTREMO"},
    {"EUROPEAN EXTREME", "EXTRÊME EUROPÉEN", "EURO-EXTREM", "ESTREMO EUROPEO", "EXTREMO EUROPEO"},
    {"VERY HARD", "TRÈS DIFFICILE", "SEHR SCHWER", "MOLTO DIFFICILE", "MUY DIFÍCIL"},
    {"SCROLL", "DÉFILER", "BLÄTTERN", "SCORRI", "MOVER"},
    {"OK", "OK", "OK", "OK", "OK"},
    {"YES", "OUI", "JA", "SÌ", "SÍ"},
    {"NO", "NON", "NEIN", "NO", "NO"},
    // NEW GAME's game-over condition (C4 364x14 / 432x14)
    {"GAME OVER IF DISCOVERED", "GAME OVER SI REPÉRÉ", "GAME OVER BEI ENTDECKUNG", "GAME OVER SE SCOPERTO",
     "GAME OVER SI TE DESCUBREN"},
    {"NOT GAME OVER IF DISCOVERED", "PAS DE GAME OVER SI REPÉRÉ", "KEIN GAME OVER BEI ENTDECKUNG",
     "NESSUN GAME OVER SE SCOPERTO", "SIN GAME OVER SI TE DESCUBREN"},
};

// the label's line in the chosen language (nullptr: none, or the language is English)
const char* labelIn(const std::string& en, const std::string& lang) {
    const int col = lang == "fr" ? 1 : lang == "de" ? 2 : lang == "it" ? 3 : lang == "es" ? 4 : 0;
    if (!col) return nullptr;
    for (const LabelTr& t : kLabelTr)
        if (en == t.en) return col == 1 ? t.fr : col == 2 ? t.de : col == 3 ? t.it : t.es;
    return nullptr;
}

// Japanese and Korean: the game's label font has no kana or hangul, so these are set by
// pre-rendered (Yu Gothic / Malgun Gothic Bold, 4x: pictures in ui-reference) and fitted in here
#include "menu_labels_cjk.inc"
// a label's coverage (its picture's alpha), read once; empty when the picture is missing
const std::vector<u8>& cjkCoverage(const CjkLabel& c) {
    static std::mutex m;
    static std::map<const CjkLabel*, std::vector<u8>> cache;
    std::lock_guard lock(m);
    auto [it, fresh] = cache.try_emplace(&c);
    if (fresh) {
        std::vector<unsigned char> rgba;
        int w = 0, h = 0;
        if (readPng(uiReferenceDir() / c.file, rgba, w, h) && w == c.w && h == c.h) {
            it->second.resize(size_t(w) * size_t(h));
            for (size_t i = 0; i < it->second.size(); i++) it->second[i] = rgba[i * 4 + 3];
        }
    }
    return it->second;
}
const CjkLabel* cjkLabel(const std::string& lang, const std::string& en) {
    for (const CjkLabel& c : kCjkLabels)
        if (lang == c.lang && en == c.en) return cjkCoverage(c).empty() ? nullptr : &c;
    return nullptr;
}
// the label at L's start (or right-aligned, L.rightGap), as tall as the band, narrowed to the room it has
void drawCjk(Out& o, const Line& L, int texW, const CjkLabel& c) {
    const std::vector<u8>& a = cjkCoverage(c);
    const int x0 = (L.glyphs.empty() ? 2 : L.glyphs.front().x0) * kScale;
    const int room = (texW - (L.rightGap >= 0 ? L.rightGap : 2)) * kScale - x0;
    if (room <= 0) return;
    const float k = c.w > room ? float(room) / float(c.w) : 1.f;
    const int dw = std::max(1, int(c.w * k));
    const int x = L.rightGap >= 0 ? x0 + room - dw : x0;
    const int y0 = L.y0 * kScale;
    for (int dy = 0; dy < int(c.h) && dy < kBand * kScale; dy++)
        for (int dx = 0; dx < dw; dx++) {
            // (a box filter over the source columns this one covers: narrowed letters stay smooth)
            const float s0 = dx / k, s1 = (dx + 1) / k;
            float sum = 0.f, wsum = 0.f;
            for (int sx = int(s0); sx < int(std::ceil(s1)) && sx < int(c.w); sx++) {
                const float wgt = std::min(s1, float(sx + 1)) - std::max(s0, float(sx));
                sum += wgt * a[size_t(dy) * c.w + sx];
                wsum += wgt;
            }
            if (wsum > 0.f) o.put(x + dx, y0 + dy, sum / wsum / 255.f);
        }
}

std::unordered_set<std::string> s_seen;  // textures looked at (a name each)
// The same by their bytes: this is asked for in every draw with a texture of such a size, the area's own too, and its name
// takes a hash and a pass over all of it
bool sameAgain(u32 fmt, u32 w, u32 h, const u8* data, u32 bytes, const u8* tlut, u32 tlutEntries) {
    static std::unordered_set<u64> had;
    const u64 palette = tlut ? XXH3_64bits(tlut, size_t(tlutEntries) * 2) : 0;
    const u64 key = XXH3_64bits_withSeed(data, bytes, palette ^ (u64(fmt) << 40 | u64(w) << 20 | h));
    if (had.size() > 16384) had.clear();
    return !had.insert(key).second;
}
struct Made {
    std::vector<u8> rgba;  // (Aurora keeps a view of it)
    aurora::texture::ReplacementRegistration reg;
};
std::map<std::string, std::unique_ptr<Made>> s_made;

}  // namespace

// (gx_bridge.cpp optionsHiddenDraw) a texture of the Options screen's SUBTITLES row
bool optionsLabelHidden(const std::string& name) {
    std::lock_guard lock(s_hiddenMutex);
    return s_hiddenNames.count(name) != 0;
}

namespace {
void pickLabelByPicture(u32 h, const std::string& lang, bool redraw, std::string& name, auto& lines,
                        const char*& fixedText) {
    if (redraw && h == kBand && name.find("_11b840a2fb11f7fe_") != std::string::npos)
        fixedText = lang == "fr"   ? "CHOIX DU NIVEAU"
                    : lang == "de" ? "SCHWIERIGKEIT"
                    : lang == "it" ? "SCEGLI IL LIVELLO"
                    : lang == "es" ? "DIFICULTAD"
                                   : "GAME LEVEL SELECT";
    // the same for its radar question, RADAR TYPE SELECT (C8 142x14; the pack has SELECIONE O TIPO DE RADAR)
    // - ending 8 columns before its right edge, as the English art does, clear of the TYPE 1/2 beside it
    if (redraw && h == kBand && name.find("_2599fe9a55411c99_") != std::string::npos) {
        fixedText = lang == "fr"   ? "TYPE DE RADAR"
                    : lang == "de" ? "RADARTYP"
                    : lang == "it" ? "TIPO DI RADAR"
                    : lang == "es" ? "TIPO DE RADAR"
                                   : "RADAR TYPE SELECT";
        lines[0].rightGap = 8;
    }
    // ... its GAME OVER CONDITION (C8 154x14; the pack: CONDIÇÃO DE FIM DE JOGO) and GAME START (C8 86x14: INICIAR JOGO)
    if (redraw && h == kBand && name.find("_95b75d24c7ad4508_") != std::string::npos) {
        fixedText = lang == "fr"   ? "FIN DE PARTIE"
                    : lang == "de" ? "SPIELENDE"
                    : lang == "it" ? "FINE PARTITA"
                    : lang == "es" ? "FIN DE PARTIDA"
                                   : "GAME OVER CONDITION";
        lines[0].rightGap = 8;
    }
    if (redraw && h == kBand && name.find("_dfbd4f4b843ca2bf_") != std::string::npos)
        fixedText = lang == "fr"   ? "COMMENCER"
                    : lang == "de" ? "SPIELSTART"
                    : lang == "it" ? "INIZIA"
                    : lang == "es" ? "EMPEZAR"
                                   : "GAME START";
}

bool chapterCard(const std::string& lang, auto& lines, const char* fixedText, std::string& chapterText) {
    {
        static const bool chapterOff = rt::envGet("MGSTT_CHAPTER_LANG") && atoi(rt::envGet("MGSTT_CHAPTER_LANG")) == 0;
        const std::string t0 = lines.empty() ? std::string() : lines[0].text;
        if (!chapterOff && !fixedText && lines.size() == 5 && lines[0].any && lines[1].any && t0.size() > 8 &&
            t0.compare(t0.size() - 8, 8, " CHAPTER") == 0 && lines[1].text.rfind("CHAPITRE ", 0) == 0) {
            if (lang == "pt-br") return true;  // (the lang-pt-br pack's picture, the same title on its 5 lines)
            const std::string who = t0.substr(0, t0.size() - 8);
            chapterText = lang == "fr"   ? "CHAPITRE " + who
                          : lang == "de" ? "KAPITEL " + who
                          : lang == "it" ? "CAPITOLO SU " + who
                          : lang == "es" ? "EL CAPÍTULO DE " + who
                                         : who + " CHAPTER";
        }
    }
    return false;
}

void drawLabelLines(u32 w, u32 h, const std::string& lang, bool redraw, bool accents, bool cjk, bool room,
                    std::string& name, Tex& t, auto& lines, const char* fixedText, int keepCols,
                    std::string& chapterText, bool hideSub, bool dolby, Out& o, std::string& said) {
    for (const Line& L : lines) {
        if (!L.any) continue;
        if (!chapterText.empty() && !L.glyphs.empty()) {  // (the chapter card, centred on the game's line)
            float total = 0.f;
            const std::vector<unsigned> cps = utf8(chapterText.c_str());
            for (size_t i = 0; i < cps.size(); i++) {
                char b = 0;
                int mk = 0;
                if (!decompose(cps[i], b, mk)) continue;
                total += b == ' ' ? 7.f : float(mgs_pc_font_width[b - 32]);
                if (i + 1 < cps.size()) total += float(L.gap);
            }
            const float mid = 0.5f * float(L.glyphs.front().x0 + L.glyphs.back().x0 + L.glyphs.back().w);
            Line R = L;
            R.glyphs = {Glyph{std::max(2, int(mid - total * 0.5f + 0.5f)), 1, 'A', 0}};
            R.rightGap = -1;
            drawText(o, R, int(w), chapterText.c_str(), room);
            if (!said.empty()) said += " / ";
            said += chapterText;
            continue;
        }
        if (hideSub) {  // (the SUBTITLES row: nothing drawn; its draws are left out too - an HD pack may replace this)
            said += "(hidden) " + L.text;
            std::lock_guard lock(s_hiddenMutex);
            s_hiddenNames.insert(name);
            continue;
        }
        if (dolby) {  // (DOLBY PRO LOGIC II: the picture as it is, moved right to end 3 columns before the edge)
            int last = -1;
            for (int x = int(w) - 1; x >= 0 && last < 0; x--)
                for (int y = 0; y < int(h); y++)
                    if (t.at(x, y) > 24) {
                        last = x;
                        break;
                    }
            const int shift = last >= 0 ? std::max(0, int(w) - 4 - last) : 0;
            for (int py = 0; py < o.h; py++)
                for (int px = 0; px < o.w; px++) o.put(px, py, t.at(px / kScale - shift, py / kScale) / 255.f);
            said += L.text;
            continue;
        }
        const char* tr = redraw ? labelIn(L.text, lang) : nullptr;
        if (fixedText) {
            for (int py = 0; py < kBand * kScale; py++)
                for (int px = 0; px < keepCols * kScale; px++) o.put(px, py, t.at(px / kScale, py / kScale) / 255.f);
            if (const CjkLabel* c = cjk ? cjkLabel(lang, fixedText) : nullptr) drawCjk(o, L, int(w), *c);
            else drawText(o, L, int(w), fixedText, true);
        } else if (isScreenAdjust(L.text)) {
            if (const CjkLabel* c = cjk ? cjkLabel(lang, "PC SETTINGS") : nullptr) drawCjk(o, L, int(w), *c);
            else drawText(o, L, int(w), pcSettingsText(lang, lang == "pt-br" ? !room : !accents), room);
        } else if (tr && isOptionValue(L.text) && !L.glyphs.empty()) {
            // an Options value ends
            // where the game's own word ended (the column's right edge), however long the translation is
            Line R = L;
            R.rightGap = std::max(0, int(w) - (L.glyphs.back().x0 + L.glyphs.back().w));
            drawText(o, R, int(w), tr, room);
        } else if (!tr && lang == "pt-br" && isPtOptionValue(L.text) && !L.glyphs.empty() &&
                   !(rt::envGet("MGSTT_PT_VALUES_RIGHT") && atoi(rt::envGet("MGSTT_PT_VALUES_RIGHT")) == 0) &&
                   std::none_of(L.glyphs.begin(), L.glyphs.end(), [](const Glyph& g) { return g.ch == 0; })) {
            Line R = L;  // (the words moved right: they end 3 columns before the texture's edge)
            const int shift = int(w) - 3 - (L.glyphs.back().x0 + L.glyphs.back().w);
            if (shift > 0)
                for (Glyph& g : R.glyphs) g.x0 += shift;
            drawLine(o, t, R, room);
        } else if (tr) drawText(o, L, int(w), tr, room);
        else if (const CjkLabel* c = cjk ? cjkLabel(lang, L.text) : nullptr) drawCjk(o, L, int(w), *c);
        else {
            drawLine(o, t, L, room);
            static int untr = 0;
            if (redraw && (accents || cjk) && untr++ < 200)
                logf("gfx", "menu label untranslated (%s): \"%s\" (%s)", lang.c_str(), L.text.c_str(), name.c_str());
        }
        if (!said.empty()) said += " / ";
        said += L.text;
        for (const Glyph& g : L.glyphs)
            if (g.mark) said += "^" + std::to_string(g.mark);
    }
}

void glowLabel(std::vector<float>& rowA, bool glow, std::vector<float>& rowRgb, Out& o) {
    if (glow) {
        // the glow: 40% of the letters spread 4 pixels (one of the game's) around them; then the game's ramp
        std::vector<u8> letters(size_t(o.w) * o.h), spread(size_t(o.w) * o.h);
        for (size_t i = 0; i < letters.size(); i++) letters[i] = o.rgba[i * 4 + 3];
        std::vector<u8> tmp(letters.size());
        constexpr int R = kScale;
        for (int py = 0; py < o.h; py++)
            for (int px = 0; px < o.w; px++) {
                u8 mx = 0;
                for (int dx = -R; dx <= R; dx++)
                    if (px + dx >= 0 && px + dx < o.w) mx = std::max(mx, letters[size_t(py) * o.w + px + dx]);
                tmp[size_t(py) * o.w + px] = mx;
            }
        for (int py = 0; py < o.h; py++)
            for (int px = 0; px < o.w; px++) {
                u8 mx = 0;
                for (int dy = -R; dy <= R; dy++)
                    if (py + dy >= 0 && py + dy < o.h) mx = std::max(mx, tmp[size_t(py + dy) * o.w + px]);
                spread[size_t(py) * o.w + px] = mx;
            }
        for (int py = 0; py < o.h; py++)
            for (int px = 0; px < o.w; px++) {
                const size_t i = size_t(py) * o.w + px;
                u8* q = &o.rgba[i * 4];
                const float a = std::max(letters[i] / 255.f, 0.4f * spread[i] / 255.f) * rowA[size_t(py / kScale)];
                q[3] = u8(std::clamp(a, 0.f, 1.f) * 255.f + 0.5f);
                for (int c = 0; c < 3; c++)
                    q[c] = u8(std::clamp(rowRgb[size_t(py / kScale) * 3 + c], 0.f, 1.f) * 255.f + 0.5f);
            }
    }
}
}  // namespace

void menuLabelsNoteTexture(u32 fmt, u32 w, u32 h, const u8* data, u32 bytes, u32 tlutFmt, const u8* tlut,
                           u32 tlutEntries) {
    // (up to 6 lines: the memory card screen's CARTÃO DE MEMÓRIA A is 5 of them, its SIM / NÃO 6)
    if (!data || (fmt != 8 && fmt != 9 && fmt != 14) || h % kBand || h > 6 * kBand || w < 8 || w > 640 ||
        envFlag("MGSTT_NO_MENU_LABELS") || sameAgain(fmt, w, h, data, bytes, tlut, tlutEntries))
        return;
    const std::string lang = settings::languageNow();
    // other languages than PT-BR: every label of the European disc's (CMPR, English) drawn again - in the
    // language where kLabelTr has it, else as it is - over the HD pack's redraw, which is the PT-BR translation's.
    // Japanese and Korean: their discs' own letters are no labels of this font (not read); the European disc's
    // labels in English (the font has no kana / hangul). MGSTT_MENU_LABELS_TR=0: as before.
    static const bool trOff = rt::envGet("MGSTT_MENU_LABELS_TR") && atoi(rt::envGet("MGSTT_MENU_LABELS_TR")) == 0;
    const bool redraw = lang != "pt-br" && !trOff;  // (CMPR; C8: the highlighted item, grey to white, and a few)
    if ((lang == "ja" || lang == "ko") && !redraw) return;  // (their own letters)
    const bool accents = lang == "fr" || lang == "de" || lang == "it" || lang == "es";
    const bool cjk = redraw && (lang == "ja" || lang == "ko");  // (their labels from menu_labels_cjk.inc)
    // (the lang-pt-br mod's labels: all of them, room for accents; the translated ones too)
    const bool room = (lang == "pt-br" && fmt == 8) || (redraw && accents);
    std::string name = texdump::name(fmt, w, h, false, data, tlut, tlutEntries);
    if (!s_seen.insert(name).second || s_seen.size() > 4096) return;
    std::vector<u8> rgba;
    if (!texdump::decodeRgba(fmt, w, h, data, tlutFmt, tlut, tlutEntries, rgba) || rgba.size() < size_t(w) * h * 4)
        return;
    fontRows();
    s_tolerance = fmt == 14 ? 0.14 : 0.07;
    bool tinted = false;
    Tex t;
    t.w = int(w);
    t.h = int(h);
    t.a.resize(size_t(w) * h);
    for (size_t i = 0; i < t.a.size(); i++) {
        const u8* p = &rgba[i * 4];
        if (p[3] > 64 && (p[0] < 160 || p[1] < 160 || p[2] < 160)) {
            if (!redraw) return;  // (white letters only)
            tinted = true;
        }
        t.a[i] = p[3];
    }
    // the highlighted item's label (C8): its letters with a glow - a soft fill around them and a vertical ramp
    // (alpha 51 at the top row, 255 in the middle): read where the alpha is over half (the letters themselves)
    std::vector<float> rowA(h, 1.f);
    size_t soft = 0, inked = 0;
    for (u8 a : t.a) {
        soft += a > 32 && a < 128;
        inked += a > 32;
    }
    const bool glow = redraw && (fmt == 8 || fmt == 9) && inked && soft * 3 > inked;  // (a third of its ink half clear)
    if (glow) {
        for (u32 y = 0; y < h; y++) {
            u8 mx = 0;
            for (u32 x = 0; x < w; x++) mx = std::max(mx, t.a[size_t(y) * w + x]);
            rowA[y] = mx / 255.f;
        }
        for (u8& a : t.a) a = a > 128 ? 255 : 0;
    }
    // a tinted label (the highlighted item's silver, darker at the bottom): each row's mean colour of its ink,
    // over the new white letters
    std::vector<float> rowRgb(size_t(h) * 3, 1.f);
    if (tinted)
        for (u32 y = 0; y < h; y++) {
            double sum[3] = {}, n = 0;
            for (u32 x = 0; x < w; x++) {
                const u8* p = &rgba[(size_t(y) * w + x) * 4];
                if (p[3] <= 64) continue;
                for (int c = 0; c < 3; c++) sum[c] += p[c];
                n++;
            }
            for (int c = 0; c < 3; c++)
                rowRgb[y * 3 + c] = n ? float(sum[c] / n / 255.0) : (y ? rowRgb[(y - 1) * 3 + c] : 1.f);
        }
    std::vector<Line> lines(h / kBand);
    // a label in another face, not read: NEW GAME's GAME LEVEL SELECT (the HD pack has the PT-BR translation's
    // SELECIONE A DIFICULDADE over it) - its text in the chosen language, in the menu's font
    const char* fixedText = nullptr;
    pickLabelByPicture(h, lang, redraw, name, lines, fixedText);
    // SPECIAL's foot "<arrows> = SCROLL" (C8 160x14): the arrows and "=" as they are (columns 0-49), the word from
    // column 53 in the language; the card screen's "▲▼ = SCROLL" (C8 160x14, bffa8244...) is laid out the same
    int keepCols = 0;
    if (redraw && (accents || cjk) && h == kBand &&
        (name.find("_3d2c10648bfb835b_") != std::string::npos ||
         name.find("_bffa8244524d7d3e_") != std::string::npos)) {
        fixedText = cjk ? "SCROLL" : labelIn("SCROLL", lang);
        keepCols = 50;
        lines[0].glyphs.push_back(Glyph{53, 15, 'S', 0});
        lines[0].gap = 3;
    }
    if (fixedText) {
        lines[0].any = true;
        lines[0].text = fixedText;
        lines[0].r0 = 2, lines[0].r1 = 11;
    }
    for (u32 b = 0; b < h / kBand && !fixedText; b++)
        if (!readLine(t, int(b * kBand), lines[b])) {
            static const bool log = envFlag("MGSTT_MENU_LABELS_LOG");
            if (log)
                logf("gfx", "menu label %s: line %u not read (\"%s\", capitals rows %d-%d of %d)", name.c_str(), b,
                     lines[b].text.c_str(), lines[b].r0 - int(b * kBand), lines[b].r1 - int(b * kBand), s_capH);
            return;
        }

    // SPECIAL > DEMO THEATER's chapter cards (MERYL, OTACON: 5 lines, the European disc's languages EN FR DE IT ES) showed
    // their English line in every language ("MERYL CHAPTER" in French, and in PT-BR this redraw hid
    // the lang-pt-br pack's CAPÍTULO DA MERYL). Every line now carries the chosen language's title, centred where the
    // game's was, so whichever line the game shows is right; PT-BR keeps the pack's art. MGSTT_CHAPTER_LANG=0: as before.
    std::string chapterText;
    if (chapterCard(lang, lines, fixedText, chapterText)) return;
    bool adjust = false;
    for (const Line& L : lines) adjust |= L.any && isScreenAdjust(L.text);
    const bool hideSub =
        ::rt::optionsSubRowHidden() && h == kBand && lines.size() == 1 && lines[0].any && isSubRowText(lines[0].text);
    const bool dolby = h == kBand && lines.size() == 1 && lines[0].any && isDolbyValue(lines[0].text) &&
                       !(rt::envGet("MGSTT_PT_VALUES_RIGHT") && atoi(rt::envGet("MGSTT_PT_VALUES_RIGHT")) == 0);
    if (!room && !adjust && !redraw && !hideSub && !dolby) return;
    auto m = std::make_unique<Made>();
    Out o{int(w) * kScale, int(h) * kScale, {}};
    o.rgba.assign(size_t(o.w) * o.h * 4, 0);
    for (u8* p = o.rgba.data(); p < o.rgba.data() + o.rgba.size(); p += 4) p[0] = p[1] = p[2] = 255;
    std::string said;
    drawLabelLines(w, h, lang, redraw, accents, cjk, room, name, t, lines, fixedText, keepCols, chapterText, hideSub,
                   dolby, o, said);
    if (tinted && !glow)
        for (int py = 0; py < o.h; py++)
            for (int px = 0; px < o.w; px++) {
                u8* q = &o.rgba[(size_t(py) * o.w + px) * 4];
                for (int c = 0; c < 3; c++)
                    q[c] = u8(std::clamp(rowRgb[size_t(py / kScale) * 3 + c], 0.f, 1.f) * 255.f + 0.5f);
            }
    glowLabel(rowA, glow, rowRgb, o);
    m->rgba = std::move(o.rgba);
    const auto key = aurora::texture::parse_replacement_filename(name + ".dds");
    if (!key) return;
    aurora::texture::RawTextureReplacement r{.bytes = {m->rgba.data(), m->rgba.size()},
                                             .width = w * kScale,
                                             .height = h * kScale,
                                             .mipCount = 1,
                                             .gxFormat = GX_TF_RGBA8_PC,
                                             .label = "menu label"};
    // This row opens the port settings. A restored texture of the original TV adjustment must not name it.
    m->reg = aurora::texture::register_replacement(*key, r, {.priority = adjust ? 1200 : 1000});
    static int lines_ = 0;
    if (lines_++ < 200)
        logf("gfx", "menu label %s: \"%s\"%s -> %ux%u%s", name.c_str(), said.c_str(), adjust ? " (PC SETTINGS)" : "",
             w * kScale, h * kScale, room ? ", room for accents" : "");
    if (const char* dir = texdump::directory())  // MGSTT_TEX_DUMP: the new pictures too
        texdump::writePng(std::string(dir) + "/label_" + name + ".png", w * kScale, h * kScale, m->rgba.data());
    s_made[name] = std::move(m);
}

}  // namespace rt::gfx
