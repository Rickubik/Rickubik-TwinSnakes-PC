// What the LOAD and SAVE lists share: the title's strips, the card and what the player asked (hle_memory_card.cpp), and the ten
// lines the port puts in the place of the game's seven (hle_card_ten.cpp).
#pragma once
#include "hle_game_internal.h"
#include "dev_saves.h"
#include <aurora/dissolve.h>

namespace rt {
namespace hle {
extern std::atomic<unsigned> s_devRowMask;
extern std::atomic<float> s_devX[10], s_devY[10], s_devPart[10];
extern std::atomic<u32> s_devAt;
extern std::atomic<unsigned> s_devSelected;
void cardHoldRelease(const char* why);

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
extern CardTen s_ten;
bool m1(u32 a, u32 n);
u32 f2u(float f);
void tenVisible(u32 el, bool visible);
void tenQuestion(u32 L, u32 D, u32 in, u32 out);
void devMarksFollow(u32 a, u32 L, u32 D);
void tenSyncTransition(u32 L, u32 D, u32 st);
void tenSyncExit(u32 L, u32 D);
// unlink the copies, put the native rows back where the game left them, give our block back
extern std::atomic<unsigned> s_saveLoading;  // (defined below, with the save loading's phases)
void tenTeardown(const Ctx& c, u32 L, const char* why);
void tenAnim();
bool tenUpdate(const Ctx& c, u32 a, u32 L, u32 D, u32 prev, int req);
extern std::atomic<unsigned> s_saveLoading;

}  // namespace hle
}  // namespace rt
