// Port 1's controller: its buttons as they are, the player's own bindings, the MGS2 layout, aiming, the directions' and the
// camera's buttons.
#include "input_internal.h"

namespace rt::input {
namespace {
static_assert(SDL_GAMEPAD_BUTTON_COUNT <= kPadLeftTrigger);

}  // namespace
float s_travel[2] = {};  // the triggers' travel as last read, 0..1 (left, right)
u32 s_physRead = 0;  // port 1's controller's buttons as last read (JoystickAccess held)
bool s_physValid = false;
// the same with L3 and R3 as decided (stick_clicks.h), once a retrace (sticksDecide), and those that went down in it: a
// click for whoever has the button. What everything here goes by
u32 s_phys = 0, s_clicks = 0;
bool s_callSticks = false;  // L3 and R3 are a codec call's just now
Pulse s_pulse;
// port 1 still idle after the menu closed (poll: its buttons not all let go yet):
// a pulse or the camera switch asked for from the menu waits for it, else the game never sees them
bool s_heldFromMenu0 = false;

// MGSTT_LAYOUT_TEST=<seconds> (automated runs): from then on port 1's buttons are scripted, no
// controller read - south, west, east, north, RB, Start held 0.5 s each with 0.5 s between, then
// a tap of View (the codec) - and the game's buttons are logged while each is held.
double s_layoutTestAt = -2.0;
int s_layoutTestLog = -1;  // the step whose buttons the next poll logs
namespace {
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

}  // namespace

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
namespace {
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

}  // namespace

const PadMasks& padMasks() {
    static PadBindingCache cache;
    return cache.refresh(settings::get().padBinds);
}
namespace {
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

}  // namespace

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
namespace {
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

}  // namespace

void startPulse(u16 first, u16 second, const char* what) {
    s_pulse = {0, first, second};
    logf("input", "%s (the game's %s)", what, second == PAD_BUTTON_A ? "Start + A" : "Start + B");
}
namespace {
bool s_lockEats = false;  // the action press that made the first person lock: kept from the game until let go

}  // namespace
// Lower weapon (the Master Collection's L3 and its keyboard's ready / unready key): the
// game's own way - its manual: "To put the weapon down after drawing it, press the Y Button while
// pressing the A Button" - Y pressed with the weapon held, then the weapon let go while Y is still
// down (letting go of A first fires). A click while the weapon is up (A held, in play): 4 frames
// A + Y, 6 frames Y alone, then A stays off until the weapon button is let go (still held then).
bool s_kbmLower = false;  // the keyboard's lower key went down (kbmApply), or the aim button was let go (PadAimer)
namespace {
int s_lowerFrame = -1;

}  // namespace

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
namespace {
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

}  // namespace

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
namespace {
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

}  // namespace
SDL_Scancode camScancode() {
    camButtonLoad();
    static constexpr SDL_Scancode kKeys[] = {SDL_SCANCODE_V, SDL_SCANCODE_G, SDL_SCANCODE_T, SDL_SCANCODE_UNKNOWN};
    return kKeys[s_camKey];
}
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
namespace {
static_assert(settings::kDpadDoesCount == int(DpadKeys::kDoesCount));
static_assert(SDL_GAMEPAD_BUTTON_DPAD_RIGHT == SDL_GAMEPAD_BUTTON_DPAD_UP + 3 && SDL_GAMEPAD_BUTTON_DPAD_DOWN == SDL_GAMEPAD_BUTTON_DPAD_UP + 1);
DpadKeys s_dpad;

}  // namespace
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

bool triggerHasAction(int side) {
    if (settings::get().buttonLayout != 0) return false;
    const auto masks = padMap().masks;
    for (int i = 0; i < settings::kPadActionCount; i++)
        if (i != settings::PadItems && i != settings::PadWeapons && (masks[size_t(i)] & (side ? kPhysRt : kPhysLt)))
            return true;
    return false;
}

}  // namespace rt::input
