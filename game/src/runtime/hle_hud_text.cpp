// The game module: the Options screen's PC SETTINGS and the HUD's words in the chosen language.
#include "../../config/addresses.h"
#include "hle_game_internal.h"
#include "scene_sound.h"

namespace rt {

// --- The Options screen's PC SETTINGS -----------------------------------------------------------------
// The Options screen's SCREEN ADJUSTMENT (row 9: the
// picture's place on a TV, nothing on a PC) is PC SETTINGS: its label is drawn so (gfx/menu_labels.cpp), A on
// it opens this port's menu instead of the game's adjustment screen, and its help line is ours.
// OptionsUpdate (the Options actor r3: +0x100 the cursor's row 0-11, +0x44 what A last chose; returns 3 for A
// on row 9, the act function then starts the adjustment screen); OptionsHelp (the actor r3: the help line of
// the cursor's row, message 17 for row 9, through MsgGet); MsgGet (message table id r3, index r4: the text).
namespace hle {
int s_optHelpRow = -1;  // the row OptionsHelp makes the help line of (-1: not in it)
constexpr u32 kOptHelpBuf = addr::kFreeText;  // (codes.cpp leaves 0x80002F00-0x80003000 to it)

// The game's text: ASCII, a letter past it as 0x1F and its Mac Roman code - 0x7F (PT-BR's "instala\x1f\x0e\x1f\x0co":
// instalação)
const unsigned short kMacRoman[128] = {
    0xC4,   0xC5,   0xC7,   0xC9,   0xD1,   0xD6,   0xDC,   0xE1,   0xE0,   0xE2,   0xE4, 0xE3,   0xE5,
    0xE7,   0xE9,   0xE8,   0xEA,   0xEB,   0xED,   0xEC,   0xEE,   0xEF,   0xF1,   0xF3, 0xF2,   0xF4,
    0xF6,   0xF5,   0xFA,   0xF9,   0xFB,   0xFC,   0x2020, 0xB0,   0xA2,   0xA3,   0xA7, 0x2022, 0xB6,
    0xDF,   0xAE,   0xA9,   0x2122, 0xB4,   0xA8,   0x2260, 0xC6,   0xD8,   0x221E, 0xB1, 0x2264, 0x2265,
    0xA5,   0xB5,   0x2202, 0x2211, 0x220F, 0x3C0,  0x222B, 0xAA,   0xBA,   0x3A9,  0xE6, 0xF8,   0xBF,
    0xA1,   0xAC,   0x221A, 0x192,  0x2248, 0x2206, 0xAB,   0xBB,   0x2026, 0xA0,   0xC0, 0xC3,   0xD5,
    0x152,  0x153,  0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0xF7,   0x25CA, 0xFF, 0x178,  0x2044,
    0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02, 0x2021, 0xB7,   0x201A, 0x201E, 0x2030, 0xC2, 0xCA,   0xC1,
    0xCB,   0xC8,   0xCD,   0xCE,   0xCF,   0xCC,   0xD3,   0xD4,   0xF8FF, 0xD2,   0xDA, 0xDB,   0xD9,
    0x131,  0x2C6,  0x2DC,  0xAF,   0x2D8,  0x2D9,  0x2DA,  0xB8,   0x2DD,  0x2DB,  0x2C7};

void putUtf8(std::string& o, unsigned cp) {
    if (cp < 0x80) o += char(cp);
    else if (cp < 0x800) o += char(0xC0 | (cp >> 6)), o += char(0x80 | (cp & 0x3F));
    else o += char(0xE0 | (cp >> 12)), o += char(0x80 | ((cp >> 6) & 0x3F)), o += char(0x80 | (cp & 0x3F));
}
std::string gameToUtf8(const std::string& g) {
    std::string o;
    for (size_t i = 0; i < g.size(); i++) {
        const u8 b = u8(g[i]);
        if (b == 0x1F && i + 1 < g.size() && u8(g[i + 1]) >= 1 && u8(g[i + 1]) <= 0x80)
            putUtf8(o, kMacRoman[u8(g[++i]) - 1]);
        else o += char(b);
    }
    return o;
}
std::string utf8ToGame(const std::string& u) {
    std::string o;
    for (size_t i = 0; i < u.size();) {
        unsigned cp = u8(u[i++]);
        int more = cp >= 0xF0 ? 3 : cp >= 0xE0 ? 2 : cp >= 0xC0 ? 1 : 0;
        if (more) cp &= 0x3F >> more;
        while (more-- && i < u.size() && (u8(u[i]) & 0xC0) == 0x80) cp = (cp << 6) | (u8(u[i++]) & 0x3F);
        if (cp < 0x80) {
            o += char(cp);
            continue;
        }
        int m = -1;
        for (int k = 0; k < 128; k++)
            if (kMacRoman[k] == cp) m = k;
        if (m >= 0) o += char(0x1F), o += char(m + 1);
        else o += '?';
    }
    return o;
}

// --- The HUD's words in the language -------------------------------------------------------------
// a requirement. The weapon and
// item names of the equip boxes and the item window, the pick-up lines ("SOCOM BULLET x 12", "RATION  FULL", "GET SOCOM
// FIRST"), LIFE and GRIP Lv1-3 are the game module's own English (shared/mgso_pal.rel, data section 5) in every language
// of the European disc - the translations on the disc only change its stage, demo and codec data. The names come
// through two pointer tables (section 5 +0x1874: 22 weapons, +0x1A20: 43 items, "None" and "" first); the code reads the
// other lines straight (lis/addi), so those are rewritten where they are, in the room they have. On link
// (hle_OSLink) and on a language change: the original bytes back, then for FR/DE/IT/ES/PT-BR every name written again
// into the two name pools (the language's or, without one, the English) and the tables pointed at them, and the lines
// that fit put in place; English, Japanese and Korean keep the game's. Plain capitals (the HUD's font has no accents). MGSTT_HUD_WORDS=0: the game's words.
// (the HUD's font has no accented letters - "LENÇO" came out "LEN  O") the HUD gets plain capitals:
// the accent dropped, German's umlauts as AE / OE / UE
std::string hudPlain(const std::string& u);
bool s_hudAccentWidths = false;  // (hudAccentWidths below)
std::string hudAscii(const std::string& u) {
    // the exact 320x42 atlas is registered by mods.cpp in native or HD resolution.
    static const char* const kAccent[][2] = {{"Á", "`"}, {"Â", "{"}, {"Ã", "|"}, {"Ç", "}"}, {"É", "~"},
                                             {"Ñ", "["}, {"Ó", "]"}, {"Í", "^"}, {"Ú", "@"}, {"Ê", "#"},
                                             {"Õ", "$"}, {"À", "&"}, {"Ô", ";"}};
    std::string a = u;
    // at the native resolution the
    // accent slots keep the punctuation glyphs' narrow widths: the plain letters there (RACAO). MGSTT_HUD_ACCENT_NATIVE=1: as before.
    static const bool accentNative = envFlag("MGSTT_HUD_ACCENT_NATIVE");
    if (mods::hudAccentsReady() && settings::languageNow() == "pt-br" &&
        (accentNative || s_hudAccentWidths || settings::get().resolution != settings::Resolution::X1))
        for (auto& m : kAccent)
            for (size_t at; (at = a.find(m[0])) != std::string::npos;) a.replace(at, strlen(m[0]), m[1]);
    return hudPlain(a);
}
std::string hudPlain(const std::string& u) {
    static const char* const kMap[][2] = {{"Ä", "AE"}, {"Ö", "OE"}, {"Ü", "UE"}, {"ß", "SS"}, {"À", "A"}, {"Á", "A"},
                                          {"Â", "A"},  {"Ã", "A"},  {"Ç", "C"},  {"È", "E"},  {"É", "E"}, {"Ê", "E"},
                                          {"Í", "I"},  {"Î", "I"},  {"Ñ", "N"},  {"Ó", "O"},  {"Ô", "O"}, {"Õ", "O"},
                                          {"Ú", "U"},  {"Û", "U"},  {"Ò", "O"},  {"Ì", "I"},  {"Ù", "U"}};
    std::string o = u;
    for (auto& m : kMap)
        for (size_t at; (at = o.find(m[0])) != std::string::npos;) o.replace(at, strlen(m[0]), m[1]);
    std::string out;
    for (char c : o) out += (u8(c) < 0x80 ? c : '?');
    return out;
}
struct HudWord {
    const char* en;
    const char* tr[5];  // fr, de, it, es, pt-br
};
const HudWord kHudNames[] = {
    {"CHAFF.G", {"G.CHAFF", "CHAFF-G", "G.CHAFF", "G.CHAFF", "G.CHAFF"}},
    {"STUN.G", {"G.ASSOM.", "BLEND-G", "G.STORD.", "G.ATURD.", "G.ATORD."}},
    {"MAGAZINE", {"CHARGEUR", "MAGAZIN", "CARICAT.", "CARGADOR", "PENTE"}},
    {"GRENADE", {"GRENADE", "GRANATE", "GRANATA", "GRANADA", "GRANADA"}},
    {"BOOK", {"LIVRE", "BUCH", "LIBRO", "LIBRO", "LIVRO"}},
    {"RATION", {"RATION", "RATION", "RAZIONE", "RACIÓN", "RAÇÃO"}},
    {"SCOPE", {"JUMELLES", "FERNGLAS", "BINOCOLO", "PRISMÁT.", "BINÓCULO"}},
    {"MEDICINE", {"MÉDICAM.", "MEDIZIN", "MEDICINA", "MEDICINA", "REMÉDIO"}},
    {"BANDAGE", {"BANDAGE", "VERBAND", "BENDA", "VENDA", "BANDAGEM"}},
    {"B.ARMOR", {"GILET P.B", "SCHUTZW.", "GIUBBOT.", "CHALECO", "COLETE"}},
    {"STEALTH", {"FURTIF", "TARNUNG", "STEALTH", "SIGILO", "STEALTH"}},
    {"MINE.D", {"DÉT.MINES", "MINENSUCH", "RIL.MINE", "DET.MINAS", "DET.MINAS"}},
    {"GAS MASK", {"MASQ.GAZ", "GASMASKE", "MASCH.GAS", "MÁSC.GAS", "MÁSC.GÁS"}},
    {"N.V.G", {"VIS.NOCT.", "NACHTSICH", "VIS.NOTT.", "VIS.NOCT.", "VIS.NOT."}},
    {"THERM.G", {"LUN.THERM", "WAERMEBR", "OCC.TERM.", "GAF.TÉRM.", "ÓC.TÉRM."}},
    {"CAMERA", {"APPAREIL", "KAMERA", "FOTOCAM.", "CÁMARA", "CÂMERA"}},
    {"BOX 1", {"CARTON 1", "KARTON 1", "SCATOLA 1", "CAJA 1", "CAIXA 1"}},
    {"BOX 2", {"CARTON 2", "KARTON 2", "SCATOLA 2", "CAJA 2", "CAIXA 2"}},
    {"BOX 3", {"CARTON 3", "KARTON 3", "SCATOLA 3", "CAJA 3", "CAIXA 3"}},
    {"BOX 4", {"CARTON 4", "KARTON 4", "SCATOLA 4", "CAJA 4", "CAIXA 4"}},
    {"CIGS", {"CIGARET.", "ZIGARETT.", "SIGARETTE", "CIGARROS", "CIGARROS"}},
    {"CARD", {"CARTE", "KARTE", "TESSERA", "TARJETA", "CARTÃO"}},
    {"ROPE", {"CORDE", "SEIL", "CORDA", "CUERDA", "CORDA"}},
    {"AP SENSR", {"CAPT.AP", "AP-SENSOR", "SENS.AP", "SENSOR AP", "SENSOR AP"}},
    {"TIME BOMB", {"BOMBE RET", "ZEITBOMBE", "BOMBA OR.", "BOMBA REL", "BOMBA REL"}},
    {"SCM.SUPR", {"SILENC.", "SCHALLD.", "SILENZ.", "SILENC.", "SILENC."}},
    {"DOG TAGS", {"PLAQUES", "MARKEN", "PIASTRINE", "PLACAS", "PLAQUETAS"}},
    {"MO DISC", {"DISQUE MO", "MO-DISK", "DISCO MO", "DISCO MO", "DISCO MO"}},
    {"HANDKER", {"MOUCHOIR", "TASCHENT.", "FAZZOL.", "PAÑUELO", "LENÇO"}},
    {"PAL KEY", {"CLÉ PAL", "PAL-SCHL.", "CHIAVE PAL", "LLAVE PAL", "CHAVE PAL"}},
};
struct HudLine {
    u32 off;  // section 5
    const char* en;
    const char* tr[5];
};
const HudLine kHudLines[] = {
    {0x1DBBC,
     "%s BULLET x %d\n",
     {"%s BALLES x %d\n", "%s KUGELN x %d\n", "%s COLPI x %d\n", "%s BALAS x %d\n", "%s BALAS x %d\n"}},
    {0x1DBCC, "%s  FULL\n", {"%s: MAX\n", "%s: MAX\n", "%s: MAX\n", "%s: MÁX\n", "%s: MÁX\n"}},
    {0x1DBD8,
     "%s BULLET  FULL\n",
     {"%s BALLES: MAX\n", "%s KUGELN: MAX\n", "%s COLPI: MAX\n", "%s BALAS: MÁX\n", "%s BALAS: MÁX\n"}},
    {0x1DBEC,
     "GET %s FIRST\n",
     {"PRENEZ %s AVANT\n", "ERST %s HOLEN\n", "PRENDI PRIMA %s\n", "COGE %s PRIMERO\n", "PEGUE %s ANTES\n"}},
    {0x09870, "LIFE", {"VIE", "LEBEN", "VITA", "VIDA", "VIDA"}},
    {0x26140, "LIFE", {"VIE", "LEBEN", "VITA", "VIDA", "VIDA"}},
    {0x09C64, "GRIP Lv3", {"PRISE Nv3", "GRIFF St3", "PRESA Lv3", "AGARRE N3", "PEGADA Nv3"}},
    {0x09C70, "GRIP Lv2", {"PRISE Nv2", "GRIFF St2", "PRESA Lv2", "AGARRE N2", "PEGADA Nv2"}},
    {0x260F8, "GRIP Lv3", {"PRISE Nv3", "GRIFF St3", "PRESA Lv3", "AGARRE N3", "PEGADA Nv3"}},
    {0x26104, "GRIP Lv2", {"PRISE Nv2", "GRIFF St2", "PRESA Lv2", "AGARRE N2", "PEGADA Nv2"}},
    {0x26148, "GRIP Lv1", {"PRISE Nv1", "GRIFF St1", "PRESA Lv1", "AGARRE N1", "PEGADA Nv1"}},
};
constexpr u32 kHudWeapTab = 0x1874, kHudWeapN = 22, kHudItemTab = 0x1A20, kHudItemN = 43;
// the names' room: their own (only the tables point there), then four of the module's allocation-failure messages (only
// ever printed to its debug output, never on screen: the names over them change nothing the player sees)
struct HudPool {
    u32 from, to;
    const char* was;  // (what must be there, else the pool is not used)
};
const HudPool kHudPools[] = {{0x1808, 0x1874, "SOCOM"},
                             {0x1924, 0x1A20, "RATION"},
                             {0x28FF0, 0x29060, "Allocation Error in CreateHuffmanList"},
                             {0x1D6B4, 0x1D6E8, "Cannot make OBJS(maybe no memory) : NewPutElevator"},
                             {0x1D9F4, 0x1DA1C, "No KMS<%d> in data.cnf!! : NewFortLight"},
                             {0x1DA7C, 0x1DAA0, "No Memory for Volume : NewFortLight"}};
u32 s_hudSec5 = 0;
// The American, Japanese and Korean modules hold the same words at other places: the names' block moved as a whole
// (+0x40 American, +0x48 Japanese and Korean), the lines, the font's widths and the spare rooms each to their own place
// (found by their text in each disc's module). Offsets below are the European module's; hudAt gives this module's.
struct HudMove {
    u32 pal, here, len;
};
const HudMove kHudNtsc[] = {{0x9EF0, 0x9F30, 96},     {0x9870, 0x98B0, 16},     {0x26140, 0x17A40, 16},
                            {0x9C64, 0x9CA4, 12},     {0x9C70, 0x9CB0, 12},     {0x260F8, 0x179F8, 12},
                            {0x26104, 0x17A04, 12},   {0x26148, 0x17A48, 12},   {0x1DBCC, 0x105DC, 64},
                            {0x28FF0, 0x28148, 0x70}, {0x1D6B4, 0x230CC, 0x34}, {0x1D9F4, 0x2340C, 0x28},
                            {0x1DA7C, 0x23494, 0x24}};
u32 s_hudDelta = 0;
bool s_hudNtsc = false;
u32 hudAt(u32 o) {
    if (o >= 0x17F8 && o < 0x1AD0) return o + s_hudDelta;
    if (s_hudNtsc)
        for (const HudMove& m : kHudNtsc)
            if (o >= m.pal && o < m.pal + m.len) return m.here + (o - m.pal);
    return o;
}
std::string s_hudLang = "?";
bool s_hudAccentApplied = false;
std::vector<u8> s_hudOrig;  // section 5 0x1800-0x1AD0 and each line's room, as the module had them
u32 hudSlot(u32 off) {  // a line's room: up to the next text (its zeros, 4-aligned)
    const u32 at = hudAt(off);
    u32 n = at;
    while (rd8(s_hudSec5 + n)) n++;
    while (n < at + 64 && !rd8(s_hudSec5 + n)) n++;
    return n - at;
}
// the HUD font's advance widths: section 5 +0x9EF0, one byte per character from 0x20 (96;
// max 10 = the 320x42 atlas' 10-pixel cells; found by its shape in shared/mgso_pal.rel). The accented letters of the
// PT-BR atlas sit in punctuation slots whose widths are narrower (| 8, } 9, ] 9, ; 5): "RAÇÃO" came out cramped, so
// Without this the accents drop at 480p. With the accents on, those 13 slots get their letter's width (10; Í 7: its ink is
// 1-5); the original bytes come back on every apply (language change, accents off). MGSTT_HUD_ACCENT_WIDTHS=0: not
// (plain letters at 480p).
constexpr u32 kHudWidthTab = 0x9EF0;
constexpr u8 kHudWidthOrig[96] = {9,  6,  9,  10, 10, 10, 10, 6,  9,  9,  9,  10, 5,  10, 5,  8,  9,  9,  9,  9,
                                  9,  9,  9,  9,  9,  9,  5,  5,  10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10,
                                  10, 5,  9,  9,  10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 9,
                                  10, 9,  9,  10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 5,  7,  9,  5,  10, 10, 10,
                                  10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 9,  8,  9,  10, 6};
void hudAccentWidths(const std::string& lang) {
    static const bool off = rt::envGet("MGSTT_HUD_ACCENT_WIDTHS") && atoi(rt::envGet("MGSTT_HUD_ACCENT_WIDTHS")) == 0;
    static const char kSlots[] = "`{|}~[]^@#$&;";
    const bool was = s_hudAccentWidths;
    s_hudAccentWidths = false;
    if (!s_hudSec5) return;
    const u32 tab = s_hudSec5 + hudAt(kHudWidthTab);
    if (was)
        for (const char* c = kSlots; *c; c++) wr8(tab + u32(*c - 0x20), kHudWidthOrig[*c - 0x20]);
    for (u32 i = 0; i < 96; i++)
        if (u8(rd8(tab + i)) != kHudWidthOrig[i]) {
            logf("hud", "HUD accent widths: the font's width table is not where it was read (+%02X): left as it is", i);
            return;
        }
    if (off || lang != "pt-br" || !mods::hudAccentsReady()) return;
    for (const char* c = kSlots; *c; c++) wr8(tab + u32(*c - 0x20), *c == '^' ? 7 : 10);
    s_hudAccentWidths = true;
    logf("hud", "HUD accent widths: the 13 accented letters' slots at their letters' widths");
}
void hudWordsApply(const std::string& lang) {
    hudAccentWidths(lang);
    if (!s_hudSec5) return;
    static const bool off = rt::envGet("MGSTT_HUD_WORDS") && atoi(rt::envGet("MGSTT_HUD_WORDS")) == 0;
    static std::vector<std::pair<u32, u32>> rooms;  // (offset, bytes) saved
    if (s_hudOrig.empty()) {
        rooms.push_back({0x17F8, 0x1AD0 - 0x17F8});
        for (size_t i = 2; i < std::size(kHudPools); i++)
            rooms.push_back({kHudPools[i].from, kHudPools[i].to - kHudPools[i].from});
        for (const HudLine& l : kHudLines) rooms.push_back({l.off, hudSlot(l.off)});
        for (auto& [o, n] : rooms)
            for (u32 i = 0; i < n; i++) s_hudOrig.push_back(u8(rd8(s_hudSec5 + hudAt(o) + i)));
    }
    size_t k = 0;  // the original bytes back
    for (auto& [o, n] : rooms)
        for (u32 i = 0; i < n; i++) wr8(s_hudSec5 + hudAt(o) + i, s_hudOrig[k++]);
    static const char* const kLangs[] = {"fr", "de", "it", "es", "pt-br"};
    int li = -1;
    for (int i = 0; i < 5; i++)
        if (lang == kLangs[i]) li = i;
    if (off || li < 0) {
        logf("hud", "HUD words: the game's own (%s)", off ? "MGSTT_HUD_WORDS=0" : lang.c_str());
        return;
    }
    // the names: every one of the two tables written again into the pools (the original strings read from the copy)
    auto origAt = [&](u32 o) {  // (a name in section 5 0x1800-0x1AD0, from the saved bytes)
        std::string s;
        for (u32 i = o - 0x17F8; i < s_hudOrig.size() && s_hudOrig[i]; i++) s += char(s_hudOrig[i]);
        return s;
    };
    std::vector<std::pair<u32, u32>> pools;  // (the pools whose text is what it should be)
    for (const HudPool& h : kHudPools) {
        std::string t;
        for (u32 i = 0; i < 64 && rd8(s_hudSec5 + hudAt(h.from) + i); i++)
            t += char(rd8(s_hudSec5 + hudAt(h.from) + i));
        if (t == h.was) pools.push_back({h.from, h.to});
    }
    if (pools.size() < 2) return;
    // all the names' bytes first: they go in only if every one fits (one left out would point at room reused)
    {
        u32 need = 0;
        for (const auto [tab, n] : {std::pair{kHudWeapTab, kHudWeapN}, std::pair{kHudItemTab, kHudItemN}})
            for (u32 i = 0; i < n; i++) {
                const u32 o = rd32(s_hudSec5 + hudAt(tab) + 4 * i) - s_hudSec5 - s_hudDelta;
                if (!((li == 4 && o == 0x17F8 && origAt(o) == "None") || (o >= 0x1808 && o < 0x1874) ||
                      (o >= 0x1924 && o < 0x1A20)))
                    continue;
                std::string t = origAt(o);
                for (const HudWord& w : kHudNames)
                    if (t == w.en) t = hudAscii(w.tr[li]);
                if (li == 4 && t == "None") t = "Vazio";
                need += (u32(t.size()) + 1 + 3) & ~3u;
            }
        u32 room = 0;
        for (auto& [a, b] : pools) room += b - a;
        if (need + 16 * u32(pools.size()) > room) {
            logf("hud", "HUD words in %s: the names need %u bytes, %u there: left in English", lang.c_str(), need,
                 room);
            pools.clear();
        }
    }
    size_t pool = 0;
    u32 cur = pools.empty() ? 0 : pools[0].first;
    std::vector<std::pair<u32, u32>> done;  // (original offset, new offset)
    int translated = 0, kept = 0, full = 0;
    for (const auto [tab, n] : {std::pair{kHudWeapTab, kHudWeapN}, std::pair{kHudItemTab, kHudItemN}})
        for (u32 i = 0; i < n && !pools.empty(); i++) {
            const u32 p = rd32(s_hudSec5 + hudAt(tab) + 4 * i);
            if (p < s_hudSec5 + s_hudDelta) continue;
            const u32 o = p - s_hudSec5 - s_hudDelta;
            const bool inPool = (li == 4 && o == 0x17F8 && origAt(o) == "None") || (o >= 0x1808 && o < 0x1874) ||
                                (o >= 0x1924 && o < 0x1A20);
            if (!inPool) continue;  // ("None", "", "M9" left as they are)
            u32 now = 0;
            for (auto& [a, b] : done)
                if (a == o) now = b;
            if (!now) {
                const std::string en = origAt(o);
                std::string text = en;
                for (const HudWord& w : kHudNames)
                    if (en == w.en) text = hudAscii(w.tr[li]);
                if (li == 4 && en == "None") text = "Vazio";
                const u32 need = (u32(text.size()) + 1 + 3) & ~3u;
                while (cur + need > pools[pool].second && pool + 1 < pools.size()) cur = pools[++pool].first;
                if (cur + need > pools[pool].second) {  // (cannot happen: measured above)
                    full++;
                    continue;
                }
                for (u32 j = 0; j < need; j++) wr8(s_hudSec5 + hudAt(cur) + j, j < text.size() ? u8(text[j]) : 0);
                now = cur;
                cur += need;
                done.push_back({o, now});
                (text == en ? kept : translated)++;
            }
            wr32(s_hudSec5 + hudAt(tab) + 4 * i, s_hudSec5 + hudAt(now));
        }
    int lines = 0;
    for (const HudLine& l : kHudLines) {
        const std::string text = hudPlain(l.tr[li]);  // pickup/maximum text font not yet independently proven
        if (text.size() + 1 > hudSlot(l.off)) continue;
        std::string was;
        for (u32 i = 0; rd8(s_hudSec5 + hudAt(l.off) + i); i++) was += char(rd8(s_hudSec5 + hudAt(l.off) + i));
        if (was != l.en) continue;  // (not the module this was measured on)
        for (u32 j = 0; j <= text.size(); j++) wr8(s_hudSec5 + hudAt(l.off) + j, j < text.size() ? u8(text[j]) : 0);
        lines++;
    }
    logf("hud", "HUD words in %s: %d names translated, %d kept, %d without room; %d of %zu lines", lang.c_str(),
         translated, kept, full, lines, std::size(kHudLines));
}
// (hle_OSLink) the game's module linked: its section 5, when it is the European module these offsets were read from
void hudWordsLinked(u32 module) {
    const u32 tab = rd32(module + 0x10);
    if (!tab || rd32(module + 0xC) <= 5) return;
    const u32 sec5 = rd32(tab + 5 * 8) & ~1u;
    // ("RATI" where the European, the American or the Japanese and Korean module has its item names; the item
    // table's first entry, None, pointing where it should)
    u32 delta = ~0u;
    for (const u32 d : {0x00u, 0x40u, 0x48u})
        if (sec5 && rd32(sec5 + 0x1924 + d) == 0x52415449u && rd32(sec5 + 0x1A20 + d) == sec5 + 0x17F8 + d) delta = d;
    if (delta == ~0u) {
        logf("hud", "HUD words: module %u is none of the ones these were read from: left as it is", rd32(module));
        return;
    }
    s_hudDelta = delta;
    s_hudNtsc = delta != 0;
    s_hudSec5 = sec5;
    s_hudOrig.clear();
    s_hudLang = "?";
    logf("hud", "HUD words: the game module's data at %08X", sec5);
}
void hudWordsTick() {
    if (!s_hudSec5) return;
    const std::string lang = settings::languageNow();
    const bool accents = mods::hudAccentsReady();
    if (lang == s_hudLang && accents == s_hudAccentApplied) return;
    s_hudLang = lang;
    s_hudAccentApplied = accents;
    hudWordsApply(lang);
}

// PT-BR's help lines (the translation on the disc) left accents out in places ("Segure o botao de visao..."):
// the words put back as written
std::string fixPtBr(const std::string& u) {
    static const char* const kWords[][2] = {{"botao", "botão"},
                                            {"botoes", "botões"},
                                            {"visao", "visão"},
                                            {"vibracao", "vibração"},
                                            {"posicao", "posição"},
                                            {"exibicao", "exibição"},
                                            {"opcao", "opção"},
                                            {"opcoes", "opções"},
                                            {"direcao", "direção"},
                                            {"nao", "não"},
                                            {"entao", "então"},
                                            {"tambem", "também"},
                                            {"voce", "você"},
                                            {"ate", "até"},
                                            {"alem", "além"},
                                            {"sera", "será"},
                                            {"audio", "áudio"},
                                            {"video", "vídeo"},
                                            {"rapida", "rápida"},
                                            {"rapido", "rápido"},
                                            {"analogico", "analógico"},
                                            {"analogica", "analógica"},
                                            {"padrao", "padrão"},
                                            {"camera", "câmera"},
                                            {"inicio", "início"},
                                            {"numero", "número"},
                                            {"titulo", "título"},
                                            {"area", "área"},
                                            {"possivel", "possível"},
                                            {"disponivel", "disponível"},
                                            {"nivel", "nível"},
                                            {"ativacao", "ativação"},
                                            {"acao", "ação"},
                                            {"acoes", "ações"},
                                            {"selecao", "seleção"},
                                            {"mudanca", "mudança"},
                                            {"distancia", "distância"},
                                            {"codigo", "código"},
                                            {"pagina", "página"},
                                            {"proxima", "próxima"},
                                            {"proximo", "próximo"},
                                            {"ultimo", "último"},
                                            {"ultima", "última"},
                                            {"unico", "único"},
                                            {"unica", "única"},
                                            {"minimo", "mínimo"},
                                            {"maximo", "máximo"},
                                            {"automatico", "automático"},
                                            {"automatica", "automática"},
                                            {"grafico", "gráfico"},
                                            {"graficos", "gráficos"},
                                            {"musica", "música"},
                                            {"mantem", "mantém"},
                                            {"contem", "contém"},
                                            {"porem", "porém"},
                                            {"dificil", "difícil"},
                                            {"facil", "fácil"},
                                            {"sao", "são"},
                                            {"estao", "estão"},
                                            {"mao", "mão"},
                                            {"versao", "versão"},
                                            {"frequencia", "frequência"},
                                            {"sequencia", "sequência"},
                                            {"deteccao", "detecção"},
                                            {"funcao", "função"},
                                            {"configuracao", "configuração"},
                                            {"configuracoes", "configurações"},
                                            {"informacao", "informação"},
                                            {"informacoes", "informações"},
                                            {"estereo", "estéreo"},
                                            {"monofonico", "monofônico"},
                                            {"tres", "três"},
                                            {"atras", "atrás"},
                                            {"apos", "após"}};
    std::string o, w;
    auto flush = [&] {
        if (w.empty()) return;
        std::string low = w;
        const bool cap = low[0] >= 'A' && low[0] <= 'Z';
        if (cap) low[0] = char(low[0] + 32);
        bool done = false;
        for (const auto& kw : kWords)
            if (low == kw[0]) {
                std::string r = kw[1];
                if (cap && r[0] >= 'a' && r[0] <= 'z') r[0] = char(r[0] - 32);
                else if (cap && u8(r[0]) == 0xC3) r[1] = char(u8(r[1]) - 0x20);  // (á -> Á: Latin-1 lower to upper)
                o += r;
                done = true;
                break;
            }
        if (!done) o += w;
        w.clear();
    };
    for (char ch : u) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (u8(ch) >= 0x80)) w += ch;
        else {
            flush();
            o += ch;
        }
    }
    flush();
    return o;
}
}  // namespace hle

