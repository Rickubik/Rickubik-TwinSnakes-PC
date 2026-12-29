// HD text textures, drawn from the game's own in every language.
//
// Subtitles (settings subtitles: 1 HD, 0 the game's own): the game writes each subtitle line into
// a 504x80 I4 texture. The PAL caption layout draws its glyphs and a separate soft box.
// Area names (settings custom_textures): the card with the place's name shown on entering an area
// is a 576x64 I4 texture, one per area and language. The HD texture pack has art for the 25
// English cards only; every other language (French, German, Italian, Spanish, our PT-BR, Japanese,
// Korean) got the native card. Now each card the pack has no art for is enlarged here, so every
// language shows its own names in HD, and the pack's English art still wins (priority below it).
//
// Each new texture (its Dolphin name, the XXH64 of its texels) is decoded, enlarged 4x with
// Catmull-Rom (bicubic, separable) interpolation and its edges firmed up (a smoothstep on the
// coverage, so the strokes keep their weight), and the result registered as that texture's
// replacement. The last kKeep of each kind are kept; older ones are unregistered.
// Our own filter (MIT, like the rest), not xBRZ (GPL).
#include <dolphin/gx/GXEnum.h>
#include <dolphin/gx/GXStruct.h>
#include <dolphin/gx/GXAurora.h>
#include <aurora/texture.hpp>
#include <aurora/imgui.h>
#include <xxhash.h>

#include <algorithm>
#include <cstring>
#include <array>
#include <utility>
#include <cmath>
#include <deque>
#include <string>
#include <vector>

#include "../runtime.h"
#include "../settings.h"
#include "tex_dump.h"
#include "subtitle_layout_pal.h"

#if defined(_WIN32)
#include <windows.h>  // (the PT-BR area names drawn with GDI)
#else
#include <SDL3/SDL_stdinc.h>

#include <fstream>
#include <iterator>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <imstb_truetype.h>
#pragma clang diagnostic pop
#endif
#include <SDL3/SDL_timer.h>

