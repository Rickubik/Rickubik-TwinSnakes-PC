// Controllers: Aurora reads gamepads (SDL3, GameCube adapters) and the keyboard; the result
// feeds the SI model (hw/hw.cpp), which answers the game's own controller polling.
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
namespace aurora::pad {
void set_keyboard_enabled(uint32_t port, bool enabled);  // (Aurora patch 0059: lib/input/profiles.cpp)
}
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
}
namespace rt::input {

namespace {
bool s_ready = false;

// MGSTT_INPUT="<vblank>:<BUTTON>[*frames],...": scripted presses for automated runs.
struct Press {
    u64 start, frames;
    u32 button;  // GameCube buttons; kStick* / kTrig* above them
    u8 value = 0;  // kTrig*: the analog trigger value
};
// script names SUP / SDOWN / SLEFT / SRIGHT: the main stick pushed fully that way; CUP / CDOWN /
// CLEFT / CRIGHT: the C-stick; LT<n> / RT<n>: the left / right trigger's analog value n (0-255)
// without the digital L / R press
constexpr u32 kStickUp = 1u << 16, kStickDown = 1u << 17, kStickLeft = 1u << 18, kStickRight = 1u << 19;
constexpr u32 kTrigL = 1u << 20, kTrigR = 1u << 21;
constexpr u32 kCUp = 1u << 22, kCDown = 1u << 23, kCLeft = 1u << 24, kCRight = 1u << 25;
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

PressSchedule s_script;
u64 s_vblank = 0;

template <class Add>
static void readPresses(const char* s, Add&& add) {
    struct Name {
        std::string_view text;
        u32 bit;
    };
    static constexpr Name names[] = {
        {"LEFT", 0x0001},        {"RIGHT", 0x0002}, {"DOWN", 0x0004},  {"UP", 0x0008},        {"Z", 0x0010},
        {"R", 0x0020},           {"L", 0x0040},     {"A", 0x0100},     {"B", 0x0200},         {"X", 0x0400},
        {"Y", 0x0800},           {"START", 0x1000}, {"SUP", kStickUp}, {"SDOWN", kStickDown}, {"SLEFT", kStickLeft},
        {"SRIGHT", kStickRight}, {"CUP", kCUp},     {"CDOWN", kCDown}, {"CLEFT", kCLeft},     {"CRIGHT", kCRight}};
    while (*s) {
        char* end;
        const u64 start = strtoull(s, &end, 10);
        if (*end != ':') break;
        const char* first = end + 1;
        s = first;
        while (*s && *s != '*' && *s != ',') ++s;
        const std::string_view name(first, size_t(s - first));
        u64 frames = 6;
        if (*s == '*') {
            frames = strtoull(s + 1, &end, 10);
            s = end;
        }
        const auto it =
            std::find_if(std::begin(names), std::end(names), [name](const Name& n) { return name == n.text; });
        if (it != std::end(names)) {
            add(Press{start, frames, it->bit});
        } else if (name.size() > 2 && (name[0] == 'L' || name[0] == 'R') && name[1] == 'T' && isdigit(u8(name[2]))) {
            const std::string digits(name.substr(2));
            add(Press{start, frames, name[0] == 'L' ? kTrigL : kTrigR, u8(std::min(255, atoi(digits.c_str())))});
        }
        while (*s == ',') ++s;
    }
}

void parseScript(const char* s) {
    readPresses(s, [](Press press) { s_script.add(press); });
    logf("input", "%zu scripted presses", s_script.total());
}

static void applyScriptSample(PADStatus& pad, ScriptSample sample, bool flipY) {
    if (!sample.buttons) return;
    pad.err = PAD_ERR_NONE;
    pad.button |= u16(sample.buttons);
    if (sample.buttons & kTrigL) pad.triggerLeft = sample.left;
    if (sample.buttons & kTrigR) pad.triggerRight = sample.right;

    // A scripted stick stands for a thumb on it; preserve the original direction precedence.
    const s8 up = flipY ? -127 : 127;
    if (sample.buttons & kStickUp) pad.stickY = up;
    if (sample.buttons & kStickDown) pad.stickY = -up;
    if (sample.buttons & kStickLeft) pad.stickX = -127;
    if (sample.buttons & kStickRight) pad.stickX = 127;
    if (sample.buttons & kCUp) pad.substickY = 127;
    if (sample.buttons & kCDown) pad.substickY = -127;
    if (sample.buttons & kCLeft) pad.substickX = -127;
    if (sample.buttons & kCRight) pad.substickX = 127;
}

// The keyboard's GameCube bindings (keyboard_layout=gamecube; the Controls page's keyboard rows): the
// keys stand for the GameCube buttons. With the Master Collection layouts the port reads the keys
// itself (kbmApply) and port 1 takes no keyboard bindings at all (useAuroraKeyboard). Those layouts
// used to hand Aurora an empty default list instead, which changed nothing (Aurora replaces defaults
// control by control), so these keys stayed on beside the layout's: E crouched as well as acting, R
// went to first person as well as the weapons, 1 opened the items with the codec, 2 the weapons
// instead of pausing.
void defaultKeyboard() {
    using aurora::binding::Binding;
    using aurora::binding::PhysicalInput;
    const auto& c = aurora::pad::controls();
    std::vector<Binding> keys;
    auto key = [&](aurora::binding::ControlId target, SDL_Scancode k, float scale = 1.f) {
        keys.push_back({.input = {.control = PhysicalInput::Key{k}}, .target = target, .held = {}, .scale = scale});
    };
    // Moving: WASD or the arrow keys; C-stick: IJKL.
    key(c.leftX, SDL_SCANCODE_A, -1.f);
    key(c.leftX, SDL_SCANCODE_D, 1.f);
    key(c.leftY, SDL_SCANCODE_W, 1.f);
    key(c.leftY, SDL_SCANCODE_S, -1.f);
    key(c.leftX, SDL_SCANCODE_LEFT, -1.f);
    key(c.leftX, SDL_SCANCODE_RIGHT, 1.f);
    key(c.leftY, SDL_SCANCODE_UP, 1.f);
    key(c.leftY, SDL_SCANCODE_DOWN, -1.f);
    key(c.rightX, SDL_SCANCODE_J, -1.f);
    key(c.rightX, SDL_SCANCODE_L, 1.f);
    key(c.rightY, SDL_SCANCODE_I, 1.f);
    key(c.rightY, SDL_SCANCODE_K, -1.f);
    key(c.a, SDL_SCANCODE_SPACE);
    key(c.b, SDL_SCANCODE_LSHIFT);
    key(c.x, SDL_SCANCODE_E);
    key(c.y, SDL_SCANCODE_Q);
    key(c.z, SDL_SCANCODE_R);
    key(c.l, SDL_SCANCODE_1);
    key(c.triggerL, SDL_SCANCODE_1);
    key(c.r, SDL_SCANCODE_2);
    key(c.triggerR, SDL_SCANCODE_2);
    key(c.start, SDL_SCANCODE_RETURN);
    key(c.up, SDL_SCANCODE_T);
    key(c.down, SDL_SCANCODE_G);
    key(c.left, SDL_SCANCODE_F);
    key(c.right, SDL_SCANCODE_H);
    aurora::pad::set_default_keyboard_bindings(0, std::move(keys));
}

// Aurora's keyboard bindings feed port 1 only with keyboard_layout=gamecube (Aurora patch 0059);
// the player's own GameCube key bindings stay stored for that layout either way.
// Test runs (MGSTT_BACKGROUND, MGSTT_HEADLESS, MGSTT_INPUT) never read the real keyboard and mouse: their window
// can still get the keyboard focus, and then took the keys typed on the PC meanwhile (a test run
// lost a scripted press to them). Scripted keys come from MGSTT_KEY_SCRIPT.
bool automatedInput() {
    static const bool a = envFlag("MGSTT_BACKGROUND") || envFlag("MGSTT_HEADLESS") || rt::envGet("MGSTT_INPUT");
    return a;
}

void useAuroraKeyboard(int keyboardLayout) {
    aurora::pad::set_keyboard_enabled(0, keyboardLayout == 2 && (!automatedInput() || rt::envGet("MGSTT_KEY_EVENTS")));
}

// --- controller updates off the game thread ---------------------------------------------------
// SDL rescans its controllers inside SDL_UpdateJoysticks when Windows reports a device change:
// DirectInput, SDL's HIDAPI driver and its raw input driver each open every HID device and ask
// it for its names (on a test machine 52 interfaces, ~0.5 s a pass: a Steam Controller
// puck's 13 at 18 ms each, wireless receivers, RGB controllers), holding SDL's joystick lock.
// SDL's event pump ran that on the game's thread: frames of 3-4 s at random moments, mid-cutscene
// too (the profile showed hid.dll under dinput8.dll and SDL3.dll). The input
// thread now updates the controllers (SDL_HINT_AUTO_UPDATE_JOYSTICKS is off, gx_bridge.cpp)
// under s_joyMutex, and the game thread's own SDL controller calls (pads, rumble, hotkeys, menu)
// only try that mutex (JoystickAccess): while a scan runs they keep the previous state. Aurora's
// controller state itself comes from SDL events, which the window's event pump still delivers.
std::mutex s_joyMutex;

void joystickThread() {
#if defined(_WIN32)
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    LARGE_INTEGER due{};
    due.QuadPart = -20000;  // 2 ms (100 ns units), then every 2 ms: 500 Hz
    SetWaitableTimer(timer, &due, 2, nullptr, nullptr, FALSE);
#endif
    u64 lastLog = 0;
    for (;;) {
#if defined(_WIN32)
        WaitForSingleObject(timer, INFINITE);
#else
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
#endif
        // A controller came or went: Aurora opens or closes it on the game thread (SDL calls that
        // wait for the joystick lock), so no new scan starts before it has.
        if (SDL_PeepEvents(nullptr, 0, SDL_PEEKEVENT, SDL_EVENT_GAMEPAD_ADDED, SDL_EVENT_GAMEPAD_REMAPPED) > 0)
            continue;
        const u64 t0 = tbNow();
        {
            std::lock_guard lock(s_joyMutex);
            SDL_UpdateJoysticks();
        }
        const u64 t1 = tbNow();
        if (t1 - t0 > kTbClock / 10 && t1 - lastLog > kTbClock) {
            lastLog = t1;
            logf("input", "controller scan: %.0f ms on the input thread (the game kept running)",
                 double(t1 - t0) * 1000.0 / double(kTbClock));
        }
    }
}

// MGSTT_JOY_SCAN_TEST=<seconds>: from then on, every 5 s the input thread holds SDL's joystick lock
// for 3 s, as a slow device scan does (the game thread must keep its frame rate)
void scanTest() {
    const char* e = rt::envGet("MGSTT_JOY_SCAN_TEST");
    if (!e) return;
    const double start = atof(e);
    std::thread([start] {
        std::this_thread::sleep_for(std::chrono::duration<double>(start));
        for (int i = 0; i < 6; i++) {
            {
                std::lock_guard lock(s_joyMutex);
                SDL_LockJoysticks();
                logf("input", "scan test: joystick lock held for 3 s");
                std::this_thread::sleep_for(std::chrono::seconds(3));
                SDL_UnlockJoysticks();
            }
            std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    }).detach();
}

PADStatus s_lastPads[PAD_CHANMAX] = {};  // what PADRead gave last (reused while a scan runs)
u32 s_rumbleWant[PAD_CHANMAX] = {}, s_rumbleSent[PAD_CHANMAX] = {};

// (the controller's rumble did nothing) port 1's motor also goes straight to SDL, to every
// controller connected that no other port has: a PC often shows one controller twice (the physical one and a
// virtual one - DS4Windows, Steam, ViGEm: two devices reported as Xbox 360 Controller), and Aurora rumbled only the one it
// gave port 1, which need not be the one in the hand. MGSTT_RUMBLE_ALL=0: Aurora's path only.
void rumbleFreeControllers(u32 cmd) {  // JoystickAccess held
    static const bool on = !rt::envGet("MGSTT_RUMBLE_ALL") || atoi(rt::envGet("MGSTT_RUMBLE_ALL")) != 0;
    if (!on) return;
    int n = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&n);
    if (!ids) return;
    static int said = 0;
    for (int i = 0; i < n; i++) {
        SDL_Gamepad* g = SDL_GetGamepadFromID(ids[i]);
        const aurora::input::SourceId src = g ? aurora::input::source_for_gamepad(ids[i]) : 0;
        if (!g) continue;
        bool otherPort = false;
        for (u32 p = 1; p < 4; p++) otherPort |= src && aurora::pad::port_controller(p) == src;
        if (otherPort) continue;
        const Uint16 s = cmd == 1 ? 0xB000 : 0;  // (1 rumble; 0 stop, 2 hard stop)
        bool ok = false;
        onSystemStack([&] { ok = SDL_RumbleGamepad(g, s, s, 0); });
        if (said < 12) {
            said++;
            logf("input", "rumble %s on '%s' (instance %u): %s", cmd == 1 ? "on" : "off", SDL_GetGamepadName(g),
                 unsigned(ids[i]), ok ? "sent" : SDL_GetError());
        }
    }
    SDL_free(ids);
}

// (roadmap 05, the DualShock 4 / DualSense light bar) the controller's light follows the game: sneaking the
// FOXHOUND teal, caution yellow, evasion orange, alert a red pulse, a Codec call green, Snake down a dim red, and the
// same teal outside play. Every controller with an RGB light (SDL's RGB LED capability) gets it, sent when the colour
// changes (the pulse 20 times a second at most). Setting lightbar=0: a plain blue, once. MGSTT_LIGHTBAR_LOG=1: each
// colour sent.
void applyLightbar() {  // JoystickAccess held
    static u64 lastAt = 0;
    static u32 sent = 0xFFFFFFFFu;
    const bool on = settings::get().lightbar;
    const u64 now = SDL_GetTicks();
    if (now - lastAt < 50) return;
    lastAt = now;
    u32 rgb = 0x000060;  // (off: a plain blue)
    if (on) {
        const int phase = inHand() ? gameAlertPhase() : 0;
        const float pulse = 0.55f + 0.45f * std::sin(float(now) * 0.0105f);  // (about 1.7 a second)
        if (inHand() && snakeLifeNow() <= 0) rgb = 0x400000;
        else if (realtimeCodecOwnsCall() || codecShown()) rgb = 0x00C83C;
        else if (phase == 1) rgb = u32(255.f * pulse) << 16;
        else if (phase == 2) rgb = 0xFF5A00;
        else if (phase == 3) rgb = 0xFFAA00;
        else rgb = 0x008C8C;
    }
    if (rgb == sent) return;
    sent = rgb;
    int n = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&n);
    if (!ids) return;
    static const bool log = envFlag("MGSTT_LIGHTBAR_LOG");
    for (int i = 0; i < n; i++) {
        SDL_Gamepad* g = SDL_GetGamepadFromID(ids[i]);
        if (!g || !SDL_GetBooleanProperty(SDL_GetGamepadProperties(g), SDL_PROP_GAMEPAD_CAP_RGB_LED_BOOLEAN, false))
            continue;
        const bool ok = SDL_SetGamepadLED(g, Uint8(rgb >> 16), Uint8(rgb >> 8), Uint8(rgb));
        if (log) logf("input", "light bar %06X on '%s': %s", rgb, SDL_GetGamepadName(g), ok ? "sent" : SDL_GetError());
    }
    SDL_free(ids);
}

void applyRumble() {  // JoystickAccess held
    for (u32 i = 0; i < PAD_CHANMAX; i++)
        if (s_rumbleWant[i] != s_rumbleSent[i]) {
            s_rumbleSent[i] = s_rumbleWant[i];
            onSystemStack([&] { PADControlMotor(i, s_rumbleWant[i]); });
            if (i == 0) rumbleFreeControllers(s_rumbleWant[i]);
        }
}

// Port 1 follows the controller in use: one on no port that has a button pressed (or a trigger
// or stick pushed most of the way) takes port 1 over. Aurora's automatic assignment gives port 1
// to the first controller it saw, and the order in which SDL finds them (XInput, Bluetooth, USB
// receivers, Steam's virtual pads) is arbitrary: an 8BitDo on its USB receiver did nothing
// next to an Elite 2. The takeover pins port 1 to that controller in Aurora; a pin left in
// input.json (the menu saves the profiles) is undone at the next start, and a pin whose
// controller went away goes back to automatic.
// Retain both snapshots across polls to avoid allocating a new vector every frame.
class ControllerActivity {
    using Entry = std::pair<SDL_JoystickID, bool>;
    std::vector<Entry> previous_, next_;

public:
    void begin(size_t count) {
        next_.clear();
        next_.reserve(count);
    }

    bool rising(SDL_JoystickID id, bool active) {
        const auto it =
            std::find_if(previous_.begin(), previous_.end(), [id](const Entry& entry) { return entry.first == id; });
        // A newly connected controller must be released before it can take over.
        const bool was = it == previous_.end() || it->second;
        next_.emplace_back(id, active);
        return active && !was;
    }

    void finish() { previous_.swap(next_); }
};

static bool controllerActive(SDL_Gamepad* pad) {
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b)
        if (SDL_GetGamepadButton(pad, SDL_GamepadButton(b))) return true;
    for (SDL_GamepadAxis axis : {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER})
        if (SDL_GetGamepadAxis(pad, axis) > 16000) return true;
    for (SDL_GamepadAxis axis :
         {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY})
        if (std::abs(int(SDL_GetGamepadAxis(pad, axis))) > 24000) return true;
    return false;
}

void followActiveController() {  // JoystickAccess held
    const auto current = aurora::pad::port_controller(0);
    if (!current && aurora::pad::port_preference(0).state == aurora::pad::PortAssignment::Controller)
        aurora::pad::set_port_auto(0);

    static ControllerActivity activity;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (!ids) return;
    activity.begin(size_t(count));
    for (int i = 0; i < count; ++i) {
        SDL_Gamepad* pad = SDL_GetGamepadFromID(ids[i]);
        const auto source = pad ? aurora::input::source_for_gamepad(ids[i]) : 0;
        if (!source) continue;
        if (!activity.rising(ids[i], controllerActive(pad)) || source == current) continue;
        bool occupied = false;
        for (u32 port = 1; port < 4; ++port) {
            if (aurora::pad::port_controller(port) == source) {
                occupied = true;
                break;
            }
        }
        if (occupied || !aurora::pad::set_port_controller(0, source)) continue;
        logf("input", "port 1: '%s' (vid %04x, pid %04x) took over, a button was pressed", SDL_GetGamepadName(pad),
             SDL_GetGamepadVendor(pad), SDL_GetGamepadProduct(pad));
    }
    SDL_free(ids);
    activity.finish();
}

bool s_port1PlayStation = false;  // port 1's controller is a PlayStation one (button prompts)