// the Options screen as the GX bridge sees it (gx_bridge.cpp optionsDraw): the retrace it ran,
// its cursor row (+0x100)
std::atomic<u32> g_optUiVi{0}, g_optUiRow{0};
bool optionsSubRowHidden() {
    static const bool on = !(rt::envGet("MGSTT_OPT_SUB_ROW") && atoi(rt::envGet("MGSTT_OPT_SUB_ROW")) != 0);
    return on;
}

// (SOM's bar stayed lit under ALTERNAR's, and ALTERNAR's
// under MOVIMENTO's) The Options' bar is the game's own animations: a move queues at +0x44 the one for (the row it
// leaves, the way) - a table of 8 bytes a row, up then down - and the player at +0x40 plays it (+0x38 busy), the row
// left going out and the next one lit. The step over SUBTITLES starts the move from row 4, so the game played "leave
// 4" and the row really left (3 or 5) kept its bar. Now the game's "leave 4" plays and "leave 3 / 5" is queued
// behind it (row 4 itself is drawn as nothing; lit by the second, it stays invisible). The table is read from OptionsUpdate's code (every region).
// MGSTT_OPT_ANIM_CHAIN=0: only the game's "leave 4".
namespace hle {
u32 optAnimTable() {
    static u32 table = ~0u;
    if (table != ~0u) return table;
    table = 0;
    const u32 f = gameSym("OptionsUpdate");
    for (u32 a = f; f && a < f + 0x800; a += 4)
        if (rd32(a) == 0x801F0100 && (rd32(a + 4) >> 16) == 0x3C60 && (rd32(a + 8) >> 16) == 0x3863 &&
            rd32(a + 12) == 0x54001838) {
            table = (rd32(a + 4) << 16) + u32(s32(s16(rd32(a + 8) & 0xFFFF)));
            break;
        }
    logf("options", "bar animations: table %08X (OptionsUpdate %08X)", table, f);
    return table;
}
u32 s_optAnimNext = 0, s_optAnimObj = 0;
}  // namespace hle