namespace rt {
namespace {

constexpr u32 kScale = 4, kKeep = 48;

struct Line {
    std::string name;
    std::vector<u8> rgba;
    aurora::texture::ReplacementRegistration reg;
};

struct Kind {
    u32 w, h;
    int32_t priority;
    const char* label;
    std::deque<Line> lines;  // newest last
};
Kind s_areas{576, 64, -10, "HD area name", {}};  // below the packs (0): their art wins

float cubic(float a, float b, float c, float d, float t) {  // Catmull-Rom
    return b + 0.5f * t * (c - a + t * (2.f * a - 5.f * b + 4.f * c - d + t * (3.f * (b - c) + d - a)));
}

// the coverage (alpha) enlarged kScale times: rows first, then columns; edges firmed up
void enlarge(const std::vector<u8>& src, u32 w, u32 h, std::vector<u8>& out) {
    const u32 W = w * kScale, H = h * kScale;
    std::vector<float> cov(size_t(w) * h);
    for (size_t i = 0; i < cov.size(); i++) cov[i] = float(src[i * 4 + 3]) / 255.f;
    // horizontal: w x h -> W x h
    std::vector<float> rows(size_t(W) * h);
    for (u32 x = 0; x < W; x++) {
        const float sx = (float(x) + 0.5f) / float(kScale) - 0.5f;
        const int x1 = int(std::floor(sx));
        const float t = sx - float(x1);
        int xs[4];
        for (int k = 0; k < 4; k++) xs[k] = std::clamp(x1 - 1 + k, 0, int(w) - 1);
        for (u32 y = 0; y < h; y++) {
            const float* r = &cov[size_t(y) * w];
            rows[size_t(y) * W + x] = cubic(r[xs[0]], r[xs[1]], r[xs[2]], r[xs[3]], t);
        }
    }
    // vertical: W x h -> W x H
    out.assign(size_t(W) * H * 4, 0);
    const float e0 = 0.18f, e1 = 0.82f;
    for (u32 y = 0; y < H; y++) {
        const float sy = (float(y) + 0.5f) / float(kScale) - 0.5f;
        const int y1 = int(std::floor(sy));
        const float t = sy - float(y1);
        const float* r[4];
        for (int k = 0; k < 4; k++) r[k] = &rows[size_t(std::clamp(y1 - 1 + k, 0, int(h) - 1)) * W];
        u8* o = &out[size_t(y) * W * 4];
        for (u32 x = 0; x < W; x++, o += 4) {
            float c = std::clamp(cubic(r[0][x], r[1][x], r[2][x], r[3][x], t), 0.f, 1.f);
            // firm edges: the coverage through a smoothstep around its middle (strokes keep their
            // weight; the soft fringe of the blown-up 16 levels becomes a short clean ramp)
            const float s = std::clamp((c - e0) / (e1 - e0), 0.f, 1.f);
            c = s * s * (3.f - 2.f * s);
            o[0] = o[1] = o[2] = o[3] = u8(std::lround(c * 255.f));  // (I4 decodes to I, I, I, I)
        }
    }
}

void dropAll(Kind& k) {
    for (auto& l : k.lines) aurora::texture::unregister_replacement(l.reg);
    k.lines.clear();
}

constexpr u32 kCaptionWidth = 504, kCaptionHeight = 80;
constexpr u32 kCaptionBytes = kCaptionWidth * kCaptionHeight / 2;
constexpr u32 kAtlasWidth = (gfx::pal_caption::MGS_CAPTION_W + 2) * kScale;
constexpr u32 kAtlasHeight = (gfx::pal_caption::MGS_CAPTION_H + 2) * kScale;

struct Caption {
    u64 hash = 0;
    int scale = 0;
    bool hd = false, valid = false, pending = false;
    std::array<float, 4> quad{};
    gfx::pal_caption::MgsCaptionLayout layout{};
    ImTextureID texture = 0;
    ImVec2 uvStart{}, uvEnd{};
    u8 fade = 0;
};
Caption s_caption;

void captionBox(ImDrawList* draw, const float (&x)[4], const float (&y)[4], u8 alpha) {
    if (!alpha) return;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    draw->PrimReserve(54, 16);
    const auto first = draw->_VtxCurrentIdx;
    for (u32 row = 0; row < 3; ++row) {
        for (u32 col = 0; col < 3; ++col) {
            const u32 a = first + row * 4 + col;
            for (u32 idx : {a, a + 1, a + 5, a, a + 5, a + 4}) draw->PrimWriteIdx(ImDrawIdx(idx));
        }
    }
    for (u32 row = 0; row < 4; ++row) {
        for (u32 col = 0; col < 4; ++col) {
            const bool inside = row > 0 && row < 3 && col > 0 && col < 3;
            draw->PrimWriteVtx({x[col], y[row]}, uv, IM_COL32(8, 8, 8, inside ? alpha : 0));
        }
    }
}

// in Brazilian
// Portuguese the translation's own cards (536x168, cardNote below) cover most areas; where it has none (area15a, the
// Underground Passage) the game shows its own card - the English name, a line, the Japanese name. In PT-BR that card
// is redrawn: the Japanese gone, the English name replaced by the area's PT-BR name (Arial through GDI, the English
// name's cap height, baseline and centre). The card is bound before the stage changes (a few tenths of a second before
// "loading stage"), so it goes up with the line only and gets its name once the new stage is known (or after 1.5 s:
// the stage it is in). An area not in the table keeps its English name, without the Japanese. MGSTT_CARD_PT=0: as before.
// the cards' English names (the game's own words) and their PT-BR, as the translation already names the places (the
// save locations: Heliponto, Doca de Carga, Pr\xC3\xA9dio das Ogivas - Subsolo 1...)
struct CardName {
    const char* en;
    const char* pt;
    const char* fr;
    const char* de;
    const char* it;
    const char* es;
};
constexpr CardName kCardNames[] = {
    {"Cargo Dock", "Doca de Carga", "Quai de chargement", "Frachtdock", "Molo di carico", "Muelle de carga"},
    {"Heliport", "Heliponto",
     "H\xC3\xA9"
     "liport",
     "Hubschrauberplatz", "Eliporto", "Helipuerto"},
    {"Tank Hangar", "Hangar de Tanques", "Hangar des chars", "Panzerhangar", "Hangar dei carri", "Hangar de tanques"},
    {"Holding Cells", "Celas de Deten\xC3\xA7\xC3\xA3o", "Cellules", "Zellentrakt", "Celle", "Celdas"},
    {"Armory", "Arsenal", "Armurerie", "Waffenkammer", "Armeria",
     "Armer\xC3\xAD"
     "a"},
    {"Canyon", "C\xC3\xA2nion", "Canyon", "Schlucht", "Canyon",
     "Ca\xC3\xB1"
     "\xC3\xB3"
     "n"},
    {"Nuke Building 1F",
     "Pr\xC3\xA9"
     "dio das Ogivas - 1\xC2\xBA Andar",
     "B\xC3\xA2"
     "timent nucl\xC3\xA9"
     "aire RDC",
     "Atomgeb\xC3\xA4"
     "ude EG",
     "Edificio nucleare PT", "Edificio nuclear PB"},
    {"Nuke Building B1",
     "Pr\xC3\xA9"
     "dio das Ogivas - Subsolo 1",
     "B\xC3\xA2"
     "timent nucl\xC3\xA9"
     "aire SS1",
     "Atomgeb\xC3\xA4"
     "ude UG1",
     "Edificio nucleare S1", "Edificio nuclear S1"},
    {"Nuke Building B2",
     "Pr\xC3\xA9"
     "dio das Ogivas - Subsolo 2",
     "B\xC3\xA2"
     "timent nucl\xC3\xA9"
     "aire SS2",
     "Atomgeb\xC3\xA4"
     "ude UG2",
     "Edificio nucleare S2", "Edificio nuclear S2"},
    {"Laboratory", "Laborat\xC3\xB3rio", "Laboratoire", "Labor", "Laboratorio", "Laboratorio"},
    {"Commander Room", "Sala do Comandante", "Bureau du commandant", "Kommandantenraum", "Ufficio del comandante",
     "Sala del comandante"},
    {"Commander's Room", "Sala do Comandante", "Bureau du commandant", "Kommandantenraum", "Ufficio del comandante",
     "Sala del comandante"},
    {"Cave", "Caverna", "Grotte",
     "H\xC3\xB6"
     "hle",
     "Grotta", "Cueva"},
    {"Underground Passage", "Passagem Subterr\xC3\xA2nea", "Passage souterrain", "Unterirdischer Gang",
     "Passaggio sotterraneo",
     "Pasaje subterr\xC3\xA1"
     "neo"},
    {"Medical Room",
     "Sala M\xC3\xA9"
     "dica",
     "Infirmerie", "Krankenstation", "Infermeria",
     "Enfermer\xC3\xAD"
     "a"},
    {"Tower A", "Torre A", "Tour A", "Turm A", "Torre A", "Torre A"},
    {"Tower B", "Torre B", "Tour B", "Turm B", "Torre B", "Torre B"},
    {"Communication Tower A", "Torre de Comunica\xC3\xA7\xC3\xA3o A", "Tour de communication A", "Kommunikationsturm A",
     "Torre di comunicazione A", "Torre de comunicaciones A"},
    {"Communication Tower B", "Torre de Comunica\xC3\xA7\xC3\xA3o B", "Tour de communication B", "Kommunikationsturm B",
     "Torre di comunicazione B", "Torre de comunicaciones B"},
    {"Communication Tower Roof", "Telhado da Torre de Comunica\xC3\xA7\xC3\xA3o", "Toit de la tour de communication",
     "Dach des Kommunikationsturms", "Tetto della torre di comunicazione", "Azotea de la torre de comunicaciones"},
    {"Communication Tower A Roof", "Telhado da Torre de Comunica\xC3\xA7\xC3\xA3o A",
     "Toit de la tour de communication A", "Dach von Kommunikationsturm A", "Tetto della torre di comunicazione A",
     "Azotea de la torre de comunicaciones A"},
    {"Communication Tower B Roof", "Telhado da Torre de Comunica\xC3\xA7\xC3\xA3o B",
     "Toit de la tour de communication B", "Dach von Kommunikationsturm B", "Tetto della torre di comunicazione B",
     "Azotea de la torre de comunicaciones B"},
    {"Communication Tower Wall", "Parede da Torre de Comunica\xC3\xA7\xC3\xA3o", "Mur de la tour de communication",
     "Wand des Kommunikationsturms", "Parete della torre di comunicazione", "Pared de la torre de comunicaciones"},
    {"Communication Tower A Wall", "Parede da Torre de Comunica\xC3\xA7\xC3\xA3o A",
     "Mur de la tour de communication A", "Wand von Kommunikationsturm A", "Parete della torre di comunicazione A",
     "Pared de la torre de comunicaciones A"},
    {"Walkway", "Passarela", "Coursive", "Laufsteg", "Passerella", "Pasarela"},
    {"Connecting Bridge", "Ponte de Liga\xC3\xA7\xC3\xA3o", "Passerelle",
     "Verbindungsbr\xC3\xBC"
     "cke",
     "Ponte di collegamento",
     "Puente de conexi\xC3\xB3"
     "n"},
    {"Snow Field", "Campo de Neve", "Champ de neige", "Schneefeld", "Campo innevato", "Campo nevado"},
    {"Snowfield", "Campo de Neve", "Champ de neige", "Schneefeld", "Campo innevato", "Campo nevado"},
    {"Blast Furnace", "Alto-Forno", "Haut fourneau", "Hochofen", "Altoforno", "Alto horno"},
    {"Cargo Elevator", "Elevador de Carga", "Monte-charge", "Lastenaufzug", "Montacarichi", "Montacargas"},
    {"Warehouse", "Dep\xC3\xB3sito",
     "Entrep\xC3\xB4"
     "t",
     "Lagerhaus", "Magazzino",
     "Almac\xC3\xA9"
     "n"},
    {"Warehouse North", "Dep\xC3\xB3sito Norte",
     "Entrep\xC3\xB4"
     "t nord",
     "Lagerhaus Nord", "Magazzino nord",
     "Almac\xC3\xA9"
     "n norte"},
    {"Underground Base", "Base Subterr\xC3\xA2nea", "Base souterraine", "Untergrundbasis", "Base sotterranea",
     "Base subterr\xC3\xA1"
     "nea"},
    {"Supply Route", "Rota de Abastecimento", "Route de ravitaillement", "Versorgungsweg", "Via di rifornimento",
     "Ruta de suministro"},
    {"Escape Route", "Rota de Fuga",
     "Route d'\xC3\xA9"
     "vasion",
     "Fluchtweg", "Via di fuga", "Ruta de escape"},
};
// Localize the card redraw in French,
// German, Italian and Spanish: their discs show the English card with the Japanese under it ("Heliport" over its Japanese name in
// French); the names are the map's own plus the towers' roofs and walls
const char* localName(const CardName& n) {
    const std::string l = settings::languageNow();
    return l == "fr" ? n.fr : l == "de" ? n.de : l == "it" ? n.it : l == "es" ? n.es : n.pt;
}
const char* ptForEnglish(const char* en) {
    for (const auto& n : kCardNames)
        if (!strcmp(n.en, en)) return localName(n);
    return nullptr;
}
// (a fallback: the stage's card, when the card's text was not recognised)
const char* ptAreaName(const std::string& stage) {
    static constexpr struct {
        const char* stage;
        const char* en;
    } kStages[] = {
        {"area01a", "Cargo Dock"},
        {"area02a", "Heliport"},
        {"area05a", "Holding Cells"},
        {"area06a", "Armory"},
        {"area07a", "Tank Hangar"},
        {"area08b", "Canyon"},
        {"area09a", "Nuke Building 1F"},
        {"area10a", "Nuke Building B1"},
        {"area13a", "Commander Room"},
        {"area14a", "Cave"},
        {"area15a", "Underground Passage"},
        {"area16a", "Medical Room"},
        {"area17a", "Communication Tower A"},
        {"area17b", "Communication Tower Roof"},
        {"area17c", "Communication Tower Roof"},
        {"area18a", "Communication Tower B"},
    };
    const std::string key = stage.substr(0, 7);
    for (const auto& n : kStages)
        if (key == n.stage) return ptForEnglish(n.en);
    return nullptr;
}

bool ptCardsOn() {
    static const bool off = rt::envGet("MGSTT_CARD_PT") && !strcmp(rt::envGet("MGSTT_CARD_PT"), "0");
    const std::string l = settings::languageNow();
    return !off && (l == "pt-br" || l == "fr" || l == "de" || l == "it" || l == "es");
}

// the native card (decoded RGBA, I4: I,I,I,I): its line, the English name's box and baseline
struct CardShape {
    int line = -1, x0 = 0, x1 = -1, y0 = 0, base = 0;
};
CardShape cardShape(const std::vector<u8>& rgba, u32 w, u32 h) {
    CardShape c;
    std::vector<int> count(h, 0);
    for (u32 y = 0; y < h; y++)
        for (u32 x = 0; x < w; x++) count[y] += rgba[(size_t(y) * w + x) * 4 + 3] > 64;
    int best = 0;
    for (u32 y = 0; y < h; y++)
        if (count[y] > best) best = count[y], c.line = int(y);
    if (best < int(w) / 3) return CardShape{};  // (no line across it: not a card)
    int maxRow = 0, top = -1, last = -1;
    c.x0 = int(w);
    for (int y = 0; y + 1 < c.line; y++) {
        if (!count[y]) continue;
        if (top < 0) top = y;
        last = y;
        maxRow = std::max(maxRow, count[y]);
        for (u32 x = 0; x < w; x++)
            if (rgba[(size_t(y) * w + x) * 4 + 3] > 64) c.x0 = std::min(c.x0, int(x)), c.x1 = std::max(c.x1, int(x));
    }
    if (top < 0) return CardShape{};
    c.y0 = top;
    c.base = last;  // the baseline: the last row with a good part of the ink (descenders have little)
    for (int y = last; y >= top; y--)
        if (count[y] * 4 >= maxRow) {
            c.base = y;
            break;
        }
    return c;
}

#if defined(_WIN32)
// the PT-BR name over an enlarged card (W x H, I,I,I,I): the English name's place cleared, the name drawn there
bool drawPtName(std::vector<u8>& out, u32 W, u32 H, const CardShape& c, const char* utf8) {
    wchar_t text[128];
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, text, 128);
    if (n <= 1) return false;
    const int capWanted = (c.base - c.y0 + 1) * int(kScale);
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), LONG(W), -LONG(H), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        DeleteDC(dc);
        return false;
    }
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    // the size whose capital H is the English name's cap height (Arial: about 0.716 of the em)
    int em = std::max(8, int(std::lround(capWanted / 0.716f)));
    HFONT font = CreateFontW(-em, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                             ANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, L"Arial");
    HGDIOBJ oldFont = SelectObject(dc, font);
    SIZE sz{};
    GetTextExtentPoint32W(dc, text, n - 1, &sz);
    const float cx = float(c.x0 + c.x1 + 1) * 0.5f * float(kScale);
    int left = int(std::lround(cx - float(sz.cx) * 0.5f));
    if (left < 0 || left + sz.cx > int(W)) {  // (too wide: smaller, to fit the card)
        em = std::max(8, int(em * float(W - 8) / float(sz.cx)));
        SelectObject(dc, oldFont);
        DeleteObject(font);
        font = CreateFontW(-em, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                           ANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, L"Arial");
        oldFont = SelectObject(dc, font);
        GetTextExtentPoint32W(dc, text, n - 1, &sz);
        left = std::max(0, int(std::lround(cx - float(sz.cx) * 0.5f)));
    }
    memset(bits, 0, size_t(W) * H * 4);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    SetTextAlign(dc, TA_BASELINE | TA_LEFT);
    TextOutW(dc, left, (c.base + 1) * int(kScale), text, n - 1);
    GdiFlush();
    // the English name's rows cleared (down to the line), the name in
    const u32 clearTo = u32(std::max(0, (c.line - 1) * int(kScale)));
    for (u32 y = 0; y < std::min(clearTo, H); y++) memset(&out[size_t(y) * W * 4], 0, size_t(W) * 4);
    const u8* px = static_cast<const u8*>(bits);
    for (u32 y = 0; y < std::min(clearTo, H); y++)
        for (u32 x = 0; x < W; x++) {
            const u8 v = px[(size_t(y) * W + x) * 4 + 1];  // (grey: any channel)
            if (v) {
                u8* o = &out[(size_t(y) * W + x) * 4];
                o[0] = o[1] = o[2] = o[3] = std::max(o[3], v);
            }
        }
    SelectObject(dc, oldFont);
    DeleteObject(font);
    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    return true;
}

