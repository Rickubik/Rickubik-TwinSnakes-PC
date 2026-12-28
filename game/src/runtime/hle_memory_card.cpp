// The game module: the PSX menu colours and the memory card list.
#include "hle_game_internal.h"
#include "dev_saves.h"

#include <aurora/dissolve.h>

namespace rt {

// --- The PSX menu's colour cycle (HUE2) ---------------------------------------------------------------------------
// The PSX menu colours (HUE2): with the
// PSX title mod on, the main menu's background - the 49 wavy strips the title actor copies (TitleStrips, PAL
// 7F1B8938) - cycles its colours: an exact 3-stage TEV hue rotation (513 phases, hue_table.inc) and, as the
// cycle peaks, five additive red glows. The labels and the rest stay the game's. The phase is the actor's own
// (+0x324 its countdown, +0x328 the period, +0x334 the kind; PAL 50 Hz). Before the strips' GXBegin the TEV is set up
// (the game's own GX functions); before the empty call that ends the strips
// (TitleStripsEnd) the glows are drawn and the GX state the strips had is put back. Every region: the GX functions are
// written below at their European DOL addresses; the American, Japanese and Korean DOLs have the same functions (the
// same bytes, the same __GXData at r2-0x7A60) 0x9B4 further on (found byte for byte in each).
#include "hue_table.inc"
namespace hle {
#if defined(MGSTT_REGION_PAL)
constexpr u32 kGxShift = 0;
#else
constexpr u32 kGxShift = 0x9B4;
#endif
bool s_inStrips = false, s_hueActive = false;
std::atomic<unsigned> s_cardHuePhase{0};
u32 s_stripActor = 0, s_hueGx = 0, s_huePhase = 0, s_hueRaw = 0, s_hueGenmode = 0, s_hueTm1 = 0, s_hueTm2 = 0,
    s_hueTcenab = 0;
constexpr u16 kHueShadow[14] = {0x100, 0x104, 0x130, 0x134, 0x138, 0x170, 0x174,
                                0x178, 0x1B0, 0x1B4, 0x1B8, 0x1BC, 0x1C0, 0x1C4};
u32 s_hueSaved[14];

u32 huePhase(s32 countdown, s32 period, s32 kind) {
    if (kind || period <= 0 || period >= 0x4000) return 0;
    const s64 t = s64(4) * period - countdown;
    if (t <= 0 || t >= 4 * s64(period)) return 0;
    const u32 raw = u32((t << 8) / period);
    return raw > 512 ? 1024 - raw : raw;
}
// a GX function of the game's (its DOL), on a copy of the context with its stack below the caller's
void gxCall(const Ctx& c, u32 addr, std::initializer_list<u32> args) {
    static Ctx g;
    g = c;
    g.r[1] = c.r[1] - 512;
    int i = 3;
    for (u32 a : args) g.r[i++] = a;
    g.lr = 0;
    addr += kGxShift;  // (the European address -> this disc's)
    const GuestFn f = lookupFn(addr);
    if (!f) fatal("HUE2: no recompiled GX function at %08X", addr);
    f(g);
}
void gxColor(const Ctx& c, u32 index, u8 r, u8 g, u8 b, u8 a) {
    const u32 at = c.r[1] - 32;  // (below the caller's frame, above ours)
    wr8(at, r), wr8(at + 1, g), wr8(at + 2, b), wr8(at + 3, a);
    gxCall(c, 0x800450B4u, {index, at});  // GXSetTevKColor
}
void hueBegin(const Ctx& c) {
    const u32 actor = s_stripActor;
    if ((!gfx::psxTitleHueOn() && !(cardGlassProbe() && cardTitleLoadActive())) || !isMem1(actor) ||
        !isMem1(actor + 0x338) || c.r[2] < 0x7A60u)
        return;
    const s32 countdown = s32(rd32(actor + 0x324)), period = s32(rd32(actor + 0x328)), kind = s32(rd32(actor + 0x334));
    const u32 phase = huePhase(countdown, period, kind);
    s_cardHuePhase.store(phase);
    static u32 logged = 0;
    if (logged < 3 && phase) {
        logged++;
        logf("gfx", "HUE2: the menu's strips at phase %u (actor %08X: countdown %d, period %d, kind %d)", phase, actor,
             countdown, period, kind);
    }
    const u8* e = hue_table[phase];
    if (e[0] == 0 && e[1] == 255 && e[2] == 0 && e[3] == 0) return;  // (identity)
    const u32 gp = rd32(c.r[2] - 0x7A60u);
    if (!isMem1(gp) || !isMem1(gp + 0x5B0)) return;
    s_hueGx = gp;
    s_huePhase = phase;
    s_hueRaw = u32(((s64(4) * period - countdown) << 8) / period);
    for (int i = 0; i < 14; i++) s_hueSaved[i] = rd32(gp + kHueShadow[i]);
    s_hueGenmode = rd32(gp + 0x204), s_hueTm1 = rd32(gp + 0x558), s_hueTm2 = rd32(gp + 0x55C),
    s_hueTcenab = rd32(gp + 0x598);
    s_hueActive = true;
    const u32 alpha0 = s_hueSaved[5], texswap = (alpha0 >> 2) & 3u;
    gxColor(c, 0, e[0], e[1], e[2], 255);
    gxCall(c, 0x80045228u, {1, 1, 2, 0, 3});  // GXSetTevSwapModeTable: GBR
    gxCall(c, 0x80045228u, {2, 2, 0, 1, 3});  //                        BRG
    gxCall(c, 0x80044E64u, {0, 15, 8, 14, 15});  // GXSetTevColorIn
    gxCall(c, 0x80044EECu, {0, 0, 0, 0, 1, 0});  // GXSetTevColorOp
    gxCall(c, 0x80045128u, {0, 0x10});  // GXSetTevKColorSel
    gxCall(c, 0x800451E0u, {0, alpha0 & 3u, 1});  // GXSetTevSwapMode
    for (u32 stage = 1; stage <= 2; stage++) {
        gxCall(c, 0x80044C2Cu, {stage});
        gxCall(c, 0x80045378u, {stage, 0, 0, 255});  // GXSetTevOrder
        gxCall(c, 0x80044E64u, {stage, 15, 8, 14, 0});
        gxCall(c, 0x80044EECu, {stage, (e[3] >> (stage - 1)) & 1u, 0, 0, stage == 2 ? 1u : 0u, 0});
        gxCall(c, 0x80044EA8u, {stage, 7, 7, 7, 0});  // GXSetTevAlphaIn
        gxCall(c, 0x80044F54u, {stage, 0, 0, 0, 1, 0});  // GXSetTevAlphaOp
        gxCall(c, 0x80045128u, {stage, stage == 1 ? 0x14u : 0x18u});
        gxCall(c, 0x800451E0u, {stage, 0, stage == 1 ? texswap : 2u});
    }
    gxCall(c, 0x80045514u, {3});  // GXSetNumTevStages
}
void hueEnd(const Ctx& c) {
    if (!s_hueActive) return;
    s_hueActive = false;
    const u32 gp = s_hueGx;
    const unsigned strength = hue_envelope[s_huePhase];
    if (strength) {  // the five red glows, growing with the cycle
        gxCall(c, 0x80045514u, {1});
        gxCall(c, 0x80045128u, {0, 0x0D});
        gxCall(c, 0x80045884u, {1, 1, 1, 3});  // GXSetBlendMode: additive
        static const unsigned weights[] = {56, 46, 36, 26, 18};
        for (unsigned layer = 0; layer < 5; layer++) {
            const unsigned red = (weights[layer] * strength) >> 8;
            gxColor(c, 1, u8(red), u8(red >> 4), 0, 255);
            const unsigned w = 0x1000 + (((layer + 1) * s_hueRaw * 164) >> 10),
                           h = 0xE00 + (((layer + 1) * s_hueRaw * 143) >> 10);
            gxCall(c, 0x80042458u, {0x80, 4, 4});  // GXBegin: quads, the strips' vertex format
            for (unsigned corner = 0; corner < 4; corner++) {
                const bool right = corner == 1 || corner == 2, bottom = corner >= 2;
                wr16(0xCC008000u, u16(right ? 0x1000 + w : 0x1000 - w));
                wr16(0xCC008000u, u16(bottom ? 0xE00 + h : 0xE00 - h));
                wr16(0xCC008000u, right ? 0x1000u : 0u);
                wr16(0xCC008000u, bottom ? 0x1000u : 0u);
            }
        }
        gxCall(c, 0x80045884u, {2, 0, 0, 3});
    }
    for (int i = 0; i < 14; i++) {  // the strips' TEV back, as it was
        wr8(0xCC008000u, 0x61);
        wr32(0xCC008000u, s_hueSaved[i]);
        wr32(gp + kHueShadow[i], s_hueSaved[i]);
    }
    wr32(gp + 0x558, s_hueTm1), wr32(gp + 0x55C, s_hueTm2), wr32(gp + 0x598, s_hueTcenab);
    wr32(gp + 0x5AC, rd32(gp + 0x5AC) | 1u);
    wr8(gp + 2, 0), wr8(gp + 3, 0);
    gxCall(c, 0x80045514u, {((s_hueGenmode >> 10) & 15u) + 1u});
}
}  // namespace hle

void hle_TitleStrips(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("TitleStrips"));
    if (!orig) fatal("hle_TitleStrips: TitleStrips is not hooked at its symbols.txt address");
    s_stripActor = c.r[3];
    if (envFlag("MGSTT_CARD_GLASS_TRACE")) {
        static unsigned seen = 0;
        if (cardTitleLoadActive() && seen++ < 24)
            logf("card", "glass: native TitleStrips active, VI=%u", viRetraceCount());
    }
    s_inStrips = true;
    orig(c);
    s_inStrips = false;  // (before the glows' own GXBegin)
    if (s_hueActive) hueEnd(c);
}
void hle_GXBegin(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("GXBegin"));
    if (!orig) fatal("hle_GXBegin: GXBegin is not hooked at its symbols.txt address");
    if (s_inStrips && !s_hueActive) {
        s_inStrips = false;  // (the first one only; the glows' own GXBegin goes through here too)
        const Ctx keep = c;
        hueBegin(c);
        c = keep;
        s_inStrips = true;
    }
    orig(c);
}
void hle_TitleStripsEnd(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("TitleStripsEnd"));
    if (!orig) fatal("hle_TitleStripsEnd: TitleStripsEnd is not hooked at its symbols.txt address");
    if (s_inStrips && s_hueActive) {
        s_inStrips = false;
        hueEnd(c);
        s_inStrips = true;
    }
    orig(c);
}