void hle_OptionsUpdate(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("OptionsUpdate"));
    if (!orig) fatal("hle_OptionsUpdate: OptionsUpdate is not hooked at its symbols.txt address");
    const u32 obj = c.r[3];
    const bool ok = isMem1(obj) && isMem1(obj + 0x160);
    const u32 chose = ok ? rd32(obj + 0x44) : 0;
    // (the bar on the empty row, the help "Liga ou desliga as legendas") the game
    // moves the cursor on the pad bits at +0x6C (0x4000 down, 0x1000 up) and in the same call starts the bar's slide
    // (+0x44, from its table by the row it leaves) and sets the help line of the row it reaches: a move that would land
    // on SUBTITLES starts from that row instead, so the game itself goes on to the next one, bar and help with it
    u32 rowPre = 0;
    bool preSkip = false;
    if (ok && optionsSubRowHidden()) {
        rowPre = rd32(obj + 0x100);
        const u32 pad = rd32(obj + 0x6C) & 0x5000;
        if ((rowPre == 3 && pad == 0x4000) || (rowPre == 5 && pad == 0x1000)) {
            wr32(obj + 0x100, 4);
            preSkip = true;
        }
    }
#if defined(MGSTT_REGION_PAL)
    // On the European disc the Options' SUBTITLES row picks the language too (OFF, ENGLISH, FRENCH...:
    // "Select language and turn subtitles ON/OFF"). The language is GAME > Language's (ours, every disc and language):
    // that row now only switches the subtitles on and off, as on the American disc - any change the game makes there
    // is taken as the switch, and the language put back. The Options object: +0x114 the row's value
    // (0 OFF, 1-5 ENGLISH, FRENCH, GERMAN, ITALIAN, SPANISH - the Brazilian translation in Spanish's place), +0x160 the
    // language it shows the game in. MGSTT_OPT_LANG_ROW=1: the row as the game has it.
    static const bool langRow = envFlag("MGSTT_OPT_LANG_ROW");
    const bool subRow = !langRow && ok;
    const u32 valueBefore = subRow ? rd32(obj + 0x114) : 0;