// text in white on black, w x h, its baseline at y, from x (GDI, grey antialiasing): the coverage per pixel
std::vector<u8> textCoverage(const char* utf8, int em, int w, int h, int x, int baseline) {
    std::vector<u8> cov;
    wchar_t text[96];
    const int len = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, text, 96) - 1;
    if (len <= 0) return cov;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return cov;
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), LONG(w), -LONG(h), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp && bits) {
        HGDIOBJ oldBmp = SelectObject(dc, bmp);
        HFONT font = CreateFontW(-em, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 ANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, L"Arial");
        HGDIOBJ oldFont = SelectObject(dc, font);
        memset(bits, 0, size_t(w) * h * 4);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        SetTextAlign(dc, TA_BASELINE | TA_LEFT);
        TextOutW(dc, x, baseline, text, len);
        GdiFlush();
        cov.resize(size_t(w) * h);
        const u8* px = static_cast<const u8*>(bits);
        for (size_t k = 0; k < cov.size(); k++) cov[k] = px[k * 4 + 1];
        SelectObject(dc, oldFont);
        DeleteObject(font);
        SelectObject(dc, oldBmp);
    }
    if (bmp) DeleteObject(bmp);
    DeleteDC(dc);
    return cov;
}
#else
// The same with the system's own copy of Arial's metrics (Liberation Sans, else a plain sans)
struct CardFont {
    std::vector<u8> file;
    stbtt_fontinfo info{};
    bool ready = false;