// --- The memory card list -------------------------------------------------------------------
// LOAD GAME goes straight to the save list, one B there goes back to the title menu, and
// LB / RB (Page Up / Page Down) turn real pages of 7 - the 8th row, which only peeked at the next page, hidden; going
// past the last row turns the page too. All through the card screen's own state, before its update (CardUpdate, r3
// the actor, level 6): +0x34 the mode (0 LOAD GAME from the title menu, 1/2 the save screens), +0x38 its window
// animating, +0x88 the result, +0x8C the state (1 look at the card, 2 the MEMORY CARD A box waiting for A, 3 read the
// card, 5 the save list, 0x13 leaving). The list L = actor+0x128: +0x00 its data D (actor+0x340), +0x0C the top row,
// +0x40 rows (7), +0x44 rows scrolled past the last one, +0x2C..+0x34 its clip targets, +0x58 its draw callback
// (SaveListDraw), +0x8C + 0x24 r the root element of row r (+0x18 flag 0x8000: hidden); D+0x4008 the saves, D+0x400A
// the cursor, D+0x400B locked. MGSTT_CARD_LIST=0: off.
extern volatile u32 g_irqLine;  // (events.cpp: cardGuestCall below)
namespace hle {
CardListState s_cardList;
std::atomic<unsigned> s_devRowMask{0};
std::atomic<bool> s_titleLoadActor{false};
std::atomic<bool> s_gameSaveActor{false};  // the card screen in play (modes 1/2: Mei Ling's save)
std::atomic<u64> s_titleLoadIntentUntil{0};
std::atomic<float> s_devX[10]{}, s_devY[10]{}, s_devPart[10]{};  // (each mark's row: its place, how much of it shows)
std::atomic<u32> s_devAt{0};  // (the retrace they were last told)
std::atomic<unsigned> s_devSelected{~0u};
std::atomic<bool> s_deleteReady{false};
std::atomic<int> s_deletePrompt{0}, s_deleteReq{0}, s_deleteRow{-1};
std::atomic<bool> s_duplicateMode{false};
std::vector<u8> s_deleteSnapshot;
void resetDeletePrompt() {
    s_deleteReady = false;
    s_deletePrompt = 0;
    s_deleteReq = 0;
    s_deleteRow = -1;
    s_duplicateMode = false;
    s_deleteSnapshot.clear();
}
bool cardDeleteEnabled() {
    if (rt::envGet("MGSTT_CARD_DELETE_UI") && atoi(rt::envGet("MGSTT_CARD_DELETE_UI")) == 0) return false;
    if (!envFlag("MGSTT_BACKGROUND")) return true;
    // automated runs delete only on the disposable card they name
    return envFlag("MGSTT_TEST_CARD_DELETE") && isTestCard(cardImagePath(0));
}
bool nativeSelectedFile(u32 D, std::vector<u8>& file, int& cur, std::string& error) {
    const int count = s8(rd8(D + 0x4008));
    cur = s8(rd8(D + 0x400A));
    if (cur < 0 || cur >= count || count > 127 || s8(rd8(D)) != 0) return false;
    const u32 row = D + 0x88 + 0x6C * u32(cur);
    if (!isMem1(row + 0x6B)) return false;
    std::string name, id;
    for (u32 k = 0; k < 32 && rd8(row + k); ++k) name += char(rd8(row + k));
    for (u32 k = 0; k < 6; ++k) id += char(rd8(row + 0x28 + k));
    std::vector<u8> image;
    return id == std::string(MGSTT_CARD_FILE).substr(0, 6) && cardCurrentImage(0, image) &&
           card::findExactFile(image, id, name, file, error);
}
std::atomic<bool> s_cardListUp{false}, s_cardAskUp{false};  // (the list; the question over it)
std::atomic<u32> s_cardListAt{0};  // (the retrace of the list's last update: the screen may go without a word)
// The ready-page hold (save-list-20261114/ready-pages, card_hold_frame):
// the save list opens with the game's seven rows and becomes ten a page a few frames later, so for those frames the
// screen kept the picture before. Held from the card screen's arrival in a save list (mode 0-2) until ten a page has
// laid its rows out; let go at once for anything else the screen shows (an error, a question: state past 5, not a
// list), when the screen stops updating (gone) and after 3.5 s whatever happens; then two more pictures held (the VI
// can still show the old XFB). The guest thread sets it, the GX thread takes it per complete picture: atomics.
std::atomic<bool> s_cardHeld{false};
std::atomic<bool> s_cardSoftReveal{false};
std::atomic<int> s_cardReveal{0};
std::atomic<bool> s_tenRowsPartial{false};  // (some of the ten rows still hidden: the DEV marks wait)
std::atomic<unsigned> s_cardHeldPictures{0};
std::atomic<bool> s_cardHoldA{false};
std::atomic<u64> s_cardHeldSince{0}, s_cardSeenAt{0};
void cardHoldRelease(const char* why) {
    s_cardSoftReveal = false;
    if (!s_cardHeld.exchange(false)) return;
    s_cardReveal.store(2);
    logf("card", "ready page: %s", why);
}

// (returns the call's r3; 0 when there is no such function)
// With interrupts off (MSR EE clear in the copy) - as the game itself brackets its critical parts
// with OSDisableInterrupts: an interrupt taken at a safepoint inside one of our calls ran its handler, and maybe a
// thread switch, on this copied context, in the middle of the ten-row setup. The USA disc with 26 saves stopped there
// (FATAL reads 4BFFD525 / 00000006 in the switch); any stall of the host (here a memory scan; a 20 ms delay without
// it did the same) opened the window. The interrupts pending meanwhile are taken at the game's next safepoint.
// MGSTT_CARD_CALL_IRQ=1: as before.
u32 cardGuestCall(const Ctx& c, u32 addr, std::initializer_list<u32> args) {
    static Ctx g;
    g = c;
    g.r[1] = c.r[1] - 512;
    int i = 3;
    for (u32 a : args) g.r[i++] = a;
    g.lr = 0;
    static const bool irqOff = !rt::envGet("MGSTT_CARD_CALL_IRQ") || atoi(rt::envGet("MGSTT_CARD_CALL_IRQ")) == 0;
    if (irqOff) g.msr &= ~0x8000u;
    const GuestFn f = addr ? lookupFn(addr) : nullptr;
    if (!f) return 0;
    g.r[3] = i > 3 ? g.r[3] : 0;
    f(g);
    if (irqOff && g_irqLine) g_irqPending = 1;  // (a safepoint inside cleared the flag without delivering)
    return g.r[3];
}

// --- Ten saves a page ---
// The card screen's layout (the disc's own) has 8 row elements: 7 rows and one that peeks at the next save. Ten a page
// needs three more: two drawn (rows 9 and 10) and one that takes the peek's writes and is never drawn. They are copies
// of row 8's nodes: the run(s) of heap blocks from row 8's root to the end of its last node (header 0x20 bytes before
// each payload: +0x10 0xC001C01D, +0x14 the heap, +0x1C the block size) copied into one block of ours (the game's
// malloc, freed with its free when the list leaves); every word pointing into the runs moves with them. The two drawn
// copies hang under the list's frame after row 8 (+0x0C next sibling, +0x08 previous, the frame's +0x04 last child);
// the third is linked to nothing. Each copied node's +0x10 (the engine's free hook) becomes a blr: nothing of ours
// is handed to the heap by the engine. Rows sit at element +0x28 = 20 r (+0x24 x); a native row's record position
// (the scene's records: +0 0x5CE356 + row, +8 element, +0x10 position) moves with it. The list's arrows (L+0x5C/0x60)
// point at a dummy in our block and stay hidden. The selection shows by the rows' text opacity (110 / 64); up / down
// are ours (input::cardUdCapture), LB/RB turn ten with a slide. Any check that fails leaves 7 a page.
// MGSTT_CARD_TEN=0: off.
constexpr u32 kTenMaxNodes = 192, kHeapMagic = 0xC001C01Du;
struct TenRun {
    u32 lo, hi, off;
};
struct CardTen {
    u32 actor = 0, block = 0, ext = 0, base7 = 0, parent = 0, dummy = 0;
    u32 set[11][9] = {}, pos[11] = {}, orig[3][9] = {}, arrows[2] = {};
    u32 textAlpha[10][kTenMaxNodes] = {};
    unsigned textCount[10] = {}, visibleSlots = 0, repairs = 0;
    int loggedPage = 0, animDir = 0;
    bool live = false, failed = false, redrawPending = false, posAll = false;
    u64 animMs = 0, redrawAt = 0;
    u64 askAt = 0, backAt = 0;  // (the question over the list came up / was answered NO: tenQuestion)
    bool out = false;           // (B in the list: the whole of it goes)
    TenRun runs[kTenMaxNodes] = {};
    unsigned nruns = 0;
};
CardTen s_ten;
bool m1(u32 a, u32 n) { return isMem1(a) && isMem1(a + n - 1); }
u32 f2u(float f) {
    u32 u;
    memcpy(&u, &f, 4);
    return u;
}
bool tenInside(u32 w) {
    for (unsigned r = 0; r < s_ten.nruns; r++)
        if (w >= s_ten.runs[r].lo && w < s_ten.runs[r].hi) return true;
    return false;
}
u32 tenReloc(u32 w, u32 dst) {
    for (unsigned r = 0; r < s_ten.nruns; r++)
        if (w >= s_ten.runs[r].lo && w < s_ten.runs[r].hi) return dst + s_ten.runs[r].off + (w - s_ten.runs[r].lo);
    return w;
}
// A pointer to where a block's header is points at no block: it is the end of what the block before holds (a list's
// begin and end). It goes with that one. The second time the list was opened, the heap in pieces, one of row 8's fell on
// the header of another row's node, was taken for a pointer into it, and the list stayed at the game's own seven rows.
bool tenHeaderAt(u32 w, u32 heap) {
    return !(w & 0x1F) && m1(w, 0x20) && rd32(w + 0x10) == kHeapMagic && rd32(w + 0x14) == heap;
}
int tenEndOf(u32 w) {  // the run that ends there, -1 none
    for (unsigned r = 0; r < s_ten.nruns; r++)
        if (w == s_ten.runs[r].hi) return int(r);
    return -1;
}
// the root and every node under it (+0x04 last child, +0x08 previous sibling)
unsigned tenNodes(u32 root, u32* out, unsigned cap) {
    unsigned n = 0, head = 0;
    out[n++] = root;
    while (head < n) {
        u32 ch = rd32(out[head++] + 4);
        unsigned guard = 0;
        while (ch) {
            if (n >= cap || ++guard > 64 || !m1(ch, 0x40)) return 0;
            for (unsigned i = 0; i < n; i++)
                if (out[i] == ch) return 0;
            out[n++] = ch;
            ch = rd32(ch + 8);
        }
    }
    return n;
}
// live blocks of one heap from the header at h to end, unbroken; their headers noted
bool tenWalk(u32 h, u32 end, u32 heap, u32* hdr, u32& nh) {
    while (h < end) {
        if (!m1(h, 0x20)) return false;
        const u32 sz = rd32(h + 0x1C);
        if (rd32(h + 0x10) != kHeapMagic || rd32(h + 0x14) != heap || (sz & 0x80000000u) || sz < 0x20 || h + sz > end ||
            nh >= kTenMaxNodes * 2)
            return false;
        hdr[nh++] = h;
        h += sz;
    }
    return true;
}
// Regression: after briefing/EXTRAS, the save list remained at seven rows per
// page, the 8th row blinking on each move) with the heap fragmented, row 8's own nodes lay in 22 runs and one of them
// pointed at a block of row 8's own that is no node of its tree (811ADF40): refused. That block is taken into the copy
// when it is a live block of the same heap that no node of rows 1-7 points into. MGSTT_CARD_TEN_ADOPT=0: refused.
// Further failures: a chain of eight owned blocks (the limit), or a block another row
// points at too) 0 refused (a node of another row), 1 taken into the copy, 2 left shared: the copies point at the same
// object (a block the other rows use too, or no heap block at all - the font, a texture). Only a pointer INTO another
// row's own nodes refuses now. MGSTT_CARD_TEN_SHARED=0: off (a shared one refuses).
int tenAdopt(u32 L, u32 w, u32 heap, u32* hdr, u32& nh, u32& total) {
    static const bool on = !rt::envGet("MGSTT_CARD_TEN_ADOPT") || atoi(rt::envGet("MGSTT_CARD_TEN_ADOPT")) != 0;
    static const bool shared = !rt::envGet("MGSTT_CARD_TEN_SHARED") || atoi(rt::envGet("MGSTT_CARD_TEN_SHARED")) != 0;
    if (!on || s_ten.nruns >= kTenMaxNodes || nh >= kTenMaxNodes * 2) return 0;
    static u32 other[kTenMaxNodes];
    // the other rows' own nodes: a pointer into one of them is never followed
    for (int k = 0; k < 7; k++) {
        const u32 root = rd32(L + 0x8C + 0x24 * u32(k));
        const unsigned n = root ? tenNodes(root, other, kTenMaxNodes) : 0;
        for (unsigned i = 0; i < n; i++) {
            const u32 oh = other[i] - 0x20, osz = m1(oh, 0x20) ? rd32(oh + 0x1C) : 0;
            if (w >= oh && w < oh + osz) return 0;
        }
    }
    u32 h = 0;
    bool header = true;
    for (u32 back = 0x20; back <= 0x1000 && !h && header; back += 0x20) {
        const u32 c = (w & ~0x1Fu) - back;
        if (!m1(c, 0x20) || rd32(c + 0x10) != kHeapMagic) continue;
        const u32 sz = rd32(c + 0x1C);
        if (rd32(c + 0x14) != heap || (sz & 0x80000000u) || sz < 0x20 || sz > 0x2000 || (sz & 0x1F) || w >= c + sz ||
            !m1(c, sz)) {
            header = false;
            break;
        }
        h = c;
    }
    if (!h) return shared ? 2 : 0;  // (no block of that heap holds it: not the row's)
    const u32 e = h + rd32(h + 0x1C);
    for (unsigned r = 0; r < s_ten.nruns; r++)
        if (h < s_ten.runs[r].hi && e > s_ten.runs[r].lo) return 0;
    for (int k = 0; k < 7; k++) {  // (another row points at it too: shared)
        const u32 root = rd32(L + 0x8C + 0x24 * u32(k));
        const unsigned n = root ? tenNodes(root, other, kTenMaxNodes) : 0;
        for (unsigned i = 0; i < n; i++) {
            const u32 oh = other[i] - 0x20, osz = m1(oh, 0x20) ? rd32(oh + 0x1C) : 0;
            if (osz > 0x4000 || !m1(oh, osz)) continue;
            for (u32 p = oh + 0x20; p < oh + osz; p += 4)
                if (rd32(p) >= h && rd32(p) < e) return shared ? 2 : 0;
        }
    }
    if (total + (e - h) > 0x6000) return 0;
    s_ten.runs[s_ten.nruns++] = {h, e, total};
    total += e - h;
    hdr[nh++] = h;
    logf("card", "ten a page: row 8's own block %08X (0x%X bytes) taken into the copy", h, e - h);
    return 1;
}
void tenHeaders(const char* when);
u32 s_tenPoisonBlock = 0, s_tenPoisonSize = 0;  // (tenPoisonCheck)
bool tenFail(const char* why, u32 a, u32 b) {
    s_ten.failed = true;
    logf("card", "ten a page refused: %s (%08X %08X); the list stays at 7 a page", why, a, b);
    return false;
}
// the list's entries: the saves, and the save screen's "new save" row after the last
int tenEntries(u32 L, u32 D, int count) {
    const u32 mode = rd32(L + 0x18);
    const bool append = mode != 0 && mode != 3 && s8(rd8(D + 5)) != 0 && rd8(L + 0x53) == 0;
    return count + (append ? 1 : 0);
}
void tenPlace(int set, int slot, float x) {
    const u32 root = s_ten.set[set][0], pos = s_ten.pos[set];
    const float y = 20.0f * float(slot);
    wr32(root + 0x24, f2u(x));
    wr32(root + 0x28, f2u(y));
    if (pos) {
        wr32(pos, f2u(x));
        wr32(pos + 4, f2u(y));
    }
}
void tenRows(u32 L) {
    for (int j = 0; j < 10; j++) {
        for (int w = 0; w < 9; w++) wr32(L + 0x8C + 0x24 * u32(j) + 4 * u32(w), s_ten.set[j][w]);
        tenPlace(j, j, 0.0f);
    }
    for (int w = 0; w < 9; w++) wr32(L + 0x8C + 0x24 * 10 + 4 * u32(w), s_ten.set[10][w]);
}
void tenVisible(u32 el, bool visible) {
    if (!el || !m1(el, 0x20)) return;
    const u32 fl = rd32(el + 0x18), want = visible ? fl & ~0x8000u : fl | 0x8000u;
    if (fl != want) wr32(el + 0x18, want);
}
void tenSyncLayout(u32 L, u32 D, int count) {
    auto& t = s_ten;
    const u32 top = rd32(L + 0x0C);
    const int entries = tenEntries(L, D, count);
    const u32 total = entries > 0 ? u32(entries) : 0;
    t.visibleSlots = std::min(top < total ? total - top : 0u, 10u);
    const int selected = s8(rd8(D + 0x400A)) - int(top);
    unsigned visible = 0;
    for (int slot = 0; slot < 10; slot++) {
        const u32 root = t.set[slot][0];
        tenVisible(root, u32(slot) < t.visibleSlots);
        if (u32(slot) < t.visibleSlots) {
            const u8 alpha = slot == selected ? 110 : 64;  // (the text nodes' opacity; root +0x20 is its scale)
            for (unsigned i = 0; i < t.textCount[slot]; i++)
                if (rd8(t.textAlpha[slot][i]) != alpha) wr8(t.textAlpha[slot][i], alpha);
            if (!t.animMs && (rd32(root + 0x24) || rd32(root + 0x28) != f2u(20.0f * float(slot))))
                tenPlace(slot, slot, 0.0f);
        }
        visible += (rd32(root + 0x18) & 0x8000) == 0;
    }
    if (t.loggedPage != int(top / 10 + 1) && !t.redrawPending) {
        t.loggedPage = int(top / 10 + 1);
        logf("card", "ten a page: page %d, %u rows shown (top %u, %d saves)", t.loggedPage, visible, top, count);
    }
    tenVisible(t.set[10][0], false);
    tenVisible(t.arrows[0], false);
    tenVisible(t.arrows[1], false);
}
// The question over the list ("Load file?") and back. The game has a clip for each of its own rows - the chosen one
// slides to the top as the others fade; NO: the question fades first (about 0.2 s), then the same backwards - and none
// for rows 9 and 10. Those are done here, the same way and as fast; with one of the game's rows chosen, 9 and 10 fade
// with the others. The list is not laid out again until it is back: it was, at once, and the ten rows showed for 0.2 s,
// went, and came back with the game's clip.
constexpr float kAskMs = 200.f;
void tenSlotAlpha(int slot, float part, int selected) {
    auto& t = s_ten;
    const u8 alpha = u8(std::lround((slot == selected ? 110.f : 64.f) * part));
    for (unsigned i = 0; i < t.textCount[slot]; i++)
        if (rd8(t.textAlpha[slot][i]) != alpha) wr8(t.textAlpha[slot][i], alpha);
    tenVisible(t.set[slot][0], u32(slot) < t.visibleSlots && alpha > 1);
}
// how much of the game's own rows shows (0..1), from one that is not the chosen one
float tenNativePart(int selected) {
    const int row = selected == 7 ? 6 : 7;
    return s_ten.textCount[row] ? std::clamp(float(rd8(s_ten.textAlpha[row][0])) / 64.f, 0.f, 1.f) : 0.f;
}
void tenQuestion(u32 L, u32 D, u32 in, u32 out) {  // (after the game's update)
    auto& t = s_ten;
    const u64 now = SDL_GetTicks();
    if (in == 5 && out == 6) t.askAt = now, t.backAt = 0;
    if (in >= 6 && in <= 10 && out == 5) t.backAt = now;
    if (out >= 11) t.askAt = t.backAt = 0;
    if (!t.askAt || !(out == 5 ? t.backAt != 0 : out >= 6 && out <= 7)) return;
    const int selected = s8(rd8(D + 0x400A)) - int(rd32(L + 0x0C));
    if (selected < 0 || selected > 9) return;
    if (selected < 8) {
        const float part = tenNativePart(selected);
        for (int i = 8; i <= 9; i++) tenSlotAlpha(i, part, selected);
        return;
    }
    float asked = out == 5 ? 1.f - (float(now - t.backAt) - kAskMs) / kAskMs : float(now - t.askAt) / kAskMs;
    asked = std::clamp(asked, 0.f, 1.f);
    asked = asked * asked * (3.f - 2.f * asked);
    for (int i = 0; i < 10; i++) tenSlotAlpha(i, i == selected ? 1.f : 1.f - asked, selected);
    wr32(t.set[selected][0] + 0x28, f2u(20.0f * float(selected) * (1.f - asked)));
}
// The DEV marks go with their rows through all that these do (coming in, turning a page, the question over the list and
// back from it, leaving): the place of each and how much of it shows, as the game's update left them. On their own they
// went and came at once, all ten on an empty list for a third of a second
void devMarksFollow(u32 a, u32 L, u32 D) {
    const auto& t = s_ten;
    const int dev = s_cardList.devCount;
    if (dev <= 0 || !t.live || t.actor != a) return;
    const int first = s8(rd8(D + 0x4008)) - dev, top = int(rd32(L + 0x0C)), selected = s8(rd8(D + 0x400A)) - top;
    unsigned mask = 0;
    for (int i = 0; i < 10; i++) {
        const u32 root = t.set[i][0];
        float part = 0.f;
        if (u32(i) < t.visibleSlots && top >= 0 && top + i >= first && t.textCount[i] && m1(root, 0x2C) &&
            !(rd32(root + 0x18) & 0x8000))
            part = std::clamp(float(rd8(t.textAlpha[i][0])) / (i == selected ? 110.f : 64.f), 0.f, 1.f);
        s_devPart[i] = part;
        if (part <= 0.f) continue;
        mask |= 1u << i;
        s_devX[i] = float(s2d(rd32(root + 0x24)));
        s_devY[i] = float(s2d(rd32(root + 0x28)));
    }
    s_devSelected = unsigned(selected);
    s_devRowMask = mask;
    s_devAt = viRetraceCount();
}
// the list on its way back (state 5 again): over once its rows show whole, the chosen one in its place
bool tenComingBack(u32 L, u32 D) {
    auto& t = s_ten;
    if (!t.backAt) return false;
    const u64 since = SDL_GetTicks() - t.backAt;
    const int selected = s8(rd8(D + 0x400A)) - int(rd32(L + 0x0C));
    const bool placed = selected >= 0 && selected <= 9 && t.textCount[selected] &&
                        std::fabs(float(s2d(rd32(t.set[selected][0] + 0x28))) - 20.f * float(selected)) < 0.5f;
    const bool there = placed && tenNativePart(selected) > 0.98f && since > 300;
    if (!there && since < 1000) return true;
    t.askAt = t.backAt = 0;
    t.redrawPending = true;
    return false;
}
// saving or reading (states 8-10): none of the extra rows
void tenSyncTransition(u32 L, u32 D, u32 st) {
    auto& t = s_ten;
    const int selected = s8(rd8(D + 0x400A)) - int(rd32(L + 0x0C));
    if (st >= 8 || !t.askAt)
        for (int i = 8; i <= 9; i++) tenVisible(t.set[i][0], st < 8 && i == selected && t.visibleSlots > u32(i));
    tenVisible(t.arrows[0], false);
    tenVisible(t.arrows[1], false);
}
// after the diary question (states 19-20): the game brings the list back (the chosen row slides
// to its place, the others fade in) and fades the panel out. Torn down at 19, that list was the game's own 7 a page
// (rows 10-17 and "PAGINA 03" on page 2, rows 0-7 on page 1). Kept ten a page until 21 (the
// page's own count and rows); the extra rows 9 and 10 stay hidden - the question is still on the panel where they
// would go ("18/19 NORMAL" under "Deseja ler o diario / da missao?"), as the game's own 7 a page leaves it.
void tenSyncExit(u32 L, u32 D) {
    auto& t = s_ten;
    const int selected = s8(rd8(D + 0x400A)) - int(rd32(L + 0x0C));
    if (t.out) {  // (B: every row fades, the chosen one too; it stood alone on the title until its menu came)
        const float part = tenNativePart(selected);
        for (int i = 8; i <= 9; i++) tenSlotAlpha(i, part, selected);
    } else {
        for (int i = 8; i <= 9; i++)
            if (i != selected) tenVisible(t.set[i][0], false);
    }
    tenVisible(t.arrows[0], false);
    tenVisible(t.arrows[1], false);
}
// the list's own redraw (its callback), and the page count when the "new save" row starts a page of its own
bool tenRedraw(const Ctx& c, u32 L, u32 D, int count) {
    const u32 cb = rd32(L + 0x58);
    if (!lookupFn(cb)) return false;
    cardGuestCall(c, cb, {L});
    const int entries = tenEntries(L, D, count);
    if (entries <= count || count < 0 || count % 10) return true;
    cardGuestCall(c, gameSym("CardNumber"), {rd32(L + 0x68), u32((entries + 9) / 10), rd32(L + 0x38), rd32(L + 0x3C)});
    return true;
}
bool tenSetup(const Ctx& c, u32 a, u32 L, u32 D, int count) {
    auto& t = s_ten;
    static u32 nodes[kTenMaxNodes], hdr[kTenMaxNodes * 2];
    t = CardTen{};
    t.actor = a;
    const u32 malloc_ = gameSym("CardMalloc"), elFree = gameSym("CardElFree"), nop = gameSym("CardNop");
    if (!malloc_ || !gameSym("CardFree") || !elFree || !nop || !lookupFn(malloc_))
        return tenFail("no heap functions", malloc_, elFree);
    const u32 base7 = rd32(L + 0x8C + 0x24 * 7);
    if (!base7 || !m1(base7, 0x40)) return tenFail("row 8 has no root", base7, 0);
    const u32 parent = rd32(base7), prev7 = rd32(base7 + 8);
    if (!m1(parent, 0x40) || rd32(parent + 4) != base7 || rd32(base7 + 0xC))
        return tenFail("row 8 is not the frame's last child", parent, m1(parent, 8) ? rd32(parent + 4) : 0);
    u32 low = 0xFFFFFFFFu, end = 0, heap = 0, nh = 0;
    for (int k = 0; k < 8; k++) {
        const u32 r = rd32(L + 0x8C + 0x24 * u32(k));
        if (!r || !m1(r, 0x40) || rd32(r) != parent) return tenFail("a native row is not under the frame", u32(k), r);
        low = std::min(low, r);
        for (int w = 0; w < 9; w++) t.set[k][w] = rd32(L + 0x8C + 0x24 * u32(k) + 4 * u32(w));
    }
    const unsigned n = tenNodes(base7, nodes, kTenMaxNodes);
    if (n < 8) return tenFail("row 8's nodes", n, base7);
    bool rootFirst = true;
    for (unsigned i = 0; i < n; i++) {
        const u32 h = nodes[i] - 0x20;
        if (!m1(h, 0x40)) return tenFail("a node has no heap header", nodes[i], h);
        const u32 sz = rd32(h + 0x1C);
        if (rd32(h + 0x10) != kHeapMagic || (sz & 0x80000000u) || sz < 0x40 || sz > 0x4000 || (sz & 0x1F) || !m1(h, sz))
            return tenFail("a node outside the run", nodes[i], sz);
        if (!heap) heap = rd32(h + 0x14);
        if (rd32(h + 0x14) != heap) return tenFail("two heaps", heap, rd32(h + 0x14));
        if (nodes[i] < base7) rootFirst = false;
        end = std::max(end, h + sz);
    }
    // one run from row 8's root to its last node's end; else the nodes grouped in runs. (
    // otherwise the list stayed at 7 a page) with the heap
    // fragmented, joining two nodes across the live blocks between them took in other rows' blocks, and the pointer
    // check refused the copy when row 8 pointed into another row. A second try takes row 8's
    // own nodes only, each its own run (adjacent ones joined) - nothing of anyone else's in the copy.
    u32 badP = 0, badW = 0;
    for (int attempt = 0; attempt < 2; attempt++) {
        const bool joinGaps = attempt == 0;
        t.nruns = 0;
        nh = 0;
        if (joinGaps && rootFirst && end - base7 >= 0x200 && end - base7 <= 0x4000 &&
            tenWalk(base7 - 0x20, end, heap, hdr, nh)) {
            t.runs[0] = {base7, end, 0};
            t.nruns = 1;
        } else {
            nh = 0;
            t.runs[0] = {base7, base7 - 0x20 + rd32(base7 - 4), 0};  // (the root first in the copy)
            for (unsigned i = 1; i < n; i++) {
                const u32 h = nodes[i] - 0x20, e = h + rd32(h + 0x1C);
                unsigned j = i;
                while (j > 1 && t.runs[j - 1].lo > h) {
                    t.runs[j] = t.runs[j - 1];
                    j--;
                }
                t.runs[j] = {h, e, 0};
            }
            unsigned kept = 1;
            for (unsigned i = 1; i < n; i++) {
                const TenRun next = t.runs[i];
                TenRun& cur = t.runs[kept - 1];
                u32 gap = 0;
                static u32 gapHdr[kTenMaxNodes * 2];
                if (next.lo == cur.hi) cur.hi = next.hi;  // (adjacent: one run)
                else if (joinGaps && next.lo > cur.hi && next.lo - cur.hi <= 0x800 &&
                         tenWalk(cur.hi, next.lo, heap, gapHdr, gap))
                    cur.hi = next.hi;
                else t.runs[kept++] = next;
            }
            t.nruns = kept;
            u32 total = 0;
            for (unsigned k = 0; k < t.nruns; k++) {
                TenRun& r = t.runs[k];
                if (!tenWalk(k ? r.lo : base7 - 0x20, r.hi, heap, hdr, nh))
                    return tenFail("the run is broken", r.lo, r.hi);
                r.off = total;
                total += r.hi - r.lo;
            }
            if (total < 0x200 || total > 0x4000) return tenFail("run size", base7, total);
            logf("card", "ten a page: row 8 lies in %u runs (0x%X bytes in all)%s", t.nruns, total,
                 joinGaps ? "" : ", its own nodes only (second try)");
        }
        static std::vector<u32> sharedW;  // pointers left at the shared objects
        sharedW.clear();
        for (int adopt = 0; adopt <= 96; adopt++) {
            badP = badW = 0;
            for (unsigned k = 0; k < t.nruns && !badP; k++)  // every pointer out of the runs is known
                for (u32 p = t.runs[k].lo; p < t.runs[k].hi; p += 4) {
                    const u32 w = rd32(p);
                    if (w < 0x80000000u || w >= 0x82000000u || tenInside(w)) continue;
                    bool header = false;
                    for (u32 i = 0; i < nh && !header; i++) header = p >= hdr[i] && p < hdr[i] + 0x20;
                    if (header || w < low || w == parent || w == prev7) continue;
                    if (tenHeaderAt(w, heap) && tenEndOf(w) >= 0) continue;
                    if (std::find(sharedW.begin(), sharedW.end(), w) != sharedW.end()) continue;
                    badP = p, badW = w;
                    break;
                }
            if (!badP || joinGaps || adopt == 96) break;
            const TenRun& lr = t.runs[t.nruns - 1];
            u32 total = lr.off + lr.hi - lr.lo;
            const int r = tenAdopt(L, tenHeaderAt(badW, heap) ? badW - 4 : badW, heap, hdr, nh, total);
            if (r == 0) break;
            if (r == 2) {
                sharedW.push_back(badW);
                if (sharedW.size() <= 6)
                    logf("card", "ten a page: %08X -> %08X left shared (other rows use it too)", badP, badW);
            }
        }
        if (!badP) break;
        if (attempt == 0)
            logf("card", "ten a page: row 8 points at another row (%08X %08X) with the gaps joined: its own nodes only",
                 badP, badW);
    }
    if (badP) return tenFail("row 8 points at another row", badP, badW);
    for (int w = 0; w < 9; w++)
        if (t.set[7][w] && !tenInside(t.set[7][w])) return tenFail("a row 8 part outside the run", u32(w), t.set[7][w]);
    const TenRun& last = t.runs[t.nruns - 1];
    t.ext = last.off + last.hi - last.lo;
    const u32 size = 3 * t.ext + 0x40;
    const u32 block = cardGuestCall(c, malloc_, {size});
    if (!block || (block & 0x1F) || !m1(block, size)) return tenFail("malloc", block, size);
    if (rd32(block - 0x10) != kHeapMagic || (rd32(block - 4) & 0x7FFFFFFFu) < size + 0x20)
        return tenFail("malloc gave no heap block", block, rd32(block - 4));
    t.block = block, t.base7 = base7, t.parent = parent, t.dummy = block + 3 * t.ext;
    for (u32 p = 0; p < 0x40; p += 4) wr32(t.dummy + p, 0);
    for (int k = 0; k < 3; k++) {
        const u32 dst = block + u32(k) * t.ext;
        for (unsigned r = 0; r < t.nruns; r++)
            for (u32 p = t.runs[r].lo; p < t.runs[r].hi; p += 4) {
                const u32 w = rd32(p);
                const int end = !tenInside(w) && tenHeaderAt(w, heap) ? tenEndOf(w) : -1;
                wr32(tenReloc(p, dst), end >= 0 ? dst + t.runs[end].off + (w - t.runs[end].lo) : tenReloc(w, dst));
            }
        for (unsigned i = 0; i < n; i++)
            if (rd32(tenReloc(nodes[i], dst) + 0x10) == elFree) wr32(tenReloc(nodes[i], dst) + 0x10, nop);
        for (int w = 0; w < 9; w++) t.set[8 + k][w] = t.set[7][w] ? tenReloc(t.set[7][w], dst) : 0;
    }
    {  // the native rows' record positions
        const u32 vars = gameSym("CardVars") ? rd32(gameSym("CardVars")) : 0;
        const u32 tblAt = vars ? vars - 0x1C410 + 0x66C20 : 0;
        const u32 tbl = tblAt && m1(tblAt, 4) ? rd32(tblAt) : 0;
        const u32 obj = tbl && m1(tbl, 0x100) ? rd32(tbl + 0x30 + 4 * (rd32(L + 0x20) & 31)) : 0;
        const u32 cnt = obj && m1(obj, 0x60) ? rd32(obj + 0x50) : 0;
        const u32 arr = cnt && cnt < 4096 ? rd32(obj + 0x54) : 0;
        unsigned found = 0;
        if (arr && m1(arr, cnt * 0x54))
            for (u32 i = 0; i < cnt; i++) {
                const u32 rec = arr + 0x54 * i, k = rd32(rec) - 0x5CE356u;
                if (k < 8 && rd32(rec + 8) == t.set[k][0]) {
                    const u32 pos = rd32(rec + 0x10);
                    if (pos && m1(pos, 0x10) && rd32(pos + 4) == f2u(20.0f * float(k))) {
                        t.pos[k] = pos;
                        found++;
                    }
                }
            }
        // the other regions' modules keep their scene table elsewhere: the records themselves, looked for in MEM1
        static const int skipBits = rt::envGet("MGSTT_CARD_TEN_SKIP") ? atoi(rt::envGet("MGSTT_CARD_TEN_SKIP")) : 0;  // (diagnosis)
        if (skipBits & 8) SDL_Delay(20);
        // Only all eight, and only as the scene keeps them: one record after another at one stride,
        // each position at rest (x 0, y 20 per row). A USA card of 26 saves matched a record that was not one, and the
        // first write to its "position" (x = 0) broke the game's memory: the next thread switch read 4BFFD525 and the
        // game stopped. A match that does not hold is dropped whole: ten a page without the page slide.
        if (found < 8 && !(skipBits & 1))
            if (const u8* mem = physPtr(0, 0x01800000)) {
                u32 recs[8] = {}, poss[8] = {};
                unsigned got = 0;
                for (u32 off = 0; off + 0x54 <= 0x01800000; off += 4) {
                    u32 h;
                    memcpy(&h, mem + off, 4);
                    const u32 k = __builtin_bswap32(h) - 0x5CE356u;
                    if (k >= 8 || t.pos[k] || recs[k]) continue;
                    const u32 rec = 0x80000000u + off;
                    if (rd32(rec + 8) != t.set[k][0]) continue;
                    const u32 pos = rd32(rec + 0x10);
                    if (pos && m1(pos, 0x10) && rd32(pos) == 0 && rd32(pos + 4) == f2u(20.0f * float(k))) {
                        recs[k] = rec, poss[k] = pos;
                        got++;
                    }
                }
                const u32 stride = recs[1] - recs[0];
                bool ok = got == 8 && found == 0 && stride && stride < 0x2000;
                for (int k = 1; ok && k < 8; k++) ok = recs[k] - recs[k - 1] == stride;
                if (ok && (skipBits & 4)) {
                    logf("card", "ten a page debug: records found (%08X, every 0x%X) and dropped", recs[0], stride);
                } else if (ok) {
                    for (int k = 0; k < 8; k++) t.pos[k] = poss[k];
                    found = 8;
                    logf("card", "ten a page: the rows' records found in MEM1 (%08X, every 0x%X)", recs[0], stride);
                } else if (got) {
                    logf(
                        "card",
                        "ten a page: %u record(s) in MEM1 look like the rows' but do not hold (first %08X, stride 0x%X): "
                        "left alone",
                        got, recs[0], stride);
                }
            }
        t.posAll = found == 8;
        logf("card", "ten a page: record positions found for %u of 8 native rows (scene %08X, %u records)%s", found,
             obj, cnt, t.posAll ? "" : "; no page slide");
    }
    for (int k = 0; k < 3; k++)
        for (int w = 0; w < 9; w++) t.orig[k][w] = rd32(L + 0x8C + 0x24 * u32(8 + k) + 4 * u32(w));
    {  // the two drawn copies after row 8; the third stays alone
        const u32 c8 = t.set[8][0], c9 = t.set[9][0], sk = t.set[10][0];
        wr32(c8 + 8, base7), wr32(c8 + 0xC, c9);
        wr32(c9 + 8, c8), wr32(c9 + 0xC, 0);
        wr32(sk + 8, 0), wr32(sk + 0xC, 0);
        wr32(base7 + 0xC, c8);
        wr32(parent + 4, c9);
    }
    t.arrows[0] = rd32(L + 0x5C);
    t.arrows[1] = rd32(L + 0x60);
    tenVisible(t.arrows[0], false);
    tenVisible(t.arrows[1], false);
    wr32(L + 0x5C, t.dummy);
    wr32(L + 0x60, t.dummy);
    for (int slot = 0; slot < 10; slot++) {  // the rows' text nodes (their opacity shows the selection)
        static u32 rowNodes[kTenMaxNodes];
        const unsigned nr = tenNodes(t.set[slot][0], rowNodes, kTenMaxNodes);
        for (unsigned i = 1; i < nr; i++) {
            const u8 type = rd8(rowNodes[i] + 0x14);
            if (type == 4) t.textAlpha[slot][t.textCount[slot]++] = rowNodes[i] + 0x37;
            else if (type == 5) t.textAlpha[slot][t.textCount[slot]++] = rowNodes[i] + 0x8F;
        }
    }
    static const bool dbg = envFlag("MGSTT_CARD_TEN_DEBUG");
    const auto chain = [&](const char* when) {  // (the page numbers' element chains, as CardNumber walks them)
        if (!dbg) return;
        for (u32 off : {0x64u, 0x68u}) {
            std::string s;
            u32 e = rd32(L + off);
            for (int i = 0; i < 8 && e; i++) {
                char b[24];
                snprintf(b, sizeof b, " %08X", e);
                s += b;
                if (!m1(e, 0x18)) break;
                e = rd32(e + 4);
            }
            logf("card", "ten a page debug (%s): L+%02X chain%s", when, off, s.c_str());
            for (u32 n = rd32(L + off), i = 0; i < 2 && n && m1(n, 0x20); i++, n = rd32(n + 4))
                logf("card", "  node %08X: %08X %08X %08X %08X %08X %08X %08X %08X", n, rd32(n), rd32(n + 4),
                     rd32(n + 8), rd32(n + 12), rd32(n + 16), rd32(n + 20), rd32(n + 24), rd32(n + 28));
        }
        logf("card", "  block %08X ext %X dummy %08X base7 %08X parent %08X", t.block, t.ext, t.dummy, t.base7,
             t.parent);
    };
    chain("after the copies");
    const int cur = s8(rd8(D + 0x400A)), top = cur >= 0 ? cur / 10 * 10 : 0;
    wr32(L + 0x40, 10);
    wr32(L + 0x44, 10);
    wr32(L + 0x0C, u32(top));
    tenRows(L);
    chain("rows set");
    if (dbg)
        logf("card", "ten a page debug: L %08X D %08X cur %d top %d count %d +38 %08X +3C %08X", L, D, cur, top, count,
             rd32(L + 0x38), rd32(L + 0x3C));
    t.live = true;
    t.redrawPending = !tenRedraw(c, L, D, count);
    tenSyncLayout(L, D, count);
    tenHeaders("setup");
    logf("card",
         "ten a page: row 8 copied 3 times (%u nodes, 0x%X bytes each, block %08X); %d saves, page %d/%d, cursor %d", n,
         t.ext, block, count, top / 10 + 1, (tenEntries(L, D, count) - 1) / 10 + 1, cur);
    return true;
}
// (diagnosis) the heap headers inside our block (copied with row 8's own blocks): their state
void tenHeaders(const char* when) {
    if (!envFlag("MGSTT_CARD_TEN_REFS")) return;
    const auto& t = s_ten;
    const u32 end = t.block + 3 * t.ext + 0x40;
    unsigned n = 0;
    for (u32 h = t.block; h + 0x20 <= end; h += 0x20)
        if (rd32(h + 0x10) == kHeapMagic && n++ < 24)
            logf("card", "ten a page hdr (%s): +%04X [%08X %08X %08X %08X] heap %08X +18 %08X size %08X", when,
                 h - t.block, rd32(h), rd32(h + 4), rd32(h + 8), rd32(h + 12), rd32(h + 0x14), rd32(h + 0x18),
                 rd32(h + 0x1C));
    const u32 bh = t.block - 0x20;
    logf("card", "ten a page hdr (%s): %u inner header(s); own [%08X %08X %08X %08X] +18 %08X size %08X", when, n,
         rd32(bh), rd32(bh + 4), rd32(bh + 8), rd32(bh + 12), rd32(bh + 0x18), rd32(bh + 0x1C));
}
// unlink the copies, put the native rows back where the game left them, give our block back
extern std::atomic<unsigned> s_saveLoading;  // (defined below, with the save loading's phases)
void tenTeardown(const Ctx& c, u32 L, const char* why) {
    auto& t = s_ten;
    if (!t.live) return;
    if (rd32(t.parent + 4) == t.set[9][0]) wr32(t.parent + 4, t.base7);
    if (rd32(t.base7 + 0xC) == t.set[8][0]) wr32(t.base7 + 0xC, 0);
    for (int k = 0; k < 8; k++) {
        for (int w = 0; w < 9; w++) wr32(L + 0x8C + 0x24 * u32(k) + 4 * u32(w), t.set[k][w]);
        tenPlace(k, k, 0.0f);
    }
    for (int k = 0; k < 3; k++)
        for (int w = 0; w < 9; w++) wr32(L + 0x8C + 0x24 * u32(8 + k) + 4 * u32(w), t.orig[k][w]);
    wr32(L + 0x40, 7);
    wr32(L + 0x44, 7);
    wr32(L + 0x5C, t.arrows[0]);
    wr32(L + 0x60, t.arrows[1]);
    tenHeaders("teardown");
    {  // (diagnosis) MGSTT_CARD_TEN_REFS=1: who in MEM1 still points into the block about to be freed
        static const bool refs = envFlag("MGSTT_CARD_TEN_REFS");
        if (refs)
            if (const u8* mem = physPtr(0, 0x01800000)) {
                const u32 lo = t.block, hi = t.block + 3 * t.ext + 0x40;
                unsigned nref = 0;
                for (u32 off = 0; off + 4 <= 0x01800000; off += 4) {
                    u32 w;
                    memcpy(&w, mem + off, 4);
                    w = __builtin_bswap32(w);
                    const u32 at = 0x80000000u + off;
                    if (w < lo || w >= hi || (at >= lo && at < hi)) continue;
                    if (nref++ < 40)
                        logf("card", "ten a page refs: %08X -> %08X (copy %u +%X) [%08X %08X %08X %08X]", at, w,
                             (w - lo) / t.ext, (w - lo) % t.ext, rd32(at - 8), rd32(at - 4), rd32(at + 4),
                             rd32(at + 8));
                }
                logf("card", "ten a page refs: %u word(s) outside the block point into it (%s)", nref, why);
            }
    }
    static const bool poison = envFlag("MGSTT_CARD_TEN_POISON"), keep = envFlag("MGSTT_CARD_TEN_KEEP");
    if (poison)
        for (u32 p = 0; p < 3 * t.ext + 0x40; p += 4) wr32(t.block + p, 0xDEAD0000u | (p & 0xFFFC));
    if (poison && keep) {
        s_tenPoisonBlock = t.block;
        s_tenPoisonSize = 3 * t.ext + 0x40;
    }
    // (test) suspected of the PAL diary crash and cleared (u8: 3/5 crashed with the block kept; the cause was the
    // held title, see titleEndHeld): freed at once as always. MGSTT_CARD_TEN_KEEP=1: never freed (diagnosis).
    if (!keep) cardGuestCall(c, gameSym("CardFree"), {t.block});
    logf("card", "ten a page: copies unlinked (%s), block %08X %s", why, t.block,
         keep ? "kept (MGSTT_CARD_TEN_KEEP)" : "freed");
    t.live = false;
}
// the cursor within the page
void tenMove(const Ctx& c, u32 L, u32 D, int count, int d) {
    const int top = int(rd32(L + 0x0C)), cur = s8(rd8(D + 0x400A)), s = cur - top, to = s + d;
    const int lim = tenEntries(L, D, count) - 1;
    if (s < 0 || s > 9 || to < 0 || to > 9 || top + to > lim) return;  // (the page's edge: nothing)
    wr8(D + 0x400A, u8(top + to));
    tenRows(L);
    s_ten.redrawPending = !tenRedraw(c, L, D, count);
    cardGuestCall(c, gameSym("MenuSe"), {0x20, 0x3F, 0xF8});
}
// LB/RB: the next or previous ten; the cursor keeps its slot (the last save when the page is shorter)
bool tenPage(const Ctx& c, u32 L, u32 D, int count, int dir) {
    const int top = int(rd32(L + 0x0C)), cur = s8(rd8(D + 0x400A)), s = cur - top;
    const int lim = tenEntries(L, D, count) - 1, ntop = top + 10 * dir;
    if (ntop < 0 || ntop > lim || s < 0 || s > 9) return false;
    const int ncur = std::min(ntop + s, lim);
    wr32(L + 0x0C, u32(ntop));
    wr8(D + 0x400A, u8(ncur));
    tenRows(L);
    s_ten.redrawPending = !tenRedraw(c, L, D, count);
    cardGuestCall(c, gameSym("MenuSe"), {0x20, 0x3F, 0xF8});
    s_ten.animMs = s_ten.posAll ? SDL_GetTicks() : 0;  // (a native row whose record was not found would not move)
    s_ten.animDir = dir;
    static int said = 0;
    if (said++ < 40)
        logf("card", "ten a page: %s, page %d/%d (cursor %d -> %d)", dir > 0 ? "RB" : "LB", ntop / 10 + 1, lim / 10 + 1,
             cur, ncur);
    return true;
}
// the page-turn slide: each row comes in from the side it was asked from, 16 ms after the one above, 190 ms ease-out
void tenAnim() {
    auto& t = s_ten;
    if (!t.animMs) return;
    const float t0 = float(SDL_GetTicks() - t.animMs);
    bool done = true;
    for (int j = 0; j < 10; j++) {
        float p = (t0 - 16.0f * float(j)) / 190.0f;
        p = std::max(p, 0.0f);
        if (p < 1.0f) done = false;
        else p = 1.0f;
        const float e = 1.0f - (1.0f - p) * (1.0f - p) * (1.0f - p);
        tenPlace(j, j, float(t.animDir) * 28.0f * (1.0f - e));
    }
    if (done) t.animMs = 0;
}
// the list in state 5 with ten a page: true when it took the update (the 7-a-page code is skipped)
bool tenUpdate(const Ctx& c, u32 a, u32 L, u32 D, u32 st, u32 prev, int req) {
    static const bool on = !rt::envGet("MGSTT_CARD_TEN") || atoi(rt::envGet("MGSTT_CARD_TEN")) != 0;
    auto& t = s_ten;
    if (!on) return false;
    if (t.actor != a) t = CardTen{}, t.actor = a;
    const u32 rows = rd32(L + 0x40), cb = rd32(L + 0x58), busy = rd32(a + 0x38);
    const int count = s8(rd8(D + 0x4008));
    const bool locked = rd8(D + 0x400B) != 0, list = cb == gameSym("SaveListDraw");
    const int entries = tenEntries(L, D, count);
    if (!t.live && !t.failed && rows == 7 && entries > 0 && !busy && !locked && list) tenSetup(c, a, L, D, count);
    if (!t.live) return false;
    input::cardUdCapture(true);
    const int ud = input::cardUdTake();
    if (prev >= 6 && prev <= 10 && !t.backAt) t.redrawPending = true;
    if (rd32(L + 0x40) == 10 && rd32(L + 0x44) == 10 && tenComingBack(L, D)) return true;
    // a native clip may put the list's fields back: they are set again before the input
    if (t.redrawPending || rd32(L + 0x40) != 10 || rd32(L + 0x44) != 10 || rd32(L + 0x5C) != t.dummy ||
        rd32(L + 0x60) != t.dummy) {
        const u64 now = SDL_GetTicks();
        if (!busy && !locked && list && now >= t.redrawAt) {
            t.redrawAt = now + 100;
            wr32(L + 0x40, 10);
            wr32(L + 0x44, 10);
            wr32(L + 0x5C, t.dummy);
            wr32(L + 0x60, t.dummy);
            tenRows(L);
            t.redrawPending = !tenRedraw(c, L, D, count);
            if (!t.redrawPending && ++t.repairs <= 4)
                logf("card", "ten a page: the ten-row layout restored after a native redraw");
        }
    }
    if (!busy && !locked && !t.redrawPending && list) {
        if (req) tenPage(c, L, D, count, req);
        else if (ud) tenMove(c, L, D, count, ud);
    }
    tenAnim();
    if (!busy && !locked && entries > 0 && !t.redrawPending) {
        tenSyncLayout(L, D, count);
        cardHoldRelease("the ten rows are laid out, shown");
    }
    return true;
}

void cardListBefore(const Ctx& c) {
    static const bool on = !rt::envGet("MGSTT_CARD_LIST") || atoi(rt::envGet("MGSTT_CARD_LIST")) != 0;
    const int req = input::cardPageTake();  // (taken every update: a press outside the list is not kept)
    const u32 a = c.r[3];
    auto& s = s_cardList;
    if (!on || !isMem1(a) || !isMem1(a + 0x4400)) return;
    // native CardUpdate can construct a new menu at exactly the previous actor address.
    // Rapid PAL A/B trace: state 20->21, then 0->1 at the same address; without this the initialization was skipped.
    // State 0 is the constructor's initial state; prev records the preceding native update.
    static const bool lifecycle = !rt::envGet("MGSTT_CARD_LIFECYCLE") || atoi(rt::envGet("MGSTT_CARD_LIFECYCLE")) != 0;
    const u32 entryState = rd32(a + 0x8C);
    const bool reused = lifecycle && a == s.actor && entryState == 0 && s.prev != 0 && s.prev != ~0u;
    if (a != s.actor || reused) {
        if (reused) logf("card", "card generation: actor address reused %08X, previous state %u", a, s.prev);
        // A title scan may already have mounted the DEV-only view. Do not swap it during Load initialization.
        if (rd32(a + 0x34) != 0) cardDevLeaveView();
        resetDeletePrompt();
        s = CardListState{};
        s.actor = a;
        logf("card", "memory card screen (actor %08X, mode %u)", a, rd32(a + 0x34));
        if (s_ten.live)
            logf("card", "ten a page: the card screen went with the copies linked (block %08X left to the heap)",
                 s_ten.block);
        s_ten = CardTen{};
        input::cardUdCapture(false);
        // (the ready-page hold: only where ten a page will set the list up)
        static const bool tenOn = !rt::envGet("MGSTT_CARD_TEN") || atoi(rt::envGet("MGSTT_CARD_TEN")) != 0;
        static const bool holdOn = !rt::envGet("MGSTT_CARD_HOLD") || atoi(rt::envGet("MGSTT_CARD_HOLD")) != 0;
        s_cardReveal.store(0);
        s_cardSoftReveal = false;
        // (the title's scene changes as the list comes: its light went, came back for a picture and went again)
        if (rd32(a + 0x34) == 0 && gameInTitle() && cardGlassProbe()) aurora_dissolve(120, 260);
        if (tenOn && holdOn && rd32(a + 0x34) <= 2 && modernList(rd32(a + 0x34) != 0)) {
            s_cardHeldSince.store(SDL_GetTicks());
            s_cardHeld.store(true);
        }
    }
    s_cardSeenAt.store(SDL_GetTicks());
    const u32 L = a + 0x128, D = rd32(L), mode = rd32(a + 0x34);
    // an empty card: the
    // game's "No file" message is state 12, past the 10 the scene was kept for - the snakes went and it stood on black.
    // MGSTT_CARD_NOFILE_SCENE=0: as before.
    static const bool noFileScene = !rt::envGet("MGSTT_CARD_NOFILE_SCENE") || atoi(rt::envGet("MGSTT_CARD_NOFILE_SCENE")) != 0;
    s_titleLoadActor.store(mode == 0 && (rd32(a + 0x8C) <= 10 || (noFileScene && rd32(a + 0x8C) == 12)));
    s_gameSaveActor.store(mode == 1 || mode == 2);
    u32 st = rd32(a + 0x8C);
    if (D != a + 0x340 || st > 0x15) {
        if (s.said++ < 2) logf("card", "memory card screen: unexpected actor (data %08X, state %u): left alone", D, st);
        cardHoldRelease("not a card screen we know, shown");
        s_cardHoldA.store(false);
        return;
    }
    const bool saveList = mode <= 2;
    if (mode == 0 && st <= 3 && !s.entered && !s.seen && !s.devCount) {
        s.devCount = cardDevLoadView();
        // said once a screen
        if (s.devCount > 0 && rd32(a + 0x34) == 0)
            gfx::toast(lang::t("DEV SAVES ON: your own saves are hidden and kept"), 5.0);
    }
    if (mode == 0 && s.devCount) cardDevKeepView();
    if (mode != 0) cardDevLeaveView();
    if (!modernList(mode != 0)) {
        if (!saveMenuSnakes()) s_titleLoadActor = false;
        s_cardListUp = false;
        s_devRowMask = 0;
        s_cardHoldA = false;
        s_cardHeld = false;
        s_cardSoftReveal = false;
        s_cardReveal = 0;
        input::cardUdCapture(false);
        resetDeletePrompt();
        return;
    }
    if (!s.devCount || (st != 5 && !(s_ten.live && s_ten.actor == a))) s_devRowMask = 0;
    if (s_cardHeld.load()) {
        if (!saveList || st > 5) cardHoldRelease("the screen asks something (an error or a choice), shown");
        else if (SDL_GetTicks() - s_cardHeldSince.load() > 3500)
            cardHoldRelease("3.5 s without the ten rows, shown as it is");
    }
    s_cardHoldA.store((s_cardHeld.load() || s_cardReveal.load() > 0) && st == 5);
    // the MEMORY CARD A box: straight on to reading the card (the load screen; the save screens when the card is the
    // game's and readable)
    if (saveList && st == 2 && !s.seen && !s.entered) {
        const s32 card = s8(rd8(D));
        if (mode == 0 || (card >= 0 && card <= 1 && rd8(D + 1 + u32(card)) == 1)) {
            wr32(a + 0x8C, 3);
            st = 3;
            s.entered = true;
            logf("card", "memory card screen: straight to the save list (mode %u)", mode);
        }
    }
    // the "No file" message answered (A or B) went back to the MEMORY CARD A box, an empty frame the LOAD never
    // shows (it goes straight to the list): back to the title menu instead, as the list's B. MGSTT_CARD_NOFILE_BACK=0: the box.
    static const bool noFileBack = !rt::envGet("MGSTT_CARD_NOFILE_BACK") || atoi(rt::envGet("MGSTT_CARD_NOFILE_BACK")) != 0;
    if (mode == 0 && st == 12) s.noFile = true;
    if (noFileBack && mode == 0 && s.noFile && s.entered && (st == 1 || st == 2)) {
        s.noFile = false;
        wr32(a + 0x88, 0xFFFFFFFFu);
        wr32(a + 0x8C, 0x13);
        cardGuestCall(c, gameSym("TitleMessage"), {4});
        st = 0x13;
        logf("card", "memory card screen: the empty card's message answered, back to the title menu");
    }
    // B in the save list took it back to the box: back to the title menu instead (the box's own B)
    if (mode == 0 && s.seen && s.back && (st == 1 || st == 2)) {
        wr32(a + 0x88, 0xFFFFFFFFu);
        wr32(a + 0x8C, 0x13);
        cardGuestCall(c, gameSym("TitleMessage"), {4});
        s.seen = s.back = false;
        st = 0x13;
        s_ten.out = true;
        if (cardGlassProbe()) aurora_dissolve(0, 260);  // (the title's scene as its menu has it comes back at once)
        logf("card", "memory card screen: B in the save list, back to the title menu");
    }
    // ten a page: leaving the list takes the copies away; confirming keeps the chosen extra row
    static const bool keepExit = !rt::envGet("MGSTT_CARD_TEN_EXIT") || atoi(rt::envGet("MGSTT_CARD_TEN_EXIT")) != 0;
    const bool exitAnim = keepExit && (st == 19 || st == 20);
    if (s_ten.live && s_ten.actor == a && (st < 5 || (st > 10 && !exitAnim)))
        tenTeardown(c, L, st == 1 || st == 2 ? "back to the box" : "leaving");
    if (s_ten.live && s_ten.actor == a && st >= 6 && st <= 10) { tenSyncTransition(L, D, st); }
    if (s_ten.live && s_ten.actor == a && exitAnim) tenSyncExit(L, D);
    // a save confirmed in the title's LOAD: the list's rows stay hidden
    // through the exit and after the copies go - the native 8-row list showed for a picture over the black before the
    // stage loaded. The prompts before (Load file? / Read Mission Log?) are as they were.
    // MGSTT_CARD_LOAD_HIDE=0: as before.
    {
        static const bool loadHide = !rt::envGet("MGSTT_CARD_LOAD_HIDE") || atoi(rt::envGet("MGSTT_CARD_LOAD_HIDE")) != 0;
        if (loadHide && s_saveLoading.load() && rd32(a + 0x34) == 0 && st >= 19) {
            for (u32 i = 0; i < 11; i++) tenVisible(rd32(L + 0x8C + 0x24 * i), false);
            tenVisible(rd32(L + 0x5C), false);
            tenVisible(rd32(L + 0x60), false);
        }
    }
    s_cardListUp = st == 5;
    s_cardAskUp = st == 6 || st == 7;
    s_cardListAt = viRetraceCount();
    if (st != 5) {
        resetDeletePrompt();
        input::cardUdCapture(false);
        return;
    }
    s.seen = true;
    // Read-only evidence of native row identities. No mutation, no delete action.
    if (envFlag("MGSTT_CARD_ID_TRACE") && !s.idTraced) {
        const int count = s8(rd8(D + 0x4008));
        if (count > 0 && count <= 127) {
            for (int j = 0; j < count; ++j) {
                const u32 row = D + 0x88 + 0x6C * u32(j);
                if (!isMem1(row + 0x6B)) break;
                std::string hex, ascii;
                for (u32 k = 0; k < 0x6C; ++k) {
                    const u8 v = rd8(row + k);
                    char b[3];
                    snprintf(b, sizeof b, "%02X", unsigned(v));
                    hex += b;
                    ascii += v >= 32 && v < 127 ? char(v) : '.';
                }
                logf("card", "native row %d: %s |%s|", j, hex.c_str(), ascii.c_str());
            }
            s.idTraced = true;
        }
    }
    // Exclusive deletion UI, with default NO and exact selected GCI snapshot.
    const bool canDelete = cardDeleteEnabled() && mode == 0 && !devSavesOn() && !s.devCount &&
                           !rd32(a + 0x38) && !rd8(D + 0x400B) && s8(rd8(D + 0x4008)) > 0 && s8(rd8(D)) == 0 &&
                           s_ten.live && !s_ten.redrawPending && !s_cardHeld.load() && s_cardReveal.load() == 0;
    s_deleteReady = canDelete;
    const int action = s_deleteReq.exchange(0);
    int phase = s_deletePrompt.load();
    if (!canDelete && phase) {
        resetDeletePrompt();
        phase = 0;
    }
    if (canDelete && !phase && (action == 1 || (action == 5 && cardDuplicateAvailable()))) {
        s_duplicateMode = (action == 5);
        int cur = -1;
        std::string err;
        if (nativeSelectedFile(D, s_deleteSnapshot, cur, err)) {
            s_deleteRow = cur;
            s_deletePrompt = 1;
            logf("card", "%s UI: row %d, confirmation default NO", s_duplicateMode.load() ? "duplicate" : "delete", cur);
        } else {
            s_deletePrompt = 3;
            logf("card", "delete UI: selection refused: %s", err.c_str());
        }
    } else if (phase) {
        if (action == 4 || (action == 3 && phase != 2)) {
            logf("card", "%s UI: cancelled or declined", s_duplicateMode.load() ? "duplicate" : "delete");
            resetDeletePrompt();
        } else if (action == 2 && phase != 3) {
            s_deletePrompt = phase == 1 ? 2 : 1;
        } else if (action == 3 && phase == 2) {
            int cur = -1;
            std::string err;
            std::vector<u8> selected;
            if (nativeSelectedFile(D, selected, cur, err) && cur == s_deleteRow.load() &&
                selected == s_deleteSnapshot &&
                (s_duplicateMode.load() ? cardDuplicateConfirmed(s_deleteSnapshot, err)
                                    : cardDeleteConfirmed(s_deleteSnapshot, err))) {
                logf("card", "%s UI: row %d committed, rescan", s_duplicateMode.load() ? "duplicate" : "delete", cur);
                resetDeletePrompt();
                if (s_ten.live && s_ten.actor == a) tenTeardown(c, L, "confirmed delete rescan");
                s_ten = CardTen{};
                s.seen = false;
                s.entered = true;
                s.back = false;
                s.idTraced = false;
                s_cardHeldSince.store(SDL_GetTicks());
                s_cardHeld.store(true);
                s_cardReveal.store(0);
                wr32(a + 0x8C, 3);
                s_cardListUp = false;
                return;
            }
            s_deletePrompt = 3;
            s_deleteSnapshot.clear();
            logf("card", "delete UI: failed: %s", err.c_str());
        }
    }
    if (s_deletePrompt.load()) {
        // Clear paging/movement requests while the modal is visible.
        input::cardUdTake();
        return;
    }
    const bool ten = tenUpdate(c, a, L, D, st, s.prev, req);
    if (s.devCount > 0) {
        const int count = s8(rd8(D + 0x4008));
        const int firstDev = count - s.devCount;
        const int top = int(rd32(L + 0x0C));
        unsigned mask = 0;
        if (firstDev >= 0 && top >= 0 && top < count) {
            const int rows = ten ? 10 : std::min(7, int(rd32(L + 0x40)));
            for (int i = 0; i < rows && top + i < count; ++i)
                if (top + i >= firstDev) mask |= 1u << i;
        }
        // (with ten a page they go with their rows: devMarksFollow, after the game's update)
        if (!ten && cardGlassProbe()) mask = 0;
        if (!ten) {
            for (unsigned i = 0; i < 10; ++i) s_devX[i] = 0.f, s_devY[i] = 20.f * float(i), s_devPart[i] = 1.f;
            s_devRowMask = mask;
            s_devAt = viRetraceCount();
        }
    }
    // Regression: rows 08-09 were lit during the fade-in of native rows 00-07. The game fades
    // its rows in through their text alpha (full for a picture, 0, then up to 64/110); the copies 08-09 keep the value
    // tenSyncLayout gave them. They follow row 07 now: the same fraction of their own target, the first pictures of
    // the list included. MGSTT_CARD_ROWS_FOLLOW=0: off.
    {
        static const bool follow = !rt::envGet("MGSTT_CARD_ROWS_FOLLOW") || atoi(rt::envGet("MGSTT_CARD_ROWS_FOLLOW")) != 0;
        if (follow && ten && s_ten.live && s_ten.actor == a && st == 5 && !s_ten.backAt && s_ten.textCount[7]) {
            const int sel = s8(rd8(D + 0x400A)) - int(rd32(L + 0x0C));
            const float t7 = sel == 7 ? 110.f : 64.f;
            const float frac = std::clamp(float(rd8(s_ten.textAlpha[7][0])) / t7, 0.f, 1.f);
            if (frac < 0.999f)
                for (int i = 8; i <= 9; i++) {
                    const u8 v = u8(std::lround((i == sel ? 110.f : 64.f) * frac));
                    for (unsigned k = 0; k < s_ten.textCount[i]; k++)
                        if (rd8(s_ten.textAlpha[i][k]) != v) wr8(s_ten.textAlpha[i][k], v);
                }
        }
    }
    // (test) MGSTT_CARD_ROW_TRACE=1: the rows' element words over the list's first updates (the native fade of rows 0-7
    // that copies 8-9 do not follow, the DEV marks' rows)
    if (ten && s_ten.live && envFlag("MGSTT_CARD_ROW_TRACE")) {
        static unsigned n = 0;
        if (n++ < 90) {
            std::string line;
            for (unsigned i : {0u, 1u, 7u, 8u, 9u}) {
                const u32 r = s_ten.set[i][0];
                if (!r || !m1(r, 0x40)) continue;
                const u32 par = rd32(r);
                char b[220];
                snprintf(
                    b, sizeof b,
                    " | r%u %08X par %08X w18 %08X w1C %08X w20 %08X w2C %08X w30 %08X w34 %08X w38 %08X w3C %08X ta %02X p18 %08X p1C %08X p20 %08X",
                    i, r, par, rd32(r + 0x18), rd32(r + 0x1C), rd32(r + 0x20), rd32(r + 0x2C), rd32(r + 0x30),
                    rd32(r + 0x34), rd32(r + 0x38), rd32(r + 0x3C),
                    s_ten.textCount[i] ? unsigned(rd8(s_ten.textAlpha[i][0])) : 0u,
                    m1(par, 0x40) ? rd32(par + 0x18) : 0, m1(par, 0x40) ? rd32(par + 0x1C) : 0,
                    m1(par, 0x40) ? rd32(par + 0x20) : 0);
                line += b;
            }
            logf("card", "row trace st %u mask %03X dev %d count %d top %u vis %u%s", st, s_devRowMask.load(),
                 s.devCount, int(s8(rd8(D + 0x4008))), rd32(L + 0x0C), s_ten.visibleSlots, line.c_str());
        }
    }
    if (ten) return;
    input::cardUdCapture(false);
    if (s_cardHeld.load() && !rd32(a + 0x38) && (s_ten.failed || s8(rd8(D + 0x4008)) <= 0))
        cardHoldRelease("the list stays the game's own (empty card or ten a page refused), shown");
    const u32 rows = rd32(L + 0x40), top = rd32(L + 0x0C), cb = rd32(L + 0x58), busy = rd32(a + 0x38);
    const s32 count = s8(rd8(D + 0x4008)), cur = s8(rd8(D + 0x400A));
    const bool locked = rd8(D + 0x400B) != 0;
    if (rows < 2 || rows > 7 || count <= 0) return;
    if (rd32(L + 0x44) != rows) {
        wr32(L + 0x44, rows);  // (past the last row: a whole page)
        logf("card", "memory card list: pages of %u (%d saves)", rows, count);
    }
    const u32 peek = rd32(L + 0x8C + rows * 0x24);
    if (isMem1(peek) && isMem1(peek + 0x1C) && !(rd32(peek + 0x18) & 0x8000))
        wr32(peek + 0x18, rd32(peek + 0x18) | 0x8000);
    if (!req || busy || locked || cb != gameSym("SaveListDraw")) return;
    s32 ntop = s32(top), ncur = cur;
    if (req > 0 && s32(top) + s32(rows) < count) {
        ntop = s32(top) + s32(rows);
        ncur = std::min(cur + s32(rows), count - 1);
    } else if (req < 0 && top > 0) {
        ntop = std::max(s32(top) - s32(rows), 0);
        ncur = cur - (s32(top) - ntop);
    }
    if (ntop == s32(top) || ncur < 0) return;
    const s32 offOld = cur - s32(top), offNew = ncur - ntop;
    wr32(L + 0x0C, u32(ntop));
    wr8(D + 0x400A, u8(ncur));
    cardGuestCall(c, cb, {L});
    cardGuestCall(c, gameSym("MenuSe"), {0x20, 0x3F, 0xF8});
    if (offNew != offOld && offNew >= 0 && offNew < 8)
        cardGuestCall(c, gameSym("MenuClip"),
                      {0x5CB21Fu + 5u * u32(offNew), rd32(L + 0x2C), rd32(L + 0x30), rd32(L + 0x34)});
    if (s.pages++ < 24)
        logf("card", "memory card list: %s, page %d/%d (cursor %d -> %d)", req > 0 ? "next" : "back",
             ntop / s32(rows) + 1, (count - 1) / s32(rows) + 1, cur, ncur);
}
}  // namespace hle