// the session log says which controller port 1 has whenever that changes (automatic or taken over)
void logPort1() {  // JoystickAccess held
    static aurora::input::SourceId s_logged = 0;
    const auto src = aurora::pad::port_controller(0);
    if (src == s_logged) return;
    s_logged = src;
    SDL_Gamepad* g = src ? SDL_GetGamepadFromID(aurora::input::gamepad_for_source(src)) : nullptr;
    const SDL_GamepadType type = g ? SDL_GetGamepadType(g) : SDL_GAMEPAD_TYPE_UNKNOWN;
    s_port1PlayStation = isPlayStation(type);
    const char* typeName = SDL_GetGamepadStringForType(type);
    if (g) {
        // how it is connected, and whether it is Steam Input's virtual pad (Valve's vendor id,
        // 28de: Steam then reads the real controller and its own layout sits in between)
        const SDL_JoystickConnectionState cs = SDL_GetGamepadConnectionState(g);
        const char* conn = cs == SDL_JOYSTICK_CONNECTION_WIRED      ? "wired"
                           : cs == SDL_JOYSTICK_CONNECTION_WIRELESS ? "wireless"
                                                                    : "connection unknown";
        const bool steamVirtual = SDL_GetGamepadVendor(g) == 0x28DE && SDL_GetGamepadProduct(g) == 0x11FF;
        logf("input", "port 1 controller: '%s' (vid %04x, pid %04x, type %s, %s)%s", SDL_GetGamepadName(g),
             SDL_GetGamepadVendor(g), SDL_GetGamepadProduct(g), typeName ? typeName : "standard", conn,
             steamVirtual ? "; Steam Input's virtual pad (Steam reads the real controller)" : "");
    } else logf("input", "port 1 controller: none (keyboard only)");
}

// Aurora's stick deadzone works on each axis alone and cuts without rescaling: with its default
// (24%) an axis jumped from 0 to a quarter of its travel as the stick left the deadzone, and
// small aiming moves snapped to the axes ("jittery, not smooth"). It is turned off for
// every controller (the profile's useDeadzones, once per controller and session) and shapeStick
// applies the settings instead.
// Triggers: Aurora presses the digital L / R (the GameCube trigger's click) at the profile's
// trigger threshold (95% of the travel). A trigger rebound in the Controls page before 1.1 bound
// the click to the trigger's axis at the default threshold (0.5): full boost / brake from half
// travel on ("only full-press boosts and full brakes"). Such bindings get the
// profile's threshold here; the menu binds new ones with it (menu.cpp bindRow).
// s_curveTriggers: the port's controller has emulated triggers (not a GameCube adapter's).
bool s_curveTriggers[4] = {};
std::vector<aurora::input::SourceId> s_setUp;  // controllers set up this session
void setUpControllers() {  // JoystickAccess held
    auto& s_done = s_setUp;
    for (u32 port = 0; port < 4; port++) {
        const auto src = aurora::pad::port_controller(port);
        const auto target = aurora::pad::ProfileTarget::controller(src);
        const aurora::pad::Profile* prof = src ? aurora::pad::profile(target) : nullptr;
        s_curveTriggers[port] = prof && prof->settings.emulateTriggers;
        if (!src || std::find(s_done.begin(), s_done.end(), src) != s_done.end()) continue;
        s_done.push_back(src);
        aurora::pad::ProfileSettings s = prof ? prof->settings : aurora::pad::ProfileSettings{};
        if (s.useDeadzones) {
            s.useDeadzones = false;
            if (!aurora::pad::set_settings(target, s))
                logf("input", "port %u: Aurora's stick deadzone could not be turned off", port + 1);
        }
        const auto& c = aurora::pad::controls();
        for (const bool left : {true, false}) {
            const float threshold = left ? s.leftTriggerThreshold : s.rightTriggerThreshold;
            auto list = aurora::pad::bindings_for_control(target, left ? c.l : c.r);
            bool changed = false;
            for (auto& b : list)
                if (const auto* ax = b.input.control.get_if<aurora::binding::PhysicalInput::GamepadAxis>();
                    ax && (ax->axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || ax->axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) &&
                    b.threshold < threshold) {
                    b.threshold = threshold;
                    changed = true;
                }
            if (changed && aurora::pad::set_binding(target, left ? c.l : c.r, std::move(list)))
                logf("input", "port %u: the %s trigger's click moved to %.0f%% of its travel (was a rebind at half)",
                     port + 1, left ? "left" : "right", threshold * 100.f);
        }
    }
}

// A controller's analog trigger spread over its travel up to the click. The SDK's PADClamp reads
// values up to 30 as 0 and 170 and more as full ((v - 30) / 140). Aurora reports the travel as
// 0-255, so a trigger was full at 67% and the last quarter before the click did nothing; a
// GameCube trigger builds up until it clicks. Now 4% of the travel reads 0 and the click's
// threshold full (170). The Twin Snakes uses the
// SDK PADClamp (0x8002DE34, its table 800630B0: 30 / 180) and opens the item (L) / weapon (R)
// window at any value past it: raw 31, ~4% of the pull (measured at the dock); the
// click at 95% adds nothing it needs.
void curveTrigger(u8& v, bool clicked) {
    if (clicked) return;  // Aurora's full press with the click (180)
    constexpr float kRest = 0.04f, kClick = 31151.f / 32767.f;  // Aurora's trigger threshold
    const float t = float(v) / 255.f, full = kClick;
    v = t <= kRest ? 0 : u8(std::min(170l, std::lround(30.f + (t - kRest) / (full - kRest) * 140.f)));
}

// MGSTT_TRIGGER_TEST=<seconds> (automated runs, with MGSTT_BG_PADS=1): a virtual gamepad takes port 1
// with a full right trigger, then holds it at several depths and logs what port 1 gets; then
// the right trigger's click is bound at half travel (a rebind from before 1.1) and set up again:
// at 60% the click must stay off.
void triggerTest(const PADStatus& p1) {  // JoystickAccess held
    static const double start = rt::envGet("MGSTT_TRIGGER_TEST") ? atof(rt::envGet("MGSTT_TRIGGER_TEST")) : -1.0;
    if (start < 0) return;
    static const auto t0 = std::chrono::steady_clock::now();
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() - start;
    static SDL_Joystick* joy = nullptr;
    static SDL_JoystickID id = 0;
    static int step = -1;
    constexpr int kSteps = 14, kRebind = 9;
    if (t < 0 || step >= kSteps) return;
    if (!joy) {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = "MGSTT trigger test pad";
        id = SDL_AttachVirtualJoystick(&desc);
        joy = id ? SDL_OpenJoystick(id) : nullptr;
        logf("input", "trigger test: virtual gamepad %s", joy ? "attached" : SDL_GetError());
        if (!joy) step = 99;
        return;
    }
    // every 0.5 s from 1 s on: set the trigger, and log what port 1 got from the previous one
    static const float depth[kSteps] = {1.f,   0.f,   0.02f, 0.25f, 0.5f, 0.75f, 0.9f,
                                        0.94f, 0.97f, 0.f,   0.f,   0.6f, 0.97f, 0.f};
    const int now = int((t - 1.0) / 0.5);
    if (now <= step || now < 0) return;
    if (step >= 0)
        logf("input", "trigger test: right trigger at %3.0f%%: port 1 trigger R %3u, R click %d", depth[step] * 100.f,
             p1.triggerRight, int((p1.button & PAD_TRIGGER_R) != 0));
    step = now;
    if (step >= kSteps) return;
    if (step == kRebind) {  // an old rebind: the click on the trigger's axis at half travel
        const auto src = aurora::pad::port_controller(0);
        const auto target = aurora::pad::ProfileTarget::controller(src);
        aurora::binding::Binding b;
        b.input.control = aurora::binding::PhysicalInput::GamepadAxis{
            SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, aurora::binding::PhysicalInput::GamepadAxis::Direction::Positive};
        const bool ok = aurora::pad::set_binding(target, aurora::pad::controls().r, {b});
        std::erase(s_setUp, src);  // set up again at the next poll
        logf("input", "trigger test: R click bound at half travel (%s), controller %llu", ok ? "ok" : "failed",
             (unsigned long long)src);
    }
    // (a virtual joystick's trigger axis spans -32768 (released) to 32767)
    SDL_SetJoystickVirtualAxis(joy, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,
                               Sint16(std::lround(-32768.0 + depth[step] * 65535.0)));
}

// MGSTT_STICK_TEST=<seconds> (automated runs, with MGSTT_BG_PADS=1; MGSTT_GYRO_LOG=1 logs the view's
// turn rate meanwhile): a virtual gamepad takes port 1 and holds its left stick right at several
// deflections, 3 s each; what port 1 got and the turn rate expected are logged for each.
void stickTest(const PADStatus& p1) {  // JoystickAccess held
    static const double start = rt::envGet("MGSTT_STICK_TEST") ? atof(rt::envGet("MGSTT_STICK_TEST")) : -1.0;
    if (start < 0) return;
    static const auto t0 = std::chrono::steady_clock::now();
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() - start;
    static SDL_Joystick* joy = nullptr;
    static int step = -1;
    static const float kDefl[] = {0.f, 0.2f, 0.35f, 0.5f, 0.65f, 0.8f, 0.9f, 1.f, 0.f};
    constexpr int kN = int(std::size(kDefl));
    if (step >= kN) return;
    if (!joy) {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = "MGSTT stick test pad";
        const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
        joy = id ? SDL_OpenJoystick(id) : nullptr;
        logf("input", "stick test: virtual gamepad %s", joy ? "attached" : SDL_GetError());
        if (!joy) step = 99;
        return;
    }
    if (t < 0) return;
    const int now = int(t / 3.0);
    if (now <= step) return;
    if (step >= 0) {
        s8 rx = 0, ry = 0;
        float rate = 0.f;
        mainStickToGame(kDefl[step], 0.f, rx, ry, &rate);
        logf("input", "stick test (%s): stick %3.0f%% -> port 1 x %d, turn rate expected %3.0f%%",
             settings::stickCurveName(settings::get().stickCurve), kDefl[step] * 100.f, p1.stickX, rate * 100.f);
    }
    step = now;
    if (step < kN) SDL_SetJoystickVirtualAxis(joy, SDL_GAMEPAD_AXIS_LEFTX, Sint16(std::lround(kDefl[step] * 32767.f)));
}

}  // namespace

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
float gameStickResponse(float g) {  // the view's turn rate (fraction of its most) for a stick fraction
    const float a = std::min(std::fabs(g), 1.f);
    return std::copysign(std::min(a / 0.8f, 1.f), g);
}
float gameStickInverse(float r) {
    const float a = std::min(std::fabs(r), 1.f);
    return std::copysign(a >= 0.999f ? 1.f : a * 0.8f, r);  // (full stays full)
}
void gameStickClamp(int& x, int& y, int max = kStickMax, int xy = kStickXY) {  // the SDK's ClampStick
    const int sx = x < 0 ? -1 : 1, sy = y < 0 ? -1 : 1;
    x = std::abs(x) <= kStickDead ? 0 : std::abs(x) - kStickDead;
    y = std::abs(y) <= kStickDead ? 0 : std::abs(y) - kStickDead;
    if (x == 0 && y == 0) return;
    const int d = y <= x ? xy * x + (max - xy) * y : xy * y + (max - xy) * x;
    if (xy * max < d) {
        x = xy * max * x / d;
        y = xy * max * y / d;
    }
    x *= sx;
    y *= sy;
}

// a fraction of a stick's range (-1..1) as a raw value: the clamp's 15 in front, full at full
s8 stickRaw(float v, int max) {
    const int u = int(std::lround(std::fabs(v) * float(max)));
    return u ? s8(v < 0 ? -(kStickDead + u) : kStickDead + u) : 0;
}

void cStickToGame(float x, float y, s8& rawX, s8& rawY, float* gameX, float* gameY) {
    shapeStick(x, y, false);  // its deadzone and sensitivity
    rawX = stickRaw(x, kSubMax);
    rawY = stickRaw(y, kSubMax);
    if (gameX || gameY) {
        int cx = rawX, cy = rawY;
        gameStickClamp(cx, cy, kSubMax, kSubXY);
        if (gameX) *gameX = float(cx) / float(kSubMax);
        if (gameY) *gameY = float(cy) / float(kSubMax);
    }
}

void mainStickToGame(float x, float y, s8& rawX, s8& rawY, float* rateX, float* rateY) {
    shapeStick(x, y, true);  // deadzone and sensitivity
    const float m = std::min(1.f, std::sqrt(x * x + y * y));
    float g[2] = {0.f, 0.f};
    if (m > 0.f) {
        const auto curve = settings::get().stickCurve;
        const float target = curve == settings::StickCurve::Smooth ? std::pow(m, 1.5f) : m;
        const float n = std::sqrt(x * x + y * y);
        const float t[2] = {x / n * target, y / n * target};
        for (int i = 0; i < 2; i++) g[i] = curve == settings::StickCurve::GameCube ? t[i] : gameStickInverse(t[i]);
    }
    rawX = stickRaw(g[0], kStickMax);
    rawY = stickRaw(g[1], kStickMax);
    if (rateX || rateY) {
        int cx = rawX, cy = rawY;
        gameStickClamp(cx, cy);
        if (rateX) *rateX = gameStickResponse(float(cx) / float(kStickMax));
        if (rateY) *rateY = gameStickResponse(float(cy) / float(kStickMax));
    }
}

// A round deadzone (settings stick_deadzone) the output rescales from, so it starts at 0 at the
// deadzone's edge and keeps its direction, then the control stick's sensitivity; x, y in -1..1
// (a keyboard's diagonal reaches past 1: it stays full on both axes).
void shapeStick(float& x, float& y, bool mainStick) {
    const auto& s = settings::get();
    const float dz = float(std::clamp(mainStick ? s.stickDeadzone : s.cStickDeadzone, 0, 50)) / 100.f;
    const float sens = float(std::clamp(mainStick ? s.stickSensitivity : s.cStickSensitivity, 25, 200)) / 100.f;
    const float m = std::sqrt(x * x + y * y);
    if (m <= dz || m <= 0.f) {
        x = y = 0.f;
        return;
    }
    const float k = (m - dz) / (1.f - dz) / m * sens;
    x = std::clamp(x * k, -1.f, 1.f);
    y = std::clamp(y * k, -1.f, 1.f);
}

bool isPlayStation(int sdlGamepadType) {
    return sdlGamepadType == SDL_GAMEPAD_TYPE_PS3 || sdlGamepadType == SDL_GAMEPAD_TYPE_PS4 ||
           sdlGamepadType == SDL_GAMEPAD_TYPE_PS5;
}
bool port1PlayStation() { return s_port1PlayStation; }

JoystickAccess::JoystickAccess() : m_held(s_joyMutex.try_lock()) {}
JoystickAccess::~JoystickAccess() {
    if (m_held) s_joyMutex.unlock();
}

bool s_pads = false;  // Aurora PAD available (not with MGSTT_NO_GFX)
namespace {
void parseKeyScript();  // (the keyboard and mouse, below)
}

void init(bool pads) {
    s_pads = pads;
    for (auto& e : s_lastPads) e.err = PAD_ERR_NO_CONTROLLER;
    if (pads) {
        defaultKeyboard();
        useAuroraKeyboard(settings::get().keyboardLayout);
        PADInit();
        // a port 1 pin is followActiveController's, from the last session: start automatic
        if (aurora::pad::port_preference(0).state == aurora::pad::PortAssignment::Controller)
            aurora::pad::set_port_auto(0);
        // The mouse pointer hides after 2 s without mouse input (Aurora's AutoHide; any movement,
        // click or wheel shows it again), windowed or fullscreen. A passive input layer under the
        // game's states that preference; ImGui's layer above keeps the pointer while the menu
        // has the mouse.
        (void)aurora::input::register_layer({
            .label = "MGSTT.pointer",
            .priority = aurora::input::kGameLayerPriority - 1,
            .onEvent = [](const aurora::input::InputEvent&, void*) { return aurora::input::EventResult::Pass; },
            // in play with the keyboard and mouse (the Master Collection layouts) the pointer has no use
            // and stays hidden (it showed whenever the mouse moved); menus keep it
            .pointerMode =
                [](void*) {
                    const bool hide = kbmPromptsInUse() && inHand() && !gfx::menuOpen();
                    static int was = -1;
                    if (int(hide) != was) {
                        was = int(hide);
                        static int lines = 0;
                        if (lines++ < 40)
                            logf("input", "mouse pointer: %s",
                                 hide ? "hidden (in play with the keyboard and mouse)" : "shown when the mouse moves");
                    }
                    return hide ? aurora::input::PointerMode::Hidden : aurora::input::PointerMode::AutoHide;
                },
        });
        gyro::init();
        std::thread(joystickThread).detach();
        scanTest();
    }
    if (const char* s = rt::envGet("MGSTT_INPUT")) parseScript(s);
    parseKeyScript();
    s_ready = true;
}

// The player's controller is Aurora's port 1 whichever port the game sees it on (settings
// controller_port): the game's rumble for that port goes to it, and none goes to an empty port 1.
// (Psycho Mantis moves the controller with his power before the player changes ports, and the
// game may rumble it after.)
static int playerPort() { return std::clamp(settings::get().controllerPort, 1, 4) - 1; }

void rumble(int chan, u32 cmd) {
    if (!s_pads || chan < 0 || chan > 3) return;
    if (const int port = playerPort(); port > 0) {
        if (chan == 0) return;
        if (chan == port) chan = 0;
    }
    s_rumbleWant[chan] = cmd;
    if (JoystickAccess joy; joy) applyRumble();  // else at the next poll
}

namespace {
PADStatus s_port1Game{};  // port 1 as the last poll shaped it (the trigger meter)
u64 s_port1Tb = 0;

void curvePort(PADStatus& e, int i) {
    if (!s_curveTriggers[i]) return;
    curveTrigger(e.triggerLeft, e.button & PAD_TRIGGER_L);
    curveTrigger(e.triggerRight, e.button & PAD_TRIGGER_R);
}
}  // namespace

// A trigger as a button (the MGS2 layout's actions): pressed from half its travel, let go below 30%, so
// one held near either point is one press, and one resting a little off its stop is none
constexpr float kTriggerPress = 0.5f, kTriggerRelease = 0.3f;
static bool triggerHasAction(int side);  // bound to an action other than the items / weapons

