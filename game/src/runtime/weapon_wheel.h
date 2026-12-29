// The weapon wheel (CONTROLS > Weapon wheel): what is in it and when it may be up (weapon_wheel.cpp), its look
// (gfx/wheel_draw.cpp), the hand that holds it (input.cpp).
#pragma once
#include "runtime.h"

#include <array>

namespace rt::wheel {

inline constexpr int kPlaces = 14;  // the weapons there are
using Order = std::array<int, kPlaces>;  // their slots (cheat_list.h), round from the top
inline constexpr Order kUsual = {1,  3,  8,  9,  21, 6, 7,
                                 17, 10, 11, 16, 18, 4, 19};  // the game's own window's, from the M9 on

struct Card {
    int slot = 0, ammo = 0, most = 0;
    bool counted = false;  // its rounds are a number worth showing
    bool may = false;      // he may have it in his hand, here and now
    char name[16] = {};    // the game's, in the game's language
};
struct Look {
    Card cards[kPlaces];
    int count = 0, now = -1 /* in his hand */, lit = -1 /* pointed at */;
    bool up = false;  // (else going)
    float size = 0;   // 0..1, linear in time; 0: nothing to draw
};
const Look& look();

// The controller or the keyboard, as it is now: once a retrace, and with each picture of the wheel's own (input.cpp)
struct Hand {
    bool held = false;     // what holds it up is down
    float x = 0, y = 0;    // what points: a stick, y up, or with pointer the mouse
    bool pointer = false;
    int step = 0;          // one round, or one back
    bool take = false;
    bool gone = false;     // the controller left, or the game was held meanwhile: it ends
};
bool hand(const Hand& h);  // true: the stick that points is the wheel's, not the game's

bool wanted();              // here the hold is the wheel's (else the game's own window's)
bool up();                  // it is up: the game's buttons that would act on the choice wait
bool slowed();              // the game runs slowly behind it, and the wheel has pictures of its own (gx_frames.cpp)
void frame(Ctx& c, u32 me);  // cover.cpp, each frame of Snake's work (me)
void forget();              // savestate.cpp: another moment of the game is in memory

Order order();  // settings wheel_order: the player's, whatever it leaves out after it in the usual order
void setOrder(const Order& o);
}  // namespace rt::wheel

namespace rt::input {
void wheelNow();  // the hand, between two retraces
}  // namespace rt::input

namespace rt::gfx {
void wheelDraw();     // (wheel_draw.cpp) over the game's picture
void wheelPicture();  // (gx_frames.cpp) a picture of its own, the game's last one behind it, when one is due
}  // namespace rt::gfx