bool cardDeleteAvailable() { return cardListShown() && s_deleteReady.load(); }
bool cardDuplicateAvailable() {
    static const bool enabled = envFlag("MGSTT_BACKGROUND") && envFlag("MGSTT_TEST_CARD_DUPLICATE");
    return enabled && cardDeleteAvailable() && isTestCard(cardImagePath(0));
}
bool cardDuplicatePrompt() { return cardDeletePrompt() && s_duplicateMode.load(); }

int cardDeletePrompt() { return cardListShown() ? s_deletePrompt.load() : 0; }
int cardDeleteRow() { return s_deleteRow.load(); }
void cardDeleteRequest(int action) {
    int empty = 0;
    if (action >= 1 && action <= 5 && (cardDeleteAvailable() || cardDeletePrompt()) &&
        (action != 5 || cardDuplicateAvailable()))
        s_deleteReq.compare_exchange_strong(empty, action);
}
// A built-in menu mod uses the existing persisted modsOff list, so the PC
// Settings snapshot/rollback/restart contract also covers this option.
constexpr const char* kNextGenSaveMod = "mgstt-nextgen-save-menu";
bool modListed(const std::string& list, const std::string& name) { return ("|" + list + "|").find("|" + name + "|") != std::string::npos; }
void modListSet(std::string& list, const std::string& name, bool in) {
    std::string out;
    for (size_t i = 0; i <= list.size();) {
        const size_t end = std::min(list.find('|', i), list.size());
        if (const std::string one = list.substr(i, end - i); !one.empty() && one != name) out += (out.empty() ? "" : "|") + one;
        i = end + 1;
    }
    if (in) out += (out.empty() ? "" : "|") + name;
    list = std::move(out);
}
bool nextGenSaveMenu() {
    const auto& list = settings::get().modsOff;
    const size_t len = std::strlen(kNextGenSaveMod);
    size_t pos = 0;
    while ((pos = list.find(kNextGenSaveMod, pos)) != std::string::npos) {
        if ((!pos || list[pos - 1] == '|') && (pos + len == list.size() || list[pos + len] == '|')) return false;
        pos += len;
    }
    return true;
}
// each of its two lists on its own: LOAD GAME's and the one Snake saves by
constexpr const char* kModernMods[2] = {"mgstt-modern-load", "mgstt-modern-save"};
bool modernList(bool save) { return nextGenSaveMenu() && !modListed(settings::get().modsOff, kModernMods[save]); }
void modernListSet(std::string& list, bool save, bool on) {
    if (!nextGenSaveMenu()) {  // (both were off by the one name they had)
        nextGenSaveMenuSet(list, true);
        modListSet(list, kModernMods[!save], true);
    }
    modListSet(list, kModernMods[save], !on);
}
void nextGenSaveMenuSet(std::string& list, bool on) {
    for (const char* m : kModernMods) modListSet(list, m, false);
    std::string out;
    for (size_t i = 0; i <= list.size();) {
        const size_t end = list.find('|', i);
        const auto token = list.substr(i, end == std::string::npos ? end : end - i);
        if (!token.empty() && token != kNextGenSaveMod) {
            if (!out.empty()) out += '|';
            out += token;
        }
        if (end == std::string::npos) break;
        i = end + 1;
    }
    if (!on) {
        if (!out.empty()) out += '|';
        out += kNextGenSaveMod;
    }
    list = std::move(out);
}
// the low save menu: the game's own list over the title's snakes and the glass, no pages or actions -
// what the LOAD shows with the Next Gen menu off (vanilla presets); on unless its token is in mods_off.
constexpr const char* kSaveSnakesMod = "mgstt-save-menu-snakes";
bool saveMenuSnakes() {
    if (modernList(false)) return true;
    const auto& list = settings::get().modsOff;
    const size_t len = std::strlen(kSaveSnakesMod);
    size_t pos = 0;
    while ((pos = list.find(kSaveSnakesMod, pos)) != std::string::npos) {
        if ((!pos || list[pos - 1] == '|') && (pos + len == list.size() || list[pos + len] == '|')) return false;
        pos += len;
    }
    return true;
}
bool saveMenuSnakesOwn() {  // (the toggle's own state, whatever the Next Gen menu)
    const auto& list = settings::get().modsOff;
    const size_t len = std::strlen(kSaveSnakesMod);
    for (size_t pos = 0; (pos = list.find(kSaveSnakesMod, pos)) != std::string::npos; pos += len)
        if ((!pos || list[pos - 1] == '|') && (pos + len == list.size() || list[pos + len] == '|')) return false;
    return true;
}
void saveMenuSnakesSet(std::string& list, bool on) {
    std::string out;
    for (size_t i = 0; i <= list.size();) {
        const size_t end = list.find('|', i);
        const auto token = list.substr(i, end == std::string::npos ? end : end - i);
        if (!token.empty() && token != kSaveSnakesMod) {
            if (!out.empty()) out += '|';
            out += token;
        }
        if (end == std::string::npos) break;
        i = end + 1;
    }
    if (!on) {
        if (!out.empty()) out += '|';
        out += kSaveSnakesMod;
    }
    list = std::move(out);
}
bool cardGlassProbe() {
    static const bool on = envFlag("MGSTT_SAVE_MENU_GLASS") && (envFlag("MGSTT_BACKGROUND") || envFlag("MGSTT_SAVE_MENU"));
    return on && saveMenuSnakes();
}
// Regression: closing the translucent LOAD menu produced a black transition before the title returned. The
// title's own scene is kept drawn, at full, from the list's B until the root menu's labels are lit again (or 4 s).
// MGSTT_CARD_GLASS_RETURN=0: as before.
std::atomic<u64> s_glassReturnSince{0};
bool cardGlassReturning() {
    static const bool on = !rt::envGet("MGSTT_CARD_GLASS_RETURN") || atoi(rt::envGet("MGSTT_CARD_GLASS_RETURN")) != 0;
    // a save confirmed in the glass LOAD: the title stops
    // its own scene there; it is kept drawn, at full, through the mission log and the load, until the stage is left.
    // MGSTT_CARD_DIARY_SNAKES=0: the diary over black as before.
    static const bool diary = !rt::envGet("MGSTT_CARD_DIARY_SNAKES") || atoi(rt::envGet("MGSTT_CARD_DIARY_SNAKES")) != 0;
    if (on && diary && cardGlassProbe() && gameInTitle() && saveLoadingPhase()) return true;
    const u64 since = s_glassReturnSince.load();
    if (!on || !since) return false;
    if (!gameInTitle() || SDL_GetTicks() - since > 4000) {
        s_glassReturnSince.store(0);
        return false;
    }
    return true;
}
void cardGlassReturnStart() {
    if (cardGlassProbe()) s_glassReturnSince.store(SDL_GetTicks() | 1);
}
void cardGlassReturnEnd() { s_glassReturnSince.store(0); }
bool cardTitleLoadActive() {
    if (!gameInTitle()) return false;
    // (behind the mission log too) a save confirmed with its diary open: the title's
    // snakes go on behind it (the glass keeps the black covers off) until the stage is left. MGSTT_CARD_DIARY_GLASS=0: the
    // diary over black as before.
    // (the title stops drawing its snakes once the panel closes - the covers kept off show black;
    // off by default, MGSTT_CARD_DIARY_GLASS=1 for the experiment)
    static const bool diaryGlass = envFlag("MGSTT_CARD_DIARY_GLASS");
    static const bool wholeLoad = envFlag("MGSTT_CARD_DIARY_GLASS_LOAD");  // (test: from the save's confirmation on)
    if (s_missionLogSeen.load() || wholeLoad) {
        if (!saveLoadingPhase()) s_missionLogSeen.store(false);
        else if (diaryGlass && cardGlassProbe()) return true;
    }
    static const bool scene = cardGlassProbe() && envFlag("MGSTT_SAVE_MENU_SCENE");
    if (!s_titleLoadActor.load() && !scene) return false;
    const u64 now = SDL_GetTicks();
    // Regression: a teal frame appeared between red frames when entering LOAD; the card screen can go
    // 250 ms without an update while it sets up; the glass then let one picture go as the root menu. 1000 ms
    // (MGSTT_CARD_SEEN_MS: another).
    static const u64 seenMs = rt::envGet("MGSTT_CARD_SEEN_MS") ? u64(atoi(rt::envGet("MGSTT_CARD_SEEN_MS"))) : 1000u;
    if (cardGlassReturning()) return true;
    return (s_titleLoadActor.load() && now - s_cardSeenAt.load() < seenMs) ||
           (scene && now < s_titleLoadIntentUntil.load());
}
bool cardGameSaveActive() {
    return s_gameSaveActor.load() && !gameInTitle() && SDL_GetTicks() - s_cardSeenAt.load() < 250;
}
float cardDevRowX(unsigned row) { return row < 10 ? s_devX[row].load() : 0.f; }
float cardDevRowY(unsigned row) { return row < 10 ? s_devY[row].load() : 0.f; }
unsigned cardDevSelected() { return s_devSelected.load(); }
float cardDevRowPart(unsigned row) { return row < 10 ? s_devPart[row].load() : 0.f; }
unsigned cardTitleHuePhase() { return s_cardHuePhase.load(); }
unsigned cardDevRows() {
    // The native renderer may still be presenting the previous picture during
    // its ready-page hold. Never present DEV on a picture without its rows.
    if (cardGlassProbe() && (s_cardHeld.load() || s_cardReveal.load() > 0 || s_cardHoldA.load())) return 0;
    if (cardGlassProbe() && s_tenRowsPartial.load()) return 0;
    return viRetraceCount() - s_devAt.load() < 4 ? s_devRowMask.load() : 0;
}