int port1Triggers(TriggerView& v) {
    if (!s_ready || !s_pads) return 0;
    JoystickAccess joy;
    if (!joy) return -1;
    const auto src = aurora::pad::port_controller(0);
    SDL_Gamepad* g = src ? SDL_GetGamepadFromID(aurora::input::gamepad_for_source(src)) : nullptr;
    if (!g) return 0;
    PADStatus p = s_port1Game;
    if (!s_port1Tb || tbNow() - s_port1Tb > kTbClock / 10) {  // no game reading the pads (the launcher)
        setUpControllers();
        PADStatus st[PAD_CHANMAX] = {};
        PADRead(st);
        curvePort(st[0], 0);
        p = st[0];
    }
    const aurora::pad::Profile* prof = aurora::pad::profile(aurora::pad::ProfileTarget::controller(src));
    for (int i = 0; i < 2; i++) {
        v.travel[i] =
            float(SDL_GetGamepadAxis(g, i ? SDL_GAMEPAD_AXIS_RIGHT_TRIGGER : SDL_GAMEPAD_AXIS_LEFT_TRIGGER)) / 32767.f;
        v.analog[i] = i ? p.triggerRight : p.triggerLeft;
        v.click[i] = p.button & (i ? PAD_TRIGGER_R : PAD_TRIGGER_L);
        v.clickAt[i] = !prof || !prof->settings.emulateTriggers ? 0.f
                       : i                                      ? prof->settings.rightTriggerThreshold
                                                                : prof->settings.leftTriggerThreshold;
        if (triggerHasAction(i)) {  // (a button then: no pull for the game)
            v.analog[i] = 0;
            v.clickAt[i] = kTriggerPress;
            v.click[i] = v.travel[i] >= kTriggerPress;
        }
    }
    return 1;
}

// --- the MGS2 button layout (settings button_layout=mgs2, the default) -----------------------------
// Metal Gear Solid 2 in the Master Collection (Konami's manual): A crawl / confirm, B punch / cancel,
// X weapon, Y action, RB first person view, LT item menu, RT weapon menu, the right stick the corner
// camera, Menu pause, View codec. The Twin Snakes has the same moves on the GameCube's X (crouch),
// B (punch), A (weapon), Y (action), Z (first person view), L / R (items / weapons) and the C-stick;
// it pauses with Start + B and opens the codec with Start + A, and its menus confirm with A. So in
// play the face buttons go by function (A -> X, X -> A), Menu sends Start + B and View the codec
// (menu.cpp: a tap of Back; Back + Start opens this menu); in menus - the title's, the codec (an
// all-2D frame) - A confirms and B cancels. The buttons are read by position (south, east, west,
// north), the same on Xbox, PlayStation and Nintendo controllers; the D-pad, sticks and triggers
// stay as bound: LT / RT open the item / weapon windows (the triggers' pull and click), RB is Z; any of
// these can go on another button or trigger (the Controls page). button_layout=gamecube: the GameCube
// buttons as bound there.
namespace {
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
static_assert(SDL_GAMEPAD_BUTTON_COUNT <= kPadLeftTrigger);
float s_travel[2] = {};  // the triggers' travel as last read, 0..1 (left, right)
u32 s_physRead = 0;  // port 1's controller's buttons as last read (JoystickAccess held)
bool s_physValid = false;
// the same with L3 and R3 as decided (stick_clicks.h), once a retrace (sticksDecide), and those that went down in it: a
// click for whoever has the button. What everything here goes by
u32 s_phys = 0, s_clicks = 0;
bool s_callSticks = false;  // L3 and R3 are a codec call's just now
// a combination sent for a moment: `first` from the start, `second` added after 3 retraces (the
// game sees Start held, then A or B pressed)
struct Pulse {
    int frame = -1;
    u16 first = 0, second = 0;
};
Pulse s_pulse;
// port 1 still idle after the menu closed (poll: its buttons not all let go yet):
// a pulse or the camera switch asked for from the menu waits for it, else the game never sees them
bool s_heldFromMenu0 = false;

// MGSTT_LAYOUT_TEST=<seconds> (automated runs): from then on port 1's buttons are scripted, no
// controller read - south, west, east, north, RB, Start held 0.5 s each with 0.5 s between, then
// a tap of View (the codec) - and the game's buttons are logged while each is held.
double s_layoutTestAt = -2.0;
int s_layoutTestLog = -1;  // the step whose buttons the next poll logs
const char* const kLayoutTestNames[] = {"A (south)", "X (west)", "B (east)", "Y (north)", "RB", "Menu (Start)"};
constexpr u32 kLayoutTestBits[] = {kPhysSouth, kPhysWest, kPhysEast, kPhysNorth, kPhysRb, kPhysStart};
bool layoutTest() {
    if (s_layoutTestAt < -1.0)
        s_layoutTestAt = rt::envGet("MGSTT_LAYOUT_TEST") ? atof(rt::envGet("MGSTT_LAYOUT_TEST")) : -1.0;
    if (s_layoutTestAt < 0) return false;
    static const u64 t0 = tbNow();
    const double t = double(tbNow() - t0) / double(kTbClock) - s_layoutTestAt;
    if (t < 0) return false;
    s_physValid = true;
    const int step = int(t / 0.5);
    s_physRead = (step % 2 == 0 && step / 2 < 6) ? kLayoutTestBits[step / 2] : 0;
    static int logged = -1;
    const double into = t - step * 0.5;
    if (step % 2 == 0 && step / 2 < 6 && into > 0.25 && logged != step) {
        logged = step;
        s_layoutTestLog = step / 2;
    }
    static bool codec = false;
    if (step == 12 && !codec) {
        codec = true;
        codecPress();
    }
    return true;
}

// MGSTT_PAD_SCRIPT="<seconds>:<button>[*<seconds held>],..." (automated runs): port 1's controller
// buttons by position from the first entry's time on (counted from the first poll), no controller
// read - south, east, west, north, start (Menu), rb, lb, l3, r3, view (a tap: the codec, as gfx/menu.cpp sends
// it), pad (no button: a controller connected from then); held 0.2 s unless given.
struct PhysPress {
    double at, len;
    u32 bits;  // 0: View
};
std::vector<PhysPress> s_padScript;
bool padScript() {
    static int state = -1;  // -1 not read, 0 none, 1 on
    if (state < 0) {
        state = 0;
        const char* s = rt::envGet("MGSTT_PAD_SCRIPT");
        static const struct {
            const char* name;
            u32 bits;
        } names[] = {{"south", kPhysSouth}, {"east", kPhysEast}, {"west", kPhysWest}, {"north", kPhysNorth},
                     {"start", kPhysStart}, {"rb", kPhysRb},     {"lb", kPhysLb},     {"view", 0},
                     {"pad", 1u << 30},     {"l3", kPhysL3},     {"r3", kPhysR3},  // (pad: no button's bit)
                     {"lt", kPhysLt},       {"rt", kPhysRt}};
        while (s && *s) {
            char* end;
            const double at = strtod(s, &end);
            if (*end != ':') break;
            s = end + 1;
            std::string name;
            while (*s && *s != '*' && *s != ',') name += *s++;
            double len = 0.2;
            if (*s == '*') len = strtod(s + 1, const_cast<char**>(&s));
            for (auto& n : names)
                if (name == n.name) s_padScript.push_back({at, len, n.bits});
            while (*s == ',') s++;
        }
        if (!s_padScript.empty()) {
            state = 1;
            logf("input", "%zu scripted controller presses (MGSTT_PAD_SCRIPT)", s_padScript.size());
        }
    }
    if (state == 0) return false;
    static const u64 t0 = tbNow();
    const double t = double(tbNow() - t0) / double(kTbClock);
    static const double from =
        std::min_element(s_padScript.begin(), s_padScript.end(), [](const PhysPress& a, const PhysPress& b) {
            return a.at < b.at;
        })->at;
    if (t < from) return false;  // (no controller yet: a scripted MGSTT_INPUT route plays as bound)
    s_physValid = true;
    s_physRead = 0;
    for (auto& p : s_padScript) {
        if (t < p.at) continue;
        if (p.bits == 0) {
            if (p.len >= 0) {
                p.len = -1;  // (once)
                logf("input", "script: View");
                codecPress();
            }
        } else if (t < p.at + p.len) {
            s_physRead |= p.bits;
        }
    }
    s_travel[0] = s_physRead & kPhysLt ? 1.f : 0.f;
    s_travel[1] = s_physRead & kPhysRt ? 1.f : 0.f;
    return true;
}

SDL_Gamepad* port1Pad() {
    const auto src = aurora::pad::port_controller(0);
    return src ? SDL_GetGamepadFromID(aurora::input::gamepad_for_source(src)) : nullptr;
}
void readPhysical() {
    if (layoutTest()) return;
    if (padScript()) return;
    s_physValid = false;
    SDL_Gamepad* g = port1Pad();
    if (!g) return;
    s_physValid = true;
    const u32 was = s_physRead;
    s_physRead = 0;
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++)
        if (SDL_GetGamepadButton(g, SDL_GamepadButton(b))) s_physRead |= 1u << b;
    for (int i = 0; i < 2; i++) {
        const u32 bit = i ? kPhysRt : kPhysLt;
        s_travel[i] =
            float(SDL_GetGamepadAxis(g, i ? SDL_GAMEPAD_AXIS_RIGHT_TRIGGER : SDL_GAMEPAD_AXIS_LEFT_TRIGGER)) / 32767.f;
        if (s_travel[i] >= (was & bit ? kTriggerRelease : kTriggerPress)) s_physRead |= bit;
    }
}

// --- the MGS2 layout's actions on the controller (settings pad_<name>) ----------------
// Each action is played by the player's own buttons, the Master Collection's by default: weapon X,
// punch B, crawl A, action Y, first person RB, move with the weapon up LB, pause Menu, codec View, the
// items and weapons on the triggers; aiming apart from the weapon button is on none. LB is cover too, with the camera
// mod's cameras (cover.cpp): the one with the weapon raised, the other without - never both of one press.
// A button bound to one action leaves the others (padBind). In menus the face buttons confirm and
// cancel by position whatever is bound. The items and weapons have nothing of their own until the
// player moves them: Aurora's L / R bindings play them, the pull included (padMap).
constexpr const char* kPadDefaults[settings::kPadActionCount] = {
    "x", "b", "a", "y", "rightshoulder", "leftshoulder", "start", "back", "none", "none", "none", "leftshoulder", "none"};
u32 padMaskOf(const std::string& names) {
    u32 mask = 0;
    std::string_view rest(names);
    while (!rest.empty()) {
        const auto comma = rest.find(',');
        auto token = rest.substr(0, comma);
        const auto first = token.find_first_not_of(' ');
        if (first != std::string_view::npos) {
            token.remove_prefix(first);
            token = token.substr(0, token.find_last_not_of(' ') + 1);
            if (token != "none") {
                const std::string name(token);
                const int button = name == padInputName(kPadLeftTrigger)    ? kPadLeftTrigger
                                   : name == padInputName(kPadRightTrigger) ? kPadRightTrigger
                                       : int(SDL_GetGamepadButtonFromString(name.c_str()));
                if (button >= 0 && button < 32) mask |= 1u << button;
            }
        }
        if (comma == std::string_view::npos) break;
        rest.remove_prefix(comma + 1);
    }
    return mask;
}

using PadMasks = std::array<u32, settings::kPadActionCount>;

// Refresh once per consumer and only reparse the actions that actually changed.
class PadBindingCache {
    std::array<std::string, settings::kPadActionCount> seen_{};
    PadMasks masks_{};
    bool ready_ = false;

public:
    const PadMasks& refresh(const std::array<std::string, settings::kPadActionCount>& binds) {
        for (size_t i = 0; i < binds.size(); ++i) {
            if (ready_ && binds[i] == seen_[i]) continue;
            masks_[i] = padMaskOf(binds[i].empty() ? std::string(kPadDefaults[i]) : binds[i]);
            seen_[i] = binds[i];
        }
        ready_ = true;
        return masks_;
    }
};

static const PadMasks& padMasks() {
    static PadBindingCache cache;
    return cache.refresh(settings::get().padBinds);
}

// A binding's input as one of the layout's (a button or a trigger), else -1
int padInputOf(const aurora::binding::PhysicalInput& in) {
    using aurora::binding::PhysicalInput;
    if (const auto* g = in.control.get_if<PhysicalInput::GamepadButton>())
        return int(g->button) >= 0 && int(g->button) < SDL_GAMEPAD_BUTTON_COUNT ? int(g->button) : -1;
    if (const auto* x = in.control.get_if<PhysicalInput::GamepadAxis>())
        return x->axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER    ? kPadLeftTrigger
               : x->axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER ? kPadRightTrigger
                                                           : -1;
    return -1;
}

// What opens the item (0) and weapon (1) windows with Aurora's bindings: the inputs of L / R's click and pull
u32 auroraWindowMask(int side) {
    static std::shared_ptr<const aurora::binding::BindingSet> seenSet;
    static u32 masks[2] = {kPhysLt, kPhysRt};
    const auto set = aurora::pad::binding_set(0);
    if (set != seenSet) {
        seenSet = set;
        masks[0] = set ? 0 : kPhysLt, masks[1] = set ? 0 : kPhysRt;
        if (set) {
            const auto& c = aurora::pad::controls();
            for (const auto& bd : set->bindings)
                if (const int input = padInputOf(bd.input); input >= 0) {
                    if (bd.target == c.l || bd.target == c.triggerL) masks[0] |= 1u << input;
                    if (bd.target == c.r || bd.target == c.triggerR) masks[1] |= 1u << input;
                }
        }
    }
    return masks[side];
}

// The actions' inputs in use. windows: whether the item / weapon window is the layout's (the player bound
// it, or gave another action a trigger Aurora has on it) or Aurora's, as bound there
struct PadMap {
    PadMasks masks;
    std::array<bool, 2> windows;
};
PadMap padMap() {
    PadMap m{padMasks(), {}};
    const auto& binds = settings::get().padBinds;
    u32 taken = 0;  // the triggers the player gave to something
    for (int i = 0; i < settings::kPadActionCount; i++) taken |= m.masks[size_t(i)] & kPhysTriggers;
    for (int side = 0; side < 2; side++) {
        const size_t action = side ? settings::PadWeapons : settings::PadItems;
        if (!binds[action].empty()) {
            m.windows[size_t(side)] = true;
            continue;
        }
        const u32 has = auroraWindowMask(side);
        m.masks[action] = has & ~taken;
        m.windows[size_t(side)] = (has & taken) != 0;
    }
    return m;
}

u32 padMask(int action) {
    if (action < 0 || action >= settings::kPadActionCount) return 0;
    return padMap().masks[size_t(action)];
}

// The GameCube buttons Aurora's bindings make of these controller buttons (port 1): a button bound to
// an action plays only that action - not also the D-pad direction or trigger Aurora binds it to.
u16 auroraBitsOf(u32 phys) {
    static std::shared_ptr<const aurora::binding::BindingSet> seenSet;
    static u16 bits[32] = {};
    const auto set = aurora::pad::binding_set(0);
    if (set != seenSet) {
        seenSet = set;
        std::fill(std::begin(bits), std::end(bits), u16(0));
        if (set) {
            const auto& c = aurora::pad::controls();
            const std::pair<aurora::binding::ControlId, u16> map[] = {
                {c.a, PAD_BUTTON_A},       {c.b, PAD_BUTTON_B},       {c.x, PAD_BUTTON_X},
                {c.y, PAD_BUTTON_Y},       {c.z, PAD_TRIGGER_Z},      {c.start, PAD_BUTTON_START},
                {c.l, PAD_TRIGGER_L},      {c.r, PAD_TRIGGER_R},      {c.up, PAD_BUTTON_UP},
                {c.down, PAD_BUTTON_DOWN}, {c.left, PAD_BUTTON_LEFT}, {c.right, PAD_BUTTON_RIGHT}};
            for (const auto& bd : set->bindings)
                if (const int input = padInputOf(bd.input); input >= 0)
                    for (const auto& [ctl, bit] : map)
                        if (bd.target == ctl) bits[input] |= bit;
        }
    }
    u16 out = 0;
    while (phys) {
        const unsigned bit = std::countr_zero(phys);
        out |= bits[bit];
        phys &= phys - 1;
    }
    return out;
}

void startPulse(u16 first, u16 second, const char* what) {
    s_pulse = {0, first, second};
    logf("input", "%s (the game's %s)", what, second == PAD_BUTTON_A ? "Start + A" : "Start + B");
}

bool s_lockEats = false;  // the action press that made the first person lock: kept from the game until let go
// Lower weapon (the Master Collection's L3 and its keyboard's ready / unready key): the
// game's own way - its manual: "To put the weapon down after drawing it, press the Y Button while
// pressing the A Button" - Y pressed with the weapon held, then the weapon let go while Y is still
// down (letting go of A first fires). A click while the weapon is up (A held, in play): 4 frames
// A + Y, 6 frames Y alone, then A stays off until the weapon button is let go (still held then).
bool s_kbmLower = false;  // the keyboard's lower key went down (kbmApply), or the aim button was let go (PadAimer)
int s_lowerFrame = -1;

// Aiming on a button of its own (pad_aim): held, the game's weapon button is held and the weapon stays
// up; the Weapon button then fires as it is pressed - The Twin Snakes fires as its button is let go, so it
// is let go for 4 retraces and held again. Only the M9 and the SOCOM work that way: the FAMAS and the rifles
// fire, and the mines are laid, as the button goes down, so the aim button leaves every other weapon alone
// (aimable) and the Weapon button is theirs as before. The aim button let go without a shot puts the weapon down
// (lowerWeapon). A press of the Weapon button that fired is spent: held on after the aim button, it does
// not raise the weapon again, whose letting go would be a second shot.
// The FAMAS has no pose raised and waiting to hold (its button down fires): the game aims it in first person,
// where the Weapon button fires and the stick (or the mouse) looks. So with the FAMAS in hand the aim button holds
// the first person view (the game's Z) while it is held (firstPersonAim), and the Weapon button is the FAMAS's as
// before. MGSTT_FAMAS_AIM=0: the aim button leaves the FAMAS alone, as before (the A/B of the lab).
bool s_famasShoulder = false;  // this poll: the FAMAS aimed over the shoulder (pad or mouse; poll hands it on)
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
PadAimer s_padAimer;

// The item / weapon windows on the player's own inputs: a button is the full pull and the click, a
// trigger its pull and, at the end of its travel, the click - as Aurora gives them
void ownWindow(u16& buttons, u8& analog, u16 bit, u32 mask) {
    buttons &= u16(~bit);
    analog = 0;
    if (s_phys & mask & ~kPhysTriggers) {
        buttons |= bit;
        analog = 200;
        return;
    }
    for (int i = 0; i < 2; i++) {
        if (!(mask & (i ? kPhysRt : kPhysLt))) continue;
        const bool click = s_travel[i] >= 0.95f;
        u8 v = u8(std::lround(std::clamp(s_travel[i], 0.f, 1.f) * 255.f));
        curveTrigger(v, click);
        analog = std::max(analog, v);
        if (click) buttons |= bit;
    }
}