    CardFont() {
        for (const char* path :
             {"/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
              "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
              "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
              "/usr/share/fonts/TTF/LiberationSans-Regular.ttf", "/usr/share/fonts/noto/NotoSans-Regular.ttf",
              "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
              "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/system/fonts/Roboto-Regular.ttf"}) {
            std::ifstream in(path, std::ios::binary);
            file.assign(std::istreambuf_iterator<char>(in), {});
            if (!file.empty() && stbtt_InitFont(&info, file.data(), stbtt_GetFontOffsetForIndex(file.data(), 0))) {
                ready = true;
                logf("gfx", "area names drawn with %s", path);
                return;
            }
        }
        logf("gfx", "no font for the area names: the cards keep the disc's");
    }
};

const CardFont& cardFont() {
    static const CardFont font;
    return font;
}

// each letter and the pen's place before it, from 0; the text's width
template <class Draw>
float eachLetter(const char* utf8, float scale, Draw&& draw) {
    float pen = 0.f;
    int before = 0;
    for (const char* s = utf8; *s;) {
        const int c = int(SDL_StepUTF8(&s, nullptr));
        if (before) pen += float(stbtt_GetCodepointKernAdvance(&cardFont().info, before, c)) * scale;
        draw(c, pen);
        int advance = 0;
        stbtt_GetCodepointHMetrics(&cardFont().info, c, &advance, nullptr);
        pen += float(advance) * scale;
        before = c;
    }
    return pen;
}

std::vector<u8> textCoverage(const char* utf8, int em, int w, int h, int x, int baseline) {
    std::vector<u8> cov;
    if (!cardFont().ready) return cov;
    cov.resize(size_t(w) * h);
    const float scale = stbtt_ScaleForMappingEmToPixels(&cardFont().info, float(em));
    eachLetter(utf8, scale, [&](int c, float pen) {
        const float at = float(x) + pen, whole = std::floor(at);
        int gw = 0, gh = 0, gx = 0, gy = 0;
        u8* glyph = stbtt_GetCodepointBitmapSubpixel(&cardFont().info, scale, scale, at - whole, 0.f, c, &gw, &gh, &gx, &gy);
        for (int j = 0; j < gh; j++)
            for (int i = 0; i < gw; i++) {
                const int px = int(whole) + gx + i, py = baseline + gy + j;
                if (px < 0 || py < 0 || px >= w || py >= h) continue;
                u8& o = cov[size_t(py) * w + px];
                o = std::max(o, glyph[size_t(j) * gw + i]);
            }
        stbtt_FreeBitmap(glyph, nullptr);
    });
    return cov;
}

bool drawPtName(std::vector<u8>& out, u32 W, u32 H, const CardShape& c, const char* utf8) {
    if (!cardFont().ready || !*utf8) return false;
    int em = std::max(8, int(std::lround((c.base - c.y0 + 1) * int(kScale) / 0.716f)));
    const auto width = [&] {
        return eachLetter(utf8, stbtt_ScaleForMappingEmToPixels(&cardFont().info, float(em)), [](int, float) {});
    };
    if (const float wide = width(); wide > float(W - 8)) em = std::max(8, int(float(em) * float(W - 8) / wide));
    const float cx = float(c.x0 + c.x1 + 1) * 0.5f * float(kScale), wide = width();
    const int left = std::clamp(int(std::lround(cx - wide * 0.5f)), 0, std::max(0, int(float(W) - wide)));
    const std::vector<u8> name = textCoverage(utf8, em, int(W), int(H), left, (c.base + 1) * int(kScale));
    const u32 clearTo = std::min(H, u32(std::max(0, (c.line - 1) * int(kScale))));
    for (size_t i = 0; i < size_t(clearTo) * W; i++) {
        u8* o = &out[i * 4];
        o[0] = o[1] = o[2] = o[3] = name[i];
    }
    return true;
}
#endif