#endif
    orig(c);
    if (static const bool trace = envFlag("MGSTT_OPT_TRACE");
        trace && ok) {  // (the Options object's words that change)
        static u32 last[0x60] = {};
        for (u32 i = 0; i < 0x60; i++) {
            const u32 v = rd32(obj + i * 4);
            if (v != last[i])
                logf("options", "trace obj+%03X %08X -> %08X (row %u)", i * 4, last[i], v, rd32(obj + 0x100));
            last[i] = v;
        }
        if (const u32 r = gameOptionsRecord()) {
            static u32 lastRec[0x40] = {};
            for (u32 i = 0; i < 0x40; i++) {
                const u32 v = rd32(r + i * 4);
                if (v != lastRec[i]) logf("options", "trace rec+%03X %08X -> %08X", i * 4, lastRec[i], v);
                lastRec[i] = v;
            }
        }
    }
#if defined(MGSTT_REGION_PAL)
    if (subRow) {
        const std::string l = settings::languageNow();
        const u32 want = l == "fr" ? 2 : l == "de" ? 3 : l == "it" ? 4 : (l == "es" || l == "pt-br") ? 5 : 1;
        const u32 value = rd32(obj + 0x114), lang = rd32(obj + 0x160);
        if (value <= 5 && valueBefore <= 5) {
            if (value != valueBefore &&
                rd32(obj + 0x100) == 4) {  // (moved on the row: the subtitles switched, the language ours)
                const bool on = valueBefore == 0;
                wr32(obj + 0x114, on ? want : 0);
                if (lang >= 1 && lang <= 5) wr32(obj + 0x160, want);
                logf("options", "SUBTITLES row: the game chose %u -> subtitles %s in language %u (ours: %s)", value,
                     on ? "ON" : "OFF", want, l.c_str());
            } else if ((value != 0 && value != want) || (lang >= 1 && lang <= 5 && lang != want)) {  // (as it opens)
                if (value != 0) wr32(obj + 0x114, want);
                if (lang >= 1 && lang <= 5) wr32(obj + 0x160, want);
            }
        }
    }