// port 1's buttons in the MGS2 layout (st: after the hotkeys' mute; muted: leave it)
void mgs2Layout(PADStatus& p, bool muted) {
    if ((s_layoutTestAt >= 0 || !s_padScript.empty()) && s_physValid &&
        p.err != PAD_ERR_NONE) {  // (a test's scripted pad)
        p = PADStatus{};
        p.err = PAD_ERR_NONE;
    }
    if (settings::get().buttonLayout != 0 || !s_physValid || p.err != PAD_ERR_NONE || muted) {
        s_padAimer.reset((s_phys & padMasks()[settings::PadWeapon]) != 0);
        return;
    }
    // (a VR mission has no codec, and START is its own pause: vr_core.cpp)
    const bool play = inHand() && gfx::frameHadWorld(), mission = vr::inPlay();
    // the codec (an all-2D screen in play) closes with Start + A: Menu does that there, so the
    // pause screen and the codec both close with Menu (their "PRESS START BUTTON TO EXIT",
    // gfx/prompt_text.cpp); a tap of View still does too
    const bool codec = !play && codecOpen();
    const PadMap map = padMap();
    const PadMasks& masks = map.masks;
    u32 used = 0;  // every button bound to an action (not the windows' while Aurora plays them)
    for (int i = 0; i < settings::kPadActionCount; i++)
        if ((i != settings::PadItems || map.windows[0]) && (i != settings::PadWeapons || map.windows[1]))
            used |= masks[size_t(i)];
    u16 b =
        p.button & ~u16(PAD_BUTTON_A | PAD_BUTTON_B | PAD_BUTTON_X | PAD_BUTTON_Y | PAD_BUTTON_START | PAD_TRIGGER_Z);
    // (a bound button plays its action only; a trigger at any travel: Aurora's threshold is not ours)
    b &= ~auroraBitsOf(used & (s_phys | kPhysTriggers));
    const auto held = [&](int action) { return (s_phys & masks[size_t(action)]) != 0; };
    if (map.windows[0]) ownWindow(b, p.triggerLeft, PAD_TRIGGER_L, masks[settings::PadItems]);
    if (map.windows[1]) ownWindow(b, p.triggerRight, PAD_TRIGGER_R, masks[settings::PadWeapons]);
    if (!play) s_padAimer.reset(held(settings::PadWeapon));
    const int slot = play ? weaponInHand() : 0;
    // (the FAMAS: with the camera mod's camera over the shoulder - famas_shoulder_aim -, else the first person view)
    const bool aimFamas = play && held(settings::PadAim) && PadAimer::firstPersonAim(slot);
    const bool aimShoulder = aimFamas && cameraStyleFamasAimOk();
    s_famasShoulder |= aimShoulder;
    const bool aimFirst = aimFamas && !aimShoulder;
    if (aimFirst) {
        static bool said = false;
        if (!said) said = true, logf("input", "aim button with the FAMAS: the first person view while held");
    }
    if (play) {
        if (s_padAimer.update(held(settings::PadAim), held(settings::PadWeapon), s_lowerFrame >= 0, slot))
            b |= PAD_BUTTON_A;
        if (held(settings::PadPunch)) b |= PAD_BUTTON_B;
        if (held(settings::PadCrawl)) b |= PAD_BUTTON_X;
        if (held(settings::PadAction) && !s_lockEats) b |= PAD_BUTTON_Y;
    } else {  // menus, the title, the codec: confirm / cancel by position, whatever is bound
        if (s_phys & kPhysSouth) b |= PAD_BUTTON_A;
        if (s_phys & kPhysEast) b |= PAD_BUTTON_B;
        if (s_phys & kPhysWest) b |= PAD_BUTTON_X;
        if (s_phys & kPhysNorth) b |= PAD_BUTTON_Y;
    }
    if (held(settings::PadFirst) || aimFirst) b |= PAD_TRIGGER_Z;  // (first person view)
    // the first person lock (RB held + Triangle, camera_style.cpp): the view's button held for the player, in play only;
    // a codec call, a cutscene or a menu lets it go (the lock ends with them)
    if (cameraFpLocked()) {
        if (play) b |= PAD_TRIGGER_Z;
        else if (!gameInPlay() || codec) cameraFpUnlock(codec ? "a codec call" : "out of play");
    }
    // Move with the weapon up (LB): as L1 does in the Master Collection. The game's own
    // move is the weapon button with B held (measured in the hangar: the weapon held and the stick only
    // turns Snake; with B too he moves, the weapon still up, and fires when it is let go) - on a
    // GameCube pad two neighboring buttons, on Xbox and PlayStation pads both under the thumb. Alone it
    // does nothing (B alone punches).
    if (play && held(settings::PadAimMove) && (b & PAD_BUTTON_A)) b |= PAD_BUTTON_B;
    // the FAMAS over the shoulder: firing he still walks (the same move with the weapon up)
    if (aimShoulder && (b & PAD_BUTTON_A)) b |= PAD_BUTTON_B;
    // the codec on a button other than View (View's tap is gfx/menu.cpp's: Back is also its menu key)
    static bool codecWas = false;
    const bool codecBtn = (s_phys & masks[settings::PadCodec] & ~kPhysBack) != 0;
    if (codecBtn && !codecWas && (play || codec)) codecPress();
    codecWas = codecBtn;
    static bool startWas = false;
    const bool start = held(settings::PadPause);
    if (play && !mission) {
        if (start && !startWas) startPulse(PAD_BUTTON_START, PAD_BUTTON_B, "Menu: pause");
    } else if (codec) {
        if (start && !startWas) startPulse(PAD_BUTTON_START, PAD_BUTTON_A, "Menu: close the codec");
    } else if (start) {
        b |= PAD_BUTTON_START;
    }
    startWas = start;
    p.button = b;
}

void applyPulse(PADStatus& p) {
    if (s_pulse.frame < 0) return;
    if (s_pulse.frame == 0 && s_heldFromMenu0)
        return;  // (asked for as the menu closed: once port 1 is the game's again)
    // no controller on port 1 (the pause menu's CODEC with the keyboard layout off, a
    // test run): the pulse on a neutral pad, as the keyboard's port 1 is (kbmApply)
    if (p.err != PAD_ERR_NONE) {
        p = PADStatus{};
        p.err = PAD_ERR_NONE;
    }
    p.button |= s_pulse.first;
    if (s_pulse.frame >= 3 && s_pulse.frame < 10) p.button |= s_pulse.second;
    if (++s_pulse.frame >= 12) s_pulse.frame = -1;
}

// the camera mod (a mod's main.dol, file_mods.cpp): R3 - or V on the keyboard - goes to the next of its cameras and the
// game's own (camera.h). R3 is then the camera's, not the lower-weapon click.
bool cameraModBooted() { return !filemods::bootDol().empty(); }
// (development: the Controls page could not remap the camera's switch) which controller click and which
// key send it: camera-button.ini next to settings.ini (button=r3|l3|lb|off, key=v|g|t|off; R3 and V as before).
// MGSTT_CAM_BUTTON / MGSTT_CAM_KEY (the same words) override it.
const char* const kCamButtons[] = {"r3", "l3", "lb", "off"};
const char* const kCamKeys[] = {"v", "g", "t", "off"};
int s_camButton = -1, s_camKey = -1;
std::string camButtonFile() {
    const std::string dir = mods::userDir();
    return dir.empty() ? std::string() : dir + "camera-button.ini";
}
int camIndex(const char* const* names, const char* v) {
    for (int i = 0; i < 4; i++)
        if (v && !strcmp(v, names[i])) return i;
    return 0;
}
void camButtonLoad() {
    if (s_camButton >= 0) return;
    s_camButton = 0, s_camKey = 0;
    if (const std::string f = camButtonFile(); !f.empty())
        if (FILE* fp = fopen(f.c_str(), "rb")) {
            char line[128];
            while (fgets(line, sizeof line, fp)) {
                line[strcspn(line, "\r\n")] = 0;
                if (!strncmp(line, "button=", 7)) s_camButton = camIndex(kCamButtons, line + 7);
                if (!strncmp(line, "key=", 4)) s_camKey = camIndex(kCamKeys, line + 4);
            }
            fclose(fp);
        }
    if (const char* e = rt::envGet("MGSTT_CAM_BUTTON"); e && *e) s_camButton = camIndex(kCamButtons, e);
    if (const char* e = rt::envGet("MGSTT_CAM_KEY"); e && *e) s_camKey = camIndex(kCamKeys, e);
}
u32 camPhysBit() {
    camButtonLoad();
    static constexpr u32 kBits[] = {kPhysR3, kPhysL3, kPhysLb, 0};
    return kBits[s_camButton];
}
SDL_Scancode camScancode() {
    camButtonLoad();
    static constexpr SDL_Scancode kKeys[] = {SDL_SCANCODE_V, SDL_SCANCODE_G, SDL_SCANCODE_T, SDL_SCANCODE_UNKNOWN};
    return kKeys[s_camKey];
}
bool scriptKeyHeld(int code);  // (below: MGSTT_KEY_SCRIPT's keys)
// L3 and R3: a call's switch of view, or clicks of their own (stick_clicks.h). Before anything reads the buttons
void sticksDecide(PADStatus& p, bool resumed) {
    constexpr u32 kSticks = kPhysL3 | kPhysR3;
    static StickClicks sticks(kPhysL3, kPhysR3);
    static u32 was = 0;
    const u32 down = s_physValid ? s_physRead : 0;
    s_callSticks = realtimeCodecTakesKeys() && settings::get().codecSwitch == 0;
    if (resumed) sticks.update(down & kSticks, s_callSticks, true), was = down;
    const auto now = sticks.update(down & kSticks, s_callSticks, gfx::menuOpen());
    if (const u32 kept = down & kSticks & ~now.held, late = now.held & ~down; (kept | late) && p.err == PAD_ERR_NONE)
        p.button = u16((p.button & ~(auroraBitsOf(kept) & ~auroraBitsOf(down & ~kept))) | auroraBitsOf(late));  // (bound
        // to a GameCube button)
    s_phys = (s_physRead & ~kSticks) | now.held;
    s_clicks = now.clicks | (down & ~was & ~kSticks);
    was = down;
    if (now.together) realtimeCodecToggleView();  // (as F8 on the keyboard)
}
// the game is seen, and played: no codec screen, map or menu over it, behind which a camera would change unseen
bool gameOnScreen() { return gameInPlay() && !codecOpen() && !gamePaused() && !gfx::menuOpen(); }
// The D-pad: the game's, the shortcuts' or a call's (dpad_keys.h). After the sticks, before anything reads the buttons
constexpr u32 kPhysDpad[4] = {1u << SDL_GAMEPAD_BUTTON_DPAD_UP, 1u << SDL_GAMEPAD_BUTTON_DPAD_DOWN,
                              1u << SDL_GAMEPAD_BUTTON_DPAD_LEFT, 1u << SDL_GAMEPAD_BUTTON_DPAD_RIGHT};
static_assert(settings::kDpadDoesCount == int(DpadKeys::kDoesCount));
static_assert(SDL_GAMEPAD_BUTTON_DPAD_RIGHT == SDL_GAMEPAD_BUTTON_DPAD_UP + 3 && SDL_GAMEPAD_BUTTON_DPAD_DOWN == SDL_GAMEPAD_BUTTON_DPAD_UP + 1);
DpadKeys s_dpad;
DpadKeys::Out s_dpadNow;  // this retrace's
u32 dpadBound() {  // the directions the player has on something of his own
    u32 bound = 0;
    for (const u32 mask : padMasks()) bound |= mask;
    for (int i = 0; i < 4; i++)
        if (hotkeys::aloneOn(SDL_GAMEPAD_BUTTON_DPAD_UP + i)) bound |= kPhysDpad[i];
    return bound & (kPhysDpad[0] | kPhysDpad[1] | kPhysDpad[2] | kPhysDpad[3]);
}
void dpadDecide(PADStatus& p, bool muted, bool resumed) {
    const auto& set = settings::get();
    const u32 phys = s_physValid ? s_phys : 0;
    const u32 bound = dpadBound();
    DpadKeys::Where where;
    where.play = inHand() && gfx::frameHadWorld() && !codecOpen() && !gamePaused() && !gfx::menuOpen();
    where.window = where.play && hudWindowSide() != 0;
    where.shoulder = cameraOverShoulder();
    where.talk = realtimeCodecTalks();
    where.muted = muted;
    DpadKeys::How how;
    how.on = set.dpad == 1 && set.buttonLayout == 0;
    how.does[0] = DpadKeys::Does(set.dpadUp), how.does[1] = DpadKeys::Does(set.dpadDown);
    how.does[2] = DpadKeys::Does(set.dpadLeft), how.does[3] = DpadKeys::Does(set.dpadRight);
    how.upShoulder = DpadKeys::Does(set.dpadUpShoulder);
    how.downSwitches = set.codecSwitch == 1;
    how.wheel = wheel::wanted();
    u32 down = 0;
    for (int i = 0; i < 4; i++) {
        if (phys & kPhysDpad[i]) down |= 1u << i;
        if (bound & kPhysDpad[i]) how.ours &= ~(1u << i);
    }
    if (resumed) s_dpad.drop(down);
    s_dpadNow = s_dpad.update(down, where, how);
    u32 taken = 0;
    for (int i = 0; i < 4; i++)
        if ((down & ~s_dpadNow.native) >> i & 1) taken |= kPhysDpad[i] & ~bound;
    if (taken && p.err == PAD_ERR_NONE) p.button &= u16(~(auroraBitsOf(taken) & ~auroraBitsOf(phys & ~taken)));
    if (s_dpadNow.view) realtimeCodecToggleView();
    if (static const bool log = envFlag("MGSTT_DPAD_LOG"); log) {
        const auto& o = s_dpadNow;
        const u32 now = down | o.native << 4 | u32(o.items) << 8 | u32(o.weapons) << 9 | u32(o.quick) << 10 |
                        u32(o.wheel) << 11 | u32(o.codec) << 12 | u32(o.camera) << 13 | u32(o.shoulder) << 14 |
                        u32(o.cover) << 15 | u32(o.map) << 16 | u32(o.view) << 17;
        static u32 last = 0;
        if (now != last)
            logf("dpad", "vi=%llu down %X native %X%s%s%s%s%s%s%s%s%s%s (play %d window %d shoulder %d talk %d)",
                 (unsigned long long)s_vblank, down, o.native, o.items ? " items" : "", o.weapons ? " weapons" : "",
                 o.quick ? " quick" : "", o.wheel ? " wheel" : "", o.codec ? " codec" : "", o.camera ? " camera" : "",
                 o.shoulder ? " shoulder" : "", o.cover ? " cover" : "", o.map ? " map" : "", o.view ? " view" : "",
                 where.play, where.window, where.shoulder, where.talk);
        last = now;
    }
}
// what holds the weapon wheel up and points in it (wheelLook, below)
struct WheelHand {
    u32 bits = 0;                    // the controller's buttons
    bool key = false, keyWas = false;  // its key, pressed for it; as it was at the last retrace
    bool left = false;               // the left stick points too
    bool sticks = false;             // they are not the game's yet
    bool weapon = false, eats = false;
    int step = 0;
    u64 offAt = 0, freeAt = 0;
    float x = 0, y = 0;              // the mouse's place: 1 is all the way out
    void mouse(float dx, float dy) {
        x += dx / 150.f, y -= dy / 150.f;
        if (const float out = std::hypot(x, y); out > 1.f) x /= out, y /= out;
    }
};
WheelHand s_wheelHand;
// The game's buttons for the shortcuts, once the layout has made its own
void dpadApply(PADStatus& p, bool muted) {
    const auto& o = s_dpadNow;
    if (muted || p.err != PAD_ERR_NONE) return;
    if (o.items) p.button |= PAD_TRIGGER_L, p.triggerLeft = 200;
    if (o.weapons) p.button |= PAD_TRIGGER_R, p.triggerRight = 200;
    if (o.quick) p.triggerRight = std::max<u8>(p.triggerRight, 200);  // (the pull alone: a tap)
    // the thumb that moves him is on the D-pad: the other one chooses in the window it holds open
    if ((o.items || o.weapons) && hudWindowSide() != 0 && std::abs(int(p.stickX)) < kStickDead &&
        std::abs(int(p.stickY)) < kStickDead) {
        p.stickX = s8(std::clamp(int(p.substickX) * kStickMax / kSubMax, -kStickMax, kStickMax));
        p.stickY = s8(std::clamp(int(p.substickY) * kStickMax / kSubMax, -kStickMax, kStickMax));
        p.substickX = p.substickY = 0;
    }
    if (o.codec) codecPress();
    if (o.map && s_pulse.frame < 0) startPulse(PAD_BUTTON_START, vr::inPlay() ? PAD_BUTTON_START : PAD_BUTTON_B, "D-pad: pause");
}
void cameraButtonPoll(bool muted) {
    static bool keyWas = false;
    SDL_Window* win = aurora_get_window();
    const bool focus = win && SDL_GetKeyboardFocus() == win;
    const bool* ks = SDL_GetKeyboardState(nullptr);
    const SDL_Scancode sc = camScancode();
    const bool key =
        sc != SDL_SCANCODE_UNKNOWN && ((focus && ks && ks[sc]) || scriptKeyHeld(int(sc))) && !gfx::menuOpen();
    const bool click = (s_clicks & camPhysBit()) || s_dpadNow.camera || (key && !keyWas);
    keyWas = key;
    if (!click || muted || !gameOnScreen()) return;
    if (!cameraModBooted()) {  // (told once, R3 is easily pressed by accident - and to one who presses it again at once)
        static u64 pressed = 0, told = 0;
        const u64 now = SDL_GetTicks(), was = std::exchange(pressed, now);
        if (filemods::cameraModThere() && (!told || (now - was < 5000 && now - told > 2000))) {
            told = now;
            logf("input", "camera button: the camera mod is off");
            gfx::toast("THE CAMERA MOD IS OFF (MODS > CAMERA)", 4.0);
        }
        return;
    }
    if (ductCameraHeld()) {  // (the player's camera is kept for after it)
        logf("input", "camera button: not on stairs or in a duct, the game's own camera is needed there");
        if (cameraNativeWhy() & (CameraNative::kPassage | CameraNative::kStairs))
            gfx::toast("ON STAIRS AND IN DUCTS THE GAME'S OWN CAMERA IS USED");
        return;
    }
    cameraCycleStep();
}
// Cover with the camera mod's cameras (cover.cpp): the buttons that ask for it - the MGS2 layout's Cover action (LB / L1
// unless moved), the same ones in the GameCube layout. One the camera mod's switch or another action has (the player's
// own bindings; moving with the weapon up aside) stays that one's: the Controls page says so (coverTaken).
u32 coverPadBits() {
    const auto& masks = padMasks();
    u32 mask = masks[size_t(settings::PadCover)] & ~(cameraModBooted() ? camPhysBit() : 0u);
    if (settings::get().buttonLayout == 0) {
        for (int i = 0; i < settings::kPadActionCount; i++)
            if (i != settings::PadCover && i != settings::PadAimMove) mask &= ~masks[size_t(i)];
    } else {
        for (u32 left = mask; left; left &= left - 1)
            if (const u32 bit = left & (~left + 1); auroraBitsOf(bit)) mask &= ~bit;
    }
    return mask;
}
bool coverHasKey(int code);  // (below: the keyboard's bindings)
// the camera styles (camera_style.cpp): the weapon's button held, and the shoulder switch - L3 (unless it lowers the
// weapon held or switches the camera) or X on the keyboard
void cameraStyleKeys(const PADStatus& p, bool muted) {
    static bool keyWas = false;
    const u32 phys = s_physValid ? s_phys : 0;
    const bool weapon = (p.button & PAD_BUTTON_A) && !muted;
    const bool l3Taken = ((settings::get().lowerWeapon & 1) && weapon) || ((camPhysBit() | coverPadBits()) & kPhysL3);
    const bool l3 = (s_clicks & kPhysL3) && !l3Taken;
    SDL_Window* win = aurora_get_window();
    const bool focus = win && SDL_GetKeyboardFocus() == win;
    const bool* ks = SDL_GetKeyboardState(nullptr);
    const bool key = ((focus && ks && ks[SDL_SCANCODE_X]) || scriptKeyHeld(int(SDL_SCANCODE_X))) && !gfx::menuOpen() &&
                     !coverHasKey(int(SDL_SCANCODE_X));
    const bool click = (l3 || s_dpadNow.shoulder || (key && !keyWas)) && !muted && gameOnScreen();
    // the first person lock: the first person view's button held and the action button pressed (Triangle / Y, as
    // set on the Controls page) - the action press is the lock's, not the game's (cameraLockEats)
    const u32 firstMask = padMasks()[size_t(settings::PadFirst)], actionMask = padMasks()[size_t(settings::PadAction)];
    if (firstMask && actionMask && (phys & firstMask) && (s_clicks & actionMask) && !muted && gameOnScreen() &&
        cameraModBooted() && !ductCameraHeld()) {
        s_lockEats = true;
        cameraFpLockToggle();
    }
    if (!(phys & actionMask)) s_lockEats = false;
    keyWas = key;
    cameraStylePad(weapon, click);
}
}  // namespace
// (the Controls page: 0..3 as kCamButtons / kCamKeys)
int cameraButton() {
    camButtonLoad();
    return s_camButton;
}
int cameraKey() {
    camButtonLoad();
    return s_camKey;
}
void setCameraButton(int button, int key) {
    camButtonLoad();
    s_camButton = std::clamp(button, 0, 3), s_camKey = std::clamp(key, 0, 3);
    if (const std::string f = camButtonFile(); !f.empty())
        if (FILE* fp = fopen(f.c_str(), "wb")) {
            fprintf(fp, "button=%s\nkey=%s\n", kCamButtons[s_camButton], kCamKeys[s_camKey]);
            fclose(fp);
        }
    logf("input", "camera mod switch: button %s, key %s", kCamButtons[s_camButton], kCamKeys[s_camKey]);
}
namespace {
void lowerWeapon(PADStatus& p, bool muted) {
    const int which = settings::get().lowerWeapon;  // 0 off, 1 L3, 2 R3, 3 either
    const u32 clicks =
        ((which & 1 ? kPhysL3 : 0) | (which & 2 ? kPhysR3 : 0)) & ~(cameraModBooted() ? camPhysBit() : 0u);
    const bool click = (s_clicks & clicks) || s_kbmLower;
    s_kbmLower = false;
    const bool weaponHeld = p.button & PAD_BUTTON_A;
    if (s_lowerFrame < 0) {
        if (!click || !weaponHeld || muted || !inHand() || p.err != PAD_ERR_NONE) return;
        s_lowerFrame = 0;
        logf("input", "lower weapon (the game's Y with the weapon held, then the weapon let go)");
    }
    const int f = s_lowerFrame++;
    if (f < 4) {
        p.button |= PAD_BUTTON_Y;  // (A still held)
    } else if (f < 10) {
        p.button = u16((p.button & ~PAD_BUTTON_A) | PAD_BUTTON_Y);
    } else {
        p.button &= u16(~PAD_BUTTON_A);
        if (!weaponHeld) s_lowerFrame = -1;  // the player let go of the weapon button
    }
}

}  // namespace

