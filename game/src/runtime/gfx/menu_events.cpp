// The menu's own keys and buttons: what opens it, closes it and what the title's code answers.
#include "menu_letters_internal.h"

namespace rt::gfx {
void menuImGuiInit(const void*) {
    ImGuiIO& io = ImGui::GetIO();
    // the menu does its own navigation (above); ImGui's would move a second cursor
    io.ConfigFlags &= ~(ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard);
    // Windows' Bahnschrift; on other platform one shipped next to the program (the other platform's
    // share/MGSTT/font.ttf, a condensed DejaVu) or the system's DejaVu / Noto
    std::vector<std::string> fonts;
    if (const char* f = rt::envGet("MGSTT_FONT")) fonts.push_back(f);
#if defined(_WIN32)
    fonts.push_back(lang::t("C:\\Windows\\Fonts\\bahnschrift.ttf"));
    static constexpr const char* kCjkFonts[] = {"C:\\Windows\\Fonts\\YuGothM.ttc", "C:\\Windows\\Fonts\\msgothic.ttc",
                                                "C:\\Windows\\Fonts\\malgun.ttf"};
#else
    if (const char* base = SDL_GetBasePath()) fonts.push_back(std::string(base) + "font.ttf");
    for (const char* f : {"/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed.ttf",
                          "/usr/share/fonts/TTF/DejaVuSansCondensed.ttf",
                          "/usr/share/fonts/dejavu-sans-fonts/DejaVuSansCondensed.ttf",
                          "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
                          "/usr/share/fonts/noto/NotoSans-Regular.ttf",
                          "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
                          "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
                          "/system/fonts/RobotoCondensed-Regular.ttf", "/system/fonts/Roboto-Regular.ttf"})  // (Android)
        fonts.push_back(f);
    static constexpr const char* kCjkFonts[] = {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                                                "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
                                                "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc",
                                                "/system/fonts/NotoSansCJK-Regular.ttc"};
#endif
    for (const std::string& path : fonts) {
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) continue;
        fclose(f);
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        // MGSTT port: the Japanese and Korean texts' glyphs from the system's CJK fonts, merged into each
        static ImVector<ImWchar> cjk;
        if (cjk.empty()) {
            ImFontGlyphRangesBuilder rb;
            lang::cjkGlyphs(rb);
            vraw::letters([&](const char* t) { rb.AddText(t); });
            vrBriefLetters([&](const char* t) { rb.AddText(t); });
            rb.BuildRanges(&cjk);
        }
        auto mergeCjk = [&](float px) {
            for (const char* f : kCjkFonts) {
                FILE* t = fopen(f, "rb");
                if (!t) continue;
                fclose(t);
                ImFontConfig m;
                m.MergeMode = true;
                m.OversampleH = 1;
                io.Fonts->AddFontFromFileTTF(f, px, &m, cjk.Data);
            }
        };
        s_font = io.Fonts->AddFontFromFileTTF(path.c_str(), kFontPx, &cfg);
        if (s_font) mergeCjk(kFontPx);
        s_fontBig = io.Fonts->AddFontFromFileTTF(path.c_str(), kBigPx, &cfg);
        if (s_fontBig) mergeCjk(kBigPx);
        if (s_font && s_fontBig) break;
    }
    if (!s_font) s_font = s_fontBig = io.Fonts->AddFontDefault();
    // the game's letters over the Latin ones, then the atlas built here to draw them in
    mgsGlyphsAdd(s_font, kFontPx, 2.f);
    if (s_fontBig != s_font) mgsGlyphsAdd(s_fontBig, kBigPx, 1.f);
    if (!s_mgsGlyphs.empty()) {
        io.Fonts->Build();
        mgsGlyphsFill();
    }
    applyStyle();
}

static bool titleKonamiKey(const SDL_Event& e) {
    if (!titleAwaitingStart() || menuOpen() || e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        s_konamiKeys = {};
        return false;
    }
    if (e.type != SDL_EVENT_KEY_DOWN || e.key.repeat || (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)))
        return false;
    char token = '\0';
    switch (e.key.scancode) {
    case SDL_SCANCODE_UP: token = 'u'; break;
    case SDL_SCANCODE_DOWN: token = 'd'; break;
    case SDL_SCANCODE_LEFT: token = 'l'; break;
    case SDL_SCANCODE_RIGHT: token = 'r'; break;
    case SDL_SCANCODE_B: token = 'b'; break;
    case SDL_SCANCODE_A: token = 'a'; break;
    default: return false;
    }
    const bool accepted = s_konamiKeys.press(token);
    static const bool trace = envFlag("MGSTT_KONAMI_TRACE");
    if (trace) logf("konami", "keyboard %c: %u/10", token, accepted ? 10 : s_konamiKeys.matched);
    if (!accepted) return false;
    s_usingPad = false;
    setOpen(true);
    secretOpen();
    return true;
}