bool cardListShown() { return s_cardListUp.load() && viRetraceCount() - s_cardListAt.load() < 4; }

bool cardPageHeld() { return s_cardHoldA.load(); }
bool cardGlassShown() {
    return (s_cardListUp.load() || s_cardAskUp.load()) && viRetraceCount() - s_cardListAt.load() < 4 && !cardPageHeld();
}

bool cardHoldPicture() {
    if (s_cardHeld.load()) {
        const u64 now = SDL_GetTicks();
        if (now - s_cardSeenAt.load() > 250) cardHoldRelease("the card screen went, shown");
        else if (now - s_cardHeldSince.load() > 3500) cardHoldRelease("3.5 s without the ten rows, shown as it is");
    }
    if (s_cardHeld.load()) {
        // Verified native row roots have been hidden after CardUpdate. The
        // background and frame may be presented normally, not the vanilla rows.
        if (s_cardSoftReveal.load() && cardTitleLoadActive()) return false;
        // the glass: the snakes go on behind the still empty panel - nothing of the vanilla list to hide yet
        static const bool glassHold = envFlag("MGSTT_CARD_GLASS_HOLD");
        if (!glassHold && cardGlassProbe() && cardTitleLoadActive()) return false;
        s_cardHeldPictures++;
        return true;
    }
    int r = s_cardReveal.load();
    while (r > 0 && !s_cardReveal.compare_exchange_weak(r, r - 1)) {}
    if (r > 0) {
        s_cardHeldPictures++;
        return true;
    }
    if (const unsigned n = s_cardHeldPictures.exchange(0))
        logf("card", "held presentation for %u pictures during page setup", n);
    return false;
}