static bool triggerHasAction(int side) {
    if (settings::get().buttonLayout != 0) return false;
    const auto masks = padMap().masks;
    for (int i = 0; i < settings::kPadActionCount; i++)
        if (i != settings::PadItems && i != settings::PadWeapons && (masks[size_t(i)] & (side ? kPhysRt : kPhysLt)))
            return true;
    return false;
}

// --- the keyboard and mouse (settings keyboard_layout) -----------------------------------------
// Metal Gear Solid 2 in the Master Collection on PC (Konami's manual, its keyboard page: layouts A
// and B), each key on the same move here - in play: Space crawl (X: crouch; while running a roll),
// punch (B), E action (Y), the weapon (A: held raises it, let go fires), first person view (Z, held),
// the item / weapon keys (L / R: a tap the quick change, held the window), pause (as Menu: the game's
// Start + B) and the codec (as View: Start + A); WASD move, Left Shift + WASD walk, I / J / K / L the
// C-stick (the corner view; the Master Collection's right stick keys). Menus as the Master
// Collection's: WASD the cursor, H / Enter confirm (A), Space / Backspace cancel (B); the pause key
// is Start there (cutscenes) and closes the codec. In the title stage Enter sends Start, then A:
// "PRESS START" takes Start only (A did nothing there) and its menu A only (Start alone and A with
// Start did nothing there); Start then A passes the title (the A comes while the menu fades in and
// is not taken) and confirms in the menu (tested). The mouse looks around in first person
// (both layouts; the view turns by as much as the mouse moved, through the game's own stick
// response, and the pointer is held in the window meanwhile). Not here: the Master Collection's
// lock-on (M / V) and ready / unready weapon (N / right click) - The Twin Snakes raises the weapon
// while its button is held and fires when it is let go, so a weapon held ready would fire on putting
// it away - its pause menu (F + M), the coolant spray and the blade.
namespace {
using namespace settings;  // (the keyboard's actions: KbmId)
// The actions the keyboard and mouse play (settings kbm_<name>: the player's own inputs, else the
// layout's). An input: a scancode (> 0), or a mouse button: -1 left, -2 right, -3 middle, -6 / -7 the
// side buttons (X1 / X2). (-4 / -5 are MGSTT_KEY_SCRIPT's mouse motion.)
constexpr int kMouseLeft = -1, kMouseRight = -2, kMouseMiddle = -3, kMouseX1 = -6, kMouseX2 = -7;
using Inputs = std::array<int, 2>;  // (0: none)
constexpr Inputs in(int a, int b = 0) { return {a, b}; }
// Layout B (keyboard and mouse) and A (keyboard): Konami's manual for the Master Collection
constexpr Inputs kDefaultsB[kKbmActionCount] = {in(SDL_SCANCODE_W),      in(SDL_SCANCODE_S),
                                                in(SDL_SCANCODE_A),      in(SDL_SCANCODE_D),
                                                in(SDL_SCANCODE_LSHIFT), in(SDL_SCANCODE_SPACE),
                                                in(SDL_SCANCODE_F),      in(SDL_SCANCODE_E),
                                                in(kMouseLeft),          in(SDL_SCANCODE_C, kMouseMiddle),
                                                in(SDL_SCANCODE_Q),      in(SDL_SCANCODE_R),
                                                in(SDL_SCANCODE_2),      in(SDL_SCANCODE_1, SDL_SCANCODE_TAB),
                                                in(kMouseRight),         in(SDL_SCANCODE_I),
                                                in(SDL_SCANCODE_K),      in(SDL_SCANCODE_J),
                                                in(SDL_SCANCODE_L),      in(SDL_SCANCODE_LCTRL),
                                                in(SDL_SCANCODE_Z)};
constexpr Inputs kDefaultsA[kKbmActionCount] = {in(SDL_SCANCODE_W),
                                                in(SDL_SCANCODE_S),
                                                in(SDL_SCANCODE_A),
                                                in(SDL_SCANCODE_D),
                                                in(SDL_SCANCODE_LSHIFT),
                                                in(SDL_SCANCODE_SPACE),
                                                in(SDL_SCANCODE_H),
                                                in(SDL_SCANCODE_E),
                                                in(SDL_SCANCODE_U),
                                                in(SDL_SCANCODE_F),
                                                in(SDL_SCANCODE_1, SDL_SCANCODE_9),
                                                in(SDL_SCANCODE_2, SDL_SCANCODE_0),
                                                in(SDL_SCANCODE_TAB),
                                                in(SDL_SCANCODE_ESCAPE),
                                                in(SDL_SCANCODE_N),
                                                in(SDL_SCANCODE_I),
                                                in(SDL_SCANCODE_K),
                                                in(SDL_SCANCODE_J),
                                                in(SDL_SCANCODE_L),
                                                in(SDL_SCANCODE_LCTRL),
                                                in(SDL_SCANCODE_Z)};

std::string inputName(int code) {
    switch (code) {
    case kMouseLeft: return "Mouse Left";
    case kMouseRight: return "Mouse Right";
    case kMouseMiddle: return "Mouse Middle";
    case kMouseX1: return "Mouse X1";
    case kMouseX2: return "Mouse X2";
    }
    const char* n = code > 0 ? SDL_GetScancodeName(SDL_Scancode(code)) : "";
    return n ? n : "";
}

int inputFromName(const std::string& name) {
    if (name == "Mouse Left") return kMouseLeft;
    if (name == "Mouse Right") return kMouseRight;
    if (name == "Mouse Middle") return kMouseMiddle;
    if (name == "Mouse X1") return kMouseX1;
    if (name == "Mouse X2") return kMouseX2;
    return int(SDL_GetScancodeFromName(name.c_str()));  // (0 = SDL_SCANCODE_UNKNOWN)
}

// what an action plays: the player's binding if set ("none": nothing), else the layout's
static Inputs parseKeyBinding(const std::string& own) {
    Inputs result{};
    if (own == "none") return result;
    size_t count = 0;
    std::string_view rest(own);
    while (!rest.empty() && count < result.size()) {
        const auto comma = rest.find(',');
        auto token = rest.substr(0, comma);
        const auto first = token.find_first_not_of(' ');
        if (first != std::string_view::npos) {
            token.remove_prefix(first);
            token = token.substr(0, token.find_last_not_of(' ') + 1);
            if (const int code = inputFromName(std::string(token))) result[count++] = code;
        }
        if (comma == std::string_view::npos) break;
        rest.remove_prefix(comma + 1);
    }
    return result;
}

class KeyboardBindingCache {
    struct Entry {
        std::string name;
        Inputs inputs{};
        bool valid = false;
    };
    std::array<Entry, kKbmActionCount> entries_{};

public:
    Inputs get(int action, const std::string& name, int layout) {
        if (name.empty()) return (layout == 1 ? kDefaultsA : kDefaultsB)[action];
        auto& entry = entries_[size_t(action)];
        if (!entry.valid || entry.name != name) {
            entry.inputs = parseKeyBinding(name);
            entry.name = name;
            entry.valid = true;
        }
        return entry.inputs;
    }
};

Inputs bound(int action) {
    static KeyboardBindingCache cache;
    const auto& st = settings::get();
    return cache.get(action, st.kbmBinds[size_t(action)], st.keyboardLayout);
}
constexpr float kWalk = 0.4f;  // Left Shift: the stick's share (Snake walks)
// first-person view: the game turns 38 units (of 4096 a circle) a frame at a clamped stick of 59 and in
// proportion below (measured, gyro.cpp); the mouse moves 0.5 units a count at 100%
constexpr float kUnitsPerStick = 38.f / 59.f, kUnitsPerCount = 0.5f;

bool s_kbmActive = false;  // the keyboard or mouse was used last (prompts, the mouse held in the window)
bool s_relative = false;
float s_lookX = 0.f, s_lookY = 0.f;  // mouse movement not yet turned (game units)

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

KeyScript s_keyScript;

double keyScriptTime() {
    static const u64 t0 = tbNow();
    return double(tbNow() - t0) / double(kTbClock);
}
KeyPress scriptKey(const std::string& name) {
    KeyPress k{0, 0, 0};
    if (name == "lmb") k.code = -1;
    else if (name == "rmb") k.code = -2;
    else if (name == "mmb") k.code = -3;
    else if (name.size() > 2 && name[0] == 'm' && (name[1] == 'x' || name[1] == 'y')) {
        k.code = name[1] == 'x' ? -4 : -5;
        k.amount = float(atof(name.c_str() + 2));
    } else k.code = int(SDL_GetScancodeFromName(name.c_str()));
    return k;
}
void parseKeyScript() {
    const char* s = rt::envGet("MGSTT_KEY_SCRIPT");
    while (s && *s) {
        char* end;
        const double at = strtod(s, &end);
        if (*end != ':') break;
        s = end + 1;
        std::string name;
        while (*s && *s != '*' && *s != ',') name += *s++;
        double len = 0.2;
        if (*s == '*') len = strtod(s + 1, const_cast<char**>(&s));
        KeyPress k = scriptKey(name);
        k.at = at, k.len = len;
        if (k.code != int(SDL_SCANCODE_UNKNOWN)) s_keyScript.push_back(k);
        else logf("input", "MGSTT_KEY_SCRIPT: no key '%s'", name.c_str());
        while (*s == ',') s++;
    }
    if (!s_keyScript.empty()) logf("input", "%zu scripted keys (MGSTT_KEY_SCRIPT)", s_keyScript.size());
}
bool scriptHeld(int code) { return s_keyScript.held(code, keyScriptTime()); }
bool scriptKeyHeld(int code) { return !s_keyScript.empty() && scriptHeld(code); }
// MGSTT_KEY_EVENTS=1: the scripted keys also go out as SDL key events, as a real keyboard's would (what
// Aurora's keyboard bindings see; the port reads its own from the script)
void scriptKeyEvents() {
    static const bool on = envFlag("MGSTT_KEY_EVENTS");
    if (!on || s_keyScript.empty()) return;
    s_keyScript.events(keyScriptTime, [](int code, bool held) {
        SDL_Event e{};
        e.type = held ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.timestamp = SDL_GetTicksNS();
        e.key.windowID = aurora_get_window() ? SDL_GetWindowID(aurora_get_window()) : 0;
        e.key.scancode = SDL_Scancode(code);
        e.key.key = SDL_GetKeyFromScancode(SDL_Scancode(code), SDL_KMOD_NONE, false);
        e.key.down = held;
        SDL_PushEvent(&e);
    });
}
float scriptMotion(int code) { return s_keyScript.motion(code, keyScriptTime()); }

void setRelative(bool on) {
    if (on == s_relative) return;
    s_relative = on;
    if (SDL_Window* w = aurora_get_window()) SDL_SetWindowRelativeMouseMode(w, on);
}

// a stick count of the game's (signed, after its clamp's 15) from the movement waiting in acc
int takeLook(float& acc) {
    const int c = int(std::clamp(std::lround(acc / kUnitsPerStick), -59l, 59l));
    acc -= float(c) * kUnitsPerStick;
    return c;
}

// Aim with the right mouse button (setting aim_mouse, as in Metal Gear Solid V): the right
// button held raises the weapon (the game's weapon button held), a left click fires (the weapon button
// let go for 4 frames - The Twin Snakes fires on letting go - then held again while the right button
// still is), the right button let go without a shot puts the weapon down (the lower step: Y with the
// weapon held, lowerWeapon). The left button without the right one punches. Returns the game's buttons.
// With the FAMAS (PadAimer::firstPersonAim) the right button holds the first person view and the left one is the
// weapon button there (the FAMAS fires as it goes down, for as long as it is held).
u16 aimWithMouse(bool rmb, bool lmb, bool active) {
    static bool rmbWas = false, lmbWas = false;
    static int fireFrames = 0;  // frames the weapon button is still let go after a shot
    u16 b = 0;
    const bool lmbPressed = lmb && !lmbWas;
    static int lines = 0;
    if (PadAimer::firstPersonAim(weaponInHand())) {
        // (with the camera mod's camera: over the shoulder, famas_shoulder_aim; firing he still walks)
        const bool shoulder = cameraStyleFamasAimOk();
        s_famasShoulder |= rmb && shoulder && gameInPlay();
        if (rmb) {
            b |= shoulder ? u16(0) : u16(PAD_TRIGGER_Z);
            if (lmb) b |= shoulder ? u16(PAD_BUTTON_A | PAD_BUTTON_B) : u16(PAD_BUTTON_A);
            if (rmb && !rmbWas && lines++ < 40) logf("input", "aim with the mouse, the FAMAS: the first person view");
        } else if (lmb) {
            b |= PAD_BUTTON_B;  // punch
        }
        fireFrames = 0;
        rmbWas = rmb;
        lmbWas = lmb;
        return b;
    }
    if (rmb) {
        if (lmbPressed && fireFrames == 0) {
            fireFrames = 4;
            if (lines++ < 40) logf("input", "aim with the mouse: fire (the weapon button let go 4 frames)");
        }
        if (fireFrames > 0) fireFrames--;
        else b |= PAD_BUTTON_A;
    } else {
        if (rmbWas && fireFrames == 0 && active) {
            b |= PAD_BUTTON_A;  // (held this one frame more: lowerWeapon takes the press from here)
            s_kbmLower = true;
        }
        fireFrames = 0;
        if (lmb) b |= PAD_BUTTON_B;  // punch
    }
    rmbWas = rmb;
    lmbWas = lmb;
    return b;
}

}  // namespace
void kbmBind(int action, int code);
namespace {
// port 1 from the keyboard and mouse; padActive: the controller was used this poll
void kbmApply(PADStatus& p, bool muted, bool padActive) {
    const auto& st = settings::get();
    static int applied = -1;
    if (st.keyboardLayout != applied) {
        applied = st.keyboardLayout;
        useAuroraKeyboard(applied);
        logf("input", "keyboard and mouse: %s",
             applied == 2   ? "the GameCube buttons as bound"
             : applied == 1 ? "Master Collection layout A (keyboard; the mouse looks in first person)"
                            : "Master Collection layout B (keyboard and mouse)");
    }
    scriptKeyEvents();
    // MGSTT_KBM_BIND="<action>=<key>,..." (tests): bound as the menu binds (kbmBind), once
    static bool bindTest = false;
    if (!bindTest) {
        bindTest = true;
        if (const char* e = rt::envGet("MGSTT_KBM_BIND")) {
            std::string all = e;
            for (size_t at = 0; at < all.size();) {
                const size_t comma = all.find(',', at), eq = all.find('=', at);
                const std::string item = all.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
                if (eq != std::string::npos && eq < (comma == std::string::npos ? all.size() : comma))
                    for (int i = 0; i < settings::kKbmActionCount; i++)
                        if (item.substr(0, eq - at) == settings::kKbmActionKeys[i])
                            kbmBind(i, inputFromName(item.substr(eq - at + 1)));
                if (comma == std::string::npos) break;
                at = comma + 1;
            }
        }
    }
    float mdx = 0.f, mdy = 0.f;
    const SDL_MouseButtonFlags mb =
        SDL_GetRelativeMouseState(&mdx, &mdy);  // (also gathers the motion since the last poll)
    if (applied == 2) {
        s_kbmActive = false;
        setRelative(false);
        return;
    }
    Inputs k[kKbmActionCount];
    for (int i = 0; i < kKbmActionCount; i++) k[i] = bound(i);
    SDL_Window* win = aurora_get_window();
    const bool focus = win && SDL_GetKeyboardFocus() == win && !automatedInput();
    const bool* ks = SDL_GetKeyboardState(nullptr);
    auto key = [&](SDL_Scancode sc) {
        return sc != SDL_SCANCODE_UNKNOWN && ((focus && ks && ks[sc]) || (!s_keyScript.empty() && scriptHeld(int(sc))));
    };
    auto button = [&](int code, SDL_MouseButtonFlags mask) {
        return (focus && (mb & mask)) || (!s_keyScript.empty() && scriptHeld(code));
    };
    if (!s_keyScript.empty()) {
        mdx += scriptMotion(-4);
        mdy += scriptMotion(-5);
    } else if (!focus) {
        mdx = mdy = 0.f;
    }
    s_wheelHand.mouse(mdx, mdy);
    const bool lmb = button(-1, SDL_BUTTON_LMASK), mmb = button(-3, SDL_BUTTON_MMASK),
               rmb = button(-2, SDL_BUTTON_RMASK);
    const bool x1 = button(kMouseX1, SDL_BUTTON_X1MASK), x2 = button(kMouseX2, SDL_BUTTON_X2MASK);
    // an input held: a key, or a mouse button
    auto inHeld = [&](int c) {
        switch (c) {
        case 0: return false;
        case kMouseLeft: return lmb;
        case kMouseRight: return rmb;
        case kMouseMiddle: return mmb;
        case kMouseX1: return x1;
        case kMouseX2: return x2;
        }
        return key(SDL_Scancode(c));
    };
    auto held = [&](int a) { return inHeld(k[a][0]) || inHeld(k[a][1]); };
    static const SDL_Scancode kWatched[] = {SDL_SCANCODE_RETURN, SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_KP_ENTER,
                                            SDL_SCANCODE_H, SDL_SCANCODE_SPACE};
    bool used = lmb || mmb || rmb || std::fabs(mdx) + std::fabs(mdy) > 3.f;
    for (SDL_Scancode sc : kWatched) used |= key(sc);
    for (int i = 0; i < kKbmActionCount; i++) used |= held(i);
    if (used != padActive && (used || padActive)) {
        const bool now = used;
        if (now != s_kbmActive) {
            static int lines = 0;
            if (lines++ < 40)
                logf("input", "prompts and controls follow the %s", now ? "keyboard and mouse" : "controller");
            s_kbmActive = now;
        }
    }
    const bool menu = gfx::menuOpen() || gfx::discChangeVideoActive();
    const bool play = inHand() && gfx::frameHadWorld();
    const bool codec = !play && codecOpen();
    const bool points = s_wheelHand.key && wheel::up();  // (the mouse in the weapon wheel)
    const bool look = play && firstPersonAim() && !menu && !points;
    setRelative((look || points) && focus && s_kbmActive);
    if (!look) s_lookX = s_lookY = 0.f;
    // the pause and codec keys act when pressed (not with Alt: Alt + Tab), and not for a press the
    // menu had (Esc closes it: still held after, it is no codec press)
    static bool pauseWas = false, codecWas = false;
    const bool alt = focus && (SDL_GetModState() & SDL_KMOD_ALT);
    const bool pause = !alt && held(KbmPause), codecKey = !alt && held(KbmCodec);
    const bool pausePressed = pause && !pauseWas, codecPressed = codecKey && !codecWas;
    pauseWas = pause;
    codecWas = codecKey;
    static bool lowerWas = false;  // the lower key: a press (lowerWeapon)
    const bool lower = !st.aimMouse && held(KbmLower);
    if (lower && !lowerWas && s_kbmActive) s_kbmLower = true;
    lowerWas = lower;
    if (p.err != PAD_ERR_NONE) {  // (no controller: the keyboard is port 1's, the menu open or not)
        p = PADStatus{};
        p.err = PAD_ERR_NONE;
    }
    if (menu) return;  // (the menu has them; port 1 is left alone)
    // WASD: the control stick (a diagonal as a stick's full push there: the game clamps it to 39, 39 of
    // its circle, and Run on diagonals squares it so Snake runs - hle_game.cpp), Left Shift walks
    float x = float(held(KbmRight)) - float(held(KbmLeft)), y = float(held(KbmUp)) - float(held(KbmDown));
    if (x != 0.f || y != 0.f) {
        const float n = std::sqrt(x * x + y * y), m = held(KbmWalk) ? kWalk : 1.f;
        p.stickX = stickRaw(x / n * m, kStickMax);
        p.stickY = stickRaw(y / n * m, kStickMax);
    }
    const float cx = float(held(KbmCamRight)) - float(held(KbmCamLeft)),
                cy = float(held(KbmCamUp)) - float(held(KbmCamDown));
    if (cx != 0.f || cy != 0.f) {
        p.substickX = stickRaw(cx, kSubMax);
        p.substickY = stickRaw(cy, kSubMax);
    }
    // the mouse in first-person view: what it moved, turned at the game's rate (up to its most a frame;
    // the rest the next frames, at most four frames' worth)
    if (look && st.mouseRaw && rawMouseLookAvailable()) {
        // raw (the default): straight into the view angles at the game's next pad update, no top speed
        const float units = kUnitsPerCount * float(std::clamp(st.mouseSpeed, 25, 400)) / 100.f;
        firstPersonTurn(-mdx * units, (st.invertY ? -mdy : mdy) * units);
        s_lookX = s_lookY = 0.f;
    } else if (look) {
        const float units = kUnitsPerCount * float(std::clamp(st.mouseSpeed, 25, 400)) / 100.f, most = 4.f * 38.f;
        s_lookX = std::clamp(s_lookX + mdx * units, -most, most);
        s_lookY = std::clamp(s_lookY + (st.invertY ? mdy : -mdy) * units, -most, most);
        if (const int c = takeLook(s_lookX)) p.stickX = s8(c > 0 ? kStickDead + c : -(kStickDead - c));
        if (const int c = takeLook(s_lookY)) p.stickY = s8(c > 0 ? kStickDead + c : -(kStickDead - c));
    }
    if (muted) return;
    u16 b = 0;
    if (play) {
        if (held(KbmCrawl)) b |= PAD_BUTTON_X;
        if (held(KbmPunch)) b |= PAD_BUTTON_B;
        if (held(KbmUse)) b |= PAD_BUTTON_Y;
        if (st.aimMouse) b |= aimWithMouse(rmb, lmb, s_kbmActive);
        else if (held(KbmWeapon)) b |= PAD_BUTTON_A;
        if (held(KbmFirst)) b |= PAD_TRIGGER_Z;
        if (held(KbmItems)) {
            b |= PAD_TRIGGER_L;
            p.triggerLeft = 200;
        }
        if (held(KbmWeapons)) {
            b |= PAD_TRIGGER_R;
            p.triggerRight = 200;
        }
        if (vr::inPlay()) {
            if (pause) b |= PAD_BUTTON_START;  // (a mission's own pause)
        } else if (pausePressed) {
            startPulse(PAD_BUTTON_START, PAD_BUTTON_B, "pause key: pause");
        }
        if (codecPressed) codecPress();
    } else {
        const bool enter = key(SDL_SCANCODE_RETURN) || key(SDL_SCANCODE_KP_ENTER), title = gameInTitle();
        static bool enterWas = false;
        static int titleEnter = -1;  // frames into the title's Enter: Start 0-3, A 6-12
        if (title && enter && !enterWas && titleEnter < 0) titleEnter = 0;
        enterWas = enter;
        if (titleEnter >= 0) {
            if (titleEnter < 4) b |= PAD_BUTTON_START;
            else if (titleEnter >= 6) b |= PAD_BUTTON_A;
            if (++titleEnter > 12) titleEnter = -1;
        }
        if (key(SDL_SCANCODE_H) || (enter && !title)) b |= PAD_BUTTON_A;
        if (key(SDL_SCANCODE_SPACE) || key(SDL_SCANCODE_BACKSPACE)) b |= PAD_BUTTON_B;
        if (codec) {
            if (pausePressed || codecPressed) startPulse(PAD_BUTTON_START, PAD_BUTTON_A, "close the codec");
        } else if (pause) {
            b |= PAD_BUTTON_START;
        }
    }
    p.button |= b;
}

// a key or mouse button something else has: the camera mod's switch, another action (the player's own bindings), a
// GameCube button in the GameCube keys layout
bool keyTaken(int code, int by) {
    if (cameraModBooted() && code > 0 && code == int(camScancode())) return true;
    if (settings::get().keyboardLayout != 2) {
        if (settings::get().aimMouse && (code == kMouseLeft || code == kMouseRight)) return true;
        for (int i = 0; i < kKbmActionCount; i++)
            if (const Inputs has = bound(i); i != by && (has[0] == code || has[1] == code)) return true;
        return false;
    }
    if (const auto set = aurora::pad::binding_set(0))
        for (const auto& bd : set->bindings)
            if (const auto* k = bd.input.control.get_if<aurora::binding::PhysicalInput::Key>(); k && int(k->scancode) == code)
                return true;
    return false;
}
bool coverKeyTaken(int code) { return keyTaken(code, KbmCover); }
bool coverHasKey(int code) {
    const Inputs keys = bound(settings::KbmCover);
    return code && (keys[0] == code || keys[1] == code) && !coverKeyTaken(code);
}

// a key or a mouse button is down (a test's too)
bool inputDown(int code) {
    if (!code) return false;
    if (scriptKeyHeld(code)) return true;
    SDL_Window* win = aurora_get_window();
    if (!win || SDL_GetKeyboardFocus() != win || automatedInput()) return false;
    const bool* ks = SDL_GetKeyboardState(nullptr);
    const SDL_MouseButtonFlags button = code == kMouseLeft     ? SDL_BUTTON_LMASK
                                        : code == kMouseRight  ? SDL_BUTTON_RMASK
                                        : code == kMouseMiddle ? SDL_BUTTON_MMASK
                                        : code == kMouseX1     ? SDL_BUTTON_X1MASK
                                        : code == kMouseX2     ? SDL_BUTTON_X2MASK
                                                               : 0;
    return code > 0 ? ks && ks[code] : (SDL_GetMouseState(nullptr, nullptr) & button) != 0;
}

// Every poll: the press of the Cover button or key, for the game's next frame. LB is "move with the weapon up" too: with
// the weapon's button held the press is that one's.
void coverKeys(const PADStatus& p, bool muted) {
    static bool keyWas = false;
    bool key = false;
    for (const int code : bound(settings::KbmCover)) key |= code && !coverKeyTaken(code) && inputDown(code);
    const bool pressed = ((s_clicks & coverPadBits()) && !(p.button & PAD_BUTTON_A)) || s_dpadNow.cover || (key && !keyWas);
    keyWas = key;
    if (pressed && !muted && gameOnScreen()) coverPress();
}

// The weapon wheel's hand (weapon_wheel.h), each retrace with the pad the game is about to get, and with each picture of the
// wheel's own without (the retraces come slower behind it). What holds it up is the button as it was pressed, a shaky
// contact's 25 ms aside. The right stick points, and the left one if it was at rest as the wheel came up (else he goes on
// walking); with its key the mouse, or the corner view's keys one after the other. The weapon's button takes what is pointed at.
void wheelLook(PADStatus* p, bool muted, bool resumed) {
    WheelHand& w = s_wheelHand;
    const auto& set = settings::get();
    const u64 now = SDL_GetTicks();
    const u32 phys = !s_physValid ? 0 : p ? s_phys : s_physRead;
    const bool open = wheel::up();
    if (p) {
        const bool play = set.weaponWheel && !muted && gameOnScreen() && wheel::wanted();
        u32 bits = 0;
        if (s_dpadNow.wheel) {
            const int does[4] = {set.dpadUp == 2 || set.dpadUpShoulder == 2 ? 2 : 0, set.dpadDown, set.dpadLeft, set.dpadRight};
            for (int i = 0; i < 4; i++)
                if (does[i] == 2) bits |= phys & kPhysDpad[i];
        }
        if (play && set.buttonLayout == 0) bits |= s_clicks & padMasks()[size_t(settings::PadWheel)];
        if (bits) w.bits |= bits, w.offAt = 0;
        bool key = false;
        for (const int code : bound(settings::KbmWheel)) key |= code && !keyTaken(code, KbmWheel) && inputDown(code);
        if (key && !w.keyWas && play && !w.bits) w.key = true, w.x = w.y = 0;
        w.keyWas = key;
    }
    if (w.key) {
        bool key = false;
        for (const int code : bound(settings::KbmWheel)) key |= code && inputDown(code);
        w.key = key;
    }
    wheel::Hand h;
    h.gone = resumed || (w.bits && !s_physValid);
    if (w.bits && !(phys & w.bits)) {
        if (!w.offAt) w.offAt = now;
        if (now - w.offAt >= 25 || h.gone) w.bits = 0;
    } else {
        w.offAt = 0;
    }
    h.held = w.bits || w.key;
    // what points
    const auto axis = [](SDL_Gamepad* g, SDL_GamepadAxis a) { return float(SDL_GetGamepadAxis(g, a)) / 32767.f; };
    float rx = 0, ry = 0, lx = 0, ly = 0;
    if (SDL_Gamepad* g = s_physValid ? port1Pad() : nullptr; g && (h.held || w.sticks)) {
        rx = axis(g, SDL_GAMEPAD_AXIS_RIGHTX), ry = -axis(g, SDL_GAMEPAD_AXIS_RIGHTY);
        lx = axis(g, SDL_GAMEPAD_AXIS_LEFTX), ly = -axis(g, SDL_GAMEPAD_AXIS_LEFTY);
    }
    const float right = std::hypot(rx, ry), left = std::hypot(lx, ly);
    if (!open && !w.sticks) w.left = left < 0.25f;
    const bool useLeft = w.left && left > right;
    if (w.key && !w.bits) {
        if (!p) {
            float dx = 0, dy = 0;
            SDL_GetRelativeMouseState(&dx, &dy);
            w.mouse(dx, dy);
        }
        h.pointer = true, h.x = w.x, h.y = w.y;
        const auto down = [](int action) { return inputDown(bound(action)[0]) || inputDown(bound(action)[1]); };
        const int step = int(down(KbmCamRight)) - int(down(KbmCamLeft));
        if (step != w.step) h.step = step;
        w.step = step;
    } else {
        h.x = useLeft ? lx : rx, h.y = useLeft ? ly : ry;
    }
    const auto weaponDown = [&] { return (phys & padMasks()[size_t(settings::PadWeapon)]) || inputDown(bound(KbmWeapon)[0]) || inputDown(bound(KbmWeapon)[1]); };
    if (p) {
        const bool weapon = weaponDown();
        if (open && weapon && !w.weapon) h.take = w.eats = true;
        if (!weapon) w.eats = false;
        w.weapon = weapon;
    }
    const bool sticks = wheel::hand(h);
    // ours until it is at rest for the game too
    if (sticks) w.sticks = true, w.freeAt = 0;
    else if (w.sticks) {
        if (!w.freeAt) w.freeAt = now;
        if (std::max(right, w.left ? left : 0.f) < 0.12f || now - w.freeAt > 300) w.sticks = false;
    }
    if (!p || p->err != PAD_ERR_NONE) return;
    if (w.sticks) {
        p->substickX = p->substickY = 0;
        if (w.left && left > 0) p->stickX = p->stickY = 0;
    }
    if (w.eats) p->button &= u16(~PAD_BUTTON_A);
}
}  // namespace