void titleKonamiPollPads() {
    if (!titleAwaitingStart() || menuOpen() || s_launcher) {
        s_konamiKeys = {};
        s_konamiPads.clear();
        return;
    }
    input::JoystickAccess access;
    if (!access) return;
    static constexpr SDL_GamepadButton buttons[] = {SDL_GAMEPAD_BUTTON_DPAD_UP,   SDL_GAMEPAD_BUTTON_DPAD_DOWN,
                                                    SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
                                                    SDL_GAMEPAD_BUTTON_EAST,      SDL_GAMEPAD_BUTTON_SOUTH};
    static constexpr char tokens[] = "udlrba";
    static const bool trace = envFlag("MGSTT_KONAMI_TRACE");
    for (auto& [id, state] : s_konamiPads) state.seen = false;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    bool accepted = false;
    for (int i = 0; ids && i < count && !accepted; ++i) {
        SDL_Gamepad* pad = SDL_GetGamepadFromID(ids[i]);
        if (!pad) continue;
        unsigned held = 0;
        for (unsigned j = 0; j < std::size(buttons); ++j)
            if (SDL_GetGamepadButton(pad, buttons[j])) held |= 1u << j;
        auto [it, first] = s_konamiPads.try_emplace(ids[i]);
        KonamiPad& state = it->second;
        const unsigned pressed = first ? 0 : held & ~state.held;
        state.held = held;
        state.seen = true;
        if (pressed & (pressed - 1)) {
            state.code = {};
            if (trace) logf("konami", "gamepad %u: overlapping presses, progress reset", unsigned(ids[i]));
            continue;
        }
        for (unsigned j = 0; j < std::size(buttons); ++j) {
            if (!(pressed & (1u << j))) continue;
            accepted = state.code.press(tokens[j]);
            if (trace)
                logf("konami", "gamepad %u %c: %u/10", unsigned(ids[i]), tokens[j], accepted ? 10 : state.code.matched);
        }
    }
    SDL_free(ids);
    std::erase_if(s_konamiPads, [](const auto& entry) { return !entry.second.seen; });
    if (accepted) {
        s_usingPad = true;
        setOpen(true);
        secretOpen();
    }
}

// The pause menu (F1, a tap of Back, Back + Start) opens in play, in the story's cutscenes and over the
// codec - not at boot, on the title and its menus (n_*: title, card, game over...), in the pre-intro (demo50a), in the
// credits (ending), over the save list or the main menu. The Konami code (secret menu) and the Options' PC SETTINGS
// row are not this. MGSTT_PAUSE_ANYWHERE=1: anywhere, as before.
bool pauseMayOpen() {
    static const bool anywhere = envFlag("MGSTT_PAUSE_ANYWHERE");
    if (anywhere || s_open) return true;
    const std::string st = currentStage();
    const char* why = st.empty() || st == "init" ? "booting"
                      : gameInTitle()            ? "the title and its menus"
                      : st == "demo50a"          ? "the pre-intro"
                      : st == "ending"           ? "the credits"
                      : cardListShown()          ? "the save list"
                      : titleMenuUp()            ? "the main menu"
                                                 : nullptr;
    if (!why) return true;
    static u64 toldTb = 0;
    if (tbNow() - toldTb > kTbClock) {
        toldTb = tbNow();
        logf("menu", "pause: not here (%s, stage %s)", why, st.empty() ? "-" : st.c_str());
    }
    return false;
}

