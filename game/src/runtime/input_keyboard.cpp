// The keyboard and the mouse: the keys for each action, the script's keys (MGSTT_KEY_SCRIPT), the mouse's look and aim, and what
// the menus ask about keys and buttons.
#include "input_internal.h"

namespace rt::input {
namespace {
using namespace settings;  // (the keyboard's actions: KbmId)
// The actions the keyboard and mouse play (settings kbm_<name>: the player's own inputs, else the
// layout's). An input: a scancode (> 0), or a mouse button: -1 left, -2 right, -3 middle, -6 / -7 the
// side buttons (X1 / X2). (-4 / -5 are MGSTT_KEY_SCRIPT's mouse motion.)
constexpr int kMouseLeft = -1, kMouseRight = -2, kMouseMiddle = -3, kMouseX1 = -6, kMouseX2 = -7;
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

}  // namespace

Inputs bound(int action) {
    static KeyboardBindingCache cache;
    const auto& st = settings::get();
    return cache.get(action, st.kbmBinds[size_t(action)], st.keyboardLayout);
}
namespace {
constexpr float kWalk = 0.4f;  // Left Shift: the stick's share (Snake walks)
// first-person view: the game turns 38 units (of 4096 a circle) a frame at a clamped stick of 59 and in
// proportion below (measured, gyro.cpp); the mouse moves 0.5 units a count at 100%
constexpr float kUnitsPerStick = 38.f / 59.f, kUnitsPerCount = 0.5f;

bool s_kbmActive = false;  // the keyboard or mouse was used last (prompts, the mouse held in the window)
bool s_relative = false;
float s_lookX = 0.f, s_lookY = 0.f;  // mouse movement not yet turned (game units)

}  // namespace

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
bool nextScripted(const char*& s, ScriptEntry& e) {
    if (!s || !*s) return false;
    char* end;
    e = {};
    e.at = strtod(s, &end);
    if (*end != ':') return false;
    s = end + 1;
    while (*s && *s != '*' && *s != ',') e.name += *s++;
    if (*s == '*') e.len = strtod(s + 1, const_cast<char**>(&s));
    while (*s == ',') s++;
    return true;
}
void parseKeyScript() {
    const char* s = rt::envGet("MGSTT_KEY_SCRIPT");
    for (ScriptEntry e; nextScripted(s, e);) {
        KeyPress k = scriptKey(e.name);
        k.at = e.at, k.len = e.len;
        if (k.code != int(SDL_SCANCODE_UNKNOWN)) s_keyScript.push_back(k);
        else logf("input", "MGSTT_KEY_SCRIPT: no key '%s'", e.name.c_str());
    }
    if (!s_keyScript.empty()) logf("input", "%zu scripted keys (MGSTT_KEY_SCRIPT)", s_keyScript.size());
}
namespace {
bool scriptHeld(int code) { return s_keyScript.held(code, keyScriptTime()); }

}  // namespace
bool scriptKeyHeld(int code) { return !s_keyScript.empty() && scriptHeld(code); }
namespace {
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
void kbmPlay(PADStatus& p, const Settings& st, auto& key, bool lmb, bool rmb, auto& held, bool play, bool codec,
             bool pause, bool pausePressed, bool codecPressed, u16& b) {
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
}
}  // namespace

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
        firstPersonTurn((st.invertX ? mdx : -mdx) * units, (st.invertY ? -mdy : mdy) * units);
        s_lookX = s_lookY = 0.f;
    } else if (look) {
        const float units = kUnitsPerCount * float(std::clamp(st.mouseSpeed, 25, 400)) / 100.f, most = 4.f * 38.f;
        s_lookX = std::clamp(s_lookX + (st.invertX ? -mdx : mdx) * units, -most, most);
        s_lookY = std::clamp(s_lookY + (st.invertY ? mdy : -mdy) * units, -most, most);
        if (const int c = takeLook(s_lookX)) p.stickX = s8(c > 0 ? kStickDead + c : -(kStickDead - c));
        if (const int c = takeLook(s_lookY)) p.stickY = s8(c > 0 ? kStickDead + c : -(kStickDead - c));
    }
    if (muted) return;
    u16 b = 0;
    kbmPlay(p, st, key, lmb, rmb, held, play, codec, pause, pausePressed, codecPressed, b);
    p.button |= b;
}
namespace {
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
            if (const auto* k = bd.input.control.get_if<aurora::binding::PhysicalInput::Key>();
                k && int(k->scancode) == code)
                return true;
    return false;
}
bool coverKeyTaken(int code) { return keyTaken(code, KbmCover); }

}  // namespace
bool coverHasKey(int code) {
    const Inputs keys = bound(settings::KbmCover);
    return code && (keys[0] == code || keys[1] == code) && !coverKeyTaken(code);
}
namespace {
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

}  // namespace