// (gx_frames.cpp wheelPicture) between two retraces: the controller as it is by now
void wheelNow() {
    if (!s_pads) return;
    if (JoystickAccess access; access) readPhysical();
    wheelLook(nullptr, false, false);
}

// (the Controls page) every button or key bound to cover is the camera mod's, or in the GameCube layout another's
bool coverTaken(bool pad) {
    if (pad) return padMasks()[size_t(settings::PadCover)] && !coverPadBits();
    const Inputs keys = bound(settings::KbmCover);
    return (keys[0] || keys[1]) && !coverHasKey(keys[0]) && !coverHasKey(keys[1]);
}

bool dpadTaken(int direction) { return (dpadBound() & kPhysDpad[direction & 3]) != 0; }

void codecPress() {
    if (s_pulse.frame < 0 && !vr::inPlay()) startPulse(PAD_BUTTON_START, PAD_BUTTON_A, "View: codec");  // (no codec in the VR Missions)
}

void pausePress() {
    if (s_pulse.frame < 0) startPulse(PAD_BUTTON_START, PAD_BUTTON_B, "pause");
}

bool kbmPromptsInUse() { return settings::get().keyboardLayout != 2 && s_kbmActive; }
bool padAvailable() { return s_physValid; }
CallSticks callSticks() { return {s_callSticks, (s_phys & kPhysL3) != 0, (s_phys & kPhysR3) != 0}; }
int kbmLayout() { return settings::get().keyboardLayout == 1 ? 1 : 0; }

// --- the keyboard's bindings, for the menu and the prompts ---------------------------------------
using settings::kKbmActionCount;
const char* kbmActionLabel(int action) {
    static const char* const kLabels[kKbmActionCount] = {"Move up",
                                                         "Move down",
                                                         "Move left",
                                                         "Move right",
                                                         "Walk (hold with moving)",
                                                         "Crawl",
                                                         "Punch",
                                                         "Action",
                                                         "Weapon (hold to aim, let go to fire)",
                                                         "First person view (hold)",
                                                         "Items: switch / window (hold)",
                                                         "Weapons: switch / window (hold)",
                                                         "Pause",
                                                         "Codec",
                                                         "Lower the weapon",
                                                         "Corner view up",
                                                         "Corner view down",
                                                         "Corner view left",
                                                         "Corner view right",
                                                         "Cover (with the mod's cameras)",
                                                         "Weapon wheel (hold)"};
    return action >= 0 && action < kKbmActionCount ? kLabels[action] : "";
}

std::vector<int> kbmInputs(int action) {
    std::vector<int> v;
    if (action < 0 || action >= kKbmActionCount) return v;
    for (int c : bound(action))
        if (c) v.push_back(c);
    return v;
}

std::string kbmInputName(int code) { return inputName(code); }

// a key's or button's name for the menu: upper case, short
std::string kbmInputLabel(int code) {
    switch (code) {
    case kMouseLeft: return "LEFT CLICK";
    case kMouseRight: return "RIGHT CLICK";
    case kMouseMiddle: return "WHEEL CLICK";
    case kMouseX1: return "MOUSE 4";
    case kMouseX2: return "MOUSE 5";
    }
    std::string n = inputName(code);
    for (char& c : n) c = char(toupper(static_cast<unsigned char>(c)));
    return n;
}