namespace hle {
std::atomic<unsigned> s_saveLoading{0};
std::atomic<u64> s_saveLoadingSince{0};
}  // namespace hle

// MGSTT_CARD_DIARY_SCENE=0: the title ended as the diary opens, the diary over black.
std::atomic<u32> s_titleEndHeld{0};
bool titleEndIsHeld() { return s_titleEndHeld.load() != 0; }
bool titleEndHeld(u32 actor) {
    static const bool on = !rt::envGet("MGSTT_CARD_DIARY_SCENE") || atoi(rt::envGet("MGSTT_CARD_DIARY_SCENE")) != 0;
    static const u32 titleFree = gameSym("TitleFree");
    if (!on || !titleFree || !cardGlassProbe() || !gameInTitle()) return false;
    if (!s_saveLoading.load() && s_titleEndHeld.load() != actor) return false;  // (held: as long as the diary is open)
    if (!isMem1(actor) || !isMem1(actor + 0x490) || rd32(actor + 0x14) != titleFree) return false;
    // (the PAL crash after the diary) the stage switch asks the held title to end while
    // gameInTitle is still true; swallowed, the title lived on into the new stage (no TitleFree) and the stage's loader
    // read freed memory ~0.3 s into play, about one load in two. Slot A on another stage than the title's = the switch is
    // under way: the end goes through. MGSTT_CARD_DIARY_SWITCH_HOLD=1: held as before.
    static const bool holdSwitch = envFlag("MGSTT_CARD_DIARY_SWITCH_HOLD");
    if (!holdSwitch) {
        const std::string a = stageName("StageSlotA");
        if (!a.empty() && a.compare(0, 2, "n_") != 0) {
            if (s_titleEndHeld.exchange(0) == actor)
                logf("card", "diary: stage %s under way: the held title ends now (actor %08X)", a.c_str(), actor);
            return false;
        }
    }
    if (s_titleEndHeld.exchange(actor) != actor)
        logf("card", "diary: the title's end held while the diary is open (actor %08X, card state %u)", actor,
             s_cardList.prev);
    return true;
}

