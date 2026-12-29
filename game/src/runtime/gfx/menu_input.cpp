// The settings menu: navigation and control remapping.
#include "menu_internal.h"

// --- navigation: controllers and keyboard ------------------------------------------------
namespace rt::gfx {
namespace menu_impl {

NavKey s_navKey[NavCount];
bool s_nav[NavCount];    // this frame: pressed (or repeated, for directions)
bool s_padPress[NavCount] = {};  // this frame's controller presses, also while they are not for navigating (typing)
bool s_navFresh = true;  // just opened: buttons already held are not presses
bool s_usingPad = false; // the last input came from a controller (button hints)
// that controller's type (the hints name a PlayStation controller's buttons): the last one
// pressed since the menu opened, else port 1's
SDL_GamepadType s_padType = SDL_GAMEPAD_TYPE_UNKNOWN;
bool s_padPsPressed = false;
const char* padName(const char* xbox, const char* ps) { return input::isPlayStation(s_padType) ? ps : xbox; }
const char* padBackName(bool upper) {  // the Back button's name on the controller
    return s_padType == SDL_GAMEPAD_TYPE_PS5   ? (upper ? lang::t("CREATE") : lang::t("Create"))
           : s_padType == SDL_GAMEPAD_TYPE_PS4 ? (upper ? lang::t("SHARE") : lang::t("Share"))
           : s_padType == SDL_GAMEPAD_TYPE_PS3 ? (upper ? lang::t("SELECT") : lang::t("Select"))
                                               : (upper ? lang::t("BACK") : lang::t("Back"));
}
const char* padStartName() {
    return padName(lang::t("START"), s_padType == SDL_GAMEPAD_TYPE_PS3 ? lang::t("START") : lang::t("OPTIONS"));
}
std::string padButtonLabel(int b) {
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return padName("A", "CROSS");
    case SDL_GAMEPAD_BUTTON_EAST: return padName("B", "CIRCLE");
    case SDL_GAMEPAD_BUTTON_WEST: return padName("X", "SQUARE");
    case SDL_GAMEPAD_BUTTON_NORTH: return padName("Y", "TRIANGLE");
    case SDL_GAMEPAD_BUTTON_BACK: return padBackName();
    case SDL_GAMEPAD_BUTTON_GUIDE: return padName("GUIDE", "PS");
    case SDL_GAMEPAD_BUTTON_START: return padStartName();
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "L3";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "R3";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return padName("LB", "L1");
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return padName("RB", "R1");
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return lang::t("D-PAD UP");
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return lang::t("D-PAD DOWN");
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return lang::t("D-PAD LEFT");
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return lang::t("D-PAD RIGHT");
    case SDL_GAMEPAD_BUTTON_MISC1: return padName("SHARE", "MIC");
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1: return "P1";
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1: return "P3";
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2: return "P2";
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2: return "P4";
    case SDL_GAMEPAD_BUTTON_TOUCHPAD: return "TOUCHPAD";
    case input::kPadLeftTrigger: return padName("LT", "L2");
    case input::kPadRightTrigger: return padName("RT", "R2");
    default: {
        std::string n = SDL_GetGamepadStringForButton(SDL_GamepadButton(b))
                            ? SDL_GetGamepadStringForButton(SDL_GamepadButton(b))
                            : "?";
        for (char& c : n) c = char(toupper(static_cast<unsigned char>(c)));
        return n;
    }
    }
}
// this frame's press is a new one, not the repeat of a held direction: ON / OFF switches take
// only these (a held d-pad / stick / arrow key repeats every 0.09 s, and on a switch row it
// flipped the setting back and forth: fast_disc 22 times in 1.4 s)
bool s_navFirst[NavCount];

void readPads(bool held[NavCount]) {
    static bool last[NavCount] = {};  // while the input thread updates the controllers (a device scan)
    input::JoystickAccess joy;
    if (!joy) {
        for (int k = 0; k < NavCount; k++) held[k] |= last[k];
        return;
    }
    struct Keep {  // what this read found, for the frames a scan blocks reading
        bool* held;
        ~Keep() { std::copy(held, held + NavCount, last); }
    } keep{held};
    int n = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&n);
    if (!ids) return;
    for (int i = 0; i < n; i++) {
        SDL_Gamepad* g = SDL_GetGamepadFromID(ids[i]);
        if (!g) continue;
        auto btn = [g](SDL_GamepadButton b) { return SDL_GetGamepadButton(g, b); };
        const int lx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX);
        const int ly = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY);
        constexpr int kDead = 16000;
        const bool vertical = std::abs(ly) >= std::abs(lx);  // only the stick's main direction
        bool mine[NavCount] = {};
        mine[NavUp] = btn(SDL_GAMEPAD_BUTTON_DPAD_UP) || (vertical && ly < -kDead);
        mine[NavDown] = btn(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || (vertical && ly > kDead);
        mine[NavLeft] = btn(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || (!vertical && lx < -kDead);
        mine[NavRight] = btn(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || (!vertical && lx > kDead);
        mine[NavAccept] = btn(SDL_GAMEPAD_BUTTON_SOUTH);
        mine[NavBack] = btn(SDL_GAMEPAD_BUTTON_EAST);
        mine[NavClear] = btn(SDL_GAMEPAD_BUTTON_WEST);
        mine[NavPrevTab] = btn(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        mine[NavNextTab] = btn(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
        mine[NavOther] = btn(SDL_GAMEPAD_BUTTON_NORTH);
        mine[NavStart] = btn(SDL_GAMEPAD_BUTTON_START);  // (the launcher: start the game)
        bool any = false;
        for (int k = 0; k < NavCount; k++) {
            held[k] |= mine[k];
            any |= mine[k];
        }
        if (any) {  // (button hints: this controller's names)
            s_padType = SDL_GetGamepadType(g);
            s_padPsPressed = true;
        }
    }
    SDL_free(ids);
    if (!s_padPsPressed) {  // nothing pressed since the menu opened: port 1's controller
        const auto src = aurora::pad::port_controller(0);
        SDL_Gamepad* g = src ? SDL_GetGamepadFromID(aurora::input::gamepad_for_source(src)) : nullptr;
        s_padType = g ? SDL_GetGamepadType(g) : SDL_GAMEPAD_TYPE_UNKNOWN;
    }
}

// this frame's presses; `enabled` false (a rebind in progress) still tracks what is held
void pollNav(bool enabled) {
    bool held[NavCount] = {};
    if (!automatedRun() || padTest() || rt::envGet("MGSTT_HOTKEY_TEST")) readPads(held);
    const double now = double(SDL_GetTicksNS()) * 1e-9;
    for (int k = 0; k < NavCount; k++) {
        NavKey& st = s_navKey[k];
        const bool repeats = k <= NavRight;
        bool fire = false, again = false;
        if (held[k] && !st.held) {
            fire = !s_navFresh;
            st.next = now + 0.40;
        } else if (held[k] && repeats && now >= st.next) {
            fire = !s_navFresh;
            again = true;
            st.next = now + 0.09;
        }
        st.held = held[k];
        s_padPress[k] = fire;
        s_nav[k] = fire && enabled;
        s_navFirst[k] = s_nav[k] && !again;
        if (s_nav[k]) s_usingPad = true;
    }
    s_navFresh = false;
    if (!enabled) return;
    // keyboard (ImGui does the key repeat)
    const bool shift = ImGui::GetIO().KeyShift;
    bool kb[NavCount] = {};
    kb[NavUp] = ImGui::IsKeyPressed(ImGuiKey_UpArrow, true);
    kb[NavDown] = ImGui::IsKeyPressed(ImGuiKey_DownArrow, true);
    kb[NavLeft] = ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true);
    kb[NavRight] = ImGui::IsKeyPressed(ImGuiKey_RightArrow, true);
    kb[NavAccept] = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
                    ImGui::IsKeyPressed(ImGuiKey_Space, false);
    kb[NavClear] = ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false);
    kb[NavOther] = ImGui::IsKeyPressed(ImGuiKey_V, false);
    kb[NavPrevTab] = ImGui::IsKeyPressed(ImGuiKey_Q, false) || (shift && ImGui::IsKeyPressed(ImGuiKey_Tab, false));
    kb[NavNextTab] = ImGui::IsKeyPressed(ImGuiKey_E, false) || (!shift && ImGui::IsKeyPressed(ImGuiKey_Tab, false));
    // (ImGui's repeats: pressed with repeat but not without it)
    const ImGuiKey dirKeys[] = {ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow};
    for (int k = 0; k < NavCount; k++)
        if (kb[k]) {
            s_nav[k] = true;
            if (k > NavRight || ImGui::IsKeyPressed(dirKeys[k], false)) s_navFirst[k] = true;
            s_usingPad = false;
        }
}

// A / Enter / Space still down (a rebind starts once it is released, or it would bind it)
bool acceptHeld() {
    return s_navKey[NavAccept].held || ImGui::IsKeyDown(ImGuiKey_Enter) || ImGui::IsKeyDown(ImGuiKey_KeypadEnter) ||
           ImGui::IsKeyDown(ImGuiKey_Space);
}

// --- control remapping ---------------------------------------------------------------------

std::vector<ControlRow> controlRows() {
    const auto& c = aurora::pad::controls();
    return {
        {"A", c.a, 0, 0},
        {"B", c.b, 0, 0},
        {"X", c.x, 0, 0},
        {"Y", c.y, 0, 0},
        {"Z", c.z, 0, 0},
        {lang::t("START"), c.start, 0, 0},
        {lang::t("L TRIGGER"), c.l, c.triggerL, 0},
        {lang::t("R TRIGGER"), c.r, c.triggerR, 0},
        {lang::t("D-PAD UP"), c.up, 0, 0},
        {lang::t("D-PAD DOWN"), c.down, 0, 0},
        {lang::t("D-PAD LEFT"), c.left, 0, 0},
        {lang::t("D-PAD RIGHT"), c.right, 0, 0},
        {lang::t("STICK UP"), c.leftY, 0, +1},
        {lang::t("STICK DOWN"), c.leftY, 0, -1},
        {lang::t("STICK LEFT"), c.leftX, 0, -1},
        {lang::t("STICK RIGHT"), c.leftX, 0, +1},
        {lang::t("C-STICK UP"), c.rightY, 0, +1},
        {lang::t("C-STICK DOWN"), c.rightY, 0, -1},
        {lang::t("C-STICK LEFT"), c.rightX, 0, -1},
        {lang::t("C-STICK RIGHT"), c.rightX, 0, +1},
    };
}

bool s_padDevice = false;  // controls page: false keyboard, true controller

aurora::pad::ProfileTarget profileTarget() {
    return s_padDevice ? aurora::pad::ProfileTarget::controller(aurora::pad::port_controller(0))
                       : aurora::pad::ProfileTarget::keyboard(0);
}
SDL_Gamepad* targetGamepad() {
    if (!s_padDevice) return nullptr;
    const auto src = aurora::pad::port_controller(0);
    return src ? SDL_GetGamepadFromID(aurora::input::gamepad_for_source(src)) : nullptr;
}

// which output sign a binding produces for an axis control (0: both)
int bindingSign(const aurora::binding::Binding& b) {
    using Dir = aurora::binding::PhysicalInput::GamepadAxis::Direction;
    if (const auto* ax = b.input.control.get_if<aurora::binding::PhysicalInput::GamepadAxis>()) {
        if (ax->direction == Dir::Full) return 0;
    }
    return b.scale < 0.f ? -1 : +1;
}

std::string bindingText(const ControlRow& row) {
    std::string out;
    SDL_Gamepad* pad = targetGamepad();
    for (const auto& b : aurora::pad::bindings_for_control(profileTarget(), row.control)) {
        if (row.sign != 0) {
            const int s = bindingSign(b);
            if (s != 0 && s != row.sign) continue;
        }
        if (!out.empty()) out += " / ";
        out += aurora::binding::input_label(b.input, pad);
    }
    return out.empty() ? std::string("-") : out;
}

// apply a captured input to a row
void bindRow(const ControlRow& row, const aurora::binding::PhysicalInput& in) {
    using namespace aurora::binding;
    using Dir = PhysicalInput::GamepadAxis::Direction;
    const auto target = profileTarget();
    if (row.sign == 0) {
        // L / R on a controller's trigger: its click (the digital L / R) at the profile's trigger
        // threshold, as Aurora binds it by default - the binding's own 0.5 clicked at half travel
        // (input.cpp setUpControllers mends older rebinds)
        Binding b{.input = in, .held = {}};
        const auto* ax = in.control.get_if<PhysicalInput::GamepadAxis>();
        if (row.second && ax &&
            (ax->axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || ax->axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
            const aurora::pad::Profile* prof = aurora::pad::profile(target);
            const aurora::pad::ProfileSettings s = prof ? prof->settings : aurora::pad::ProfileSettings{};
            b.threshold = row.control == aurora::pad::controls().l ? s.leftTriggerThreshold : s.rightTriggerThreshold;
        }
        aurora::pad::rebind(target, row.control, b);
        if (row.second) aurora::pad::rebind(target, row.second, in, aurora::pad::ConflictPolicy::Allow);
    } else {
        // keep the other direction's bindings (splitting a full axis into its other half)
        std::vector<Binding> list;
        for (auto b : aurora::pad::bindings_for_control(target, row.control)) {
            const int s = bindingSign(b);
            if (s == row.sign) continue;
            if (s == 0) {
                auto ax = *b.input.control.get_if<PhysicalInput::GamepadAxis>();
                const int other = -row.sign;
                ax.direction = float(other) * b.scale > 0.f ? Dir::Positive : Dir::Negative;
                b.input.control = ax;
                b.scale = float(other);
            }
            list.push_back(b);
        }
        Binding nb{.input = in, .target = row.control, .held = {}};
        nb.scale = float(row.sign);
        list.push_back(nb);
        aurora::pad::set_binding(target, row.control, std::move(list));
    }
    aurora::pad::save_profiles();
}

void clearRow(const ControlRow& row) {
    const auto target = profileTarget();
    std::vector<aurora::binding::Binding> keep;
    if (row.sign != 0)
        for (const auto& b : aurora::pad::bindings_for_control(target, row.control))
            if (bindingSign(b) == -row.sign) keep.push_back(b);
    aurora::pad::set_binding(target, row.control, std::move(keep));
    if (row.second) aurora::pad::set_binding(target, row.second, {});
    aurora::pad::save_profiles();
}

// capture in progress: the row, and the input once it arrives (from the event loop)
int s_captureRow = -1;
int s_pendingCapture = -1;  // chosen with A / Enter: starts once that is released
bool s_captured = false, s_captureCancel = false, s_captureRearm = false;
aurora::binding::PhysicalInput s_capturedInput;
u64 s_navBackTb = 0;  // keyboard/controller navigation resumes after a capture (not on its press)

void startCapture(int row) {
    s_captureRow = row;
    s_captured = s_captureCancel = false;
    aurora::binding::capture_next([](const aurora::binding::PhysicalInput& in) {
        using namespace aurora::binding;
        if (const auto* k = in.control.get_if<PhysicalInput::Key>()) {
            if (k->scancode == SDL_SCANCODE_ESCAPE || k->scancode == SDL_SCANCODE_F1) {
                s_captureCancel = true;
                return;
            }
        }
        if (const auto* g = in.control.get_if<PhysicalInput::GamepadButton>()) {
            if (g->button == SDL_GAMEPAD_BUTTON_BACK) {
                s_captureCancel = true;
                return;
            }
        }
        if (in.control.get_if<PhysicalInput::MouseButton>()) {  // a click elsewhere: cancel
            s_captureCancel = true;
            return;
        }
        // keys for the keyboard page, buttons and sticks for the controller page
        const bool isKey = in.control.get_if<PhysicalInput::Key>() != nullptr;
        if (isKey == s_padDevice) {
            s_captureRearm = true;
            return;
        }
        s_capturedInput = in;
        s_captured = true;
    });
}

void finishCapture(const std::vector<ControlRow>& rows) {
    if (s_captureRow >= 0 && s_captureRearm) {  // the other device's input: keep listening
        s_captureRearm = false;
        startCapture(s_captureRow);
        return;
    }
    if (s_captureRow < 0 || !(s_captured || s_captureCancel)) return;
    if (s_captured && s_captureRow < int(rows.size())) bindRow(rows[size_t(s_captureRow)], s_capturedInput);
    s_captureRow = -1;
    s_captured = s_captureCancel = false;
    s_navBackTb = tbNow() + kTbClock / 4;
}

// the keyboard's actions (Master Collection layouts, input.cpp): a key or mouse button each, captured
// through Aurora as the GameCube rows are; Esc (or F1) cancels
int s_kbmCaptureRow = -1, s_kbmPending = -1;
std::atomic<int> s_kbmCaptured{0};  // the input that arrived: a scancode, or a mouse button (< 0); INT_MIN cancel

void startKbmCapture(int action) {
    s_kbmCaptureRow = action;
    s_kbmCaptured = 0;
    aurora::binding::capture_next([](const aurora::binding::PhysicalInput& in) {
        using namespace aurora::binding;
        if (const auto* k = in.control.get_if<PhysicalInput::Key>()) {
            s_kbmCaptured =
                k->scancode == SDL_SCANCODE_ESCAPE || k->scancode == SDL_SCANCODE_F1 ? INT_MIN : int(k->scancode);
            return;
        }
        if (const auto* m = in.control.get_if<PhysicalInput::MouseButton>()) {
            switch (m->button) {
            case SDL_BUTTON_LEFT: s_kbmCaptured = -1; return;
            case SDL_BUTTON_RIGHT: s_kbmCaptured = -2; return;
            case SDL_BUTTON_MIDDLE: s_kbmCaptured = -3; return;
            case SDL_BUTTON_X1: s_kbmCaptured = -6; return;
            case SDL_BUTTON_X2: s_kbmCaptured = -7; return;
            }
        }
        s_kbmCaptured = INT_MIN;  // (a controller's button: cancel)
    });
}

// true when a key was bound (settings changed)
bool finishKbmCapture() {
    if (s_kbmCaptureRow < 0) return false;
    const int got = s_kbmCaptured.load();
    if (got == 0) return false;
    if (got != INT_MIN) input::kbmBind(s_kbmCaptureRow, got);
    s_kbmCaptureRow = -1;
    s_kbmCaptured = 0;
    s_navBackTb = tbNow() + kTbClock / 4;
    return got != INT_MIN;
}

// the controller's actions in the MGS2 layout (input.cpp): a button or a trigger each, read from port
// 1's controller while the row listens (not Aurora's capture, which also ends on a stick past half, and
// a button pressed before it listened again was lost); any button binds (View and Menu included: they
// are the codec's and the pause's), buttons already down when it starts count once let go; Esc, F1, a
// click or 8 s with none cancels. A trigger is taken from 60% of its travel and counts as let go below
// 30%, so one resting a little off its stop is neither taken nor waited for.
int s_padCaptureRow = -1, s_padPending = -1;
u32 s_padCaptureHeld = 0;  // buttons down when the row started listening (not taken until let go)
u64 s_padCaptureTb = 0;

// (every controller's, as the hotkeys read them) triggerAt: how far a trigger is pulled to count
u32 padButtonsDown(int triggerAt) {
    input::JoystickAccess joy;
    if (!joy) return ~0u;  // (a device scan: try again next frame)
    u32 m = 0;
    int n = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
        for (int i = 0; i < n; i++)
            if (SDL_Gamepad* g = SDL_GetGamepadFromID(ids[i])) {
                for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++)
                    if (SDL_GetGamepadButton(g, SDL_GamepadButton(b))) m |= 1u << b;
                if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) >= triggerAt)
                    m |= 1u << input::kPadLeftTrigger;
                if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) >= triggerAt)
                    m |= 1u << input::kPadRightTrigger;
            }
        SDL_free(ids);
    }
    return m;
}