// which English name the game's card shows: each candidate drawn at the card's cap height, its ink box against the
// card's (width within 6%), then the two inks overlaid (intersection over union); the best above 0.55, else none
const CardName* recogniseCard(const std::vector<u8>& rgba, u32 w, u32 h, const CardShape& c) {
    const int cap = c.base - c.y0 + 1;
    if (cap < 4) return nullptr;
    const int em = std::max(4, int(std::lround(cap / 0.716f)));
    const int boxW = c.x1 - c.x0 + 1;
    const CardName* best = nullptr;
    float bestScore = 0.55f;
    for (const auto& n : kCardNames) {
        const std::vector<u8> cov = textCoverage(n.en, em, int(w), int(h), 2, c.base + 1);
        if (cov.empty()) continue;
        int x0 = int(w), x1 = -1, y0 = int(h);
        for (u32 y = 0; y < h; y++)
            for (u32 x = 0; x < w; x++)
                if (cov[size_t(y) * w + x] > 64)
                    x0 = std::min(x0, int(x)), x1 = std::max(x1, int(x)), y0 = std::min(y0, int(y));
        if (x1 < 0 || std::abs((x1 - x0 + 1) - boxW) > boxW * 6 / 100 + 2) continue;
        // overlaid: the candidate shifted onto the card's box (left edges, the same baseline)
        int inter = 0, uni = 0;
        for (int y = c.y0 - 2; y <= std::min(int(h) - 1, c.line - 2); y++) {
            if (y < 0) continue;
            for (int x = c.x0; x <= c.x1; x++) {
                const int sx = x - c.x0 + x0;
                const bool a = rgba[(size_t(y) * w + x) * 4 + 3] > 64;
                const bool b = sx >= 0 && sx < int(w) && cov[size_t(y) * w + sx] > 64;
                inter += a && b;
                uni += a || b;
            }
        }
        const float score = uni ? float(inter) / float(uni) : 0.f;
        if (score > bestScore) bestScore = score, best = &n;
    }
    if (best) logf("gfx", "area name card read as \"%s\" (match %.2f)", best->en, double(bestScore));
    return best;
}

// a card waiting for its stage (one at a time: the game shows one)
struct PtPending {
    std::string name, stage;
    std::vector<u8> native;
    u64 t0 = 0;
    bool active = false;
} s_ptPending;

void note(Kind& k, bool on, u32 fmt, u32 w, u32 h, const u8* data, u32 bytes) {
    if (fmt != 0 || w != k.w || h != k.h || !data || bytes < k.w * k.h / 2) return;
    if (!on) {
        if (!k.lines.empty()) dropAll(k);  // (switched off: the replacements go)
        return;
    }
    const std::string name = gfx::texdump::name(fmt, w, h, false, data, nullptr, 0);
    for (const auto& l : k.lines)
        if (l.name == name) return;  // (already enlarged)
    std::vector<u8> rgba;
    if (!gfx::texdump::decodeRgba(fmt, w, h, data, 0, nullptr, 0, rgba)) return;
    const auto key = aurora::texture::parse_replacement_filename(name + ".png");
    if (!key) return;
    Line l;
    l.name = name;
    bool ptCard = false;
    if (&k == &s_areas && ptCardsOn()) {
        const CardShape c = cardShape(rgba, w, h);
        if (c.line >= 0) {
            ptCard = true;
            const CardName* known = recogniseCard(rgba, w, h, c);
            for (u32 y = u32(c.line) + 2; y < h; y++)  // the Japanese name: gone
                memset(&rgba[size_t(y) * w * 4], 0, size_t(w) * 4);
            if (known) {
                enlarge(rgba, w, h, l.rgba);
                drawPtName(l.rgba, w * kScale, h * kScale, c, localName(*known));
                logf("gfx", "area name card %s: %s (in PT-BR, without the Japanese)", name.c_str(), known->en);
            } else {
                s_ptPending = {name, currentStage(), rgba, SDL_GetTicks(), true};
                for (u32 y = 0; y + 1 < u32(c.line); y++)  // the English name: until the stage is known
                    memset(&rgba[size_t(y) * w * 4], 0, size_t(w) * 4);
                logf("gfx", "area name card %s (the game's own, not recognised): PT-BR once the stage is known",
                     name.c_str());
            }
        }
    }
    if (l.rgba.empty()) enlarge(rgba, w, h, l.rgba);
    k.lines.push_back(std::move(l));
    Line& n = k.lines.back();
    aurora::texture::RawTextureReplacement r{.bytes = {n.rgba.data(), n.rgba.size()},
                                             .width = w * kScale,
                                             .height = h * kScale,
                                             .mipCount = 1,
                                             .gxFormat = GX_TF_RGBA8_PC,
                                             .label = k.label};
    // (a PT-BR card: above the packs - their English art would win)
    n.reg = aurora::texture::register_replacement(*key, r, {.priority = ptCard ? 10 : k.priority});
    static u32 logs = 0;
    if (logs < 6 && ++logs) logf("gfx", "%s: %s enlarged to %ux%u", k.label, name.c_str(), w * kScale, h * kScale);
    while (k.lines.size() > kKeep) {
        aurora::texture::unregister_replacement(k.lines.front().reg);
        k.lines.pop_front();
    }
}

// The Brazilian Portuguese translation's area name cards (its stage.dat): a 536x168
// RGB5A3 picture per area - the name and a line under it - where the game's own card is a 576x64 one (the English
// name, a line, the Japanese name); the game sizes a card by its picture, so the Portuguese names came out more than
// twice as big as the English ones (Heliponto 490 pixels wide at 1280x960, Heliport 225). Each is redrawn here at 4x
// with its content at kCardScale around the middle of its line, so the name is as tall as the English one and sits
// where it does; Catmull-Rom (separable), premultiplied alpha. In every texture setting.
constexpr float kCardScale = 0.48f;
Kind s_cards{536, 168, -10, "area name card (PT-BR)", {}};

