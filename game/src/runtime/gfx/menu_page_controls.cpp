// The menu's CONTROLS page, with the weapon wheel's and the directions' rows.
#include "menu_installer_internal.h"

namespace rt::gfx {
namespace menu_impl {
// The weapon wheel, and which weapon has which place on it (weapon_wheel.h)
void wheelRows() {
    settings::Settings& st = settings::get();
    if (toggleRow(
            lang::t("Weapon wheel"), st.weaponWheel,
            lang::t("The weapons on a wheel instead of in the game's window, with the game in slow motion behind it. "
                    "Hold the D-pad direction that has WEAPONS, or the wheel's own button or key; point with the "
                    "right stick or the mouse, then let the stick go back or let go of what you hold. A tap swaps the "
                    "weapon with the one he held before, or with none, as the game does. A hit closes the wheel. "
                    "OFF: the game's own window.")))
        s_changed = true;
    if (!st.weaponWheel) return;
    static bool shown = false;
    if (buttonRow(lang::t("The wheel's order"), lang::t(shown ? "HIDE" : "SHOW"),
                  lang::t("Which weapon has which place, clockwise from the top. Only the weapons Snake has are on the "
                          "wheel.")))
        shown = !shown;
    if (!shown) return;
    wheel::Order order = wheel::order();
    for (int i = 0; i < wheel::kPlaces; i++) {
        char label[64];
        snprintf(label, sizeof label, lang::t("Place %d"), i + 1);
        const bool sel =
            rowBegin(label, lang::t("Left and right choose the weapon for this place; the one that was here "
                                    "goes where that one was."));
        const int cur =
            int(std::find(wheel::kUsual.begin(), wheel::kUsual.end(), order[size_t(i)]) - wheel::kUsual.begin());
        const char* name = "";
        for (const auto& w : cheats::kWeapons)
            if (w.slot == order[size_t(i)]) name = w.label;
        const int next = choiceStep(cur, wheel::kPlaces,
                                    selector(label, lang::t(name), cur > 0, cur < wheel::kPlaces - 1, sel), sel);
        if (next != cur) {
            std::swap(order[size_t(i)], *std::find(order.begin(), order.end(), wheel::kUsual[size_t(next)]));
            wheel::setOrder(order);
            s_changed = true;
        }
    }
    if (!st.wheelOrder.empty() &&
        buttonRow(lang::t("Usual order"), lang::t("RESET"), lang::t("Back to the order of the game's own window."))) {
        st.wheelOrder.clear();
        s_changed = true;
    }
}

// The D-pad in play and what switches a call's view (dpad_keys.h, input.cpp dpadDecide)
void dpadRows() {
    settings::Settings& st = settings::get();
    heading(lang::t("D-PAD"));
    const bool mgs2 = st.buttonLayout == 0;
    if (!mgs2) {
        infoRow(lang::t("The D-pad in play"), lang::t("WALKS"),
                lang::t("Its shortcuts are for the MGS2 controller layout (Controller layout, above)."), kDim);
    } else {
        const bool sel = rowBegin(
            lang::t("The D-pad in play"),
            lang::t("WALKS: it moves Snake, as on the GameCube. SHORTCUTS: each direction does what its row below says "
                    "while you play. In menus, in lists and on the Codec's frequencies it chooses, as always."));
        static const char* const kNames[] = {"WALKS", "SHORTCUTS"};
        const int cur = std::clamp(st.dpad, 0, 1);
        const int next = choiceStep(cur, 2, selector("dpad", lang::t(kNames[cur]), cur > 0, cur < 1, sel), sel);
        if (next != cur) {
            st.dpad = next;
            s_changed = true;
        }
    }
    if (mgs2 && st.dpad == 1) {
        struct Row {
            const char *label, *help;
            int direction;
            int settings::Settings::* does;
        };
        static const char* const kHelp =
            "What this direction does while you play. ITEMS and WEAPONS: a tap takes the item or the weapon off or puts "
            "it back on; held, the window opens and the right stick chooses.";
        static const Row kRows[] = {
            {"D-pad left", kHelp, 2, &settings::Settings::dpadLeft},
            {"D-pad right", kHelp, 3, &settings::Settings::dpadRight},
            {"D-pad down", kHelp, 1, &settings::Settings::dpadDown},
            {"D-pad up: camera over the shoulder",
             "What it does while the camera on the screen is over Snake's shoulder. With any other camera the row below "
             "counts.",
             0, &settings::Settings::dpadUpShoulder},
            {"D-pad up: other cameras", "What it does with any camera that is not over Snake's shoulder.", 0,
             &settings::Settings::dpadUp}};
        static const char* const kDoes[settings::kDpadDoesCount] = {
            "NOTHING", "ITEMS", "WEAPONS", "CODEC", "CHANGE CAMERA", "CHANGE SHOULDER", "COVER", "PAUSE"};
        for (const Row& row : kRows) {
            const bool taken = input::dpadTaken(row.direction);
            std::string help = lang::t(row.help);
            if (taken)
                help =
                    std::string(lang::t("Another action or hotkey of yours has this direction, and it comes first. ")) +
                    help;
            else if (row.direction == 1 && st.codecSwitch == 1)
                help += lang::t(" During a call it switches the Codec (Live Codec switch, below).");
            const bool sel = rowBegin(lang::t(row.label), help.c_str());
            int& does = st.*row.does;
            // (the shoulder is not changed where the camera is not over it)
            const auto offered = [&](int d) { return d != 5 || row.does != &settings::Settings::dpadUp; };
            int list[settings::kDpadDoesCount], n = 0, cur = 0;
            for (int d = 0; d < settings::kDpadDoesCount; d++)
                if (offered(d)) {
                    if (d == does) cur = n;
                    list[n++] = d;
                }
            std::string text = lang::t(kDoes[list[cur]]);
            if (taken) text += std::string("  ") + lang::t("(TAKEN)");
            const int next = choiceStep(cur, n, selector(row.label, text.c_str(), cur > 0, cur < n - 1, sel), sel);
            if (next != cur) {
                does = list[next];
                s_changed = true;
            }
        }
    }
    wheelRows();
    {
        const bool sel = rowBegin(
            lang::t("Live Codec switch"),
            lang::t(
                "What switches a call between the classic and the live Codec; on the keyboard F8 always does. "
                "L3 + R3: both sticks pressed in. D-PAD DOWN: while they talk; on the frequencies and at a question "
                "it chooses, as always. OFF: no button."));
        static const char* const kNames[] = {"L3 + R3", "D-PAD DOWN", "OFF"};
        const int cur = std::clamp(st.codecSwitch, 0, 2);
        const int next = choiceStep(cur, 3, selector("codecswitch", lang::t(kNames[cur]), cur > 0, cur < 2, sel), sel);
        if (next != cur) {
            st.codecSwitch = next;
            s_changed = true;
        }
    }
}

namespace {
void layoutRows() {
    {
        settings::Settings& st = settings::get();
        const bool sel =
            rowBegin(lang::t("Controller layout"),
                     lang::t("MGS2: as in Metal Gear Solid 2 (Master Collection). In play A crouches and crawls, "
                             "B punches, X uses the weapon, Y is the action button, RB first person view, LT / RT "
                             "items / weapons, Menu pauses, a tap of View opens the codec (Back + Start opens this "
                             "menu), and Menu closes the pause screen and the codec; in menus A confirms and B "
                             "cancels. GameCube: the GameCube buttons as bound below."));
        static const char* const kNames[] = {"MGS2", "GAMECUBE"};
        const int cur = std::clamp(st.buttonLayout, 0, 1);
        const int next = choiceStep(cur, 2, selector("layout", kNames[cur], cur > 0, cur < 1, sel), sel);
        if (next != cur) {
            st.buttonLayout = next;
            s_changed = true;
        }
    }
    {
        settings::Settings& st = settings::get();
        const bool sel =
            rowBegin(lang::t("Lower weapon"),
                     lang::t("A click of the stick while holding the weapon puts it down without firing, as L3 does in "
                             "the Master Collection. It is the game's own move (Y while holding the weapon button, the "
                             "weapon button let go first): the click does both for you. Keyboard: N (layout A) or the "
                             "right click (layout B)."));
        static const char* const kNames[] = {"OFF", "L3", "R3", "L3 OR R3"};
        const int cur = std::clamp(st.lowerWeapon, 0, 3);
        const int next = choiceStep(cur, 4, selector("lower", kNames[cur], cur > 0, cur < 3, sel), sel);
        if (next != cur) {
            st.lowerWeapon = next;
            s_changed = true;
        }
    }
    {  // the camera mod's switch (input.cpp, camera-button.ini)
        const bool sel =
            rowBegin(lang::t("Camera mod button"),
                     lang::t("The controller button that switches between the camera mod's camera and the "
                             "game's own (with the camera mod on). The button it takes no longer lowers the weapon."));
        static const char* const kNames[] = {"R3", "L3", "LB", "OFF"};
        const int cur = std::clamp(input::cameraButton(), 0, 3);
        const int next = choiceStep(cur, 4, selector("cambtn", kNames[cur], cur > 0, cur < 3, sel), sel);
        if (next != cur) input::setCameraButton(next, input::cameraKey());
    }
    {
        const bool sel =
            rowBegin(lang::t("Camera mod key"),
                     lang::t("The keyboard key that switches between the camera mod's camera and the game's own."));
        static const char* const kNames[] = {"V", "G", "T", "OFF"};
        const int cur = std::clamp(input::cameraKey(), 0, 3);
        const int next = choiceStep(cur, 4, selector("camkey", kNames[cur], cur > 0, cur < 3, sel), sel);
        if (next != cur) input::setCameraButton(input::cameraButton(), next);
    }
    {  // flat against a wall with the camera mod's cameras (cover.cpp)
        settings::Settings& st = settings::get();
        const bool sel = rowBegin(
            lang::t("Cover with the mod's cameras"),
            lang::t("With one of the camera mod's cameras. MANUAL: next to a wall, the Cover button (LB or L1, "
                    "Left Ctrl on the keyboard; its own row below changes it) puts Snake flat against it, and he "
                    "stays there; press it again or walk away to leave. Walking into a wall only stops him. "
                    "AUTOMATIC: he goes against a wall when he is pushed into it, as he always does with the "
                    "game's own cameras."));
        static const char* const kNames[] = {"MANUAL", "AUTOMATIC"};
        const int cur = std::clamp(st.modCover, 0, 1);
        const int next = choiceStep(cur, 2, selector("modcover", lang::t(kNames[cur]), cur > 0, cur < 1, sel), sel);
        if (next != cur) {
            st.modCover = next;
            s_changed = true;
        }
    }
    {  // (posture.cpp)
        settings::Settings& st = settings::get();
        const bool sel = rowBegin(
            lang::t("Crouch and lie down"),
            lang::t("CLASSIC: the Crawl button crouches Snake, the stick then lies him down and he crawls, and the "
                    "button gets him up. MODERN: a tap crouches him, and the stick walks him crouched; held, he lies "
                    "down and crawls. Lying down, a tap brings him back to a crouch; held, he stands up."));
        static const char* const kNames[] = {"CLASSIC", "MODERN"};
        const int cur = std::clamp(st.posture, 0, 1);
        const int next = choiceStep(cur, 2, selector("posture", lang::t(kNames[cur]), cur > 0, cur < 1, sel), sel);
        if (next != cur) {
            st.posture = next;
            s_changed = true;
        }
    }
}

void keyboardLayoutRows() {
    {
        settings::Settings& st = settings::get();
        const bool sel = rowBegin(
            lang::t("Keyboard layout"),
            lang::t(
                "The keyboard and mouse as in Metal Gear Solid 2 (Master Collection). Layout B: Space "
                "crawl, F punch, E action, left click weapon, wheel click or C first person view, Q / R "
                "items / weapons (tap to switch, hold for the window), right click lowers the weapon, 2 pause, 1 or Tab codec. Layout A: "
                "Space crawl, H punch, E action, U weapon, N lowers it, F first person view, 1 / 2 items / weapons, Tab "
                "pause, Esc codec. Both: WASD move, Left Shift + WASD walk, I / J / K / L corner view, the "
                "mouse looks around in first person; in menus H or Enter confirms, Space or Backspace "
                "cancels. GameCube keys: the GameCube buttons as bound below. The game's prompts show "
                "the keys while you play with the keyboard."));
        static const char* const kNames[] = {"LAYOUT B (KEYS + MOUSE)", "LAYOUT A (KEYBOARD)", "GAMECUBE KEYS"};
        // (your own keys, set below, stay on top of either layout)
        const int cur = std::clamp(st.keyboardLayout, 0, 2);
        const int next = choiceStep(cur, 3, selector("kblayout", kNames[cur], cur > 0, cur < 2, sel), sel);
        if (next != cur) {
            st.keyboardLayout = next;
            s_changed = true;
        }
    }
    if (settings::get().keyboardLayout != 2) {
        settings::Settings& st = settings::get();
        const bool raw = st.mouseRaw && rawMouseLookAvailable();
        if (percentRow(
                lang::t("Mouse look speed"), st.mouseSpeed,
                raw ? lang::t("How far the view turns for a move of the mouse in first-person view. Invert Y axis "
                              "below flips the mouse's up and down too.")
                    : lang::t(
                          "How far the view turns for a move of the mouse in first-person view (up to the game's own most, "
                          "about 200 degrees a second; a faster move catches up over the next frames). Invert Y axis below "
                          "flips the mouse's up and down too."),
                25, 400, 5))
            s_changed = true;
        // (the game's first-person view hooked: its own turn; else the mouse steers the stick, as before)
        if (rawMouseLookAvailable() &&
            toggleRow(
                lang::t("Raw mouse look"), st.mouseRaw,
                lang::t(
                    "On: in first-person view the mouse turns the view directly, as far and as fast as you move it. "
                    "Off: the mouse steers the game's stick, which turns at most about 200 degrees a second "
                    "and eases in, like a controller.")))
            s_changed = true;
    }
}

void stickRows() {
    {
        settings::Settings& st = settings::get();
        if (percentRow(lang::t("Sensitivity"), st.stickSensitivity,
                       lang::t("How much the control stick (your left stick) steers: below 100% finer aiming (full "
                               "deflection is never reached), above it full deflection comes sooner. The meter below "
                               "shows the result."),
                       25, 200, 5))
            s_changed = true;
        if (enumRow(
                lang::t("Response"), st.stickCurve, stickCurveLabel,
                lang::t(
                    "How fast the view turns for how far the stick goes when you aim in first person. GameCube "
                    "(default): the stick as the game reads it - in proportion up to 80% of the stick, then full "
                    "speed. Linear: in proportion over the whole stick. Smooth: gentle near the center, building up "
                    "to full speed. A full push is full in all three.")))
            s_changed = true;
        if (percentRow(
                lang::t("Deadzone"), st.stickDeadzone,
                lang::t("How far the control stick moves before anything happens (round, and the output grows from "
                        "zero at its edge). Raise it if Snake drifts with the stick let go."),
                0, 50, 1))
            s_changed = true;
        if (toggleRow(
                lang::t("Run on diagonals"), st.diagonalRun,
                lang::t("On: a full push of the stick runs in every direction, as on the PlayStation 2. Off: as on the "
                        "GameCube, where a full push straight to a diagonal walks (the stick reaches less far there; a "
                        "known bug of the original). Works for the keyboard's diagonals too.")))
            s_changed = true;
        if (toggleRow(lang::t("Invert X axis"), st.invertX,
                      lang::t("First-person view (RB held, or the GameCube Z button): stick or mouse right looks left, "
                              "and left looks right. The other cameras, walking and menus stay as they are.")))
            s_changed = true;
        if (toggleRow(
                lang::t("Invert Y axis"), st.invertY,
                lang::t("First-person view (RB held, or the GameCube Z button): stick up looks down and down looks up. "
                        "Walking, crawling and menus keep up = up. (Gyro aiming has its own Invert setting.)")))
            s_changed = true;
        stickMeter(true);
    }
}

void cStickRows() {
    {
        settings::Settings& st = settings::get();
        if (percentRow(
                lang::t("C-stick sensitivity"), st.cStickSensitivity,
                lang::t("How much the C-stick (your right stick) moves: below 100% it never reaches the edge, above "
                        "it the edge comes sooner. The meter below shows the result."),
                25, 200, 5))
            s_changed = true;
        if (percentRow(
                lang::t("C-stick deadzone"), st.cStickDeadzone,
                lang::t("How far the C-stick moves before anything happens (round, and the output grows from zero at "
                        "its edge)."),
                0, 50, 1))
            s_changed = true;
        stickMeter(false);
    }
}

void screenButtonRows() {
    {
        settings::Settings& st = settings::get();
        const bool sel =
            rowBegin(lang::t("Button prompts"),
                     lang::t("The buttons the game shows in its prompts (the button each GameCube "
                             "button is bound to; with the MGS2 layout an incoming call shows "
                             "View or Create): Automatic shows PlayStation symbols with a "
                             "PlayStation controller and Xbox buttons otherwise; or the original GameCube ones."));
        static const char* const kNames[] = {"AUTOMATIC", "XBOX", "PLAYSTATION", "GAMECUBE"};
        constexpr int n = int(settings::ButtonPrompts::Count);
        static_assert(std::size(kNames) == n);
        const int cur = int(st.buttonPrompts);
        const int next = choiceStep(cur, n, selector("prompts", kNames[cur], cur > 0, cur < n - 1, sel), sel);
        if (next != cur) {
            st.buttonPrompts = settings::ButtonPrompts(next);
            s_changed = true;
            buttonIconsUpdate();
        }
    }
}

void gyroRows() {
    {
        settings::Settings& st = settings::get();
        const std::string pad = gyro::controllerName();
        std::string help = lang::t(
            "Turn and tilt the controller to look around and aim in first-person view (RB held, or the "
            "GameCube Z button), on top of the stick. Walking, crawling, menus and cutscenes are left alone. ");
        help += pad.empty()
                    ? lang::t(
                          "No controller with a gyro found (a Steam Deck, DualSense, DualShock 4 or Switch Pro "
                          "Controller has one; Xbox controllers do not). Steam Input hides it: turn Steam Input off "
                          "for MGSTT (Properties > Controller).")
                    : lang::t("Gyro: ") + pad + ".";
        if (enumRow(lang::t("Gyro aiming"), st.gyroMode, settings::gyroModeName, help.c_str())) s_changed = true;
    }
    {
        settings::Settings& st = settings::get();
        const bool sel =
            rowBegin(lang::t("Gyro button"),
                     lang::t("The button for While held, Button toggles and Off while held, from those "
                             "the gyro's controller has. Touches keep the gyro on while a finger rests: "
                             "the Steam Deck's left stick touch (the stick you look around with), a DualSense's "
                             "or DualShock 4's touchpad."));
        // the buttons the controller has (all of them while none is found), in kButtons' order
        const u32 avail = gyro::availableButtons();
        const int eff = gyro::effectiveButton();  // the setting's, or what stands in for it
        int list[gyro::kButtonCount], n = 0, shown = -1;
        for (int i = 0; i < gyro::kButtonCount; i++)
            if (avail >> i & 1) {
                if (i == eff) shown = n;
                list[n++] = i;
            }
        const char* label = eff >= 0 ? gyro::kButtons[eff].label : st.gyroButton.c_str();  // (one set in settings.ini)
        const int cur = std::max(shown, 0);
        const int next =
            n ? choiceStep(cur, n, selector("gyrobutton", lang::t(label), cur > 0, cur < n - 1, sel), sel) : cur;
        if (n && (next != cur || (shown < 0 && sel && (s_in.dx || s_in.accept)))) {
            st.gyroButton = gyro::kButtons[list[next]].sdlName;
            s_changed = true;
        }
    }
    if (gyroSpeedRow(
            lang::t("Gyro turning"), settings::get().gyroSpeedX,
            lang::t("How far the view turns left / right for a turn of the controller: 100% as far as the controller "
                    "(up to the game's own limit, about 200 degrees a second).")))
        s_changed = true;
    if (gyroSpeedRow(
            lang::t("Gyro pitch"), settings::get().gyroSpeedY,
            lang::t("How far the view goes up / down for a tilt of the controller: 100% as far as the controller.")))
        s_changed = true;
    if (toggleRow(lang::t("Invert gyro pitch"), settings::get().gyroInvertY,
                  lang::t("Off: tilting the top of the controller toward you looks up. On: it looks down.")))
        s_changed = true;
    // (roadmap 05) the DualShock 4 / DualSense light bar (input.cpp applyLightbar)
    if (toggleRow(lang::t("Light bar follows the game"), settings::get().lightbar,
                  lang::t("DualShock 4 and DualSense: the light bar shows the game's state - teal sneaking, yellow "
                          "caution, orange evasion, pulsing red alert, green during a Codec call. Off: plain blue.")))
        s_changed = true;
}

void hotkeyRows() {
    static const char* const kHotkeyNames[settings::HkCount] = {
        "Save state", "Load state", "Next slot", "Previous slot", "Texture packs on / off", "Log marker"};
    for (int a = 0; a < settings::HkCount; a++) {
        ImGui::PushID(100 + a);
        const bool capturing = hotkeys::captureAction() == a || s_pendingHotkey == a;
        const std::string text =
            capturing ? std::string(lang::t("HOLD, THEN LET GO...")) : hotkeys::label(a, s_padDevice);
        const bool idle = !rebindingNow();
        const std::string padHelp = std::string(lang::t("Press ")) + padName("A", lang::t("Cross")) +
                                    lang::t(" (or click), then hold the buttons together - ") + padBackName(false) +
                                    " + " + padName(lang::t("RB"), "R1") + lang::t(" - and let go. ") +
                                    padName("X", lang::t("Square")) + lang::t(" or a right-click clears it.");
        const bool pressed =
            buttonRow(kHotkeyNames[a], text.c_str(),
                      s_padDevice ? padHelp.c_str()
                                  : lang::t("Press Enter (or click), then hold the keys together and let go. Delete "
                                            "or a right-click clears it. Esc cancels."),
                      capturing ? kGold : kText);
        const bool sel = s_rowSel[s_section] == s_row - 1;
        if (pressed && idle) s_pendingHotkey = a;  // listens once the click / A / Enter is released
        if (idle && (ImGui::IsItemClicked(ImGuiMouseButton_Right) || (sel && s_in.clear)))
            hotkeys::clear(a, s_padDevice);
        ImGui::PopID();
    }
}

bool keyboardRows(auto& kbmRow) {
    if (!s_padDevice && settings::get().keyboardLayout != 2) {
        // the Master Collection layouts (Konami's keys) with the player's own keys on top (input.cpp)
        settings::Settings& st = settings::get();
        const bool a = st.keyboardLayout == 1;
        heading(a ? lang::t("KEYBOARD: LAYOUT A") : lang::t("KEYBOARD AND MOUSE: LAYOUT B"));
        if (toggleRow(
                lang::t("Aim with the right mouse button"), st.aimMouse,
                lang::t("As in Metal Gear Solid V: hold the right mouse button to raise the weapon, click the left "
                        "one to fire; let go of the right button without firing to put the weapon down. The left "
                        "button alone punches. With the FAMAS the right button holds the first person view and the "
                        "left one fires (held). Off: the Weapon key below (hold to aim, let go to fire).")))
            s_changed = true;
        for (int i = 0; i < settings::kKbmActionCount; i++)
            if (!st.aimMouse || (i != settings::KbmWeapon && i != settings::KbmLower))
                kbmRow(i);  // (the mouse has them)
        infoRow(
            lang::t("Menus: confirm / cancel"), lang::t("H, ENTER / SPACE, BACKSPACE"),
            lang::t("In menus, the title and the codec these keys always confirm and cancel; the pause and codec keys "
                    "above close the codec."),
            kText);
        infoRow(lang::t("Look around in first person"), lang::t("MOUSE"), lang::t("Mouse look speed above."), kText);
        if (input::kbmCustomized() &&
            buttonRow(lang::t("Reset keys"), a ? lang::t("LAYOUT A'S KEYS") : lang::t("LAYOUT B'S KEYS"),
                      lang::t("Back to the Master Collection layout's own keys (the layout chosen above).")))
            input::kbmResetBindings(), s_changed = true;
        return true;
    }
    return false;
}

void padRows(bool mgs2Pad) {
    if (s_padDevice) {
        if (mgs2Pad) heading(lang::t("CONTROLLER: MGS2 LAYOUT"));
        static constexpr int kOrder[] = {
            settings::PadWeapon, settings::PadAim,   settings::PadAimMove, settings::PadPunch,   settings::PadCrawl,
            settings::PadAction, settings::PadFirst, settings::PadItems,   settings::PadWeapons, settings::PadCover,
            settings::PadPause,  settings::PadCodec, settings::PadWheel};
        static_assert(std::size(kOrder) == size_t(settings::kPadActionCount));
        for (const int i : kOrder) {
            if (!mgs2Pad && i != settings::PadCover) continue;  // (the GameCube layout's own rows are below)
            ImGui::PushID(2000 + i);
            const bool capturing = s_padCaptureRow == i || s_padPending == i;
            std::string text;
            if (capturing) {
                text = lang::t("PRESS A BUTTON...");
            } else {
                for (int b : input::padButtons(i)) text += (text.empty() ? "" : " / ") + padButtonLabel(b);
                if (text.empty()) text = "-";
            }
            const bool taken = i == settings::PadCover && !capturing && input::coverTaken(true);
            if (taken) text += std::string("  ") + lang::t("(TAKEN)");
            const bool own = !settings::get().padBinds[size_t(i)].empty();
            const bool idle = !rebindingNow();
            const std::string what =
                i == settings::PadAim
                    ? lang::t(
                          "With the M9 and the SOCOM: held, it keeps the weapon up and the Weapon button fires at "
                          "once; let go without firing to put it down. With the FAMAS: held, it is the first "
                          "person view, where the Weapon button (held) fires. The other weapons use the Weapon "
                          "button alone. ")
                : i == settings::PadItems || i == settings::PadWeapons
                    ? lang::t(
                          "A tap switches the item / weapon, holding opens the window; against a wall it peeks "
                          "around the corner. ")
                : taken
                    ? lang::t(
                          "The camera mod's own switch (above) or another control has this button or key, and it comes "
                          "first: choose another one here. ")
                : i == settings::PadCover
                    ? lang::t(
                          "Next to a wall, with one of the camera mod's cameras: flat against it, and away from it "
                          "again. It may share its button with Move with the weapon up: that one is with the weapon "
                          "raised, this one without. ")
                    : "";
            const std::string help =
                what + lang::t("Press ") + padName("A", lang::t("Cross")) +
                lang::t(
                    " (or click), then the button or trigger for it. One bound here leaves the action that had "
                    "it. ") +
                padName("X", lang::t("Square")) + lang::t(" or a right-click: nothing. Esc cancels.");
            const bool pressed = buttonRow(lang::t(input::padActionLabel(i)), text.c_str(), help.c_str(),
                                           capturing ? kGold
                                           : own     ? kAmber
                                                     : kText);
            const bool sel = s_rowSel[s_section] == s_row - 1;
            if (pressed && idle) s_padPending = i;  // listens once the click / A is let go
            if (idle && (ImGui::IsItemClicked(ImGuiMouseButton_Right) || (sel && s_in.clear))) {
                input::padBind(i, -1);
                s_changed = true;
            }
            ImGui::PopID();
        }
    }
    if (mgs2Pad) {
        infoRow(lang::t("Lower the weapon"),
                settings::get().lowerWeapon == 0 ? std::string(lang::t("OFF")) : std::string(lang::t("STICK CLICK")),
                lang::t("Lower weapon above."), kText);
        infoRow(
            lang::t("Menus: confirm / cancel"), padName("A / B", lang::t("CROSS / CIRCLE")),
            lang::t("In menus, the title and the codec the face buttons confirm and cancel by position, whatever the "
                    "actions above use."),
            kText);
        if (input::padCustomized() && buttonRow(lang::t("Reset buttons"), lang::t("MGS2 LAYOUT'S"),
                                                lang::t("Back to the Master Collection layout's own buttons.")))
            input::padResetBindings(), s_changed = true;
    }
}

// what each GameCube button does in play (the GameCube layout and the keyboard's GameCube keys)
void buttonRows(const std::vector<ControlRow>& rows, bool mgs2Pad) {
    static const char* const kRowActions[] = {
        "WEAPON", "PUNCH", "CRAWL", "ACTION", "FIRST PERSON", "+ B PAUSE, + A CODEC", "ITEMS", "WEAPONS"};
    for (int i = 0; i < int(rows.size()); i++) {
        const ControlRow& row = rows[size_t(i)];
        if (mgs2Pad && i < 8) continue;  // (A, B, X, Y, Z, Start, L, R: the actions above)
        ImGui::PushID(i);
        const std::string rowName = i < int(std::size(kRowActions))
                                        ? std::string(row.name) + "  (" + lang::t(kRowActions[i]) + ")"
                                        : std::string(row.name);
        const bool capturing = s_captureRow == i || s_pendingCapture == i;
        const std::string text = capturing ? std::string(lang::t("PRESS A KEY OR BUTTON...")) : bindingText(row);
        const bool idle = s_captureRow < 0 && s_pendingCapture < 0 && s_pendingHotkey < 0 && !hotkeys::capturing();
        const std::string help = std::string(lang::t("Press ")) + padName("A", lang::t("Cross")) +
                                 lang::t(" / Enter (or click), then the new key or button. ") +
                                 padName("X", lang::t("Square")) + lang::t(" / Delete or a right-click clears it. ") +
                                 padBackName(false) + lang::t(" / Esc cancels.");
        const bool pressed = buttonRow(rowName.c_str(), text.c_str(), help.c_str(), capturing ? kGold : kText);
        const bool sel = s_rowSel[s_section] == s_row - 1;
        if (pressed && idle) s_pendingCapture = i;  // listens once the click / A / Enter is released
        if (idle && (ImGui::IsItemClicked(ImGuiMouseButton_Right) || (sel && s_in.clear))) clearRow(row);
        ImGui::PopID();
    }
}
}  // namespace

void pageControls() {
    const auto rows = controlRows();
    finishCapture(rows);
    if (finishKbmCapture()) s_changed = true;
    if (finishPadCapture()) s_changed = true;
    if (s_padPending >= 0 && !acceptHeld() && !(SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK)) {
        startPadCapture(s_padPending);
        s_padPending = -1;
    }
    if (s_pendingCapture >= 0 && !acceptHeld()) {
        startCapture(s_pendingCapture);
        s_pendingCapture = -1;
    }
    if (s_kbmPending >= 0 && !acceptHeld() && !(SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK)) {
        startKbmCapture(s_kbmPending);
        s_kbmPending = -1;
    }
    if (s_pendingHotkey >= 0 && !acceptHeld()) {
        hotkeys::captureStart(s_pendingHotkey, s_padDevice);
        s_pendingHotkey = -1;
    } else if (hotkeys::capturing() &&
               (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))) {
        hotkeys::captureCancel();  // a click elsewhere
    }
    hotkeys::captureTick();
    if (s_hotkeyWasCapturing && !hotkeys::capturing())
        s_navBackTb = tbNow() + kTbClock / 4;  // (its release is no menu press)
    s_hotkeyWasCapturing = hotkeys::capturing();
    if (touchScreen()) pageTouch();
    heading(lang::t("BUTTON LAYOUT"));
    layoutRows();
    keyboardLayoutRows();
    dpadRows();
    heading(lang::t("CONTROL STICK"));
    stickRows();
    heading(lang::t("C-STICK"));
    cStickRows();
    heading(lang::t("TRIGGERS"));  // (LT items, RT weapons: the pull and the click; never the bumpers)
    if (toggleRow(
            lang::t("Quick change on taps"), settings::get().triggerQuick,
            lang::t(
                "On: a tap of LT / RT (under a fifth of a second) takes the item / weapon off or puts it back on, and "
                "holding it longer opens the window, as in the Master Collection - also with digital triggers and "
                "the keyboard. Off: as on the GameCube, where only a light pull quick-changes and a full pull clicks, "
                "opening the window at once.")))
        s_changed = true;
    triggerMeter();
    heading(lang::t("ON-SCREEN BUTTONS"));
    screenButtonRows();
    heading(lang::t("GYRO AIMING"));
    gyroRows();
    heading(lang::t("INPUT DEVICE"));
    {
        const bool sel = rowBegin(lang::t("Remap"), lang::t("Which device's bindings this page shows and changes."));
        const int step = selector("device", s_padDevice ? lang::t("CONTROLLER") : lang::t("KEYBOARD"), s_padDevice,
                                  !s_padDevice, sel);
        if (step || (sel && (s_in.dx || s_in.accept))) {
            const bool want = step ? step > 0 : (s_in.dx ? s_in.dx > 0 : !s_padDevice);
            s_padDevice = want;
        }
    }
    const bool noPad = s_padDevice && !aurora::pad::port_controller(0);
    if (buttonRow(lang::t("Reset to defaults"), lang::t("RESET"),
                  lang::t("Puts back the original bindings and hotkeys of the device shown.")) &&
        !noPad)
        resetControls();
    if (noPad) {
        ImGui::TextDisabled("%s", lang::t("No controller connected."));
        return;
    }
    if (s_padDevice) {
        SDL_Gamepad* pad = targetGamepad();
        const char* name = pad ? SDL_GetGamepadName(pad) : nullptr;
        ImGui::TextDisabled("%s", name ? name : lang::t("Controller"));
    }
    heading(lang::t("HOTKEYS"));
    hotkeyRows();
    // an action of the keyboard and mouse: its row, with its keys to be changed
    const auto kbmRow = [&](int i) {
        const settings::Settings& st = settings::get();
        ImGui::PushID(1000 + i);
        const bool capturing = s_kbmCaptureRow == i || s_kbmPending == i;
        std::string text;
        if (capturing) {
            text = lang::t("PRESS A KEY OR MOUSE BUTTON...");
        } else {
            for (int c : input::kbmInputs(i)) text += (text.empty() ? "" : " / ") + input::kbmInputLabel(c);
            if (text.empty()) text = "-";
        }
        const bool taken = i == settings::KbmCover && !capturing && input::coverTaken(false);
        if (taken) text += std::string("  ") + lang::t("(TAKEN)");
        const std::string what =
            taken ? lang::t(
                        "The camera mod's own switch (above) or another control has this button or key, and it comes "
                        "first: choose another one here. ")
            : i == settings::KbmCover
                ? lang::t(
                      "Next to a wall, with one of the camera mod's cameras: flat against it, and away from it "
                      "again. ")
                : "";
        const std::string help = what + lang::t(
                                            "Enter or A (or a click), then the new key or mouse button. Delete or a "
                                            "right-click on the row: nothing. Esc cancels.");
        const bool own = !st.kbmBinds[size_t(i)].empty();
        const bool idle = !rebindingNow();
        const bool pressed = buttonRow(lang::t(input::kbmActionLabel(i)), text.c_str(), help.c_str(),
                                       capturing ? kGold
                                       : taken   ? kAmber
                                       : own     ? kAmber
                                                 : kText);
        const bool sel = s_rowSel[s_section] == s_row - 1;
        if (pressed && idle) s_kbmPending = i;  // listens once the click / A / Enter is let go
        if (idle && (ImGui::IsItemClicked(ImGuiMouseButton_Right) || (sel && s_in.clear))) {
            input::kbmBind(i, 0);
            s_changed = true;
        }
        ImGui::PopID();
    };
    if (keyboardRows(kbmRow)) return;
    // the controller in the MGS2 layout: a row per action (its A, B, X, Y, Z and Start rows below are
    // the layout's, so they are left out there)
    const bool mgs2Pad = s_padDevice && settings::get().buttonLayout == 0;
    if (!mgs2Pad) heading(lang::t("GAMECUBE CONTROLLER"));
    if (!s_padDevice) kbmRow(settings::KbmCover);
    padRows(mgs2Pad);
    if (mgs2Pad) heading(lang::t("GAMECUBE CONTROLLER: STICKS, D-PAD"));
    buttonRows(rows, mgs2Pad);
}

}  // namespace menu_impl
}  // namespace rt::gfx