void menuEvent(const void* p) {
    const SDL_Event& e = *static_cast<const SDL_Event*>(p);
    if (((e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER)) ||
         (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_START)) &&
        bootRemakeSkipRequest())
        return;
    if (touchEditing()) return;  // Arrange controls takes the back key (gfx/touch.cpp)
    if (rebindingNow()) return;  // rebinding takes these
    if (s_launcher) {  // no opening or closing: Esc only leaves the folder browser / the disc page
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_ESCAPE && !s_textEditing) menuStepBack();
        return;
    }
    if (titleKonamiKey(e)) return;
    if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
        if (e.key.key == SDLK_F8 && !s_open && realtimeCodecToggleView()) return;
        if (e.key.key == SDLK_F1 || e.key.key == SDLK_AC_BACK) {  // (AC_BACK: other platform's back button / gesture)
            logf("menu", "F1: %s", s_open ? "close" : "open");
            s_usingPad = false;
            if (!s_open) s_padDevice = false;  // Controls shows the keyboard's
            if ((!s_open && pauseMayOpen()) || (s_open && settingsMayLeave(true))) setOpen(!s_open);
        } else if (e.key.key == SDLK_ESCAPE && s_open && s_prompt) {  // (the unsaved question - Esc stays)
            s_prompt = 0;
        } else if (e.key.key == SDLK_ESCAPE && s_open && !s_textEditing) {
            if (!menuStepBack() &&
                settingsMayLeave(!(!s_pause && s_fromPause))) {  // (the folder browser / the disc page: back a step)
                if (!s_pause && s_fromPause) {  // (back to the pause menu)
                    s_pause = true;
                    s_secret = false;
                    if (s_section >= SectionCount) s_section = Graphics;
                } else {
                    logf("menu", "Esc: close");
                    setOpen(false);
                }
            }
        }
    } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        // Back toggles the menu when it is let go with nothing else pressed meanwhile: Back + RB
        // and the other hotkeys hold it too
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) {
            s_backDown = true;
            s_backChord = false;
        } else if (s_backDown) {
            s_backChord = true;
            // Back + Start: this menu (in the MGS2 button layout a tap of Back is the codec)
            if (e.gbutton.button == SDL_GAMEPAD_BUTTON_START && (!automatedRun() || rt::envGet("MGSTT_HOTKEY_TEST"))) {
                logf("menu", "controller Back + Start: %s", s_open ? "close" : "open");
                s_usingPad = true;
                if (!s_open) s_padDevice = aurora::pad::port_controller(0) != 0;
                if ((!s_open && pauseMayOpen()) || (s_open && settingsMayLeave(true))) {
                    setOpen(!s_open);
                    // (issue #7) the optional art missing: opened on its row, to download it
                    // (past the pause menu, as its SETTINGS row goes: B steps back to it)
                    if (s_open && (!artCoversHere() || !artBoxHere())) {
                        s_section = Game;
                        s_artFocus = true;
                        if (s_pause) {
                            s_pause = false;
                            s_fromPause = true;
                            s_scrollToSel = true;
                        }
                    }
                }
            }
        }
    } else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && s_backDown && e.gaxis.value > 16000 &&
               (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
        s_backChord = true;
    } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP && e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) {
        const bool toggle = s_backDown && !s_backChord && (!automatedRun() || rt::envGet("MGSTT_HOTKEY_TEST"));
        s_backDown = false;
        // a tap of Back opens our pause menu, as the - in every
        // layout; the MGS2 layout's codec (its View) is the pause menu's CODEC row. View bound to another of the
        // layout's actions (CONTROLS): input.cpp plays that action instead
        if (toggle && !s_open && !s_launcher && (input::padActionButtons() & (1u << SDL_GAMEPAD_BUTTON_BACK)) &&
            gameInPlay()) {
        } else if (toggle) {
            logf("menu", "controller Back: %s", s_open ? "close" : "open");
            s_usingPad = true;
            if (!s_open) s_padDevice = aurora::pad::port_controller(0) != 0;  // Controls shows the controller's
            if ((!s_open && pauseMayOpen()) || (s_open && settingsMayLeave(true))) setOpen(!s_open);
        }
    }
}

void toast(const std::string& text, double seconds) {
    s_toast = lang::t(text);
    s_toastTb = tbNow();
    s_toastSecs = std::max(seconds, 1.0);
}

// The aspect Aurora renders at: the setting's, or the window's (-1) up to settings::kMaxAspect -
// a wider window gets a fixed 48:9 frame with bars at the sides.
float s_appliedAspect = 0.f;

static float displayAspect() {
    const float a = settings::aspectValue(settings::get().aspect);
    if (a > 0.f) return std::min(a, settings::kMaxAspect);
    int w = 0, h = 0;
    if (SDL_Window* win = aurora_get_window()) SDL_GetWindowSizeInPixels(win, &w, &h);
    return w > 0 && h > 0 && float(w) / float(h) > settings::kMaxAspect ? settings::kMaxAspect : -1.f;
}

void applyDisplayAspect() {
    const float a = displayAspect();
    if (a == s_appliedAspect) return;  // (AuroraSetDisplayAspect drains the GX worker)
    s_appliedAspect = a;
    AuroraSetDisplayAspect(a);
}

}  // namespace rt::gfx
