// What input.cpp's parts share: the controllers and the script (input.cpp), the buttons and the pad's layout (input_pad.cpp),
// the keyboard and mouse (input_keyboard.cpp), and the poll that puts them together (input_poll.cpp).
#pragma once
#if defined(_WIN32)
#include <windows.h>
#endif
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_joystick.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_timer.h>
#include <aurora/aurora.h>
#include <aurora/input.hpp>
#include <aurora/pad.hpp>
#include <dolphin/pad.h>
#include <algorithm>
#include <bit>
#include <memory>
#include <atomic>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <iterator>
#include <thread>
#include <vector>
#include <unordered_map>
#include <utility>
#include "camera.h"
#include "camera_native.h"
#include "ctx.h"
#include "cover.h"
#include "dpad_keys.h"
#include "tap_or_hold.h"
#include "weapon_wheel.h"
#include "file_mods.h"
#include "mods.h"
#include "gyro.h"
#include "hw/gx_fifo.h"
#include "hotkeys.h"
#include "realtime_codec.h"
#include "scene_library.h"
#include "stick_clicks.h"
#include "vr/vr.h"
#include "runtime.h"
#include "settings.h"

namespace rt::gfx {
u32 pausesEnded();  // gx_frames.cpp: the times the port's own pause (its menu, PAUSE) gave the game back

}  // namespace rt::gfx

namespace rt::input {
extern bool s_ready;

// MGSTT_INPUT="<vblank>:<BUTTON>[*frames],...": scripted presses for automated runs.
struct Press {
    u64 start, frames;
    u32 button;  // GameCube buttons; kStick* / kTrig* above them
    u8 value = 0;  // kTrig*: the analog trigger value
};
constexpr u32 kTrigL = 1u << 20, kTrigR = 1u << 21;
// Script time is monotonic. Keep future presses in a heap and retain only live presses.
struct ScriptSample {
    u32 buttons = 0;
    u8 left = 0, right = 0;
};

class PressSchedule {
    std::vector<Press> pending_, active_;
    size_t total_ = 0;

    static bool later(const Press& a, const Press& b) { return a.start > b.start; }

public:
    void add(Press press) {
        ++total_;
        if (press.frames == 0 || press.start + press.frames <= press.start) return;
        pending_.push_back(press);
        std::push_heap(pending_.begin(), pending_.end(), later);
    }

    size_t total() const { return total_; }