// Every poll: the press of the Cover button or key, for the game's next frame. LB is "move with the weapon up" too: with
// the weapon's button held the press is that one's.
void coverKeys(const PADStatus& p, bool muted) {
    static bool keyWas = false;
    bool key = false;
    for (const int code : bound(settings::KbmCover)) key |= code && !coverKeyTaken(code) && inputDown(code);
    const bool pressed =
        ((s_clicks & coverPadBits()) && !(p.button & PAD_BUTTON_A)) || s_dpadNow.cover || (key && !keyWas);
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
            const int does[4] = {set.dpadUp == 2 || set.dpadUpShoulder == 2 ? 2 : 0, set.dpadDown, set.dpadLeft,
                                 set.dpadRight};
            for (int i = 0; i < 4; i++)
                if (does[i] == 2) bits |= phys & kPhysDpad[i];
        }
        const u32 own = set.buttonLayout == 0 ? phys & padMasks()[size_t(settings::PadWheel)] : 0;
        if (resumed) w.button.drop(), w.keyboard.drop(), w.quick = 0;
        const TapOrHold::Out button = w.button.update(own != 0, play || open, now);
        if (button.hold) bits |= own;
        if (bits) w.bits |= bits, w.offAt = 0;
        bool key = false;
        for (const int code : bound(settings::KbmWheel)) key |= code && !keyTaken(code, KbmWheel) && inputDown(code);
        const TapOrHold::Out held = w.keyboard.update(key, play || open, now);
        if (held.hold && !w.keyWas && !w.bits) w.key = true, w.x = w.y = 0;
        w.keyWas = held.hold;
        if (!play || w.bits || w.key) w.quick = 0;
        else if (button.tap || held.tap) w.quick = DpadKeys::kQuick;
        if (w.quick > 0 && p->err == PAD_ERR_NONE) w.quick--, p->triggerRight = std::max<u8>(p->triggerRight, 200);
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
    const auto weaponDown = [&] {
        return (phys & padMasks()[size_t(settings::PadWeapon)]) || inputDown(bound(KbmWeapon)[0]) ||
               inputDown(bound(KbmWeapon)[1]);
    };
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
    if (s_pulse.frame < 0 && !vr::inPlay())
        startPulse(PAD_BUTTON_START, PAD_BUTTON_A, "View: codec");  // (no codec in the VR Missions)
}

bool selectIsCodec() {
    return settings::get().buttonLayout != 0 || (padMasks()[size_t(settings::PadCodec)] & kPhysBack) != 0;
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
    static const char* const kLabels[settings::kPadActionCount] = {"Weapon (hold to aim)",
                                                                   "Punch",
                                                                   "Crawl",
                                                                   "Action",
                                                                   "First person view (hold)",
                                                                   "Move with the weapon up (hold)",
                                                                   "Pause",
                                                                   "Codec",
                                                                   "Aim (hold)",
                                                                   "Items (hold: window)",
                                                                   "Weapons (hold: window)",
                                                                   "Cover (with the mod's cameras)",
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
            static constexpr std::pair<int, int> kMouse[] = {{-1, SDL_BUTTON_LEFT},
                                                             {-2, SDL_BUTTON_RIGHT},
                                                             {-3, SDL_BUTTON_MIDDLE},
                                                             {-6, SDL_BUTTON_X1},
                                                             {-7, SDL_BUTTON_X2}};
            bool down = code > 0 && keys && keys[code];
            for (const auto& [id, button] : kMouse) down |= code == id && (mouse & SDL_BUTTON_MASK(button));
            if (!down || std::find(seen.begin(), seen.end(), code) != seen.end()) continue;
            seen.push_back(code);
            out.keys.push_back(kbmInputLabel(code));
        }
}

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

}  // namespace rt::input
