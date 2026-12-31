// Once a retrace: port 1 as the game is to read it, from the script, the controllers, the keyboard and what comes from
// outside (MGSTT_INPUT_FILE, the virtual pad); and the card's windows, which take the buttons first.
#include "input_internal.h"
#include "cut_trim.h"
#include "hle_game_internal.h"

namespace rt::input {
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

static void shapePadSample(PADStatus (&pads)[PAD_CHANMAX], StickFlip flip) {
    for (int i = 0; i < PAD_CHANMAX; ++i) {
        auto& pad = pads[i];
        if (pad.err != PAD_ERR_NONE) continue;
        mainStickToGame(float(pad.stickX) / 127.f, float(pad.stickY) / 127.f, pad.stickX, pad.stickY);
        if (flip.x && i == 0) pad.stickX = s8(std::clamp(-int(pad.stickX), -127, 127));
        if (flip.y && i == 0) pad.stickY = s8(std::clamp(-int(pad.stickY), -127, 127));
        cStickToGame(float(pad.substickX) / 127.f, float(pad.substickY) / 127.f, pad.substickX, pad.substickY);
        curvePort(pad, i);
    }
    s_port1Game = pads[0];
    s_port1Tb = tbNow();
}

static void sampleControllers(PADStatus (&pads)[PAD_CHANMAX], StickFlip flip) {
    if (!s_pads) {
        for (auto& pad : pads) pad.err = PAD_ERR_NO_CONTROLLER;
        return;
    }
    JoystickAccess access;
    if (!access) {
        memcpy(pads, s_lastPads, sizeof pads);
        shapePadSample(pads, flip);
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
    shapePadSample(pads, flip);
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
        if (pad_)
            SDL_SetJoystickVirtualAxis(pad_, axis, Sint16(std::lround(trigger ? at * 65535. - 32768. : at * 32767.)));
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
            if (const auto axis = SDL_GetGamepadAxisFromString(cmd.name.substr(0, at).c_str());
                axis != SDL_GAMEPAD_AXIS_INVALID) {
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

namespace {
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
void liveScript(u64 t) {
    if (static const char* live = rt::envGet("MGSTT_INPUT_FILE"); live && *live) {
        static LiveInputState input;
        input.poll(live, t);
    }
}

void releaseForView(PADStatus (&st)[4]) {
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
}

// The memory card list's pages (hle_game.cpp: LB / RB
// on the controller, Page Up / Page Down, the game's L / Z in test scripts - as presses, taken by cardPageTake
void cardListPads(PADStatus (&st)[4], u32 scripted) {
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
}

// The right stick in the first person view (issue 16). The game turns the view against it there: pushed right he looks left
// and pushed up he looks down, on the disc as here, while its main stick and every other camera of the port look where they
// are pushed. So it goes to the game turned round, and Invert X and Y stand for it as for the other. The last thing done to
// it: the weapon wheel and the windows have had it as it was pushed.
void rightStickLooks(PADStatus& pad, bool aims) {
    if (!aims || pad.err != PAD_ERR_NONE) return;
    const auto turned = [](s8 v) { return s8(std::clamp(-int(v), -127, 127)); };
    if (!settings::get().invertX) pad.substickX = turned(pad.substickX);
    if (!settings::get().invertY) pad.substickY = turned(pad.substickY);
}
}  // namespace

// (a scene is skipped: its picture is kept for the live call it may end in)
static void sceneSkipKept(const PADStatus& pad) {
    static bool started = false;
    const bool start = pad.err == PAD_ERR_NONE && (pad.button & PAD_BUTTON_START);
    if (start && !started && s_inScene && realtimeCodecEnabled() && cutTrimPlaying()) gfx::codecKeepPicture();
    started = start;
}
// a call bound for the game, before its lines run: no button reaches the codec (realtimeCodecHoldsInput)
// - nor one that was down as they are given back, until it is let go: it would skip a line, or open the pause
static void callHolds(PADStatus& pad) {
    static bool held = false;
    held = realtimeCodecHoldsInput() || (held && pad.button);
    if (!held || pad.err != PAD_ERR_NONE) return;
    pad = PADStatus{};
    pad.err = PAD_ERR_NONE;
}

void poll() {
    if (!s_ready) return;
    s_vblank++;
    PADStatus st[PAD_CHANMAX] = {};
    // the sticks' deadzone and sensitivity (settings) and the triggers' travel, then gyro aiming
    // on port 1's main stick (its own scale: not through the thumb's deadzone and sensitivity)
    // Invert X and Y (settings invert_x, invert_y): in first-person view the stick looks where it is
    // pushed; flipped there only (the crawl view, menus and walking keep up = up). Gyro aiming
    // has its own Invert setting. The right stick: rightStickLooks.
    const bool aims = firstPersonAim();
    const StickFlip flip{settings::get().invertX && aims, settings::get().invertY && aims};
    sampleControllers(st, flip);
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
    // script times count 59.94 Hz retraces, whatever the retrace rate (settings fps; it also
    // changes while a cinematic is skipped)
    static double scriptTime = 0;
    scriptTime += (60000.0 / 1001.0) / viRate();
    liveScript(u64(scriptTime));
    const auto sample = s_script.sample(u64(scriptTime));
    const u32 scripted = sample.buttons;
    applyScriptSample(st[0], sample, flip);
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
                      (st[0].button & (PAD_BUTTON_START | PAD_TRIGGER_L | PAD_TRIGGER_R | PAD_TRIGGER_Z)) ||
                          st[0].triggerLeft > 40 || st[0].triggerRight > 40);
    // START + A as the game gets it: the player's own codec (realtime_codec.cpp)
    {
        const bool startA = st[0].err == PAD_ERR_NONE &&
                            (st[0].button & (PAD_BUTTON_START | PAD_BUTTON_A)) == (PAD_BUTTON_START | PAD_BUTTON_A);
        if (realtimeCodecAnswers(startA)) st[0].button &= u16(~(PAD_BUTTON_START | PAD_BUTTON_A));
        else realtimeCodecPad(startA);
        sceneSkipKept(st[0]);
    }
    rightStickLooks(st[0], aims);
    releaseForView(st);
    callHolds(st[0]);
    cardListPads(st, scripted);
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
