// Controllers: Aurora reads gamepads (SDL3, GameCube adapters) and the keyboard; the result
// feeds the SI model (hw/hw.cpp), which answers the game's own controller polling.
#include "input_internal.h"

namespace aurora::pad {
void set_keyboard_enabled(uint32_t port, bool enabled);  // (Aurora patch 0059: lib/input/profiles.cpp)

}  // namespace aurora::pad

namespace rt::input {
bool s_ready = false;
namespace {
// script names SUP / SDOWN / SLEFT / SRIGHT: the main stick pushed fully that way; CUP / CDOWN /
// CLEFT / CRIGHT: the C-stick; LT<n> / RT<n>: the left / right trigger's analog value n (0-255)
// without the digital L / R press
constexpr u32 kStickUp = 1u << 16, kStickDown = 1u << 17, kStickLeft = 1u << 18, kStickRight = 1u << 19;
constexpr u32 kCUp = 1u << 22, kCDown = 1u << 23, kCLeft = 1u << 24, kCRight = 1u << 25;

}  // namespace

PressSchedule s_script;
u64 s_vblank = 0;
namespace {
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

}  // namespace

void parseScript(const char* s) {
    readPresses(s, [](Press press) { s_script.add(press); });
    logf("input", "%zu scripted presses", s_script.total());
}

void applyScriptSample(PADStatus& pad, ScriptSample sample, StickFlip flip) {
    if (!sample.buttons) return;
    pad.err = PAD_ERR_NONE;
    pad.button |= u16(sample.buttons);
    if (sample.buttons & kTrigL) pad.triggerLeft = sample.left;
    if (sample.buttons & kTrigR) pad.triggerRight = sample.right;

    // A scripted stick stands for a thumb on it; preserve the original direction precedence.
    const s8 up = flip.y ? -127 : 127, right = flip.x ? -127 : 127;
    if (sample.buttons & kStickUp) pad.stickY = up;
    if (sample.buttons & kStickDown) pad.stickY = -up;
    if (sample.buttons & kStickLeft) pad.stickX = -right;
    if (sample.buttons & kStickRight) pad.stickX = right;
    if (sample.buttons & kCUp) pad.substickY = 127;
    if (sample.buttons & kCDown) pad.substickY = -127;
    if (sample.buttons & kCLeft) pad.substickX = -127;
    if (sample.buttons & kCRight) pad.substickX = 127;
}
namespace {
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

}  // namespace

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
namespace {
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

}  // namespace

PADStatus s_lastPads[PAD_CHANMAX] = {};  // what PADRead gave last (reused while a scan runs)
u32 s_rumbleWant[PAD_CHANMAX] = {}, s_rumbleSent[PAD_CHANMAX] = {};
namespace {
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

}  // namespace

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
    const u64 from = tbNow();
    bool any = false;
    for (u32 i = 0; i < PAD_CHANMAX; i++)
        if (s_rumbleWant[i] != s_rumbleSent[i]) {
            s_rumbleSent[i] = s_rumbleWant[i];
            onSystemStack([&] { PADControlMotor(i, s_rumbleWant[i]); });
            if (i == 0) rumbleFreeControllers(s_rumbleWant[i]);
            any = true;
        }
    // (said in the log a few times: a controller that keeps the game waiting shows in a player's report)
    static int lines = 0;
    if (const u64 took = tbNow() - from; any && took > kTbClock / 500 && lines < 8)
        lines++, logf("input", "rumble: the controller took %.1f ms of the picture", double(took) * 1e3 / kTbClock);
}
namespace {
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

}  // namespace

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
namespace {
bool s_port1PlayStation = false;  // port 1's controller is a PlayStation one (button prompts)

}  // namespace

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
namespace {
std::vector<aurora::input::SourceId> s_setUp;  // controllers set up this session

}  // namespace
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

// the two tests below start `seconds` (their variable's value) after the first poll; without one they are off
class TestClock {
public:
    explicit TestClock(const char* variable) {
        if (const char* seconds = rt::envGet(variable)) m_start = atof(seconds);
    }
    bool on() const { return m_start >= 0; }
    double now() const {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_first).count() - m_start;
    }

private:
    double m_start = -1.0;
    std::chrono::steady_clock::time_point m_first = std::chrono::steady_clock::now();
};
// a virtual gamepad for them; none: said in the log
SDL_Joystick* testPad(const char* test) {
    const std::string name = std::string("MGSTT ") + test + " pad";
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = name.c_str();
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    SDL_Joystick* joy = id ? SDL_OpenJoystick(id) : nullptr;
    logf("input", "%s: virtual gamepad %s", test, joy ? "attached" : SDL_GetError());
    return joy;
}

// MGSTT_TRIGGER_TEST=<seconds> (automated runs, with MGSTT_BG_PADS=1): a virtual gamepad takes port 1
// with a full right trigger, then holds it at several depths and logs what port 1 gets; then
// the right trigger's click is bound at half travel (a rebind from before 1.1) and set up again:
// at 60% the click must stay off.
void triggerTest(const PADStatus& p1) {  // JoystickAccess held
    static const TestClock clock("MGSTT_TRIGGER_TEST");
    if (!clock.on()) return;
    const double t = clock.now();
    static SDL_Joystick* joy = nullptr;
    static int step = -1;
    constexpr int kSteps = 14, kRebind = 9;
    if (t < 0 || step >= kSteps) return;
    if (!joy) {
        joy = testPad("trigger test");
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
    static const TestClock clock("MGSTT_STICK_TEST");
    if (!clock.on()) return;
    const double t = clock.now();
    static SDL_Joystick* joy = nullptr;
    static int step = -1;
    static const float kDefl[] = {0.f, 0.2f, 0.35f, 0.5f, 0.65f, 0.8f, 0.9f, 1.f, 0.f};
    constexpr int kN = int(std::size(kDefl));
    if (step >= kN) return;
    if (!joy) {
        joy = testPad("stick test");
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
int playerPort() { return std::clamp(settings::get().controllerPort, 1, 4) - 1; }

void rumble(int chan, u32 cmd) {
    if (!s_pads || chan < 0 || chan > 3) return;
    if (const int port = playerPort(); port > 0) {
        if (chan == 0) return;
        if (chan == port) chan = 0;
    }
    s_rumbleWant[chan] = cmd;
    if (JoystickAccess joy; joy) applyRumble();  // else at the next poll
}

PADStatus s_port1Game{};  // port 1 as the last poll shaped it (the trigger meter)
u64 s_port1Tb = 0;

void curvePort(PADStatus& e, int i) {
    if (!s_curveTriggers[i]) return;
    curveTrigger(e.triggerLeft, e.button & PAD_TRIGGER_L);
    curveTrigger(e.triggerRight, e.button & PAD_TRIGGER_R);
}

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

}  // namespace rt::input