// (a key or button bound here leaves the other actions that had it: one key, one action)
void kbmBind(int action, int code) {
    if (action < 0 || action >= kKbmActionCount) return;
    auto& binds = settings::get().kbmBinds;
    if (code && settings::get().keyboardLayout != 2)  // (in the GameCube keys layout only cover is bound here)
        for (int i = 0; i < kKbmActionCount; i++) {
            if (i == action) continue;
            const Inputs had = bound(i);
            if (had[0] != code && had[1] != code) continue;
            std::string rest;
            for (int c : had)
                if (c && c != code) rest += (rest.empty() ? "" : ", ") + inputName(c);
            binds[size_t(i)] = rest.empty() ? std::string("none") : rest;
            logf("input", "keyboard: %s no longer on %s", kbmActionLabel(i), inputName(code).c_str());
        }
    binds[size_t(action)] = code ? inputName(code) : std::string("none");
    logf("input", "keyboard: %s -> %s", kbmActionLabel(action), code ? binds[size_t(action)].c_str() : "nothing");
}

void kbmResetBindings() {
    for (auto& b : settings::get().kbmBinds) b.clear();
    logf("input", "keyboard: the layout's keys again");
}

bool kbmCustomized() {
    for (const auto& b : settings::get().kbmBinds)
        if (!b.empty()) return true;
    return false;
}

bool mgs2LayoutInUse() { return settings::get().buttonLayout == 0 && s_physValid; }

// --- the controller's actions (MGS2 layout), for the menu and the hotkeys -----------------------
const char* padInputName(int button) {
    if (button == kPadLeftTrigger) return "lefttrigger";
    if (button == kPadRightTrigger) return "righttrigger";
    const bool known = button >= 0 && button < SDL_GAMEPAD_BUTTON_COUNT;
    const char* name = known ? SDL_GetGamepadStringForButton(SDL_GamepadButton(button)) : nullptr;
    return name ? name : "";
}

const char* padActionLabel(int action) {
    static const char* const kLabels[settings::kPadActionCount] = {
        "Weapon (hold to aim)",           "Punch", "Crawl", "Action", "First person view (hold)",
        "Move with the weapon up (hold)", "Pause", "Codec", "Aim (hold)",
        "Items (hold: window)",           "Weapons (hold: window)", "Cover (with the mod's cameras)",
        "Weapon wheel (hold)"};
    return action >= 0 && action < settings::kPadActionCount ? kLabels[action] : "";
}

std::vector<int> padButtons(int action) {
    std::vector<int> v;
    const u32 m = padMask(action);
    for (int b = 0; b < kPadInputCount; b++)
        if (m & (1u << b)) v.push_back(b);
    return v;
}

u32 padActionButtons() {
    if (settings::get().buttonLayout != 0) return 0;
    u32 m = 0;
    // (View for the codec is a tap gfx/menu.cpp plays: it stays the hotkeys' modifier, Back + RB saving
    // without sending RB's action)
    const auto masks = padMap().masks;
    for (int i = 0; i < settings::kPadActionCount; ++i)
        m |= masks[size_t(i)] & (i == settings::PadCodec ? ~kPhysBack : ~0u);
    return m;
}

void heldInputs(HeldInputs& out) {
    out = {};
    if (!s_kbmActive && s_physValid) {
        out.pad = true;
        out.buttons = s_physRead;
        std::copy(std::begin(s_travel), std::end(s_travel), out.travel);
        const PADStatus& p = s_lastPads[0];
        out.stick[0] = float(p.stickX) / 127.f, out.stick[1] = float(p.stickY) / 127.f;
        out.stick[2] = float(p.substickX) / 127.f, out.stick[3] = float(p.substickY) / 127.f;
        return;
    }
    if (!s_kbmActive) return;
    const bool* keys = SDL_GetKeyboardState(nullptr);
    const SDL_MouseButtonFlags mouse = SDL_GetMouseState(nullptr, nullptr);
    std::vector<int> seen;
    for (int a = 0; a < settings::kKbmActionCount; a++)
        for (const int code : kbmInputs(a)) {
            static constexpr std::pair<int, int> kMouse[] = {
                {-1, SDL_BUTTON_LEFT}, {-2, SDL_BUTTON_RIGHT}, {-3, SDL_BUTTON_MIDDLE}, {-6, SDL_BUTTON_X1}, {-7, SDL_BUTTON_X2}};
            bool down = code > 0 && keys && keys[code];
            for (const auto& [id, button] : kMouse) down |= code == id && (mouse & SDL_BUTTON_MASK(button));
            if (!down || std::find(seen.begin(), seen.end(), code) != seen.end()) continue;
            seen.push_back(code);
            out.keys.push_back(kbmInputLabel(code));
        }
}

bool padCodecOnView() { return settings::get().buttonLayout == 0 && (padMask(settings::PadCodec) & kPhysBack); }

// (a button bound here leaves the other actions that had it: one button, one action - but for the pair that goes by the
// weapon raised or not: moving with it up, cover)
void padBind(int action, int button) {
    if (action < 0 || action >= settings::kPadActionCount) return;
    auto& binds = settings::get().padBinds;
    const auto nameOf = [](u32 m) {
        std::string s;
        for (int b = 0; b < kPadInputCount; b++)
            if (m & (1u << b)) s += (s.empty() ? "" : ",") + std::string(padInputName(b));
        return s.empty() ? std::string("none") : s;
    };
    const u32 bit = *padInputName(button) ? 1u << button : 0;
    const auto m = padMap().masks;
    if (bit && settings::get().buttonLayout == 0)  // (in the GameCube layout only cover is bound here)
        for (int i = 0; i < settings::kPadActionCount; i++)
            if (i != action && (m[size_t(i)] & bit) &&
                !((i == settings::PadCover && action == settings::PadAimMove) ||
                  (i == settings::PadAimMove && action == settings::PadCover))) {
                binds[size_t(i)] = nameOf(m[size_t(i)] & ~bit);
                logf("input", "controller: %s no longer on %s", padActionLabel(i), padInputName(button));
            }
    binds[size_t(action)] = nameOf(bit);
    logf("input", "controller: %s -> %s", padActionLabel(action), binds[size_t(action)].c_str());
}

void padResetBindings() {
    for (auto& b : settings::get().padBinds) b.clear();
    logf("input", "controller: the MGS2 layout's buttons again");
}

bool padCustomized() {
    for (const auto& b : settings::get().padBinds)
        if (!b.empty()) return true;
    return false;
}

// Skip intro logos (hle_game.cpp) presses Start for the player while the intro plays: the game's
// own skip to the title. Port 1 counts as connected meanwhile (as for a scripted press).
static bool s_holdStart = false;
std::atomic<int> s_pageReq{0};  // (cardPageTake: -1 back a page, 1 on, 0 none)
void holdStartForGame(bool on) { s_holdStart = on; }
int cardPageTake() { return s_pageReq.exchange(0); }
// (the capture lasts 150 ms past the list's last update: a card screen gone without a word gives the keys back)
static std::atomic<u64> s_udCaptureAt{0};
static std::atomic<int> s_udReq{0};
void cardUdCapture(bool on) {
    if (on) s_udCaptureAt = SDL_GetTicks() | 1;
    else if (s_udCaptureAt.exchange(0)) s_udReq = 0;
}
static bool udCapturing() {
    const u64 at = s_udCaptureAt.load();
    return at && SDL_GetTicks() - at < 150;
}
int cardUdTake() { return s_udReq.exchange(0); }

bool cameraModOn() { return cameraModBooted(); }
// one of the mod's cameras is on the screen (it drives in the story's stages alone, by their names: the VR Missions keep
// their own cameras)
bool cameraModActive() {
    return cameraModBooted() && cameraPicked() != kCameraGame && !cameraModLent() && !vr::inPlay();
}

// Quick-change state only needs to distinguish a tap from a sustained press.
class TriggerQuickState {
    static constexpr int tapPolls = 12;
    static constexpr u8 pulled = 30;
    u8 held_[2]{};

    void updateSide(u16& buttons, u8& analog, u16 bit, u8& held) {
        const bool click = (buttons & bit) != 0;
        if (!click && analog < pulled) {
            held = 0;
            return;
        }
        if (held <= tapPolls) ++held;
        if (held > tapPolls) {
            buttons |= bit;
        } else if (click) {
            buttons &= u16(~bit);
            analog = std::max<u8>(analog, 200);
        }
    }

public:
    void update(PADStatus& pad, bool quick, bool wall) {
        if (quick) {
            updateSide(pad.button, pad.triggerLeft, PAD_TRIGGER_L, held_[0]);
            updateSide(pad.button, pad.triggerRight, PAD_TRIGGER_R, held_[1]);
            return;
        }
        held_[0] = held_[1] = 0;
        if (wall) {
            if (pad.triggerLeft >= 100) pad.button |= PAD_TRIGGER_L;
            if (pad.triggerRight >= 100) pad.button |= PAD_TRIGGER_R;
        }
    }
};

// Keep the menu's confirmation input independent of the controller polling pipeline.
enum class CardAction : int { None, Open, Choice, Accept, Cancel, Duplicate };

struct CardInputResult {
    CardAction action;
    bool suppress;
};

class CardConfirmationInput {
    u16 previous_ = 0;
    bool deleteDown_ = false, insertDown_ = false, suppressed_ = false;

public:
    template <class CanDelete, class CanDuplicate>
    CardInputResult update(u16 buttons, bool keyDelete, bool keyInsert, bool menu, int modal, CanDelete&& canDelete,
                           CanDuplicate&& canDuplicate) {
        const u16 edge = buttons & ~previous_;
        const bool openEdge = (edge & PAD_BUTTON_X) || (keyDelete && !deleteDown_);
        const bool duplicateEdge = (edge & PAD_BUTTON_Y) || (keyInsert && !insertDown_);
        CardAction action = CardAction::None;
        if (menu) {
            if (modal) action = CardAction::Cancel;
        } else if (modal) {
            suppressed_ = true;
            if (edge & PAD_BUTTON_B) action = CardAction::Cancel;
            else if (edge & PAD_BUTTON_A) action = CardAction::Accept;
            else if (edge & (PAD_BUTTON_LEFT | PAD_BUTTON_RIGHT)) action = CardAction::Choice;
        } else if (canDelete() && openEdge) {
            action = CardAction::Open;
            suppressed_ = true;
        } else if (canDuplicate() && duplicateEdge) {
            action = CardAction::Duplicate;
            suppressed_ = true;
        }
        previous_ = buttons;
        deleteDown_ = keyDelete;
        insertDown_ = keyInsert;
        const bool suppress = suppressed_;
        if (suppress && !modal && !buttons && !keyDelete && !keyInsert) suppressed_ = false;
        return {action, suppress};
    }
};

static void neutraliseCardPad(PADStatus& pad) {
    pad.button = 0;
    pad.stickX = pad.stickY = pad.substickX = pad.substickY = 0;
    pad.triggerLeft = pad.triggerRight = 0;
}

// Translate host input to the SI register representation, with a per-port release gate.
class GuestPadOutput {
    bool held_[PAD_CHANMAX]{};

public:
    bool publish(int index, int player, bool menu, const PADStatus& host, PadState& guest) {
        constexpr u16 gameButtons = 0x1f7f;
        constexpr u16 origin = 0x0080;
        if (menu) held_[index] = true;
        else if (held_[index] && (host.err != PAD_ERR_NONE || !(host.button & gameButtons))) held_[index] = false;

        const bool idle = held_[index];
        const bool present = host.err != PAD_ERR_NO_CONTROLLER;
        if (!present || idle) {
            // Keep the player's chosen port connected even without a physical controller.
            guest.connected = index == player || (idle && present);
            guest.buttons = origin;
            guest.stickX = guest.stickY = guest.substickX = guest.substickY = 0x80;
            guest.triggerL = guest.triggerR = 0;
        } else {
            guest.connected = true;
            guest.buttons = u16((host.button & gameButtons) | origin);
            guest.stickX = u8(host.stickX + 128);
            guest.stickY = u8(host.stickY + 128);
            guest.substickX = u8(host.substickX + 128);
            guest.substickY = u8(host.substickY + 128);
            guest.triggerL = host.triggerLeft;
            guest.triggerR = host.triggerRight;
        }
        return idle;
    }
};

static void shapePadSample(PADStatus (&pads)[PAD_CHANMAX], bool flipY) {
    for (int i = 0; i < PAD_CHANMAX; ++i) {
        auto& pad = pads[i];
        if (pad.err != PAD_ERR_NONE) continue;
        mainStickToGame(float(pad.stickX) / 127.f, float(pad.stickY) / 127.f, pad.stickX, pad.stickY);
        if (flipY && i == 0) pad.stickY = s8(std::clamp(-int(pad.stickY), -127, 127));
        cStickToGame(float(pad.substickX) / 127.f, float(pad.substickY) / 127.f, pad.substickX, pad.substickY);
        curvePort(pad, i);
    }
    s_port1Game = pads[0];
    s_port1Tb = tbNow();
}

static void sampleControllers(PADStatus (&pads)[PAD_CHANMAX], bool flipY) {
    if (!s_pads) {
        for (auto& pad : pads) pad.err = PAD_ERR_NO_CONTROLLER;
        return;
    }
    JoystickAccess access;
    if (!access) {
        memcpy(pads, s_lastPads, sizeof pads);
        shapePadSample(pads, flipY);
        gyro::apply(pads[0], false);
        return;
    }
    followActiveController();
    logPort1();
    setUpControllers();
    PADRead(pads);
    readPhysical();
    if (s_curveTriggers[0] && pads[0].err == PAD_ERR_NONE) {
        PADStatus measured = pads[0];
        curveTrigger(measured.triggerRight, measured.button & PAD_TRIGGER_R);
        triggerTest(measured);
    } else {
        triggerTest(pads[0]);
    }
    memcpy(s_lastPads, pads, sizeof pads);
    applyRumble();
    applyLightbar();
    shapePadSample(pads, flipY);
    stickTest(pads[0]);
    gyro::apply(pads[0], true);
}

// MGSTT_INPUT_FILE: laboratory commands, consumed by ordinal even if the file is rewritten.
class LiveCommandReader {
    size_t taken_ = 0;

public:
    template <class Emit>
    void read(FILE* file, Emit&& emit) {
        char line[128];
        size_t count = 0;
        while (fgets(line, sizeof line, file)) {
            if (++count <= taken_) continue;
            std::string command(line);
            const auto last = command.find_last_not_of("\n\r ");
            if (last == std::string::npos) continue;
            command.resize(last + 1);
            emit(count, command);
        }
        // Preserve the consumed ordinal on a read failure; never replay a command
        // that was already delivered before that failure.
        taken_ = ferror(file) ? std::max(taken_, count) : count;
    }
};

struct LiveCommand {
    enum Kind { Guest, Keyboard, Gamepad } kind = Guest;
    std::string name;
    double duration = 0;
    u32 after = 0;  // (a controller's button: so many retraces from now)
};

static LiveCommand decodeLiveCommand(const std::string& text) {
    LiveCommand result;
    if (text.rfind("KEY ", 0) == 0 || text.rfind("PAD ", 0) == 0) {
        result.kind = text[0] == 'K' ? LiveCommand::Keyboard : LiveCommand::Gamepad;
        result.duration = result.kind == LiveCommand::Keyboard ? 0.2 : 8.0;
        result.name = text.substr(4);
        if (const auto late = result.name.find('>'); late != std::string::npos) {
            result.after = u32(std::clamp(atoi(result.name.c_str() + late + 1), 0, 100000));
            result.name.resize(late);
        }
        const auto star = result.name.find('*');
        if (star != std::string::npos) {
            result.duration = atof(result.name.c_str() + star + 1);
            result.name.resize(star);
        }
    } else {
        result.name = text;
    }
    return result;
}

static bool virtualDeadline(u64 now, double duration, u64& deadline) {
    // Reject undefined floating-point to unsigned conversions and frame overflow.
    if (!std::isfinite(duration) || duration < 0 || duration >= 0x1p64) return false;
    const u64 frames = u64(duration);
    if (frames > ~u64(0) - now) return false;
    deadline = now + frames;
    return true;
}

// One deadline per button: overlapping holds extend the existing press rather
// than releasing it early. Only active buttons need to be visited on each tick.
class VirtualPresses {
    static_assert(SDL_GAMEPAD_BUTTON_COUNT <= 32);
    std::array<u64, SDL_GAMEPAD_BUTTON_COUNT> deadlines_{};
    u32 active_ = 0;

public:
    template <class Set>
    void press(SDL_GamepadButton button, u64 until, Set&& set) {
        const unsigned index = unsigned(button);
        if (index >= deadlines_.size()) return;
        const u32 bit = 1u << index;
        if (active_ & bit) deadlines_[index] = std::max(deadlines_[index], until);
        else {
            deadlines_[index] = until;
            active_ |= bit;
        }
        // Preserve the explicit SDL press even if the button was already held.
        set(button, true);
    }

    template <class Set>
    void expire(u64 now, Set&& set) {
        for (u32 pending = active_; pending; pending &= pending - 1) {
            const unsigned index = std::countr_zero(pending);
            if (now < deadlines_[index]) continue;
            active_ &= ~(1u << index);
            set(SDL_GamepadButton(index), false);
        }
    }
};

class LiveInputState {
    u64 checked_ = 0;
    LiveCommandReader reader_;
    VirtualPresses presses_;
    struct Later {
        u64 at, frames;
        SDL_GamepadButton button;
    };
    std::vector<Later> later_;
    SDL_Joystick* pad_ = nullptr;
    bool tried_ = false;

    // (MGSTT_VPAD=ps5: a DualSense's numbers in place of an Xbox controller's)
    void attach() {
        if (tried_ || !envFlag("MGSTT_VPAD")) return;
        tried_ = true;
        const bool sony = !strcmp(rt::envGet("MGSTT_VPAD"), "ps5");
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.vendor_id = sony ? 0x054C : 0x045E;
        desc.product_id = sony ? 0x0CE6 : 0x0B12;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = sony ? "Test virtual DualSense controller" : "Test virtual Xbox controller";
        const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
        pad_ = id ? SDL_OpenJoystick(id) : nullptr;
        for (const auto axis : {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER})
            setAxis(axis, 0.);  // (an axis at 0 would be a trigger half pulled)
        logf("input", "%s %u %s", desc.name, unsigned(id), pad_ ? "attached" : SDL_GetError());
    }
    void unplug() {
        if (!pad_) return;
        SDL_DetachVirtualJoystick(SDL_GetJoystickID(pad_));
        SDL_CloseJoystick(pad_);
        pad_ = nullptr;
        logf("input", "test virtual controller unplugged");
    }

    void setButton(SDL_GamepadButton button, bool down) {
        if (pad_) SDL_SetJoystickVirtualButton(pad_, button, down);
    }