void cardNote(const u8* data, u32 bytes) {
    Kind& k = s_cards;
    const u32 w = k.w, h = k.h;
    if (!data || bytes < w * h * 2) return;
    const std::string name = gfx::texdump::name(3, w, h, false, data, nullptr, 0);
    for (const auto& l : k.lines)
        if (l.name == name) return;
    std::vector<u8> rgba;
    if (!gfx::texdump::decodeRgba(3, w, h, data, 0, nullptr, 0, rgba)) return;
    // its ink: the name over the line (the lowest row)
    int x0 = int(w), x1 = -1, y1 = -1;
    for (u32 y = 0; y < h; y++)
        for (u32 x = 0; x < w; x++)
            if (rgba[(size_t(y) * w + x) * 4 + 3] > 16) {
                x0 = std::min(x0, int(x));
                x1 = std::max(x1, int(x));
                y1 = std::max(y1, int(y));
            }
    if (x1 < 0) return;  // (an empty card: the game draws into it later)
    const auto key = aurora::texture::parse_replacement_filename(name + ".png");
    if (!key) return;
    const float ax = float(x0 + x1 + 1) * 0.5f, ay = float(y1) + 0.5f;
    // premultiplied
    std::vector<float> src(size_t(w) * h * 4);
    for (size_t i = 0; i < size_t(w) * h; i++) {
        const float a = float(rgba[i * 4 + 3]) / 255.f;
        for (int c = 0; c < 3; c++) src[i * 4 + c] = float(rgba[i * 4 + c]) / 255.f * a;
        src[i * 4 + 3] = a;
    }
    const u32 W = w * kScale, H = h * kScale;
    auto tap = [](float s, int n, int idx[4], float wt[4]) {  // Catmull-Rom weights at s (texel centres at i + 0.5)
        const float p = s - 0.5f;
        const int i1 = int(std::floor(p));
        const float t = p - float(i1);
        const float t2 = t * t, t3 = t2 * t;
        wt[0] = 0.5f * (-t3 + 2.f * t2 - t);
        wt[1] = 0.5f * (3.f * t3 - 5.f * t2 + 2.f);
        wt[2] = 0.5f * (-3.f * t3 + 4.f * t2 + t);
        wt[3] = 0.5f * (t3 - t2);
        for (int q = 0; q < 4; q++) {
            idx[q] = i1 - 1 + q;
            if (idx[q] < 0 || idx[q] >= n) wt[q] = 0.f, idx[q] = 0;  // (outside: clear)
        }
    };
    // horizontal: W x h
    std::vector<float> rows(size_t(W) * h * 4, 0.f);
    for (u32 X = 0; X < W; X++) {
        const float sx = ax + ((float(X) + 0.5f) / float(kScale) - ax) / kCardScale;
        int idx[4];
        float wt[4];
        tap(sx, int(w), idx, wt);
        for (u32 y = 0; y < h; y++)
            for (int c = 0; c < 4; c++) {
                float v = 0.f;
                for (int q = 0; q < 4; q++) v += wt[q] * src[(size_t(y) * w + size_t(idx[q])) * 4 + c];
                rows[(size_t(y) * W + X) * 4 + c] = v;
            }
    }
    // vertical: W x H, unpremultiplied
    Line l;
    l.name = name;
    l.rgba.assign(size_t(W) * H * 4, 0);
    for (u32 Y = 0; Y < H; Y++) {
        const float sy = ay + ((float(Y) + 0.5f) / float(kScale) - ay) / kCardScale;
        int idx[4];
        float wt[4];
        tap(sy, int(h), idx, wt);
        if (wt[0] == 0.f && wt[1] == 0.f && wt[2] == 0.f && wt[3] == 0.f) continue;
        for (u32 X = 0; X < W; X++) {
            float v[4] = {};
            for (int q = 0; q < 4; q++)
                for (int c = 0; c < 4; c++) v[c] += wt[q] * rows[(size_t(idx[q]) * W + X) * 4 + c];
            const float a = std::clamp(v[3], 0.f, 1.f);
            u8* o = &l.rgba[(size_t(Y) * W + X) * 4];
            for (int c = 0; c < 3; c++) o[c] = u8(std::lround(a > 0.f ? std::clamp(v[c] / a, 0.f, 1.f) * 255.f : 0.f));
            o[3] = u8(std::lround(a * 255.f));
        }
    }
    k.lines.push_back(std::move(l));
    Line& n = k.lines.back();
    aurora::texture::RawTextureReplacement r{.bytes = {n.rgba.data(), n.rgba.size()},
                                             .width = W,
                                             .height = H,
                                             .mipCount = 1,
                                             .gxFormat = GX_TF_RGBA8_PC,
                                             .label = k.label};
    n.reg = aurora::texture::register_replacement(*key, r, {.priority = k.priority});
    static u32 logs = 0;
    if (logs < 12 && ++logs)
        logf("gfx", "%s: %s redrawn at %.0f%% (ink %d..%d, line at row %d)", k.label, name.c_str(),
             double(kCardScale * 100.f), x0, x1, y1);
    while (k.lines.size() > kKeep) {
        aurora::texture::unregister_replacement(k.lines.front().reg);
        k.lines.pop_front();
    }
}

// (live Codec) the codec's faces (104x178) and their mouth and eye overlays
// (68x68) have no art in the HD packs (the 2.1 pack: none of that size): with the texture packs on (custom_textures),
// each one the game binds is enlarged 4x here - Catmull-Rom on premultiplied colour, separable - and registered as its
// replacement (416x712, 272x272), below any pack's art. Off: the game's own pixels. MGSTT_CODEC_FACES_4K=0: never.
Kind s_faces{104, 178, -10, "codec face 4x", {}};
Kind s_overlays{0, 0, -10, "codec overlay 4x", {}};  // (the mouths and eyes: their sizes go with the face)

// the strip's pieces too - the meter, PTT, the digits, the
// panel's labels (C4 / C8 with their palette, or CMPR) - 4x the same way, their alpha's edges firmed up as our HD
// subtitles' (the lettering stays sharp); the HD pack's own art for any of them wins (higher priority)
Kind s_panel{0, 0, -10, "codec panel 4x", {}};

void enlargeRgba(const std::vector<u8>& src, u32 w, u32 h, std::vector<u8>& out, bool firm = false);
void enlargeRgbaImpl(const std::vector<u8>& src, u32 w, u32 h, std::vector<u8>& out);
void enlargeRgba(const std::vector<u8>& src, u32 w, u32 h, std::vector<u8>& out, bool firm) {
    enlargeRgbaImpl(src, w, h, out);
    if (!firm) return;
    const float e0 = 0.18f, e1 = 0.82f;
    for (size_t i = 3; i < out.size(); i += 4) {
        const float c = float(out[i]) / 255.f;
        const float s = std::clamp((c - e0) / (e1 - e0), 0.f, 1.f);
        out[i] = u8(std::lround(s * s * (3.f - 2.f * s) * 255.f));
    }
}
void enlargeRgbaImpl(const std::vector<u8>& src, u32 w, u32 h, std::vector<u8>& out) {
    const u32 W = w * kScale, H = h * kScale;
    std::vector<float> pm(size_t(w) * h * 4);
    for (size_t i = 0; i < size_t(w) * h; i++) {
        const float a = float(src[i * 4 + 3]) / 255.f;
        for (int c = 0; c < 3; c++) pm[i * 4 + c] = float(src[i * 4 + c]) / 255.f * a;
        pm[i * 4 + 3] = a;
    }
    std::vector<float> rows(size_t(W) * h * 4);
    for (u32 x = 0; x < W; x++) {
        const float sx = (float(x) + 0.5f) / float(kScale) - 0.5f;
        const int x1 = int(std::floor(sx));
        const float t = sx - float(x1);
        int xs[4];
        for (int k = 0; k < 4; k++) xs[k] = std::clamp(x1 - 1 + k, 0, int(w) - 1);
        for (u32 y = 0; y < h; y++) {
            const float* r = &pm[size_t(y) * w * 4];
            for (int c = 0; c < 4; c++)
                rows[(size_t(y) * W + x) * 4 + c] =
                    cubic(r[xs[0] * 4 + c], r[xs[1] * 4 + c], r[xs[2] * 4 + c], r[xs[3] * 4 + c], t);
        }
    }
    out.assign(size_t(W) * H * 4, 0);
    for (u32 y = 0; y < H; y++) {
        const float sy = (float(y) + 0.5f) / float(kScale) - 0.5f;
        const int y1 = int(std::floor(sy));
        const float t = sy - float(y1);
        const float* r[4];
        for (int k = 0; k < 4; k++) r[k] = &rows[size_t(std::clamp(y1 - 1 + k, 0, int(h) - 1)) * W * 4];
        u8* o = &out[size_t(y) * W * 4];
        for (u32 x = 0; x < W; x++, o += 4) {
            float v[4];
            for (int c = 0; c < 4; c++)
                v[c] =
                    std::clamp(cubic(r[0][x * 4 + c], r[1][x * 4 + c], r[2][x * 4 + c], r[3][x * 4 + c], t), 0.f, 1.f);
            const float a = v[3];
            for (int c = 0; c < 3; c++) o[c] = u8(std::lround(a > 0.f ? std::min(1.f, v[c] / a) * 255.f : 0.f));
            o[3] = u8(std::lround(a * 255.f));
        }
    }
}