#endif
    // the SUBTITLES row (row 4:
    // the subtitles, on the European disc their language too) is GAME > Language and Subtitles in this port's menu:
    // the cursor steps over it, the GX bridge leaves it out and moves the rows below up (gx_bridge.cpp
    // optionsRowProjection). MGSTT_OPT_SUB_ROW=1: the row as the game has it.
    if (ok && optionsSubRowHidden()) {
        static u32 lastRow = 0;
        const u32 row = rd32(obj + 0x100);
        if (row == 4) {  // (preSkip: the game did not move after all; otherwise it came here some other way)
            const u32 to = preSkip ? rowPre : lastRow >= 5 ? 3 : 5;
            wr32(obj + 0x100, to);
            logf("options", "SUBTITLES row left out: the cursor %u -> %u", lastRow, to);
        } else if (preSkip) {
            logf("options", "SUBTITLES row stepped over: the cursor %u -> %u", rowPre, row);
            static const bool chain =
                !rt::envGet("MGSTT_OPT_ANIM_CHAIN") || atoi(rt::envGet("MGSTT_OPT_ANIM_CHAIN")) != 0;
            const u32 t = chain ? optAnimTable() : 0, way = rowPre == 3 ? 4 : 0;
            if (t && row != rowPre && rd32(obj + 0x44) == rd32(t + 4 * 8 + way)) {
                // the game's "leave 4" first (the new row lit at once, as a plain move), "leave 3 / 5" after (tested
                // A/B: that order lit ALTERNAR in ~0.3 s; the other ~1 s). MGSTT_OPT_ANIM_CHAIN=1: "leave 3 / 5" first
                const bool newFirst =
                    !(rt::envGet("MGSTT_OPT_ANIM_CHAIN") && atoi(rt::envGet("MGSTT_OPT_ANIM_CHAIN")) == 1);
                s_optAnimObj = obj;
                if (newFirst) {
                    s_optAnimNext = rd32(t + rowPre * 8 + way);
                } else {
                    s_optAnimNext = rd32(obj + 0x44);
                    wr32(obj + 0x44, rd32(t + rowPre * 8 + way));
                }
            }
        }
        // the game's "leave 4" behind the first: queued once that one is playing (taken at its end, no frame between)
        if (s_optAnimNext && !preSkip) {
            if (s_optAnimObj != obj) {
                s_optAnimNext = 0;
            } else if (rd32(obj + 0x44) == 0 && rd32(obj + 0x38) != 0) {
                wr32(obj + 0x44, s_optAnimNext);
                s_optAnimNext = 0;
            }
        }
        lastRow = rd32(obj + 0x100);
    }
    gameOptionsOnScreen();  // (what the player sets here is kept)
    if (ok) {
        g_optUiRow.store(rd32(obj + 0x100));
        g_optUiVi.store(viRetraceCount() | 0x80000000u);
    }
    if (ok && c.r[3] == 3 && rd32(obj + 0x100) == 9) {
        c.r[3] = 0;  // (the screen stays; the game's "chosen" sound was played)
        wr32(obj + 0x44, chose);
        gfx::menuOpenSettings();
        logf("menu", "Options: PC SETTINGS chosen: this port's menu");
    }
}

void hle_OptionsHelp(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("OptionsHelp"));
    if (!orig) fatal("hle_OptionsHelp: OptionsHelp is not hooked at its symbols.txt address");
    const u32 obj = c.r[3];
    s_optHelpRow = isMem1(obj) ? int(rd32(obj + 0x100)) : -1;
    orig(c);
    s_optHelpRow = -1;
}