constexpr int kTriggerTaken = 32767 * 60 / 100, kTriggerLetGo = 32767 * 30 / 100;

void startPadCapture(int action) {
    s_padCaptureRow = action;
    s_padCaptureHeld = padButtonsDown(kTriggerLetGo);
    if (s_padCaptureHeld == ~0u) s_padCaptureHeld = 0;
    s_padCaptureTb = tbNow();
}

bool finishPadCapture() {
    if (s_padCaptureRow < 0) return false;
    int got = -1;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyPressed(ImGuiKey_F1) ||
        ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right) ||
        tbNow() - s_padCaptureTb > 8 * kTbClock) {
        got = INT_MIN;
    } else if (const u32 down = padButtonsDown(kTriggerTaken), still = padButtonsDown(kTriggerLetGo);
               down != ~0u && still != ~0u) {
        s_padCaptureHeld &= still;  // (let go: may count from now on)
        const u32 fresh = down & ~s_padCaptureHeld;
        for (int b = 0; b < input::kPadInputCount && got < 0; b++)
            if (fresh & (1u << b)) got = b;
    }
    if (got == -1) return false;
    if (got != INT_MIN) input::padBind(s_padCaptureRow, got);
    s_padCaptureRow = -1;
    s_navBackTb = tbNow() + kTbClock / 2;  // (its release is no menu press)
    return got != INT_MIN;
}