void faceNote(Kind& k, bool on, u32 fmt, u32 w, u32 h, const u8* data, u32 tlutFmt = 0, const u8* tlut = nullptr,
              u32 tlutEntries = 0) {
    if (!on) {
        if (!k.lines.empty()) dropAll(k);
        return;
    }
    const std::string name = gfx::texdump::name(fmt, w, h, false, data, tlut, tlutEntries);
    for (const auto& l : k.lines)
        if (l.name == name) return;
    std::vector<u8> rgba;
    if (!gfx::texdump::decodeRgba(fmt, w, h, data, tlutFmt, tlut, tlutEntries, rgba)) return;
    const auto key = aurora::texture::parse_replacement_filename(name + ".png");
    if (!key) return;
    Line l;
    l.name = name;
    enlargeRgba(rgba, w, h, l.rgba, &k == &s_panel);
    k.lines.push_back(std::move(l));
    Line& n = k.lines.back();
    aurora::texture::RawTextureReplacement r{.bytes = {n.rgba.data(), n.rgba.size()},
                                             .width = w * kScale,
                                             .height = h * kScale,
                                             .mipCount = 1,
                                             .gxFormat = GX_TF_RGBA8_PC,
                                             .label = k.label};
    n.reg = aurora::texture::register_replacement(*key, r, {.priority = k.priority});
    static u32 logs = 0;
    if (logs < 4 && ++logs) logf("gfx", "%s: %s enlarged to %ux%u", k.label, name.c_str(), w * kScale, h * kScale);
    while (k.lines.size() > kKeep) {
        aurora::texture::unregister_replacement(k.lines.front().reg);
        k.lines.pop_front();
    }
}

}  // namespace