// The memory
// card screen's 48 messages (MsgGet table USA 00E825A0, Japan / Korea 00E825A5: 48 of the disc's language, then 48 of
// another) came in English or Japanese whatever the language. Europe's discs have them per language (their tables
// 00E825A1.., cardmsg.inc, from MGSTT_MSG_DUMP dumps); for the language chosen they are written over the table's own
// 96 strings (one block of text: laid out again, the original kept and put back for the disc's own language) and
// MsgGet answers there. MGSTT_CARD_MSGS=0: the disc's.
extern volatile u32 g_irqLine;  // (events.cpp: msgGetQuiet below)
std::atomic<bool> s_missionLogSeen{false};  // (the mission log asked for over the title)
namespace hle {
// (FATAL "guest read of unmapped address 009ADBA3" one run in five, right after
// MsgGet(card, 24) on A in the save list - the same bug as cardGuestCall's, back in the hook) MsgGet called
// from inside our hook ran on a plain copy of the context with interrupts on: an interrupt taken at a safepoint in
// there ran its handler, and maybe a thread switch, on the copy, and the game came back with another thread's
// registers. Now as cardGuestCall: interrupts off in the copy (MSR EE), its own stack below the caller's, the pending
// interrupt taken at the game's next safepoint. MGSTT_CARD_MSG_IRQ=1: the plain copy.
u32 msgGetQuiet(GuestFn orig, const Ctx& c, u32 table, u32 index) {
    static const bool irqOff = !rt::envGet("MGSTT_CARD_MSG_IRQ") || atoi(rt::envGet("MGSTT_CARD_MSG_IRQ")) == 0;
    // MGSTT_CARD_MSG_STALL=<ms>: the host stalls before each of these calls, so an interrupt is due inside it
    static const int stall = rt::envGet("MGSTT_CARD_MSG_STALL") ? atoi(rt::envGet("MGSTT_CARD_MSG_STALL")) : 0;
    if (stall > 0) SDL_Delay(u32(stall));
    Ctx g = c;
    g.r[3] = table, g.r[4] = index;
    if (irqOff) {
        g.r[1] = c.r[1] - 512;
        g.lr = 0;
        g.msr &= ~0x8000u;
    }
    orig(g);
    if (irqOff && g_irqLine) g_irqPending = 1;  // (a safepoint inside cleared the flag without delivering)
    return g.r[3];
}
#include "cardmsg.inc"  // kCardMsgLangs[], kCardMsgs[lang][48] (game text: ASCII, 0x1F + Mac Roman - 0x7F)
#if defined(MGSTT_REGION_PAL)
constexpr u32 kCardTable = 0;  // (Europe: its own per language)
constexpr const char* kCardNative = "";
#elif defined(MGSTT_REGION_KOREAN)
constexpr u32 kCardTable = 0x00E825A5;
constexpr const char* kCardNative = "ko";
#elif defined(MGSTT_REGION_JAPAN)
constexpr u32 kCardTable = 0x00E825A5;
constexpr const char* kCardNative = "ja";
#else
constexpr u32 kCardTable = 0x00E825A0;
constexpr const char* kCardNative = "en";
#endif
struct CardPool {
    bool tried = false, ok = false;
    u32 lo = 0, hi = 0;
    std::vector<u8> orig;
    std::string lang;  // laid out for ("": the original)
    u32 at[48] = {};
    u32 origAt[48] = {};  // (each message's own place: a message a language lacks keeps the disc's text)
    std::vector<std::pair<u32, u32>> seg;  // the strings' own bytes (start, end), zero padding after them included
};
CardPool s_cardPool;
int cardMsgLang(const std::string& l) {
    for (int k = 0; k < int(std::size(kCardMsgLangs)); k++)
        if (l == kCardMsgLangs[k]) return k;
    return -1;
}
// the table's block of strings (all 96 found one after another, nothing else between): false if not
bool cardPoolFind(GuestFn orig, const Ctx& c) {
    CardPool& p = s_cardPool;
    p.tried = true;
    std::vector<std::pair<u32, u32>> s;  // (address, length with its NUL)
    for (u32 i = 0; i < 96; i++) {
        const u32 a = msgGetQuiet(orig, c, kCardTable, i);
        if (!isMem1(a) && !isVm(a)) continue;
        if (i < 48) p.origAt[i] = a;
        u32 n = 0;
        while (n < 1024 && rd8(a + n)) n++;
        s.emplace_back(a, n + 1);
    }
    std::sort(s.begin(), s.end());
    s.erase(std::unique(s.begin(), s.end()), s.end());
    if (s.size() < 48) return false;
    // (Korea's table has other bytes between some strings: only the strings' own places are written, each one
    // with the zero bytes that follow it up to the next string)
    for (size_t k = 0; k < s.size(); k++) {
        u32 end = s[k].first + s[k].second;
        if (k + 1 < s.size()) {
            if (s[k + 1].first < end) return false;  // (overlapping strings: not a plain pool)
            u32 z = end;
            while (z < s[k + 1].first && z - end < 16 && !rd8(z)) z++;
            if (z == s[k + 1].first) end = z;
        }
        if (!p.seg.empty() && p.seg.back().second == s[k].first) p.seg.back().second = end;
        else p.seg.emplace_back(s[k].first, end);
    }
    p.lo = s.front().first, p.hi = s.back().first + s.back().second;
    p.orig.resize(p.hi - p.lo);
    for (u32 a = p.lo; a < p.hi; a++) p.orig[a - p.lo] = u8(rd8(a));
    p.ok = true;
    logf("lang", "card messages: the table's %zu strings at %08X..%08X (%u bytes, %zu pieces)", s.size(), p.lo, p.hi,
         p.hi - p.lo, p.seg.size());
    return true;
}
std::string asciiFold(const char* t) {  // (game text -> plain letters: the Japanese routine's)
    static const char* const kBase = "AAACEEEEIIIINOOOOOUUUUaaaaaaceeeeiiiinooooouuuu";
    static const char* const kFrom[] = {"À", "Á", "Â", "Ç", "È", "É", "Ê", "Ë", "Ì", "Í", "Î", "Ï", "Ñ", "Ò", "Ó", "Ô",
                                        "Õ", "Ö", "Ù", "Ú", "Û", "Ü", "à", "á", "â", "ã", "ä", "å", "ç", "è", "é", "ê",
                                        "ë", "ì", "í", "î", "ï", "ñ", "ò", "ó", "ô", "õ", "ö", "ù", "ú", "û", "ü"};
    std::string u = gameToUtf8(t), o;
    for (size_t i = 0; i < u.size();) {
        bool done = false;
        for (size_t m = 0; m < std::size(kFrom) && !done; m++) {
            const size_t n = strlen(kFrom[m]);
            if (!u.compare(i, n, kFrom[m])) o += kBase[m], i += n, done = true;
        }
        if (done) continue;
        if (!u.compare(i, 2, "ß")) o += "ss", i += 2;
        else if (!u.compare(i, 2, "Ä")) o += "Ae", i += 2;
        else if (u8(u[i]) < 0x80) o += u[i++];
        else {  // (any other letter past ASCII: left out)
            i++;
            while (i < u.size() && (u8(u[i]) & 0xC0) == 0x80) i++;
        }
    }
    return o;
}
// (the Options screen's help lines per language: optmsg.inc; null where the language has none or is the disc's own)
#include "optmsg.inc"  // kOptMsgLangs[], kOptMsgs[lang][32]
const char* optMsgFor(const std::string& lang, s32 index) {
    if (lang == kCardNative || index < 0 || index >= 32) return nullptr;
    for (size_t k = 0; k < std::size(kOptMsgLangs); k++)
        if (lang == kOptMsgLangs[k]) return kOptMsgs[k][index] && *kOptMsgs[k][index] ? kOptMsgs[k][index] : nullptr;
    return nullptr;
}
// MsgGet's answer for the card table's index in the chosen language (0: the disc's own)
// (test) MGSTT_GLYPH_TEST=1: the text of each 0x1F code 01..7F, 16 a line ("hex digit" + letter), so a frame shows
// which letters a font of the game has
std::string glyphTestText() {
    std::string s;
    for (int i = 1; i < 0x80; i++) {
        if (i % 16 == 0) s += char(0x0A);
        s += "0123456789ABCDEF"[i % 16];
        s += char(0x1F);
        s += char(i);
    }
    return s;
}
// (test) MGSTT_GLYPH_PAIR_TEST=1: the mission log shows ways to write two accented letters in a row (ção lost its ã)
std::string glyphPairText() {
    const auto E = [](int x) { return std::string(1, char(0x1F)) + char(x); };
    std::string s;
    s += "1:a" + E(0x0E) + E(0x0C) + "o. ";
    s += "2:a" + E(0x0E) + " " + E(0x0C) + "o." + char(0x0A);
    s += "3:a" + E(0x0E) + char(0x1F) + E(0x0C) + "o. ";
    s += "4:a" + E(0x0E) + E(0x0C) + E(0x0C) + "o." + char(0x0A);
    s += "5:a" + E(0x0C) + E(0x0E) + "o. ";
    s += "6:x" + E(0x0E) + E(0x0C) + E(0x1C) + "y." + char(0x0A);
    s += "7:a" + E(0x0E) + "\x7F" + E(0x0C) + "o. ";
    s += "8:" + E(0x0E) + E(0x0C) + "o " + E(0x08) + E(0x11) + "z." + char(0x0A);
    s += "9:ra" + E(0x0E) + E(0x0C) + "o " + "na" + E(0x0E) + E(0x0C) + "o";
    return s;
}
u32 cardMsgFor(GuestFn orig, const Ctx& c, u32 index) {
    static const bool off = rt::envGet("MGSTT_CARD_MSGS") && !strcmp(rt::envGet("MGSTT_CARD_MSGS"), "0");
    if (off || !kCardTable || index >= 48) return 0;
    const std::string lang = settings::languageNow();
    CardPool& p = s_cardPool;
    if (p.ok && !p.origAt[index]) return 0;  // (a message the table does not have: the game's null, as it was)
    if (p.ok) {  // (the table is loaded data: where it is now; moved or loaded again elsewhere: found again)
        const u32 now = msgGetQuiet(orig, c, c.r[3], c.r[4]);
        if (!now) return 0;  // (the game has no text there now: its null)
        if (now != p.origAt[index]) {
            logf("lang", "card messages: the table moved (%08X, was %08X): found again", now, p.origAt[index]);
            p = CardPool{};
        }
    }
    const int k = lang == kCardNative ? -1 : cardMsgLang(lang);
    if (k < 0) {
        if (p.ok && !p.lang.empty()) {  // (the disc's own language again: the original back)
            for (u32 a = p.lo; a < p.hi; a++) wr8(a, p.orig[a - p.lo]);
            p.lang.clear();
        }
        return 0;
    }
    if (!p.tried && !cardPoolFind(orig, c)) return 0;
    if (!p.ok || !p.origAt[index]) return 0;
    // (a message the language lacks: the disc's own text, kept in the block)
    std::string own[48];
#if defined(MGSTT_REGION_JAPAN)
    // (the Japanese text routine hangs on the 0x1F accented letters: plain letters there)
    std::string plain[48];
    auto fold = [](const char* t) { return asciiFold(t); };
    auto text = [&](u32 i) -> const char* {
        const char* t = kCardMsgs[k][i];
        if (t && *t) {
            if (plain[i].empty()) plain[i] = fold(t);
            return plain[i].c_str();
        }
#else
    auto text = [&](u32 i) -> const char* {
        if (i == 27 && envFlag("MGSTT_GLYPH_TEST")) {
            static const std::string g = glyphTestText();
            return g.c_str();
        }
        const char* t = kCardMsgs[k][i];
        if (t && *t) return t;
#endif
        if (own[i].empty() && p.origAt[i] >= p.lo && p.origAt[i] < p.hi)
            for (u32 o = p.origAt[i] - p.lo; o < p.orig.size() && p.orig[o]; o++) own[i] += char(p.orig[o]);
        return own[i].c_str();
    };
    const char* want = text(index);
    bool fresh = p.lang == lang;
    if (fresh)  // (the block reloaded or written over since: laid out again)
        for (u32 i = 0, n = u32(strlen(want)); i <= n; i++)
            if (u8(rd8(p.at[index] + i)) != u8(want[i])) {
                fresh = false;
                break;
            }
    if (!fresh) {
        // the longest first, each into the first piece with room
        std::vector<std::pair<u32, u32>> free = p.seg;  // (next free byte, end)
        u32 order[48];
        for (u32 i = 0; i < 48; i++) order[i] = i;
        std::sort(order, order + 48, [&](u32 a, u32 b) { return strlen(text(a)) > strlen(text(b)); });
        u32 at[48] = {};
        for (u32 oi = 0; oi < 48; oi++) {
            const u32 i = order[oi];
            if (!p.origAt[i]) continue;
            const u32 n = u32(strlen(text(i))) + 1;
            auto f = std::find_if(free.begin(), free.end(), [&](auto& r) { return r.second - r.first >= n; });
            if (f == free.end()) {
                logf("lang", "card messages: %s does not fit in the table's %zu pieces: the disc's", lang.c_str(),
                     p.seg.size());
                if (!p.lang.empty())
                    for (u32 a = p.lo; a < p.hi; a++) wr8(a, p.orig[a - p.lo]);
                p.ok = false;
                return 0;
            }
            at[i] = f->first;
            f->first += n;
        }
        for (const auto& [a0, a1] : p.seg)
            for (u32 a = a0; a < a1; a++) wr8(a, 0);
        for (u32 i = 0; i < 48; i++) {
            if (!at[i]) continue;
            const char* t = text(i);
            for (u32 j = 0; t[j]; j++) wr8(at[i] + j, u8(t[j]));
            p.at[i] = at[i];
        }
        static std::string told;
        if (told != lang) logf("lang", "card messages in %s (the table's block laid out again)", lang.c_str());
        told = lang;
        p.lang = lang;
    }
    return p.at[index];
}
}  // namespace hle

// (issue 4) The codec's and the cutscenes' text in the language on the American disc. The game keeps the text's
// language in a byte (USA 801E8018, Europe 801E7DD8: 0 none, 1 English, 2 French, 3 German, 4 Italian, 5 Spanish -
// the Brazilian translation in Spanish's place -, 7 Japanese); the boot code sets it from the disc's region (the
// American disc: 1 English) and from the console's language (Europe). The American disc carries every European
// language's text and the Japanese text and letters too (codec.dat and demo.dat), so the byte is the language chosen:
// French, German, Italian, Spanish and Japanese from the disc itself; PT-BR (in Spanish's place) and Korean (in
// Japanese's place) only with their lang- mod's files, without them it stays English. The European disc chooses its
// own languages; it has the Japanese text and letters too, so Japanese (and Korean with lang-ko) are given the same
// way there (its byte at 801E7DD8; 0 there is the subtitles off, left so). The Japanese disc (its main.dol the
// American one's, byte and letters at the same places) has the same text as the American: English, the European
// languages and Japanese from the disc, PT-BR and Korean with their mods. MGSTT_TEXT_LANG=0: the disc's.
//
// Korean (the Korean patch, from the Japanese disc): its lang-ko mod gives, under GGSEA4/ and GGSPA4/ (the American
// and the European discs'; GGSJA4/ the Japanese disc's),
// the patch's stage.dat, demo.dat, codec.dat, movie.dat and vox.dat, and ko-font.bin: the patch's letters, which it
// writes over the main.dol's (the same on the American and the Japanese discs) from 801B7400 ("MGSKOFNT", the address
// and the length, big-endian, then the bytes). The patch also changed the module's letter lookup (GlyphAddr, below).
namespace hle {
// (the European main.dol's data sit 0x1E0 lower than the American and Japanese one's: the same empty run there)
#if defined(MGSTT_REGION_PAL)
constexpr u32 kKoShift = 0x1E0u;
#else
constexpr u32 kKoShift = 0;
#endif
bool s_koFont = false;  // the Korean letters are in memory (GlyphAddr looks them up the patch's way)

bool koFontLoad(const std::string& mod) {
    const std::string path = filemods::modsDir() + mod + "/" + MGSTT_GAME_ID + "/ko-font.bin";
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) {
        logf("lang", "Korean letters: %s not found - the text stays English", path.c_str());
        return false;
    }
    std::vector<u8> d;
    u8 buf[1 << 16];
    for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) d.insert(d.end(), buf, buf + n);
    fclose(f);
    if (d.size() < 16 || memcmp(d.data(), "MGSKOFNT", 8) != 0) return false;
    const u32 at = ((u32(d[8]) << 24) | (u32(d[9]) << 16) | (u32(d[10]) << 8) | d[11]) - kKoShift,
              len = (u32(d[12]) << 24) | (u32(d[13]) << 16) | (u32(d[14]) << 8) | d[15];
    if (len != d.size() - 16 || at < addr::kMainText || at + len > addr::kMainDataEnd) return false;
    for (u32 i = 0; i < len; i++) wr8(at + i, d[16 + i]);
    logf("lang", "Korean letters: %u bytes at %08X (%s)", len, at, mod.c_str());
    return true;
}
}  // namespace hle

