// VR Missions: the title menu's sixth row and what it opens (the disc's own title screen and selection screens), and its
// seventh, EXIT, which without VR Missions the port draws there itself (hle_title_camera.cpp, titleExitRowOn).
//
// The rows are in the game's own layout (the converter adds them); here only their cursor: the game's selection stays on
// its last row (4) while one of them is the chosen one. The screens are layouts of this game's kind over the menu, which stays under
// them, faded out: PRESS START BUTTON, then the disc's options in a wheel, then the pages: mode, weapon, practice / time
// attack, level. A page's first row is the one the next page came from. One page is the port's own: who plays.
#include "vr_core.h"

#include <SDL3/SDL_timer.h>

#include <mutex>

namespace rt::vr {
namespace {

constexpr const char* kPlayerNames[] = {"SOLID SNAKE", "GRAY FOX", "REVOLVER OCELOT", "PSYCHO MANTIS"};  // (as Player)

// the main menu's actor
constexpr u32 kBusy = 0x34, kClip = 0x3C, kPressed = 0x50, kRow = 0xDC;
// clips the converter puts in the menu's layout
constexpr u32 kSpecialToVr = 0x3FDE87, kNewToVr = 0xEC6C36, kVrToNew = 0x5652B0, kVrToSpecial = 0x5652B1,
              kVrChosen = 0x5652B2, kVrBack = 0x5652B3, kVrToExit = 0x5652B4, kExitToNew = 0x5652B5, kNewToExit = 0x5652B6,
              kExitToVr = 0x5652B7;
enum Row : int { kOwn, kVrRow, kExitRow };  // the game's own rows, or one of ours
constexpr u32 kLayBack = 0x5652C1, kLayUi = 0x5652C2, kLaySel = 0x5652C4;
enum Clip : u32 { kScroll = 0x5652D0, kOpen, kPulse, kWheel, kUnwheel, kChoose, kClose, kTurn = 0x5652E0 };
// + 0x80 * page: 0 enter, 0x10 straight from nothing, all but its rows (the first page: SAVE's answer), 0x20 + row leave,
// 0x40 + 2 * row + up turns, 0x60 + row go, 0x70 + row its rows, that one chosen
constexpr u32 kSel = 0x565400, kSaved = kSel + 0x10;

enum State : u32 {
    kNone, kLeaving, kLoaded, kOpening, kPress, kInWheel, kChosen, kGone, kClosing,
    kSelLoaded, kSelOpening, kSelect, kStart, kSelBack, kSelLeft
};
constexpr u32 kUp = 0x1000, kDown = 0x4000, kAccept = 0x100080, kBack = 0x20;

const Page& page(u32 n) { return data()->pages[std::min(size_t(n), data()->pages.size() - 1)]; }
u32 clipOf(u32 pg) { return kSel + 0x80 * pg; }

bool menuTurn(Guest& g, u32 a, u32 clip, u32 row, Row ours) {
    wr32(a + kClip, clip);
    wr32(a + kRow, row);
    now.menuRow = ours;
    menuSound(g, 0xF8);
    return true;
}

// the page of the mission he comes from, and its row there
u32 pageOf(int stage, int variant, u32& row) {
    if (stage >= 96 && stage <= 105) stage = 96;
    const auto& pages = data()->pages;
    for (u32 n = 1; n < pages.size(); n++)
        if (pages[n].variant == variant)
            for (row = 0; row < pages[n].rows.size(); row++)
                if (pages[n].rows[row].act == 3 && pages[n].rows[row].to == stage) return n;
    return row = 0;
}

void selectTick(Guest& g, u32 key) {
    if (layBusy(g, now.laySel)) return;
    switch (now.menuState) {
    case kSelLoaded:
        now.page = now.pageRow = 0;
        now.chosen = playerKept();
        if (now.comesBack) now.page = pageOf(now.stage, now.variant, now.pageRow), now.comesBack = false;
        layPlay(g, now.laySel, clipOf(now.page) + (now.page ? 0x10 : 0));
        layPlay(g, now.layUi, kClose);
        layPlay(g, now.layBack, kClose);
        now.menuState = kSelOpening;
        break;
    case kSelOpening:
        if (layBusy(g, now.layBack) || layBusy(g, now.layUi)) break;
        layFree(g, now.layUi);
        layFree(g, now.layBack);
        if (now.page) layPlay(g, now.laySel, clipOf(now.page) + 0x70 + now.pageRow);
        now.menuState = kSelect;
        break;
    case kSelect: {
        const Page& p = page(now.page);
        const u32 rows = u32(p.rows.size());
        const Page::Row row = p.rows[now.pageRow];
        if (key & (kUp | kDown)) {
            const bool up = key & kUp;
            menuSound(g, 0xF8);
            layPlay(g, now.laySel, clipOf(now.page) + 0x40 + 2 * now.pageRow + up);
            now.pageRow = (now.pageRow + (up ? rows - 1 : 1)) % rows;
        } else if ((key & kBack) || ((key & kAccept) && row.act == 2)) {
            menuSound(g, 0xF7);
            if (now.page) {
                layPlay(g, now.laySel, clipOf(now.page) + 0x20 + now.pageRow);
                now.pageRow = u32(p.upRow);
                now.page = u32(p.up);
            } else {
                now.layUi = layLoad(g, kLayUi, 4);
                now.layBack = layLoad(g, kLayBack, 4);
                now.menuState = kSelBack;
            }
        } else if ((key & kAccept) && row.act) {
            menuSound(g, 0xF9);
            if (row.act == 3) {
                layPlay(g, now.laySel, clipOf(now.page) + 0x60 + now.pageRow);
                now.menuState = kStart;
            } else if (row.act == 5) {  // that one plays, and back
                playerKeep(now.chosen = row.to);
                layPlay(g, now.laySel, clipOf(now.page) + 0x20 + now.pageRow);
                now.pageRow = u32(p.upRow);
                now.page = u32(p.up);
            } else if (row.act == 4) {  // (the records are written as they are made)
                layPlay(g, now.laySel, kSaved);
            } else {
                now.page = u32(row.to), now.pageRow = 0;
                layPlay(g, now.laySel, clipOf(now.page));
            }
        }
        break;
    }
    case kStart:
        loadMission(g, page(now.page).rows[now.pageRow].to, page(now.page).variant);
        now.menuState = kGone;
        break;
    case kSelBack:  // the title screen again, under this one
        if (layBusy(g, now.layBack) || layBusy(g, now.layUi)) break;
        layPlay(g, now.layBack, kOpen);
        layPlay(g, now.layUi, kOpen);
        layPlay(g, now.laySel, kSel + 0x20 + now.pageRow);
        now.menuState = kSelLeft;
        break;
    case kSelLeft:
        layFree(g, now.laySel);
        now.laySel = layLoad(g, kLaySel, 4);  // under it again
        now.menuState = kOpening;
        break;
    default: break;
    }
}

void titleTick(Guest& g, u32 a, u32 key) {
    if (now.menuState == kGone) return;
    if (now.menuState > kOpening && now.menuState < kClosing && !layBusy(g, now.layBack)) layPlay(g, now.layBack, kScroll);
    if (now.menuState >= kSelLoaded) return selectTick(g, key);
    const bool ready = now.menuState == kLeaving ? !rd32(a + kBusy) && !rd32(a + kClip) : !layBusy(g, now.layUi);
    if (!ready && !(now.menuState == kPress && (key & (kAccept | kBack)))) return;  // (the pulse does not hold the keys)
    switch (now.menuState) {
    case kLeaving:
        now.layUi = layLoad(g, kLayUi, 4);
        now.layBack = layLoad(g, kLayBack, 4);  // (the later one goes under; other layers show nothing)
        now.laySel = layLoad(g, kLaySel, 4);    // waits under the title screen, its pictures already read
        now.menuState = kLoaded;
        break;
    case kLoaded:  // their base clips have ended
        if (layBusy(g, now.layBack)) break;
        layPlay(g, now.layBack, kOpen);
        layPlay(g, now.layUi, kOpen);
        now.menuState = kOpening;
        break;
    case kOpening: now.menuState = now.comesBack ? kSelLoaded : kPress, now.menuKey = now.frames; break;
    case kPress:
        if (key & kAccept) {
            menuSound(g, 0xF9);
            layPlay(g, now.layUi, kWheel);
            now.wheel = 0;
            now.menuState = kInWheel;
        } else if (key & kBack) {
            menuSound(g, 0xF7);
            layPlay(g, now.layUi, kClose);
            layPlay(g, now.layBack, kClose);
            now.menuState = kClosing;
        } else layPlay(g, now.layUi, kPulse);
        break;
    case kInWheel:
        if (key & (kUp | kDown)) {
            const bool up = key & kUp;
            menuSound(g, 0xF8);
            layPlay(g, now.layUi, kTurn + 2 * now.wheel + up);
            now.wheel = (now.wheel + (up ? 2 : 1)) % 3;
        } else if (key & kAccept) {
            if (now.wheel == 0) menuSound(g, 0xF9), layPlay(g, now.layUi, kChoose), now.menuState = kChosen;
        } else if (key & kBack) menuSound(g, 0xF7), layPlay(g, now.layUi, kUnwheel), now.menuState = kPress;
        break;
    case kChosen: now.menuState = kSelLoaded; break;
    case kClosing:
        layFree(g, now.layUi);
        layFree(g, now.layBack);
        layFree(g, now.laySel);
        wr32(a + kClip, kVrBack);
        now.menuState = kNone;
        break;
    default: break;
    }
}

}  // namespace

bool menuOpen() { return now.menuState != kNone && now.frames - now.menuSeen <= 1; }

namespace {
std::mutex s_lookMutex;
TitleLook s_look;
}  // namespace
TitleLook titleLook() {
    std::lock_guard lk(s_lookMutex);
    TitleLook t = s_look;
    if (SDL_GetTicks() - t.at > 4000) t = {};
    return t;
}
void titleShow() {
    TitleLook t;
    t.menu = !stageHere() && now.menuSeen && now.frames - now.menuSeen <= 2;
    if (t.menu) switch (now.menuState) {
        case kOpening: case kSelLeft: t.state = kTitleComes; break;
        case kPress: t.state = kTitlePress; break;
        case kInWheel: t.state = kTitleWheel; break;
        case kChosen: case kSelLoaded: t.state = kTitleChosen; break;
        case kSelOpening: case kClosing: t.state = kTitleLeaves; break;
        default: break;
        }
    t.wheel = int(now.wheel), t.idle = now.frames - now.menuKey, t.at = SDL_GetTicks();
    std::lock_guard lk(s_lookMutex);
    s_look = t;
}

// in the game's main menu's own input function: -1 back, 0, 1 chosen
bool menuInput(Ctx& c, u32 a) {
    if (data()->pages.empty() || !inRam(a)) return false;
    const u32 key = rd32(a + kPressed) & 0x50A0u, row = rd32(a + kRow);
    if (now.frames - now.menuSeen > 1) now.menuRow = kOwn, now.menuState = kNone;  // the menu is new
    now.menuSeen = now.frames;
    if (rd32(a + kPressed)) now.menuKey = now.frames;
    bool mine = false;
    {
        Guest g(c);
        if (now.menuState) {
            titleTick(g, a, rd32(a + kPressed) | (keys() & 0x100000u));
            mine = true;
        } else if (!rd32(a + kBusy)) {
            if (now.comesBack) {  // back from a mission
                wr32(a + kRow, 4);
                now.menuRow = kVrRow;
                wr32(a + kClip, kVrChosen);
                now.menuState = kLeaving;
                mine = true;
            } else if (now.menuRow == kOwn) {
                if (row == 4 && key == kDown) mine = menuTurn(g, a, kSpecialToVr, 4, kVrRow);
                else if (row == 0 && key == kUp) mine = data()->exitRow ? menuTurn(g, a, kNewToExit, 4, kExitRow) : menuTurn(g, a, kNewToVr, 4, kVrRow);
            } else if (now.menuRow == kExitRow) {
                if (key == kDown) mine = menuTurn(g, a, kExitToNew, 0, kOwn);
                else if (key == kUp) mine = menuTurn(g, a, kExitToVr, 4, kVrRow);
                else if (key == 0x80) menuSound(g, 0xF9), gfx::menuRequestTitleExit(), mine = true;
                else mine = key != kBack;
            } else if (key == kDown) mine = data()->exitRow ? menuTurn(g, a, kVrToExit, 4, kExitRow) : menuTurn(g, a, kVrToNew, 0, kOwn);
            else if (key == kUp) mine = menuTurn(g, a, kVrToSpecial, 4, kOwn);
            else if (key == 0x80) {
                wr32(a + kClip, kVrChosen);
                now.menuState = kLeaving;
                menuSound(g, 0xF9);
                mine = true;
            } else mine = key != kBack;
        }
    }
    now.menuAt = now.menuRow ? 5 + u32(now.menuRow) : 1 + rd32(a + kRow);
    if (mine) c.r[3] = 0;
    return mine;
}

// The levels' records beside the list, where the disc has them: the three best times (or how many, in a match)
void menuText(Guest& g) {
    if (!menuOpen() || now.menuState != kSelect || stageHere()) return;
    const Page& p = page(now.page);
    if (!now.page) put(g, 256, 308, kPlayerNames[now.chosen], 0x96FFBE);
    if (p.records < 0 || now.pageRow >= p.rows.size() || p.rows[now.pageRow].act != 3) return;
    const int stage = p.rows[now.pageRow].to;
    const Mission* m = data()->find(stage, p.variant);
    const int slot = m ? recordSlot(m, stage == 96 ? kRunSlot : m->slot, playerFor(m)) : -1;
    if (slot < 0) return;
    const int x = 2 * (53 + p.records);  // (words are written around the place given)
    const bool match = m && m->group.compare(0, 5, "1 MIN") == 0;
    put(g, x + 45, 328, match ? "SCORE" : "RECORD");
    static constexpr const char* kPlace[3] = {"1ST", "2ND", "3RD"};
    for (int k = 0; k < 3; k++) {
        const u32 t = best(slot, k);
        put(g, x + 22, 356 + 24 * k, kPlace[k]);
        put(g, x + 118, 356 + 24 * k, t == kNoTime ? (match ? "--" : "--:--.--") : match ? std::to_string(kCounted - t) : clock(t));
    }
}

}  // namespace rt::vr