    ScriptSample sample(u64 now) {
        while (!pending_.empty() && pending_.front().start <= now) {
            std::pop_heap(pending_.begin(), pending_.end(), later);
            const Press press = pending_.back();
            pending_.pop_back();
            if (now < press.start + press.frames) active_.push_back(press);
        }

        ScriptSample result;
        size_t keep = 0;
        for (const Press press : active_) {
            if (now >= press.start + press.frames) continue;
            active_[keep++] = press;
            result.buttons |= press.button;
            if (press.button == kTrigL) result.left = std::max(result.left, press.value);
            if (press.button == kTrigR) result.right = std::max(result.right, press.value);
        }
        active_.resize(keep);
        return result;
    }
};

extern PressSchedule s_script;
extern u64 s_vblank;
void parseScript(const char* s);
struct StickFlip {
    bool x = false, y = false;
};
void applyScriptSample(PADStatus& pad, ScriptSample sample, StickFlip flip);
bool automatedInput();
void useAuroraKeyboard(int keyboardLayout);
extern PADStatus s_lastPads[PAD_CHANMAX];
extern u32 s_rumbleWant[PAD_CHANMAX], s_rumbleSent[PAD_CHANMAX];
void applyLightbar();
void applyRumble();
void followActiveController();
void logPort1();
extern bool s_curveTriggers[4];
void setUpControllers();
void curveTrigger(u8& v, bool clicked);
void triggerTest(const PADStatus& p1);
void stickTest(const PADStatus& p1);

// --- the control stick as the game takes it ("small movements barely do anything,
// then a sudden jump") ---
// The game's PADClamp (the SDK's, ClampRegion r13-0x51C0) takes 15 units off each axis and limits
// the stick to an octagon of 72 (40 each on the diagonal), and the first-person view turns and
// pitches at half the stick's fraction up to 80% of it, then three times as steep to its maximum
// (measured for gyro.cpp, both axes). Aurora reports a controller's
// travel as -127..127: on top of the settings' deadzone the clamp's 15 left the first quarter of
// the travel dead, 87 was full at 73% of it, and the game's steep last fifth - 40% to 100% of the
// turn rate - was a tenth of the stick's travel. Now the travel past the deadzone is the game's
// range (15 put back in front, full at full), and the rate follows the stick by settings
// stick_curve: Smooth (deflection^1.5), Linear, or the game's own curve (GameCube).
// The response model is The Twin Snakes' (measured in first-person view, gyro.cpp): the view turns
// in proportion to the clamped stick up to 80% of it, then at its most (200 deg/s). (Smooth and
// Linear used an older model before: partial pushes reached the game larger than meant - 50% of
// the stick as 83%.) A full stick stays full for both, so Snake
// still runs.
constexpr int kStickDead = 15, kStickMax = 72, kStickXY = 40;
constexpr int kSubMax = 59, kSubXY = 31;  // the C-stick's (the SDK's ClampRegion, read from the game's copy)
s8 stickRaw(float v, int max);
extern bool s_pads;
void parseKeyScript();  // (the keyboard and mouse, below)
int playerPort();
extern PADStatus s_port1Game;
extern u64 s_port1Tb;
void curvePort(PADStatus& e, int i);

// A trigger as a button (the MGS2 layout's actions): pressed from half its travel, let go below 30%, so
// one held near either point is one press, and one resting a little off its stop is none
constexpr float kTriggerPress = 0.5f, kTriggerRelease = 0.3f;
bool triggerHasAction(int side);  // bound to an action other than the items / weapons

// port 1's controller's buttons: a bit each, by SDL's button number (SDL_GAMEPAD_BUTTON_COUNT < 30)
enum : u32 {
    kPhysSouth = 1u << SDL_GAMEPAD_BUTTON_SOUTH,
    kPhysEast = 1u << SDL_GAMEPAD_BUTTON_EAST,
    kPhysWest = 1u << SDL_GAMEPAD_BUTTON_WEST,
    kPhysNorth = 1u << SDL_GAMEPAD_BUTTON_NORTH,
    kPhysBack = 1u << SDL_GAMEPAD_BUTTON_BACK,
    kPhysStart = 1u << SDL_GAMEPAD_BUTTON_START,
    kPhysRb = 1u << SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
    kPhysLb = 1u << SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
    kPhysL3 = 1u << SDL_GAMEPAD_BUTTON_LEFT_STICK,
    kPhysR3 = 1u << SDL_GAMEPAD_BUTTON_RIGHT_STICK,
    kPhysLt = 1u << kPadLeftTrigger,
    kPhysRt = 1u << kPadRightTrigger,
    kPhysTriggers = kPhysLt | kPhysRt
};
extern float s_travel[2];
extern u32 s_physRead;
extern bool s_physValid;
extern u32 s_phys, s_clicks;
extern bool s_callSticks;
// a combination sent for a moment: `first` from the start, `second` added after 3 retraces (the
// game sees Start held, then A or B pressed)
struct Pulse {
    int frame = -1;
    u16 first = 0, second = 0;
};
extern Pulse s_pulse;
extern bool s_heldFromMenu0;
extern double s_layoutTestAt;
extern int s_layoutTestLog;
inline const char* const kLayoutTestNames[] = {"A (south)", "X (west)", "B (east)", "Y (north)", "RB", "Menu (Start)"};
SDL_Gamepad* port1Pad();
void readPhysical();
using PadMasks = std::array<u32, settings::kPadActionCount>;
const PadMasks& padMasks();

// The actions' inputs in use. windows: whether the item / weapon window is the layout's (the player bound
// it, or gave another action a trigger Aurora has on it) or Aurora's, as bound there
struct PadMap {
    PadMasks masks;
    std::array<bool, 2> windows;
};
PadMap padMap();
u32 padMask(int action);
void startPulse(u16 first, u16 second, const char* what);
extern bool s_kbmLower;
extern bool s_famasShoulder;
class PadAimer {
    static constexpr int kRaised = 8;  // retraces the weapon is up before a shot (both pressed at once)
    static constexpr int kLetGo = 4, kLower = 4;
    bool aimWas_ = false, weaponWas_ = false, spent_ = false, shot_ = false, wait_ = false;
    int up_ = 0, fire_ = 0, lower_ = 0, slot_ = 0;

public:
    static bool aimable(int slot) { return slot == 1 || slot == 3; }  // (cheat_list.h's slots)
    static bool firstPersonAim(int slot) {  // the FAMAS (slot 18): aimed in first person
        static const bool on = !rt::envGet("MGSTT_FAMAS_AIM") || *rt::envGet("MGSTT_FAMAS_AIM") != '0';
        return on && slot == 18;
    }