// On the Japanese and the Korean discs the language comes with the save: as it loads, a command of the stage's script puts
// it in the byte, and as the stage starts the script engine takes its own copy (language << 24, at +8 of its state),
// which picks the Codec's and the cutscenes' routines. A save brought from another edition says that edition's
// language: the byte came back within a frame, the copy did not, and the text stayed in English.
void textLangTick() {
    static const u32 kTextLang = gameSym("TextLanguage");
    static const bool on = kTextLang && (!rt::envGet("MGSTT_TEXT_LANG") || atoi(rt::envGet("MGSTT_TEXT_LANG")) != 0);
    if (!on) return;
    const u8 now = u8(rd8(kTextLang));
    if (now < 1 || now > 7) return;  // (not set yet; on the European disc 0 is the subtitles off)
    const std::string l = settings::languageNow();
#if defined(MGSTT_REGION_PAL)
    if (l != "ja" && l != "ko") return;  // (the European languages: the disc's own choice)
#elif defined(MGSTT_REGION_KOREAN)
    // (the menus in another language: the text stays the disc's or the save's - but not with the Brazilian translation's
    // files, which have no Korean: in Japanese's place they have Japanese)
    if (l != "ko" && l != "pt-br") return;
#endif
    const u8 want = l == "fr"                     ? 2
                    : l == "de"                   ? 3
                    : l == "it"                   ? 4
                    : (l == "es" || l == "pt-br") ? 5
                    : (l == "ja" || l == "ko")    ? 7
                                                  : 1;
#if defined(MGSTT_REGION_KOREAN)  // (Korean there: the patch's own text and letters, in Japanese's place)
    if (l == "pt-br" && filemods::replacedBy(discNumber(), "stage.dat").rfind("lang-", 0) != 0) return;
#else
    if (l == "pt-br" || l == "ko") {
        const std::string mod = filemods::replacedBy(discNumber(), "stage.dat");
        if (mod.rfind("lang-", 0) != 0) return;
        if (l == "ko" && !s_koFont) {
            static bool tried = false;
            if (tried) return;
            tried = true;
            if (!(s_koFont = koFontLoad(mod))) return;
        }
    }
#endif
    static u32 s_logged = 0;
    static const u32 kGcl = gameSym("GclState");
    if (const u32 had = kGcl ? rd32(kGcl + 8) : 0; had >> 24 >= 1 && had >> 24 <= 7 && had != u32(want) << 24) {
        wr32(kGcl + 8, u32(want) << 24);
        if (s_logged++ < 8) logf("lang", "the scripts' language: %u -> %u (%s)", had >> 24, want, l.c_str());
    }
    if (now == want) return;
    wr8(kTextLang, want);
    if (s_logged++ < 8) logf("lang", "codec and cutscene text: language %u -> %u (%s)", now, want, l.c_str());
}

// (issue 4, Korean) The module's letter lookup (r3 the letter's two bytes -> its 144-byte picture). The Korean patch
// changed two of its words: the kana's pictures from the patch's letters at 801B7400 (not through the pointer at
// 80546D28), and the lead bytes 84 and 85 (the Korean letters) looked up there too, after 83's, not among the kanji.
// While the Korean letters are in memory the lookup does as the patch's.
void hle_GlyphAddr(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("GlyphAddr"));
    if (!orig) fatal("hle_GlyphAddr: GlyphAddr is not hooked at its symbols.txt address");
    if (const u32 own = sceneCaptionLetter(c.r[3] & 0xFFFFu)) {  // (a cutscene's caption with the PlayStation's words)
        c.r[3] = own;
        return;
    }
    const u32 code = c.r[3] & ~0x6000u;
    orig(c);
    if (!s_koFont) return;
    const s32 lead = s32(code) >> 8;
    if (lead < 0x81 || lead > 0x85) return;  // (the kanji: as the game has it)
    constexpr u32 kBase = addr::kKoreanLetters - kKoShift;
    const u32 index = lead == 0x81 ? code - 0x8101u : lead == 0x82 ? code - 0x81B0u : code - 0x825Cu;
    const u32 a = kBase + index * 144u;
    c.r[3] = a < kBase ? kBase : a;
}

static thread_local u32 s_palLangWord = 0;  // (the language field's word, until its value is read)

// (codec and subtitles in the language) The European scripts pick the codec's and the cutscenes' text block by the
// language field (+0xE0: 1 English, 2 French, 3 German, 4 Italian, 5 Spanish - PT-BR's); on the American module that
// place is another variable, so the translation's text came in English. The script's variable reader gives the
// language chosen for that word instead. MGSTT_PAL_SCRIPT_LANG=0: the American place's value.
void hle_GclReadVar(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("GclReadVar"));
    if (!orig) fatal("hle_GclReadVar: GclReadVar is not hooked at its symbols.txt address");
    const u32 w = s_palLangWord, word = c.r[4], out = c.r[6], lr = u32(c.lr);
    s_palLangWord = 0;
    orig(c);
    static const u32 kLanguageReadLR = gameSym("GclReadVarLanguageLR");
    if (!w || word != w || !kLanguageReadLR || lr != kLanguageReadLR || !isMem1(out)) return;
    static const bool on = !rt::envGet("MGSTT_PAL_SCRIPT_LANG") || atoi(rt::envGet("MGSTT_PAL_SCRIPT_LANG")) != 0;
    const std::string l = settings::languageNow();
    const u32 v = l == "fr"                     ? 2
                  : l == "de"                   ? 3
                  : l == "it"                   ? 4
                  : (l == "es" || l == "pt-br") ? 5
                  : (l == "ja" || l == "ko")    ? 7
                                                : 1;
    static u32 s_logged = 0;
    if (s_logged++ < 16)
        logf("palvars", "language field read: American place %d, %s %u (%s)", s32(rd32(out)), on ? "given" : "kept", v,
             l.c_str());
    if (on) wr32(out, v);
}

// (issue 4) The lang-pt-br mod's stage.dat and demo.dat were made from the European disc, whose scripts name the
// game's variables (the record at *CardVars) by their European place: that record has 4 more bytes at +0xDE (the
// language; Japan's too), so from +0xE2 on each European place is the American one + 4. On the American module the
// translation's scripts wrote 4 bytes past each variable - +0x128 got 2000, the index of the module's 22-entry call
// table, and the game jumped to FFFFFFFF entering the first area. The script word reader, at its 6 callers that take
// a variable's name (the base in bits 20-23: 8 = the record, the place in the low 16 bits), moves those back 4 while
// a lang- mod gives the disc's stage.dat. The language's 4 bytes have no American place: left as they are, the value read
// given by hle_GclReadVar.
// MGSTT_PAL_SCRIPT_VARS=0: as before.
void hle_GclReadWord(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("GclReadWord"));
    if (!orig) fatal("hle_GclReadWord: GclReadWord is not hooked at its symbols.txt address");
    orig(c);
    static const bool on = !rt::envGet("MGSTT_PAL_SCRIPT_VARS") || atoi(rt::envGet("MGSTT_PAL_SCRIPT_VARS")) != 0;
    if (!on) return;
    const u32 w = c.r[3];
    if ((w & 0x00F00000u) != 0x00800000u || (w & 0xFFFFu) < 0xDEu) return;
    const u32 lr = u32(c.lr);
    static const u32 kNameCallers[6] = {gameSym("GclReadWordNameLR1"), gameSym("GclReadWordNameLR2"),
                                        gameSym("GclReadWordNameLR3"), gameSym("GclReadWordNameLR4"),
                                        gameSym("GclReadWordNameLR5"), gameSym("GclReadWordNameLR6")};
    if (!lr || std::find(std::begin(kNameCallers), std::end(kNameCallers), lr) == std::end(kNameCallers)) return;
    if (filemods::replacedBy(discNumber(), "stage.dat").rfind("lang-", 0) != 0) return;
    static std::set<u32> s_seen;  // (each variable logged once)
    const bool first = s_seen.size() < 256 && s_seen.insert(w).second;
    if ((w & 0xFFFFu) < 0xE2u) {
        // (the European language field: the American record has no such place, so the value is the language chosen,
        // given by GclReadVar below when the script reads it)
        if (lr == kNameCallers[0] && (w & 0xFFFFu) == 0xE0u) s_palLangWord = w;
        if (first) logf("palvars", "European language field %08X (lr %08X): the language chosen", w, lr);
        return;
    }
    c.r[3] = w - 4u;
    if (first) logf("palvars", "script variable %08X -> %08X (lr %08X)", w, c.r[3], lr);
}