unsigned saveLoadingPhase() {
    const auto phase = s_saveLoading.load();
    // no time limit while the diary is open over the held title (the player reads it as long as he likes)
    if (phase && (gameInPlay() || (tbNow() - s_saveLoadingSince.load() > kTbClock * 15u && !s_titleEndHeld.load()))) {
        s_saveLoading.store(0);
        return 0;
    }
    return phase;
}

// "SIM / NÃO" read "SIM / NÃ" with NÃO chosen, in every question of the card screen and the
// mission log's (it came back across builds). The answers are sprites of a 6-row label atlas,
// each a 0x44-byte record in the heap: +0 u0, +4 v0, +8 u1, +C the row (1/6), +10 its texture object, +14 width, +18
// height. The translation widened the NO label to NÃO (60 px), and the chosen answer's records kept the disc's
// width: 36 px, u1 0.6 - the O never drawn. A label row is never meant to stop inside its letters: a record that
// shows the left part of a whole atlas row (u0 0, row 1/6, width = u1 x the texture's width) gets the whole row.
// On the discs' own labels the widths match (nothing found); the PT-BR translation's labels are where it happens.
// MGSTT_LABEL_ROW_FULL=0: as the game had it.
void labelRowsFull(u32 key) {
    static const bool on = !rt::envGet("MGSTT_LABEL_ROW_FULL") || atoi(rt::envGet("MGSTT_LABEL_ROW_FULL")) != 0;
    static u32 doneKey = 0;  // (once per screen and state: the records are made when the question comes up)
    if (!on || doneKey == key) return;
    doneKey = key;
    constexpr u32 kLo = 0x01000000, kLen = 0x00700000;  // (the game's heap in MEM1, where the screen's records live)
    const u8* mem = physPtr(kLo, kLen);
    if (!mem) return;
    const auto be = [&](u32 off) {
        u32 v;
        memcpy(&v, mem + off, 4);
        return __builtin_bswap32(v);
    };
    const u32 sixth = f2u(1.0f / 6.0f);
    unsigned fixed = 0;
    for (u32 off = 0; off + 0x20 <= kLen; off += 4) {
        if (be(off + 0xC) != sixth || be(off) != 0) continue;
        float u1, w, h;
        u32 b = be(off + 8);
        memcpy(&u1, &b, 4);
        b = be(off + 0x14);
        memcpy(&w, &b, 4);
        b = be(off + 0x18);
        memcpy(&h, &b, 4);
        if (!(u1 > 0.05f && u1 < 0.999f && w >= 4.f && w <= 640.f && h >= 4.f && h <= 64.f)) continue;
        // the same label's other copies: the sprite records next to it (0x44 apart), same row and height, whole row
        // (u1 1.0) - their width is the label's
        float texW = 0.f;
        for (int d = -6; d <= 6 && texW == 0.f; d++) {
            const s64 o2 = s64(off) + s64(d) * 0x44;
            if (d == 0 || o2 < 0 || u32(o2) + 0x20 > kLen) continue;
            const u32 n = u32(o2);
            if (be(n) != 0 || be(n + 0xC) != sixth || be(n + 8) != f2u(1.0f) || be(n + 0x18) != be(off + 0x18))
                continue;
            float w2;
            const u32 bw = be(n + 0x14);
            memcpy(&w2, &bw, 4);
            if (w2 > w && std::fabs(u1 * w2 - w) <= 0.75f) texW = w2;
        }
        if (texW == 0.f) continue;
        const u32 rec = 0x80000000u + kLo + off;
        wr32(rec + 8, f2u(1.0f));
        wr32(rec + 0x14, f2u(texW));
        if (fixed++ < 8)
            logf("card",
                 "label row %08X: %.0f of %.0f px shown (u %.2f) while its other copies show it whole: now whole too",
                 rec, double(w), double(texW), double(u1));
    }
    if (fixed) logf("card", "label rows: %u answer sprite(s) widened to their whole row", fixed);
}

