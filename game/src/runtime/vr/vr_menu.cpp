// VR Missions: the title menu's sixth row and what it opens (the disc's own title screen), and its
// seventh, EXIT, which without VR Missions the port draws there itself (hle_title_camera.cpp, titleExitRowOn).
//
// The rows are in the game's own layout (the converter adds them); here only their cursor: the game's selection stays on
// its last row (4) while one of them is the chosen one. The screens are layouts of this game's kind over the menu, which stays under
// them, faded out: PRESS START BUTTON, then the disc's three words in a wheel. What each opens is in vr_select.cpp.
#include "vr_core.h"

#include <SDL3/SDL_timer.h>

#include <mutex>

namespace rt::vr {
namespace {

// the main menu's actor
constexpr u32 kBusy = 0x34, kClip = 0x3C, kPressed = 0x50, kRow = 0xDC;
// clips the converter puts in the menu's layout
constexpr u32 kSpecialToVr = 0x3FDE87, kNewToVr = 0xEC6C36, kVrToNew = 0x5652B0, kVrToSpecial = 0x5652B1,
              kVrChosen = 0x5652B2, kVrBack = 0x5652B3, kVrToExit = 0x5652B4, kExitToNew = 0x5652B5,
              kNewToExit = 0x5652B6, kExitToVr = 0x5652B7;
enum Row : int { kOwn, kVrRow, kExitRow };  // the game's own rows, or one of ours
constexpr u32 kUp = 0x1000, kDown = 0x4000, kAccept = 0x100080, kBack = 0x20;

bool menuTurn(Guest& g, u32 a, u32 clip, u32 row, Row ours) {
    wr32(a + kClip, clip);
    wr32(a + kRow, row);
    now.menuRow = ours;
    menuSound(g, 0xF8);
    return true;
}

void titleTick(Guest& g, u32 a, u32 key) {
    if (now.menuState == kGone) return;
    if (now.menuState > kOpening && now.menuState < kClosing && !layBusy(g, now.layBack))
        layPlay(g, now.layBack, kScroll);
    if (now.menuState >= kSelLoaded) return selectTick(g, key);
    const bool ready = now.menuState == kLeaving ? !rd32(a + kBusy) && !rd32(a + kClip) : !layBusy(g, now.layUi);
    if (!ready && !(now.menuState == kPress && (key & (kAccept | kBack))))
        return;  // (the pulse does not hold the keys)
    switch (now.menuState) {
    case kLeaving:
        now.layUi = layLoad(g, kLayUi, 4);
        now.layBack = layLoad(g, kLayBack, 4);  // (the later one goes under; other layers show nothing)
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
            layPlay(g, now.layUi, kWheelTurn + 2 * now.wheel + up);
            now.wheel = (now.wheel + (up ? 2 : 1)) % 3;
        } else if (key & kAccept) {
            menuSound(g, 0xF9);
            if (now.wheel == 0) layPlay(g, now.layUi, kChoose);  // (the layout's clip is the first word's)
            now.menuState = kChosen, now.menuKey = now.frames;
        } else if (key & kBack) menuSound(g, 0xF7), layPlay(g, now.layUi, kUnwheel), now.menuState = kPress;
        break;
    case kChosen:
        if (now.frames - now.menuKey > 36) now.menuState = kSelLoaded;
        break;
    case kClosing:
        layFree(g, now.layUi);
        layFree(g, now.layBack);
        wr32(a + kClip, kVrBack);
        now.menuState = kNone;
        break;
    default: break;
    }
}

}  // namespace

bool menuOpen() { return now.menuState != kNone && now.frames - now.menuSeen <= 1; }
bool menuList() { return menuOpen() && now.menuState == kSelect; }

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
        case kOpening: t.state = kTitleComes; break;
        case kPress: t.state = kTitlePress; break;
        case kInWheel: t.state = kTitleWheel; break;
        case kChosen:
        case kSelLoaded: t.state = kTitleChosen; break;
        case kSelOpening:
        case kClosing: t.state = kTitleLeaves; break;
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
                curtain(true);  // (the main menu, the title and its wheel go by under it, to the list)
                mine = true;
            } else if (now.menuRow == kOwn) {
                if (row == 4 && key == kDown) mine = menuTurn(g, a, kSpecialToVr, 4, kVrRow);
                else if (row == 0 && key == kUp)
                    mine =
                        data()->exitRow ? menuTurn(g, a, kNewToExit, 4, kExitRow) : menuTurn(g, a, kNewToVr, 4, kVrRow);
            } else if (now.menuRow == kExitRow) {
                if (key == kDown) mine = menuTurn(g, a, kExitToNew, 0, kOwn);
                else if (key == kUp) mine = menuTurn(g, a, kExitToVr, 4, kVrRow);
                else if (key == 0x80) menuSound(g, 0xF9), gfx::menuRequestTitleExit(), mine = true;
                else mine = key != kBack;
            } else if (key == kDown)
                mine = data()->exitRow ? menuTurn(g, a, kVrToExit, 4, kExitRow) : menuTurn(g, a, kVrToNew, 0, kOwn);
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

}  // namespace rt::vr