    // a trigger's travel, 0 to 100, or a stick's axis, -100 to 100
    u64 axisUntil_[SDL_GAMEPAD_AXIS_COUNT] = {};
    void setAxis(SDL_GamepadAxis axis, double percent) {
        const bool trigger = axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
        const double at = std::clamp(percent, trigger ? 0. : -100., 100.) / 100.;
        if (pad_) SDL_SetJoystickVirtualAxis(pad_, axis, Sint16(std::lround(trigger ? at * 65535. - 32768. : at * 32767.)));
    }

    void dispatch(u64 now, size_t ordinal, const std::string& text) {
        logf("input", "live press %zu: %s at %llu", ordinal, text.c_str(), (unsigned long long)(now + 2));
        const auto cmd = decodeLiveCommand(text);
        switch (cmd.kind) {
        case LiveCommand::Keyboard: {
            KeyPress key = scriptKey(cmd.name);
            key.at = keyScriptTime() + 0.03, key.len = cmd.duration;
            if (key.code == int(SDL_SCANCODE_UNKNOWN)) logf("input", "MGSTT_INPUT_FILE: no key '%s'", cmd.name.c_str());
            else if (std::isfinite(cmd.duration) && cmd.duration >= 0) s_keyScript.push_back(key);
            else logf("input", "MGSTT_INPUT_FILE: invalid key duration");
            break;
        }
        case LiveCommand::Gamepad: {
            u64 until = 0;
            if (cmd.name == "unplug") {
                unplug();
                break;
            }
            if (cmd.name == "plug") {
                if (!pad_) tried_ = false;  // (attached at the next poll)
                break;
            }
            // (a trigger or a stick's axis: "lefttrigger", "rightx@-50" - percent of its travel -, back at rest after the duration)
            const auto at = cmd.name.find('@');
            if (const auto axis = SDL_GetGamepadAxisFromString(cmd.name.substr(0, at).c_str()); axis != SDL_GAMEPAD_AXIS_INVALID) {
                if (virtualDeadline(now, cmd.duration, until)) {
                    axisUntil_[axis] = until;
                    setAxis(axis, at == std::string::npos ? 100. : atof(cmd.name.c_str() + at + 1));
                }
                break;
            }
            const auto button = SDL_GetGamepadButtonFromString(cmd.name.c_str());
            if (!pad_ || button == SDL_GAMEPAD_BUTTON_INVALID)
                logf("input", "MGSTT_INPUT_FILE: no virtual controller button '%s'", cmd.name.c_str());
            else if (!virtualDeadline(now, cmd.duration, until))
                logf("input", "MGSTT_INPUT_FILE: invalid virtual controller duration");
            else if (cmd.after) later_.push_back({now + cmd.after, until - now, button});
            else presses_.press(button, until, [this](auto b, bool down) { setButton(b, down); });
            break;
        }
        case LiveCommand::Guest: parseScript((std::to_string(now + 2) + ":" + cmd.name).c_str()); break;
        }
    }

public:
    void poll(const char* path, u64 now) {
        attach();
        presses_.expire(now, [this](auto b, bool down) { setButton(b, down); });
        std::erase_if(later_, [&](const Later& press) {
            if (now < press.at) return false;
            presses_.press(press.button, now + press.frames, [this](auto b, bool down) { setButton(b, down); });
            return true;
        });
        for (int axis = 0; axis < SDL_GAMEPAD_AXIS_COUNT; axis++)
            if (axisUntil_[axis] && now >= axisUntil_[axis]) axisUntil_[axis] = 0, setAxis(SDL_GamepadAxis(axis), 0.);
        if (now < checked_ + 6) return;
        checked_ = now;
        std::unique_ptr<FILE, decltype(&fclose)> file(fopen(path, "rb"), &fclose);
        if (file)
            reader_.read(file.get(),
                         [this, now](size_t ordinal, const std::string& cmd) { dispatch(now, ordinal, cmd); });
    }
};

void poll() {
    if (!s_ready) return;
    s_vblank++;
    PADStatus st[PAD_CHANMAX] = {};
    // the sticks' deadzone and sensitivity (settings) and the triggers' travel, then gyro aiming
    // on port 1's main stick (its own scale: not through the thumb's deadzone and sensitivity)
    // Invert Y (settings invert_y): in first-person view the stick looks up when
    // pushed up; flipped there only (the crawl view, menus and walking keep up = up). Gyro aiming
    // has its own Invert setting.
    const bool flipY = settings::get().invertY && firstPersonAim();
    sampleControllers(st, flipY);
    static u32 pauses = 0;
    const bool resumed = gfx::pausesEnded() != pauses;  // (no poll ran while the port held the game)
    pauses = gfx::pausesEnded();
    sticksDecide(st[0], resumed);
    // the controller in use this poll (its buttons, a stick or a trigger pushed well out): the
    // prompts and the mouse follow whichever was used last (kbmApply)
    const bool padActive = s_physValid && st[0].err == PAD_ERR_NONE &&
                           (s_physRead || (st[0].button & 0x1F7F) || std::abs(int(st[0].stickX)) > 50 ||
                            std::abs(int(st[0].stickY)) > 50 || std::abs(int(st[0].substickX)) > 50 ||
                            std::abs(int(st[0].substickY)) > 50 || st[0].triggerLeft > 100 || st[0].triggerRight > 100);
    // a hotkey's modifier (Back) is down, or a hotkey just fired: its buttons are not the game's
    const bool muted = hotkeys::muteGame();
    if (muted)
        for (auto& e : st) {
            e.button = 0;
            e.triggerLeft = e.triggerRight = 0;
        }
    if (s_pads) dpadDecide(st[0], muted, resumed);
    if (s_pads) mgs2Layout(st[0], muted);
    if (s_pads) dpadApply(st[0], muted);
    if (s_pads) kbmApply(st[0], muted, padActive);
    if (s_pads) wheelLook(&st[0], muted, resumed);
    if (s_pads) lowerWeapon(st[0], muted);
    if (s_pads) cameraButtonPoll(muted);
    if (s_pads) cameraStyleKeys(st[0], muted);
    if (s_pads) coverKeys(st[0], muted);
    cameraStyleFamasAim(s_famasShoulder && !muted);
    s_famasShoulder = false;
    const bool pulsing = s_pulse.frame >= 3 && s_pulse.frame < 10;
    applyPulse(st[0]);
    if (s_layoutTestLog >= 0 || (s_layoutTestAt >= 0 && pulsing && s_pulse.frame == 6)) {
        logf("input", "layout test: %s -> the game's buttons %04X (in play %d, the 3D scene %d)",
             s_layoutTestLog >= 0 ? kLayoutTestNames[s_layoutTestLog] : "pulse", st[0].button, int(gameInPlay()),
             int(gfx::frameHadWorld()));
        s_layoutTestLog = -1;
    }
    gfx::touchApply(&st[0]);  // on-screen touch controls (other platform), with or without a controller
    u32 scripted = 0;
    // script times count 59.94 Hz retraces, whatever the retrace rate (settings fps; it also
    // changes while a cinematic is skipped)
    static double scriptTime = 0;
    scriptTime += (60000.0 / 1001.0) / viRate();
    const u64 t = u64(scriptTime);
    // MGSTT_INPUT_FILE=<file>: presses written into the file while the game
    // runs, one a line, "<BUTTON>[*frames]" with MGSTT_INPUT's names, each line taken once, from two retraces on - for a
    // test driver that waits for the game's own log events instead of guessing times (a start takes 4 to 165 s,
    // with the disc and the textures' drive). Read every 6 retraces; each line taken says so in the log.
    // Also "KEY <scancode name>[*seconds]" (a key of the keyboard, as MGSTT_KEY_SCRIPT's) and, with MGSTT_VPAD=1, "PAD <SDL
    // gamepad button name>[*retraces]" (start, back, a, b, x, y, leftshoulder, dpup, ...) pressed on a virtual Xbox
    // controller attached at the start - the path a real controller takes (port 1's controller, the MGS2 layout, the
    // prompts' icons and their keyboard / controller switch), with the test's real controllers off. "PAD rightx@-50*60": an
    // axis (percent of its travel); "PAD a*4>12": a button twelve retraces from now; "PAD unplug" and "PAD plug": the
    // controller gone and back.
    if (static const char* live = rt::envGet("MGSTT_INPUT_FILE"); live && *live) {
        static LiveInputState input;
        input.poll(live, t);
    }
    const auto sample = s_script.sample(t);
    scripted = sample.buttons;
    applyScriptSample(st[0], sample, flipY);
    // Quick change on trigger taps (setting trigger_quick): in play the triggers' click does not reach the
    // game, only the pull - a short pull quick-changes the item / weapon and a held one opens the window,
    // as a tap and a hold do in the Master Collection. Measured in the hangar (scripted, 6 retraces):
    // the pull alone (LT 200) took the stealth item off and on again with no window; the click alone and
    // pull + click (a digital trigger) only flashed the window. Leaning in first person (L / R) works the
    // same with the pull alone. Not in the codec or on the pause screen (theirs, unchanged).
    // Held past a tap (kTapPolls), the click goes through again: the pull alone opens the window only
    // after the game's own ~0.5 s, and a digital trigger (a Switch Pro Controller's ZL / ZR, the
    // keyboard's keys) is always the full pull, so every hold waited that long; with the
    // click the window opens at once, as before 1.1.0. A pull short of the click counts the same.
    // Up against a wall the click goes through at once: there the triggers peek around the wall's
    // corner, and the game peeks on the click only, never on the pull (measured at the
    // dock's first wall: the click alone peeks, the full pull alone does not).
    static TriggerQuickState triggerQuick;
    const bool quickEligible = settings::get().triggerQuick && st[0].err == PAD_ERR_NONE && inHand();
    const bool quick = quickEligible && !codecOpen() && !gamePaused() && !snakeAgainstWall();
    const bool wallPeek =
        !quick && settings::get().triggerQuick && st[0].err == PAD_ERR_NONE && inHand() && snakeAgainstWall();
    triggerQuick.update(st[0], quick, wallPeek);
    if (s_holdStart) {
        if (st[0].err != PAD_ERR_NONE) {
            st[0] = PADStatus{};
            st[0].err = PAD_ERR_NONE;
        }
        st[0].button |= PAD_BUTTON_START;
    }
    if (st[0].err == PAD_ERR_NONE)
        cameraKeepWay(st[0].stickX, st[0].stickY,
                      (st[0].button & (PAD_BUTTON_START | PAD_TRIGGER_L | PAD_TRIGGER_R | PAD_TRIGGER_Z)) || st[0].triggerLeft > 40 || st[0].triggerRight > 40);
    // START + A as the game gets it: the player's own codec (realtime_codec.cpp)
    {
        const bool startA = st[0].err == PAD_ERR_NONE &&
                            (st[0].button & (PAD_BUTTON_START | PAD_BUTTON_A)) == (PAD_BUTTON_START | PAD_BUTTON_A);
        if (realtimeCodecAnswers(startA)) st[0].button &= u16(~(PAD_BUTTON_START | PAD_BUTTON_A));
        else realtimeCodecPad(startA);
    }
    {  // What is held when a call's view switches (F8, L3 + R3) was pressed for the view it leaves: nothing of it reaches
        // the other until all is let go. (The same button is another of the game's in each: the one that holds the weapon
        // up cut the line's voice.) Only the ones the game had when it went to the original codec are still the game's if
        // they were never let go: the weapon stays up. MGSTT_CODEC_LIVE_HELD_GUARD=0: not kept back
        static const bool guard =
            !(rt::envGet("MGSTT_CODEC_LIVE_HELD_GUARD") && rt::envGet("MGSTT_CODEC_LIVE_HELD_GUARD")[0] == '0');
        static u32 seen = 0;
        static u64 since = 0;
        static bool hushed = false;
        static u16 games = 0, last = 0;  // the buttons the game had, and gets again; the last retrace's
        const u32 n = realtimeCodecToggleCount();
        if (guard && n != seen) {
            if (!realtimeCodecHudActive()) games = hushed ? 0 : last;
            else if (!hushed) games = 0;
            hushed = true, since = s_vblank;
        }
        seen = n;
        if (hushed && st[0].err == PAD_ERR_NONE) {
            if (!st[0].button && !(s_physValid && (s_physRead & ~(kPhysL3 | kPhysR3)))) hushed = false, games = 0;
            else if (!realtimeCodecHudActive() && codecShown()) st[0].button = 0;
            else if (s_vblank - since < 12) st[0].button = games;  // (until the buttons are the game's in play again)
            else st[0].button &= games;
        }
        last = st[0].button;
    }
    // a call bound for the game, before its lines run: no button reaches the codec (realtimeCodecHoldsInput)
    if (realtimeCodecHoldsInput() && st[0].err == PAD_ERR_NONE) {
        st[0].button = 0;
        st[0].triggerLeft = st[0].triggerRight = 0;
    }
    // The memory card list's pages (hle_game.cpp: LB / RB
    // on the controller, Page Up / Page Down, the game's L / Z in test scripts - as presses, taken by cardPageTake
    {
        static bool prevBack = false, prevNext = false;
        const bool pad = st[0].err == PAD_ERR_NONE;
        const bool* ks = SDL_GetKeyboardState(nullptr);
        const bool back = (s_physValid && (s_phys & kPhysLb)) || (pad && (scripted & PAD_TRIGGER_L)) ||
                          (ks && ks[SDL_SCANCODE_PAGEUP]);
        const bool next = (s_physValid && (s_phys & kPhysRb)) || (pad && (scripted & PAD_TRIGGER_Z)) ||
                          (ks && ks[SDL_SCANCODE_PAGEDOWN]);
        if (back && !prevBack) s_pageReq = -1;
        if (next && !prevNext) s_pageReq = 1;
        prevBack = back, prevNext = next;
    }
    // test deletion prompt: keep native input from moving or loading the row while confirming.
    {
        static CardConfirmationInput confirmation;
        const u16 buttons = st[0].err == PAD_ERR_NONE ? st[0].button : 0;
        const bool* keys = SDL_GetKeyboardState(nullptr);
        const bool keyDelete = !envFlag("MGSTT_BACKGROUND") && keys && keys[SDL_SCANCODE_DELETE];
        const bool keyInsert = !envFlag("MGSTT_BACKGROUND") && keys && keys[SDL_SCANCODE_INSERT];
        const int modal = cardDeletePrompt();
        const auto result = confirmation.update(buttons, keyDelete, keyInsert, gfx::menuOpen(), modal,
                                                cardDeleteAvailable, cardDuplicateAvailable);
        if (result.action != CardAction::None) cardDeleteRequest(int(result.action));
        if (result.suppress) {
            neutraliseCardPad(st[0]);
            s_pageReq = 0;
            s_udReq = 0;
        }
    }
    // A is not the game's while the save list is still being set up (hle_game.cpp:
    // the ready-page hold): a save is never chosen from a page not on screen yet
    if (cardPageHeld() && st[0].err == PAD_ERR_NONE) st[0].button &= u16(~PAD_BUTTON_A);
    // Ten a page: the list's up / down (the D-pad, the stick, the arrows) are
    // ours while it is up - a press, then repeated (380 ms, then every 110 ms) - and the game sees none of them
    {
        static int prevUd = 0;
        static u64 repAt = 0;
        int ud = 0;
        if (udCapturing() && st[0].err == PAD_ERR_NONE) {
            const bool up = (st[0].button & PAD_BUTTON_UP) || st[0].stickY > 64;
            const bool down = (st[0].button & PAD_BUTTON_DOWN) || st[0].stickY < -64;
            ud = up && !down ? -1 : down && !up ? 1 : 0;
            st[0].button &= u16(~(PAD_BUTTON_UP | PAD_BUTTON_DOWN));
            st[0].stickY = 0;
        }
        const u64 now = SDL_GetTicks();
        if (ud && ud != prevUd) {
            s_udReq = ud;
            repAt = now + 380;
        } else if (ud && now >= repAt) {
            s_udReq = ud;
            repAt = now + 110;
        }
        prevUd = ud;
    }
    titleExitPad(st[0].button, st[0].stickY);
    if (st[0].err == PAD_ERR_NONE || sceneLibState() != LibState::Off) {  // (the DEMO THEATER's cards)
        if (sceneLibState() != LibState::Off) st[0].err = PAD_ERR_NONE;
        sceneLibPad(st[0].button);
    }
    // The controller port (settings controller_port, GAME > GAMEPLAY): the player's controller and
    // keyboard reach the game on that port and port 1 is left empty. Psycho Mantis reads the mind of
    // a player on port 1; the game's own hint is to plug the controller into port 2.
    const int port = playerPort();
    static int lastPort = 0;
    if (port != lastPort) {
        logf("input", "the controller is on port %d for the game%s", port + 1, port ? " (port 1 empty)" : "");
        for (auto& w : s_rumbleWant) w = 0;  // (a motor left running stops)
        lastPort = port;
    }
    if (port > 0) {
        st[port] = st[0];
        st[0] = PADStatus{};
        st[0].err = PAD_ERR_NO_CONTROLLER;
    }
    // MGSTT_PAD_CHANGES=1: what port 1 gets each time its buttons, or a trigger's pull past the game's rest, change
    if (static const bool changes = envFlag("MGSTT_PAD_CHANGES"); changes) {
        static u32 last = ~0u;
        const u32 now =
            st[0].button | (st[0].triggerLeft > 30 ? 0x10000u : 0u) | (st[0].triggerRight > 30 ? 0x20000u : 0u);
        if (now != last)
            logf("pad", "retrace %llu: buttons %04X triggers %u,%u (controller %08X)", (unsigned long long)s_vblank,
                 unsigned(st[0].button), st[0].triggerLeft, st[0].triggerRight, s_physValid ? s_phys : 0u);
        last = now;
    }
    static const bool padLog = envFlag("MGSTT_PAD_LOG");
    if (padLog && s_vblank % 30 == 0) {
        for (int i = 0; i < 2; i++) {
            const auto src = s_pads ? aurora::pad::port_controller(u32(i)) : 0;
            logf("pad", "port %d: err %d buttons %04X stick %d,%d c %d,%d triggers %u,%u controller %llu", i, st[i].err,
                 st[i].button, st[i].stickX, st[i].stickY, st[i].substickX, st[i].substickY, st[i].triggerLeft,
                 st[i].triggerRight, (unsigned long long)src);
        }
    }
    const bool menu = gfx::menuOpen() || gfx::discChangeVideoActive();  // (nothing skips the disc change's animation)
    // After the menu closes, a controller stays idle until its buttons are let go: B (which
    // closes the menu) or A must not reach the game as a press.
    static GuestPadOutput output;
    for (int i = 0; i < PAD_CHANMAX; ++i) {
        const bool idle = output.publish(i, port, menu, st[i], padState(i));
        if (i == 0) s_heldFromMenu0 = idle;
    }
}

// a key an automated run holds (hotkeys.cpp: the save state keys)
bool scriptedKey(int scancode) { return scriptKeyHeld(scancode); }

}  // namespace rt::input