void hle_CardUpdate(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("CardUpdate"));
    if (!orig) fatal("hle_CardUpdate: CardUpdate is not hooked at its symbols.txt address");
    cardListBefore(c);
    const u32 a = c.r[3];
    const u32 in = isMem1(a + 0x90) ? rd32(a + 0x8C) : 0;
    const Ctx cardEntryContext = c;
    orig(c);
    auto& s = s_cardList;
    if (a != s.actor || !isMem1(a + 0x90)) return;
    const u32 out = rd32(a + 0x8C);
    if (out >= 19 && out <= 21 && rd32(a + 0x34) == 0 && s_saveLoading.load())  // (the diary open as long as
        s_saveLoadingSince.store(tbNow());  //  the player reads it)
    // Prepare the native list within the same CardUpdate that publishes state 5, not a retrace later.
    // Keep the ready-picture hold as a safety net; do not touch empty/error/confirmation screens.
    static const bool lifecycle = !rt::envGet("MGSTT_CARD_LIFECYCLE") || atoi(rt::envGet("MGSTT_CARD_LIFECYCLE")) != 0;
    if (lifecycle && in < 5 && out == 5 && rd32(a + 0x34) <= 2 && modernList(rd32(a + 0x34) != 0)) {
        const u32 L = a + 0x128, D = rd32(L);
        if (D == a + 0x340 && !rd32(a + 0x38) && !rd8(D + 0x400B) && s8(rd8(D + 0x4008)) > 0) {
            const bool ready = tenUpdate(cardEntryContext, a, L, D, out, in, 0);
            if (ready && s_ten.posAll && envFlag("MGSTT_SAVE_MENU_ENTRY_SLIDE") && cardGlassProbe() && rd32(a + 0x34) == 0) {
                s_ten.animMs = SDL_GetTicks();
                s_ten.animDir = 1;
                tenAnim();
                logf("card", "native entry: staggered ten-row slide, VI=%u", viRetraceCount());
            }
            logf("card", "card generation: first state-5 update, ten-row layout %s",
                 ready ? "prepared" : "pending");
        }
    }
    // Diagnostic opt-in: only expose the native background during preparation
    // when all eight native row roots and their common parent were verified.
    // Never suppress dialogs or apply this to in-game saving.
    // on by default, without the glass
    // probe: the title's LOAD list keeps presenting its background while the ten rows are set up (PAL: 51 held
    // pictures -> 25). MGSTT_SAVE_MENU_ROW_REVEAL=0: the whole picture held as before.
    static const bool softReveal = !rt::envGet("MGSTT_SAVE_MENU_ROW_REVEAL") || atoi(rt::envGet("MGSTT_SAVE_MENU_ROW_REVEAL")) != 0;
    if (softReveal && rd32(a + 0x34) == 0 && s_cardHeld.load()) {
        s_cardSoftReveal = false;
        const u32 L = a + 0x128, D = rd32(L);
        if (out >= 1 && out <= 3 && D == a + 0x340 && !s_ten.live) {
            u32 roots[8]{};
            const u32 last = rd32(L + 0x8C + 7 * 0x24);
            const u32 parent = m1(last, 0x40) ? rd32(last) : 0;
            bool ok = m1(parent, 0x40) && rd32(parent + 4) == last && rd32(last + 0x0C) == 0;
            for (unsigned i = 0; i < 8 && ok; ++i) {
                roots[i] = rd32(L + 0x8C + i * 0x24);
                ok = m1(roots[i], 0x40) && rd32(roots[i]) == parent;
                for (unsigned k = 0; k < i && ok; ++k) ok = roots[i] != roots[k];
            }
            if (ok) {
                for (u32 root : roots) tenVisible(root, false);
                tenVisible(rd32(L + 0x5C), false);
                tenVisible(rd32(L + 0x60), false);
                s_cardSoftReveal = true;
                static unsigned n = 0;
                if (n++ < 24)
                    logf("card",
                         "selective reveal: 8 validated native rows hidden, background presented; state %u VI %u",
                         out, viRetraceCount());
            }
        }
    }
    // Regression: with ten rows, the down arrow overlapped row 08 and the up arrow appeared on page 1. The game's
    // own update may show the 7-a-page arrows again in this call - hidden before the picture now, not at the next
    // update; with ten a page they never show (as from the first picture). MGSTT_CARD_ARROWS_AFTER=0: off.
    static const bool arrowsAfter = !rt::envGet("MGSTT_CARD_ARROWS_AFTER") || atoi(rt::envGet("MGSTT_CARD_ARROWS_AFTER")) != 0;
    if (arrowsAfter && s_ten.live && s_ten.actor == a) {
        tenVisible(s_ten.arrows[0], false);
        tenVisible(s_ten.arrows[1], false);
        const u32 L = a + 0x128;
        if (rd32(L + 0x5C) != s_ten.dummy && rd32(L + 0x5C) != s_ten.arrows[0]) tenVisible(rd32(L + 0x5C), false);
        if (rd32(L + 0x60) != s_ten.dummy && rd32(L + 0x60) != s_ten.arrows[1]) tenVisible(rd32(L + 0x60), false);
    }
    // the glass LOAD shows its pictures while the ten rows
    // are set up: a picture had rows 08-09 (and the DEV marks) over a list whose first rows were still hidden. While
    // any of the shown slots' rows is hidden, 08-09 stay hidden too and the DEV marks wait; they come with the rest.
    // MGSTT_CARD_ROWS_TOGETHER=0: off.
    {
        static const bool together = !rt::envGet("MGSTT_CARD_ROWS_TOGETHER") || atoi(rt::envGet("MGSTT_CARD_ROWS_TOGETHER")) != 0;
        bool partial = false;
        if (together && cardGlassProbe() && s_ten.live && s_ten.actor == a && out == 5 && s_ten.visibleSlots > 8) {
            for (u32 i = 0; i < 8 && !partial; i++) {
                const u32 root = s_ten.set[i][0];
                partial = root && m1(root, 0x20) && (rd32(root + 0x18) & 0x8000);
            }
            if (partial) {
                tenVisible(s_ten.set[8][0], false);
                tenVisible(s_ten.set[9][0], false);
            }
        }
        s_tenRowsPartial.store(partial);
    }
    if (s_ten.live && s_ten.actor == a) tenQuestion(a + 0x128, a + 0x340, in, out);
    devMarksFollow(a, a + 0x128, a + 0x340);
    if (out == 6 || out == 10) labelRowsFull(a ^ (out << 28));  // (a question's answers: once as it comes up)
    static const bool trace = envFlag("MGSTT_CARD_TRACE");
    if (trace && out != in)
        logf("card", "memory card screen: state %u -> %u (mode %u, busy %u)", in, out, rd32(a + 0x34), rd32(a + 0x38));
    if (trace &&
        (out == 7 || out == 8 || out == 9)) {  // (which element shows the load message: the list's, the actor's)
        std::string s;
        for (u32 off = 0; off < 0x128 + 0x8C; off += 4) {
            const u32 el = rd32(a + off);
            if (!m1(el, 0x40) || rd32(el + 0x10) == 0 || (rd32(el + 0x10) >> 24) != 0x7F)
                continue;  // (an element: +0x10 its draw fn)
            char b[48];
            snprintf(b, sizeof b, " +%X=%08X%s", off, el, rd32(el + 0x18) & 0x8000 ? "h" : "");
            s += b;
        }
        static int n = 0;
        if (n++ < 60) logf("card", "state %u elements:%s", out, s.c_str());
    }
    // Tried and taken out: setting the page count again over
    // the question / after the list, and hiding +0x6C while a save loads. Both made the game's load message show
    // through the panel (the list and the bar show clean without it).
    if (rd32(a + 0x34) == 0 && in != out) {
        if (out == 8) {
            s_saveLoadingSince.store(tbNow());
            s_saveLoading.store(1);
        } else if (s_saveLoading.load() && out >= 9 && out <= 10) {
            s_saveLoading.store(2);
        } else if (s_saveLoading.load() && out >= 19 && out <= 21) {
            s_saveLoading.store(3);
        } else if (out <= 6) {
            s_saveLoading.store(0);
        }
    }
    if (in == 5 && out < 5 && rd32(a + 0x34) == 0 && gameInTitle()) cardGlassReturnStart();
    if (in == 5 && out < 5) s.back = true;  // (the list left backwards: its B)
    if (out >= 5) s.back = false;
    s.prev = out;
}

}  // namespace rt