namespace {
// (the mission log's texts per language) MGSTT_MSG_PROBE="<lo>-<hi>" (hex table ids):
// MGSTT_MSG_PROBE_AT ms after start, every text of each table, whole, to MGSTT_MSG_PROBE_FILE (id, index, hex per line)
void msgTests(Ctx& c, void (*orig)(Ctx&), s32 index, u32 table) {
    if (static const char* pr = rt::envGet("MGSTT_MSG_PROBE"); pr && *pr) {
        static bool done = false;
        static const u32 at = rt::envGet("MGSTT_MSG_PROBE_AT") ? u32(atoi(rt::envGet("MGSTT_MSG_PROBE_AT"))) : 60000u;
        if (!done && SDL_GetTicks() > at && rt::envGet("MGSTT_MSG_PROBE_FILE")) {
            done = true;
            char* e = nullptr;
            const u32 lo = u32(strtoul(pr, &e, 16)), hi = e && *e == '-' ? u32(strtoul(e + 1, nullptr, 16)) : lo;
            if (FILE* f = fopen(rt::envGet("MGSTT_MSG_PROBE_FILE"), "wb")) {
                for (u32 id = lo; id <= hi && hi - lo < 64; id++) {
                    u32 miss = 0;
                    for (u32 i = 0; i < 2048 && miss < 8; i++) {
                        const u32 a = msgGetQuiet(orig, c, id, i);
                        if (!isMem1(a)) {
                            miss++;
                            continue;
                        }
                        miss = 0;
                        fprintf(f, "%08X\t%u\t%08X\t", id, i, a);
                        for (u32 k = 0; k < 16384; k++) {
                            const u8 b = u8(rd8(a + k));
                            if (!b) break;
                            fprintf(f, "%02X", b);
                        }
                        fputc('\n', f);
                    }
                }
                fclose(f);
                logf("msgdump", "probe %08X-%08X written", lo, hi);
            }
        }
    }
    if (static const char* dump = rt::envGet("MGSTT_MSG_DUMP"); dump && *dump) {  // (test: a table's every text)
        static std::set<u32> s_dumped;
        const u32 want = u32(strtoul(dump, nullptr, 16));
        if ((want == 0 || want == table) && s_dumped.insert(table).second) {
            for (s32 i = 0; i < 96; i++) {
                Ctx c2 = c;
                c2.r[3] = msgGetQuiet(orig, c, table, u32(i));
                if (!isMem1(c2.r[3])) continue;  // (a table has holes)
                std::string hex, t;
                for (u32 k = 0; k < 400; k++) {
                    const u8 b = u8(rd8(c2.r[3] + k));
                    if (!b) break;
                    char h[3];
                    snprintf(h, sizeof h, "%02X", b);
                    hex += h, t += char(b);
                }
                logf("msgdump", "%08X %d [%s] \"%s\"", table, i, hex.c_str(), gameToUtf8(t).c_str());
            }
        }
    }
    orig(c);
    if (static const bool log = envFlag("MGSTT_MSG_LOG");
        log && isMem1(c.r[3])) {  // (every text the game asks for, once)
        static std::set<u64> s_logged;
        if (s_logged.insert((u64(table) << 32) | u32(index)).second && s_logged.size() < 4000) {
            std::string t;
            for (u32 i = 0; i < 300; i++) {
                const u8 b = u8(rd8(c.r[3] + i));
                if (!b) break;
                t += char(b);
            }
            logf("msg", "MsgGet %08X %d: \"%s\"", table, index, gameToUtf8(t).c_str());
        }
    }
}
}  // namespace

void hle_MsgGet(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("MsgGet"));
    if (!orig) fatal("hle_MsgGet: MsgGet is not hooked at its symbols.txt address");
    // (the mission log in the chosen language) The load list's mission log (MsgGet table
    // 00AC67BF, the same on the USA, Japan and Korea discs) holds 6 blocks of 80 texts: English, French, German, Italian,
    // Spanish (PT-BR's stage.dat: Portuguese) and the disc's Japanese / Korean. The American and Japanese games read the
    // English block whatever language is chosen; the text is taken from the block of the language chosen (Japanese /
    // Korean only on their own discs: their letters). MGSTT_MISSION_LOG_LANG=0: the game's own.
    if (c.r[3] == 0x00AC67BFu && c.r[4] < 480) {
        if (gameInTitle()) s_missionLogSeen.store(true);  // (the diary is open over the title)
        // (on the European disc the remap crashed the game as the diary was
        // left - a null read in the stage's loader, also without it; MGSTT_MISSION_LOG_LANG=0 went into the stage clean). The
        // European game already reads the block of its own language (PT-BR's stage.dat: the Spanish one): not remapped there.
        // back on in PAL too: the crash was ten a page's block freed as the list was left for the stage (see
        // tenTeardown); the remap only changed the heap's layout so the freed block got reused (5/5 crashed freeing,
        // 4/4 clean keeping it)
        static const bool mlOff =
            rt::envGet("MGSTT_MISSION_LOG_LANG") && atoi(rt::envGet("MGSTT_MISSION_LOG_LANG")) == 0;
        const std::string ml = settings::languageNow();
        int blk = ml == "en"                      ? 0
                  : ml == "fr"                    ? 1
                  : ml == "de"                    ? 2
                  : ml == "it"                    ? 3
                  : (ml == "es" || ml == "pt-br") ? 4
                                                  : -1;
#if defined(MGSTT_REGION_JAPAN) || defined(MGSTT_REGION_KOREAN)
        if (ml == "ja" || ml == "ko") blk = 5;
#endif
        const u32 want = blk < 0 ? c.r[4] : u32(blk) * 80u + c.r[4] % 80u;
        if (!mlOff && want != c.r[4]) {
            const u32 a = msgGetQuiet(orig, c, c.r[3], want);
            if (isMem1(a) && rd8(a)) {
                static u32 s_mlLogged = 0;
                if (s_mlLogged++ < 8) logf("lang", "mission log %u -> %u (%s)", c.r[4], want, ml.c_str());
                if (envFlag("MGSTT_GLYPH_TEST") || envFlag("MGSTT_GLYPH_PAIR_TEST")) {
                    static const std::string g = envFlag("MGSTT_GLYPH_PAIR_TEST") ? glyphPairText() : glyphTestText();
                    for (u32 k = 0; k <= g.size(); k++) wr8(a + k, k < g.size() ? u8(g[k]) : 0);
                }
                orig(c);
                c.r[3] = a;
                return;
            }
        }
    }
    if (kCardTable && c.r[3] == kCardTable && c.r[4] < 48) {
        const Ctx before = c;
        if (const u32 a = cardMsgFor(orig, before, c.r[4])) {
            orig(c);
            c.r[3] = a;
            return;
        }
    }
    const s32 index = s32(c.r[4]);
    const u32 table = c.r[3];
    msgTests(c, orig, index, table);
    if (s_optHelpRow < 0 || !isMem1(c.r[3])) return;
    const std::string lang = settings::languageNow();
    if (lang == "ja" || lang == "ko") return;  // (their own text and letters: left as they are)
    std::string own;
    for (u32 i = 0; i < 400; i++) {
        const u8 b = u8(rd8(c.r[3] + i));
        if (!b) break;
        own += char(b);
    }
    const std::string was = gameToUtf8(own);
    std::string text;
    if (s_optHelpRow == 4 && index == 8 && !envFlag("MGSTT_OPT_LANG_ROW"))  // (the language is ours, GAME > Language)
        text = lang == "pt-br" ? "Liga ou desliga as legendas."
               : lang == "fr"  ? "Active ou désactive les sous-titres."
               : lang == "de"  ? "Schaltet die Untertitel ein oder aus."
               : lang == "it"  ? "Attiva o disattiva i sottotitoli."
               : lang == "es"  ? "Activa o desactiva los subtítulos."
                               : "Turn subtitles ON/OFF.";
    else if (s_optHelpRow == 9 && index == 17)
        text = lang == "pt-br" ? "Abre as configurações do PC: gráficos, tela, som e mods."
               : lang == "fr"  ? "Ouvre les réglages du PC : graphismes, écran, son et mods."
               : lang == "de"  ? "Öffnet die PC-Einstellungen: Grafik, Bild, Ton und Mods."
               : lang == "it"  ? "Apre le impostazioni del PC: grafica, schermo, audio e mod."
               : lang == "es"  ? "Abre la configuración del PC: gráficos, pantalla, sonido y mods."
                               : "Opens the PC settings: graphics, display, sound and mods.";
#if !defined(MGSTT_REGION_PAL)
    // (every screen in the language chosen: PT-BR on the American disc had
    // the help lines in English) the European disc's help line for that row in the language (optmsg.inc, from dumps);
    // Japan / Korea: plain letters (their text routine). MGSTT_OPT_HELP_LANG=0: the disc's.
    else if (const char* t = optMsgFor(lang, index);
             t && !(rt::envGet("MGSTT_OPT_HELP_LANG") && !strcmp(rt::envGet("MGSTT_OPT_HELP_LANG"), "0")))
#if defined(MGSTT_REGION_JAPAN)
        text = asciiFold((lang == "pt-br" ? utf8ToGame(fixPtBr(gameToUtf8(t))) : std::string(t)).c_str());
#else
        text = lang == "pt-br" ? fixPtBr(gameToUtf8(t)) : gameToUtf8(t);  // (the PT-BR fixes the European disc gets)
#endif
#endif
    else if (lang == "pt-br") text = fixPtBr(was);
    static std::string s_told[32];
    const int slot = std::clamp(index, 0, 31);
    if (s_told[slot] != lang + was) {
        s_told[slot] = lang + was;
        logf("menu", "Options help %d (row %d, %s): \"%s\"%s%s%s", index, s_optHelpRow, lang.c_str(), was.c_str(),
             text.empty() || text == was ? "" : " -> \"", text.empty() || text == was ? "" : text.c_str(),
             text.empty() || text == was ? "" : "\"");
    }
    if (text.empty() || text == was) return;
    std::string out = utf8ToGame(text);
    if (out.size() > 250) out.resize(250);
    for (size_t i = 0; i < out.size(); i++) wr8(kOptHelpBuf + u32(i), u8(out[i]));
    wr8(kOptHelpBuf + u32(out.size()), 0);
    c.r[3] = kOptHelpBuf;
}

}  // namespace rt