// hotkey rows (hotkeys.cpp captures a combination: held together, then let go)
int s_pendingHotkey = -1;  // chosen with A / Enter: the capture starts once that is released
bool s_hotkeyWasCapturing = false;

// The Controls page's "Reset to defaults" for the device shown
void resetControls() {
    aurora::pad::reset_to_defaults(profileTarget());
    aurora::pad::save_profiles();
    hotkeys::resetDefaults(s_padDevice);
    if (s_padDevice && input::padCustomized()) input::padResetBindings(), s_changed = true;
}

void cancelCapture() {
    if (s_captureRow >= 0 || s_kbmCaptureRow >= 0) aurora::binding::cancel_capture();
    s_captureRow = s_pendingCapture = -1;
    s_kbmCaptureRow = s_kbmPending = -1;
    s_padCaptureRow = s_padPending = -1;
    s_pendingHotkey = -1;
    hotkeys::captureCancel();
}

bool rebindingNow() {
    return s_captureRow >= 0 || s_pendingCapture >= 0 || s_kbmCaptureRow >= 0 || s_kbmPending >= 0 ||
           s_pendingHotkey >= 0 || s_padCaptureRow >= 0 || s_padPending >= 0 || hotkeys::capturing() ||
           (s_navBackTb && tbNow() < s_navBackTb);
}

}  // namespace menu_impl
}  // namespace rt::gfx