namespace gfx {
void codecPanelNoteTexture(u32 fmt, u32 w, u32 h, const u8* data, u32 tlutFmt, const u8* tlut, u32 entries) {
    static const bool allowed = !(rt::envGet("MGSTT_CODEC_FACES_4K") && rt::envGet("MGSTT_CODEC_FACES_4K")[0] == '0');
    if (!data || !codecShown()) return;
    if ((fmt == 8 || fmt == 9) && !tlut) return;
    faceNote(s_panel, allowed && settings::get().customTextures, fmt, w, h, data, tlutFmt, tlut, entries);
}
void codecFaceNoteTexture(u32 fmt, u32 w, u32 h, const u8* data, u32 bytes) {
    static const bool allowed = !(rt::envGet("MGSTT_CODEC_FACES_4K") && rt::envGet("MGSTT_CODEC_FACES_4K")[0] == '0');
    if (fmt != 14 || !data || bytes < ((w + 7) / 8) * ((h + 7) / 8) * 32) return;
    const bool on = allowed && settings::get().customTextures;
    if (w == 104 && h == 178) faceNote(s_faces, on, fmt, w, h, data);
    else if (w >= 16 && w < 104 && h >= 16 && h < 120 && codecShown())
        faceNote(s_overlays, on, fmt, w, h, data);  // (any size: 68x68, Otacon's 62x36...)
}
// the live call's words get our subtitles' box (codec_hud.cpp)
void subtitlesCaptionBox(ImDrawList* draw, const float (&x)[4], const float (&y)[4], u8 alpha) {
    captionBox(draw, x, y, alpha);
}

void subtitlesUpscaleMask(const std::vector<u8>& native, u32 width, u32 height, std::vector<u8>& result) {
    enlarge(native, width, height, result);
}

void subtitlesNoteTexture(u32 fmt, u32 w, u32 h, const u8* data, u32 bytes) {
    if (s_ptPending.active) {  // (the PT-BR card waiting for its stage)
        const std::string now = currentStage();
        const u64 age = SDL_GetTicks() - s_ptPending.t0;
        if (now != s_ptPending.stage || age > 1500) {
            s_ptPending.active = false;
            const u32 cw = s_areas.w, ch = s_areas.h;
            const CardShape c = cardShape(s_ptPending.native, cw, ch);
            const char* pt = ptAreaName(now);
            std::vector<u8> rgba = s_ptPending.native;
            for (u32 y = u32(c.line) + 2; y < ch; y++) memset(&rgba[size_t(y) * cw * 4], 0, size_t(cw) * 4);
            for (auto it = s_areas.lines.begin(); it != s_areas.lines.end(); ++it) {
                if (it->name != s_ptPending.name) continue;
                std::vector<u8> out;
                enlarge(rgba, cw, ch, out);
                const bool named = pt && drawPtName(out, cw * kScale, ch * kScale, c, pt);
                const auto key = aurora::texture::parse_replacement_filename(it->name + ".png");
                if (!key) break;
                aurora::texture::unregister_replacement(it->reg);
                it->rgba = std::move(out);
                aurora::texture::RawTextureReplacement r{.bytes = {it->rgba.data(), it->rgba.size()},
                                                         .width = cw * kScale,
                                                         .height = ch * kScale,
                                                         .mipCount = 1,
                                                         .gxFormat = GX_TF_RGBA8_PC,
                                                         .label = s_areas.label};
                it->reg = aurora::texture::register_replacement(*key, r, {.priority = 10});
                logf("gfx", "area name card %s: %s (stage %s, after %llu ms)", it->name.c_str(),
                     named ? pt : "its English name, without the Japanese", now.c_str(), (unsigned long long)age);
                break;
            }
        }
    }
    if (fmt == 3 && w == s_cards.w && h == s_cards.h) cardNote(data, bytes);
    else if (w == s_areas.w && h == s_areas.h)
        note(s_areas, settings::get().customTextures || ptCardsOn(), fmt, w, h, data, bytes);
}

bool subtitlesSubmit(const u8* data, float x, float y, float w, float h, u8 fade) {
    const auto& settings = settings::get();
    // (centered cutscenes: subtitlesDraw fits them in the lower bar)
    if (!settings.subtitlesVisible) {
        s_caption.pending = false;
        return true;
    }
    const u64 hash = XXH64(data, kCaptionBytes, 0);
    const std::array quad{x, y, w, h};
    const bool hd = settings.subtitles == 1;
    const int scale = settings.subtitleScale;
    if (s_caption.hash != hash || s_caption.quad != quad || s_caption.scale != scale || s_caption.hd != hd) {
        s_caption.hash = hash;
        s_caption.quad = quad;
        s_caption.scale = scale;
        s_caption.hd = hd;
        std::vector<u8> decoded;
        s_caption.valid = false;
        s_caption.pending = false;
        if (!texdump::decodeRgba(0, kCaptionWidth, kCaptionHeight, data, 0, nullptr, 0, decoded)) return false;
        std::array<u32, kCaptionWidth * kCaptionHeight> native;
        for (size_t i = 0; i < native.size(); ++i) native[i] = u32(decoded[i * 4 + 3]) << 24;
        using namespace pal_caption;
        static std::array<u32, MGS_CAPTION_W * MGS_CAPTION_H> bitmap;
        auto& layout = s_caption.layout;
        s_caption.valid = mgs_caption_native_layout(native.data(), kCaptionWidth, kCaptionHeight, scale, x, y, w,
                                                         h, bitmap.data(), bitmap.size(), &layout) != 0;
        if (s_caption.valid && layout.words) {
            // A transparent texel on each edge preserves the same filtering at the ink boundary.
            const u32 width = layout.width + 2, height = layout.height + 2;
            std::vector<u8> rgba(size_t(width) * height * 4, 255);
            for (u32 row = 0; row < height; ++row) {
                for (u32 col = 0; col < width; ++col) {
                    const bool edge = row == 0 || col == 0 || row == height - 1 || col == width - 1;
                    rgba[(size_t(row) * width + col) * 4 + 3] =
                        edge ? 0 : u8(bitmap[(row - 1) * MGS_CAPTION_W + col - 1] >> 24);
                }
            }
            const u32 upscale = hd ? kScale : 1;
            if (hd) {
                std::vector<u8> enlarged;
                enlarge(rgba, width, height, enlarged);
                for (size_t i = 0; i < enlarged.size(); i += 4) enlarged[i] = enlarged[i + 1] = enlarged[i + 2] = 255;
                rgba = std::move(enlarged);
            }
            if (!s_caption.texture) {
                const std::vector<u8> empty(size_t(kAtlasWidth) * kAtlasHeight * 4);
                s_caption.texture = aurora_imgui_add_texture(kAtlasWidth, kAtlasHeight, empty.data());
            }
            if (s_caption.texture)
                aurora_imgui_update_texture_rect(s_caption.texture, 0, 0, width * upscale, height * upscale,
                                                 rgba.data(), width * upscale * 4);
            const float u = float(upscale) / kAtlasWidth, v = float(upscale) / kAtlasHeight;
            s_caption.uvStart = {u, v};
            s_caption.uvEnd = {u * (width - 1), v * (height - 1)};
            s_caption.valid = s_caption.texture != 0;
            static const bool trace = envFlag("MGSTT_CAPTION_LAYOUT_TRACE");
            if (trace)
                logf("gfx",
                     "PAL caption layout: x=%.3f y=%.3f %.3fx%.3f bitmap=%ux%u scale=%d colour=%d box=%d fade=%u",
                     layout.x, layout.y, layout.w, layout.h, layout.width, layout.height, scale,
                     settings.subtitleColour, settings.subtitleBoxOpacity, fade);
        }
    }
    s_caption.pending = s_caption.valid && s_caption.layout.words && fade;
    s_caption.fade = fade;
    return s_caption.valid;
}

static bool s_captionShown = false;  // (in the last picture)
void subtitlesAgain() { s_caption.pending |= s_captionShown; }  // (gx_frames.cpp wheelPicture: that picture again)
void subtitlesDraw() {
    s_captionShown = s_caption.pending;
    if (!std::exchange(s_caption.pending, false)) return;
    const auto& settings = settings::get();
    const ImVec2 window = ImGui::GetIO().DisplaySize;
    if (window.x <= 0 || window.y <= 0) return;
    const float aspect = settings::aspectValue(settings.aspect);
    const float displayAspect = std::min(aspect > 0 ? aspect : window.x / window.y, settings::kMaxAspect);
    const float width = std::min(window.x, window.y * displayAspect);
    const float height = std::min(window.y, window.x / displayAspect);
    const float sx = width / 512.f, sy = height / 448.f;
    const auto px = [&](float x) { return (window.x - width) * 0.5f + x * sx; };
    const auto py = [&](float y) { return (window.y - height) * 0.5f + y * sy; };
    auto p = s_caption.layout;
    if (settings.centerCutscenes && AuroraCinematicsCentered()) {
        // the picture centered between equal bars: the caption fitted in the lower one, its box inside it
        const float bar = std::clamp(AuroraCinematicsBarHeight(), 0.f, 0.3f) * 448.f;
        if (bar > 12.f && p.h > 0.f) {
            const float k = std::clamp((bar - 22.f) / p.h, 0.45f, 1.f), cx = p.x + p.w * 0.5f;
            p.w *= k, p.h *= k;
            p.x = cx - p.w * 0.5f, p.y = 448.f - bar * 0.5f - p.h * 0.5f;
        }
    }
    const ImVec2 start{px(p.x), py(p.y)}, end{px(p.x + p.w), py(p.y + p.h)};
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float x[] = {px(p.x - 12.f), px(p.x - 7.f), px(p.x + p.w + 7.f), px(p.x + p.w + 12.f)};
    const float y[] = {py(p.y - 10.f), py(p.y - 5.f), py(p.y + p.h + 5.f), py(p.y + p.h + 10.f)};
    const u8 alpha = s_caption.fade;
    captionBox(draw, x, y, u8((alpha * settings.subtitleBoxOpacity + 50) / 100));
    const ImU32 ink = settings.subtitleColour ? IM_COL32(243, 215, 121, alpha) : IM_COL32(245, 245, 240, alpha);
    const ImVec2 uv0 = s_caption.uvStart, uv1 = s_caption.uvEnd;
    draw->AddImage(s_caption.texture, {start.x + .8f * sx, start.y + .8f * sy}, {end.x + .8f * sx, end.y + .8f * sy},
                   uv0, uv1, IM_COL32(0, 0, 0, (alpha * 7 + 5) / 10));
    draw->AddImage(s_caption.texture, start, end, uv0, uv1, ink);
}

}  // namespace gfx
}  // namespace rt
