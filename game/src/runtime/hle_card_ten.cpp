// The LOAD and SAVE lists with ten lines to a page: the port's own lines in the game's screen.
#include <optional>
#include "hle_memory_card_internal.h"

namespace rt {
namespace hle {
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
namespace {
std::optional<bool> tenBuildRows(u32 L, CardTen& t, u32 (&nodes)[192], u32 (&hdr)[384], u32 base7, u32 parent,
                                 u32 prev7, u32 low, u32 end, u32 heap, u32& nh, unsigned int n, bool rootFirst,
                                 u32& badP, u32& badW) {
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
    return std::nullopt;
}

void tenRecordPositions(u32 L, CardTen& t) {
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
        static const int skipBits =
            rt::envGet("MGSTT_CARD_TEN_SKIP") ? atoi(rt::envGet("MGSTT_CARD_TEN_SKIP")) : 0;  // (diagnosis)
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
}
}  // namespace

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
    if (auto done = tenBuildRows(L, t, nodes, hdr, base7, parent, prev7, low, end, heap, nh, n, rootFirst, badP, badW))
        return *done;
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
    tenRecordPositions(L, t);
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
bool tenUpdate(const Ctx& c, u32 a, u32 L, u32 D, u32 prev, int req) {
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

}  // namespace hle
}  // namespace rt