    void reset(bool weapon) {  // not in play, or the game's buttons are muted
        aimWas_ = shot_ = wait_ = false;
        up_ = fire_ = lower_ = 0;
        spent_ = spent_ && weapon;
        weaponWas_ = weapon;
    }
    // Whether the game's weapon button is down. lowering: lowerWeapon is at work
    bool update(bool aim, bool weapon, bool lowering, int slot) {
        if (slot != slot_) reset(weapon);  // (another weapon in hand: nothing of the last one's goes on)
        slot_ = slot;
        aim = aim && aimable(slot);
        if (!weapon) spent_ = false;
        bool down = false;
        if (aim) {
            lower_ = 0;
            if (!aimWas_) wait_ = lowering;  // (pressed again while the weapon goes down: once it is)
            wait_ = wait_ && lowering;
            if (weapon && !weaponWas_) spent_ = shot_ = true;
            if (fire_ > 0) {
                fire_--;
            } else if (shot_ && up_ >= kRaised && !lowering) {
                shot_ = false;
                fire_ = kLetGo - 1;
                up_ = 0;
                static int lines = 0;
                if (lines++ < 40) logf("input", "aim button: fire (the weapon button let go %d retraces)", kLetGo);
            } else if (!wait_) {
                down = true;
                up_++;
            }
        } else {
            // (a shot still waiting for the weapon to come up: letting go fires it)
            if (aimWas_ && up_ > 0 && !shot_ && !lowering && (!weapon || spent_)) {
                s_kbmLower = true;
                lower_ = kLower;
            }
            shot_ = wait_ = false;
            up_ = fire_ = 0;
            if (lower_ > 0) lower_--, down = true;
            else down = weapon && !spent_;
        }
        aimWas_ = aim;
        weaponWas_ = weapon;
        return down;
    }
};

void mgs2Layout(PADStatus& p, bool muted);
void applyPulse(PADStatus& p);
bool cameraModBooted();
SDL_Scancode camScancode();
bool scriptKeyHeld(int code);  // (below: MGSTT_KEY_SCRIPT's keys)
void sticksDecide(PADStatus& p, bool resumed);
bool gameOnScreen();
// The D-pad: the game's, the shortcuts' or a call's (dpad_keys.h). After the sticks, before anything reads the buttons
constexpr u32 kPhysDpad[4] = {1u << SDL_GAMEPAD_BUTTON_DPAD_UP, 1u << SDL_GAMEPAD_BUTTON_DPAD_DOWN,
                              1u << SDL_GAMEPAD_BUTTON_DPAD_LEFT, 1u << SDL_GAMEPAD_BUTTON_DPAD_RIGHT};
extern DpadKeys::Out s_dpadNow;
u32 dpadBound();
void dpadDecide(PADStatus& p, bool muted, bool resumed);
// what holds the weapon wheel up and points in it (wheelLook, below)
struct WheelHand {
    TapOrHold button, keyboard;  // its own button and key
    int quick = 0;  // retraces the tap is still a trigger's pull for
    u32 bits = 0;  // the controller's buttons
    bool key = false, keyWas = false;  // its key, pressed for it; as it was at the last retrace
    bool left = false;  // the left stick points too
    bool sticks = false;  // they are not the game's yet
    bool weapon = false, eats = false;
    int step = 0;
    u64 offAt = 0, freeAt = 0;
    float x = 0, y = 0;  // the mouse's place: 1 is all the way out
    void mouse(float dx, float dy) {
        x += dx / 150.f, y -= dy / 150.f;
        if (const float out = std::hypot(x, y); out > 1.f) x /= out, y /= out;
    }
};
extern WheelHand s_wheelHand;
void dpadApply(PADStatus& p, bool muted);
void cameraButtonPoll(bool muted);
u32 coverPadBits();
bool coverHasKey(int code);  // (below: the keyboard's bindings)
void cameraStyleKeys(const PADStatus& p, bool muted);
void lowerWeapon(PADStatus& p, bool muted);
using Inputs = std::array<int, 2>;  // (0: none)
constexpr Inputs in(int a, int b = 0) { return {a, b}; }
Inputs bound(int action);

// MGSTT_KEY_SCRIPT="<seconds>:<key>[*<seconds held>],..." (automated runs): keys by SDL scancode name
// (Space, Tab, Escape, U, Left Shift, W, ...), lmb / rmb / mmb, mx<n> / my<n> (the mouse moved n counts a
// poll while held); seconds from the first poll; held 0.2 s unless given.
struct KeyPress {
    double at, len;
    int code;  // a scancode, or -1 / -2 / -3 the left / right / middle button, -4 mouse x, -5 mouse y
    float amount = 0.f;
};
// Keep insertion order for SDL events and floating-point motion sums.
// Index by input code so a held-key query need not walk unrelated presses.
class KeyScript {
    std::vector<KeyPress> presses_;
    std::unordered_map<int, std::vector<size_t>> byCode_;
    std::vector<bool> eventHeld_;

    static bool active(const KeyPress& key, double time) { return time >= key.at && time < key.at + key.len; }

public:
    void push_back(KeyPress key) {
        byCode_[key.code].push_back(presses_.size());
        presses_.push_back(key);
        eventHeld_.push_back(false);
    }

    bool empty() const { return presses_.empty(); }
    size_t size() const { return presses_.size(); }

    bool held(int code, double time) const {
        const auto found = byCode_.find(code);
        if (found == byCode_.end()) return false;
        for (size_t index : found->second)
            if (active(presses_[index], time)) return true;
        return false;
    }

    float motion(int code, double time) const {
        float result = 0.f;
        const auto found = byCode_.find(code);
        if (found != byCode_.end())
            for (size_t index : found->second) {
                const auto& key = presses_[index];
                if (active(key, time)) result += key.amount;
            }
        return result;
    }

    template <class Clock, class Emit>
    void events(Clock&& clock, Emit&& emit) {
        for (size_t i = 0; i < presses_.size(); ++i) {
            const auto& key = presses_[i];
            if (key.code <= 0) continue;
            const bool down = active(key, clock());
            if (down == eventHeld_[i]) continue;
            eventHeld_[i] = down;
            emit(key.code, down);
        }
    }
};

extern KeyScript s_keyScript;
double keyScriptTime();
KeyPress scriptKey(const std::string& name);
void kbmApply(PADStatus& p, bool muted, bool padActive);
void coverKeys(const PADStatus& p, bool muted);
void wheelLook(PADStatus* p, bool muted, bool resumed);

// The next of a script's entries, "<seconds>:<name>[*<seconds held>],..." (MGSTT_PAD_SCRIPT, MGSTT_KEY_SCRIPT); false: no
// more, or not one. Held 0.2 s unless given.
struct ScriptEntry {
    double at = 0, len = 0.2;
    std::string name;
};
bool nextScripted(const char*& s, ScriptEntry& e);

}  // namespace rt::input
