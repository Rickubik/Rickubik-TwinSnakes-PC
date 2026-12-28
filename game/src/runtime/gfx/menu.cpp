// In-game settings menu: Dear ImGui (through Aurora), drawn over the game's frame. F1 or the
// controller's Back/Select button (the GameCube pad has none, so the game never sees it) opens
// and closes it - Back when it is let go without another button pressed meanwhile, since Back
// also starts the save state hotkeys (Back + RB); Escape or the controller's B closes it. While
// it is open the game sees idle controllers (input.cpp, which also keeps buttons held when it
// closes from the game).
//
// Tabs run along the top: LB / RB (Q / E, Tab) switch them. The d-pad or the left stick (arrow
// keys) moves through a page's rows and left / right changes the selected value; A (Enter)
// toggles or picks, X (Delete) clears a binding. The mouse works everywhere too.
//
// The look: a tactical terminal in the spirit of the series (an original design, nothing drawn
// from the game): green phosphor type and frame lines on a near-black chamfered panel with
// scanlines, alert red for the active tab, markers and the status lamp, a cyan marker on the
// selected row, a radar grid with a slow sweep behind the panel, Bahnschrift (Windows'
// DIN-style face) for type. The palette's names are older than its colors (kGold is the primary
// green, kAmber the selection cyan, kHolo the secondary green).

#include "menu_internal.h"

namespace rt::gfx {
namespace menu_impl {

// ---------------------------------------------------------------------------------------
// theme
// ---------------------------------------------------------------------------------------

ImU32 alpha(ImU32 c, int a) { return (c & ~IM_COL32_A_MASK) | (ImU32(std::clamp(a, 0, 255)) << IM_COL32_A_SHIFT); }
ImVec4 vec(ImU32 c, float a) {
    ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
    if (a >= 0.f) v.w = a;
    return v;
}

ImFont* s_font = nullptr;     // body text
ImFont* s_fontBig = nullptr;  // titles

void applyStyle() {
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 0.f;
    st.ChildRounding = 0.f;
    st.FrameRounding = 2.f;
    st.PopupRounding = 2.f;
    st.GrabRounding = 2.f;
    st.WindowBorderSize = 0.f;
    st.ChildBorderSize = 0.f;
    st.FrameBorderSize = 1.f;
    st.PopupBorderSize = 1.f;
    st.ScrollbarSize = 10.f;
    ImVec4* c = st.Colors;
    c[ImGuiCol_Text] = vec(kText);
    c[ImGuiCol_TextDisabled] = vec(kDim);
    c[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = ImVec4(0.02f, 0.07f, 0.04f, 0.98f);
    c[ImGuiCol_Border] = vec(kGold, 0.35f);
    c[ImGuiCol_FrameBg] = ImVec4(0.04f, 0.11f, 0.07f, 0.90f);
    c[ImGuiCol_FrameBgHovered] = vec(kHolo, 0.22f);
    c[ImGuiCol_FrameBgActive] = vec(kHolo, 0.35f);
    c[ImGuiCol_Button] = ImVec4(0.05f, 0.13f, 0.08f, 0.92f);
    c[ImGuiCol_ButtonHovered] = vec(kHolo, 0.30f);
    c[ImGuiCol_ButtonActive] = vec(kAmber, 0.65f);
    c[ImGuiCol_Header] = vec(kAmber, 0.22f);
    c[ImGuiCol_HeaderHovered] = vec(kHolo, 0.28f);
    c[ImGuiCol_HeaderActive] = vec(kAmber, 0.45f);
    c[ImGuiCol_CheckMark] = vec(kGold);
    c[ImGuiCol_SliderGrab] = vec(kAmber);
    c[ImGuiCol_Separator] = vec(kGold, 0.25f);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0.2f);
    c[ImGuiCol_ScrollbarGrab] = vec(kGold, 0.25f);
    c[ImGuiCol_ScrollbarGrabHovered] = vec(kGold, 0.45f);
    c[ImGuiCol_ScrollbarGrabActive] = vec(kAmber, 0.7f);
    c[ImGuiCol_NavCursor] = vec(kAmber);
    c[ImGuiCol_TextSelectedBg] = vec(kHolo, 0.35f);
}

// text with letter spacing (tracking) and an optional glow, at a size in pixels
void drawText(ImDrawList* dl, ImFont* font, float px, ImVec2 at, ImU32 col, const char* text, float tracking,
              ImU32 glow) {
    if (!font) font = ImGui::GetFont();
    text = lang::t(text);  // (the chosen language)
    auto pass = [&](ImVec2 p, ImU32 c) {
        for (const char* s = text; *s;) {  // one character at a time (UTF-8: accents, Japanese, Korean)
            const unsigned char lead = static_cast<unsigned char>(*s);
            const int len = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
            char buf[5] = {};
            int k = 0;
            for (; k < len && s[k]; k++) buf[k] = s[k];
            dl->AddText(font, px, p, c, buf);
            p.x += font->CalcTextSizeA(px, FLT_MAX, 0.f, buf).x + tracking;
            s += k;
        }
    };
    if (glow) {
        const float r = std::max(1.f, px * 0.05f);
        for (int i = 0; i < 8; i++) {
            const float a = float(i) * 0.785398f;
            pass(ImVec2(at.x + std::cos(a) * r, at.y + std::sin(a) * r), glow);
        }
    }
    pass(at, col);
}
float textWidth(ImFont* font, float px, const char* text, float tracking) {
    if (!font) font = ImGui::GetFont();
    text = lang::t(text);
    size_t n = 0;  // characters (UTF-8), for the gaps between them
    for (const char* s = text; *s; s++)
        if ((static_cast<unsigned char>(*s) & 0xC0) != 0x80) n++;
    return font->CalcTextSizeA(px, FLT_MAX, 0.f, text).x + tracking * float(n > 0 ? n - 1 : 0);
}

// a text on lines of a width: between words (Korean's too) and, in Japanese, which has none, between letters. There a
// line never begins with a mark that closes (comma, stop, bracket, long vowel, small kana) nor ends with one that opens
std::vector<std::string> wrapText(const std::string& text, float px, float room, float tracking) {
    static const std::string kClose =
        "\xE3\x80\x81 \xE3\x80\x82 \xE3\x80\x8D \xE3\x80\x8F \xE3\x83\xBB \xE3\x83\xBC "
        "\xEF\xBC\x81 \xEF\xBC\x89 \xEF\xBC\x8C \xEF\xBC\x9A \xEF\xBC\x9F "
        "\xE3\x81\x81 \xE3\x81\x83 \xE3\x81\x85 \xE3\x81\x87 \xE3\x81\x89 \xE3\x81\xA3 "
        "\xE3\x82\x83 \xE3\x82\x85 \xE3\x82\x87 \xE3\x82\xA1 \xE3\x82\xA3 \xE3\x82\xA5 "
        "\xE3\x82\xA7 \xE3\x82\xA9 \xE3\x83\x83 \xE3\x83\xA3 \xE3\x83\xA5 \xE3\x83\xA7 ";
    static const std::string kOpen = "\xEF\xBC\x88 \xE3\x80\x8C \xE3\x80\x8E ";
    const auto size = [&](size_t at) {
        const unsigned char c = static_cast<unsigned char>(text[at]);
        return size_t(c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4);
    };
    const auto oneOf = [&](const std::string& set, size_t at) {
        return size(at) == 3 && set.find(text.substr(at, 3) + " ") != std::string::npos;
    };
    const auto japanese = [&](size_t at) {
        const unsigned char c = static_cast<unsigned char>(text[at]);
        return c >= 0xE3 && c <= 0xE9;
    };
    const auto closes = [&](size_t at) { return oneOf(kClose, at) || (text[at] && std::strchr(").,:;!?%]", text[at])); };
    std::vector<std::string> lines;
    std::string cur;
    for (size_t i = 0; i < text.size();) {
        size_t n = i;  // the end of the next piece: a word, or a letter with its marks, and the spaces after it
        for (bool open = true; open && n < text.size() && text[n] != ' ';) {
            open = oneOf(kOpen, n);
            if (open || japanese(n)) {
                n += size(n);
            } else {
                while (n < text.size() && text[n] != ' ' && !japanese(n) && !oneOf(kOpen, n)) {
                    open = text[n] == '(';
                    n += size(n);
                }
            }
        }
        while (n < text.size() && closes(n)) n += size(n);
        while (n < text.size() && text[n] == ' ') n++;
        while (n < text.size() && n > i && text[n - 1] == ' ' && std::strchr(":;!?", text[n]) &&
               (n + 1 == text.size() || text[n + 1] == ' '))  // (French: a space before these)
            for (n++; n < text.size() && text[n] == ' ';) n++;
        const std::string piece = text.substr(i, n - i);
        std::string trial = cur + piece;
        while (!trial.empty() && trial.back() == ' ') trial.pop_back();
        if (!cur.empty() && textWidth(s_font, px, trial.c_str(), tracking) > room) {
            while (!cur.empty() && cur.back() == ' ') cur.pop_back();
            lines.push_back(cur);
            cur = piece;
        } else {
            cur += piece;
        }
        i = n;
    }
    while (!cur.empty() && cur.back() == ' ') cur.pop_back();
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

// a panel with two cut corners (top-left, bottom-right), a vertical gradient and a glowing edge
void panel(ImDrawList* dl, ImVec2 a, ImVec2 b, float cut, ImU32 top, ImU32 bottom, ImU32 edge, float thick) {
    const ImVec2 pts[6] = {ImVec2(a.x + cut, a.y), ImVec2(b.x, a.y), ImVec2(b.x, b.y - cut),
                           ImVec2(b.x - cut, b.y), ImVec2(a.x, b.y), ImVec2(a.x, a.y + cut)};
    const int start = dl->VtxBuffer.Size;
    dl->AddConvexPolyFilled(pts, 6, top);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, start, dl->VtxBuffer.Size, a, ImVec2(a.x, b.y), top, bottom);
    if (edge) {
        dl->AddPolyline(pts, 6, alpha(edge, 40), ImDrawFlags_Closed, thick * 5.f);
        dl->AddPolyline(pts, 6, alpha(edge, 70), ImDrawFlags_Closed, thick * 2.5f);
        dl->AddPolyline(pts, 6, edge, ImDrawFlags_Closed, thick);
    }
}

void brackets(ImDrawList* dl, ImVec2 a, ImVec2 b, float len, ImU32 col, float thick) {
    const float o = thick * 3.f;
    const ImVec2 tr[3] = {ImVec2(b.x - len, a.y - o), ImVec2(b.x + o, a.y - o), ImVec2(b.x + o, a.y + len)};
    const ImVec2 bl[3] = {ImVec2(a.x - o, b.y - len), ImVec2(a.x - o, b.y + o), ImVec2(a.x + len, b.y + o)};
    dl->AddPolyline(tr, 3, col, ImDrawFlags_None, thick);
    dl->AddPolyline(bl, 3, col, ImDrawFlags_None, thick);
}

// behind the panel: a faint tactical grid, a radar ring with a slow sweep and blips it lights
void radarBackdrop(ImDrawList* dl, ImVec2 size, float t) {
    const float cell = std::max(24.f, size.y / 18.f);
    for (float x = std::fmod(size.x * 0.5f, cell); x < size.x; x += cell)
        dl->AddLine(ImVec2(x, 0), ImVec2(x, size.y), alpha(kHolo, 14), 1.f);
    for (float y = std::fmod(size.y * 0.5f, cell); y < size.y; y += cell)
        dl->AddLine(ImVec2(0, y), ImVec2(size.x, y), alpha(kHolo, 14), 1.f);
    const ImVec2 c(size.x * 0.5f, size.y * 0.5f);
    const float r = std::hypot(size.x, size.y) * 0.5f;
    for (int k = 1; k <= 4; k++) dl->AddCircle(c, r * float(k) / 4.f, alpha(kHolo, 18), 96, 1.f);
    const float ang = std::fmod(t * 0.6f, 6.2831853f);
    for (int k = 0; k < 24; k++) {  // the sweep: a fading wedge behind its leading edge
        const float a0 = ang - float(k) * 0.02f, a1 = a0 - 0.02f;
        const ImVec2 p0(c.x + std::cos(a0) * r, c.y + std::sin(a0) * r),
            p1(c.x + std::cos(a1) * r, c.y + std::sin(a1) * r);
        dl->AddTriangleFilled(c, p0, p1, alpha(kGold, int(34.f * (1.f - float(k) / 24.f))));
    }
    struct Blip {
        float x, y;
    };
    static std::vector<Blip> blips;
    if (blips.empty()) {
        u32 seed = 0x0DE7EC7u;
        auto rnd = [&seed] {
            seed = seed * 1664525u + 1013904223u;
            return float(seed >> 8) / float(1 << 24);
        };
        for (int i = 0; i < 14; i++) blips.push_back({rnd(), rnd()});
    }
    for (const Blip& b : blips) {
        const ImVec2 p(b.x * size.x, b.y * size.y);
        float d = ang - std::atan2(p.y - c.y, p.x - c.x);  // how long since the sweep passed it
        d = std::fmod(d + 12.566371f, 6.2831853f);
        const float glow = std::max(0.f, 1.f - d / 2.5f);
        if (glow > 0.f) dl->AddCircleFilled(p, std::max(2.f, size.y / 360.f), alpha(kGold, int(150.f * glow)), 10);
    }
}

// ---------------------------------------------------------------------------------------
// state
// ---------------------------------------------------------------------------------------
bool s_open = false;
std::atomic<bool> s_coverNativeOptions{false};
bool s_secret = false;  // the secret menu (the CHEATS page) is up: its red
bool s_resumeAsked = false;  // the pause menu's Return to the game
int s_mgsCapTop = 1, s_mgsBase = 11;  // 'A''s first ink row and the row under its last (the baseline)
int s_footSel = -1;  // the full menu's footer strip chosen; -1: the rows (drawMenu)
bool s_focus = false;  // just opened: focus the window
// The launcher: this menu before the game boots (gx_bridge.cpp runLauncher), with the game's
// start on its first row; B / Esc / F1 / Back do not close it. s_launch: start was chosen.
bool s_launcher = false, s_launch = false;
u64 s_fpsFrames = 0, s_fpsTb = 0;
float s_fps = 0.f;
int s_previewFrame = 0;  // the frame the disc change preview started at
// automated runs: nobody's controller drives the menu (or opens it over a scripted test)
bool automatedRun() {
    static const bool automated = envFlag("MGSTT_BACKGROUND") || envFlag("MGSTT_HEADLESS") || rt::envGet("MGSTT_INPUT");
    return automated;
}
// MGSTT_MENU_PAD_TEST=1 (automated runs): a virtual gamepad drives the menu (padSelfTest)
bool padTest() {
    static const bool on = envFlag("MGSTT_MENU_PAD_TEST") && automatedRun();
    return on;
}

int s_section = 0;
int s_rowSel[SectionAll] = {};    // each page's selected row
int s_rowCount[SectionAll] = {};  // the rows each page had when it was last drawn

}  // namespace menu_impl

// ---------------------------------------------------------------------------------------
// interface
// ---------------------------------------------------------------------------------------
bool menuOpen() { return s_open || s_exitOpen.load(); }
bool menuCoversNativeOptions() { return s_coverNativeOptions.load(); }
// the window closed: the exit dialog (false: quit at once - the launcher, automated runs)
bool menuRequestExit() {
    if (s_launcher || automatedRun() || envFlag("MGSTT_NO_EXIT_CONFIRM")) return false;
    s_exitWanted = true;
    return true;
}
void menuRequestTitleExit() {
    s_exitWanted = true;
    logf("menu", "main menu: quit selected");
}
// the Options screen's PC SETTINGS (hle_game.cpp, the game thread): the full menu at the next frame;
// B closes it, back to the game's Options
std::atomic<bool> s_wantSettings{false};
std::atomic<const char*> s_wantPage{nullptr};
void menuOpenSettings(const char* page) { s_wantPage = page, s_wantSettings = true; }
void menuTouchScroll(float dy) { s_touchScroll += dy; }
void* menuFontHandle() { return s_font; }
bool launcherShowing() { return s_launcher; }

// --install: this launcher is the installer (pageInstall)
void menuSetInstaller() { s_install = true; }

void launcherOpen() {
    s_launcher = true;
    s_launch = false;
    s_section = Game;
    s_rowSel[Game] = 0;  // Start game: Enter / A right away
    s_usingPad = SDL_HasGamepad();  // (button hints; the first input decides after that)
    s_padDevice = s_usingPad && aurora::pad::port_controller(0) != 0;  // (the Controls page's device)
    setOpen(true);
    s_pause = false;  // (the launcher is the full menu)
    if (!s_install && (!discReady() || !discSecondFound()))
        discPageOpen();  // (a disc missing: that first; Start game on top)
    else contentOfferOnce();
}

void launcherSetDisc(const std::string& path, const std::string& note) { discSet(path, note); }
std::string launcherDisc() { return s_discPath; }

// one frame of the launcher, inside an ImGui frame; true: the player started the game
bool launcherFrame() {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx || !ctx->WithinFrameScope) return false;
    modsPoll();
    updatePoll();
    const float t = float(double(SDL_GetTicks()) / 1000.0);
    drawMenu(settings::get(), t);
    if (s_open) bindSelfTest();
    padSelfTest();
    // MGSTT_LAUNCHER_AUTO=<seconds> (tests): start the game that long after the launcher opened
    static const char* autoEnv = rt::envGet("MGSTT_LAUNCHER_AUTO");
    static const u64 openedTb = tbNow();
    // MGSTT_LAUNCHER_DISC=<path>[|<path>] (tests): those paths entered on disc 1's path row 1 s after
    // the launcher opened (MGSTT_LAUNCHER_DISC2: on disc 2's, those first), each a second after the last
    static const char* discEnv[2] = {rt::envGet("MGSTT_LAUNCHER_DISC"), rt::envGet("MGSTT_LAUNCHER_DISC2")};
    static size_t discAt[2] = {0, 0};
    static int discNext = 1;
    if (double(tbNow() - openedTb) / double(kTbClock) >= double(discNext))
        for (int slot = 1; slot >= 0; slot--) {
            const std::string list = discEnv[slot] ? discEnv[slot] : "";
            if (discAt[slot] >= list.size()) continue;
            const size_t end = std::min(list.find('|', discAt[slot]), list.size());
            const std::string one = list.substr(discAt[slot], end - discAt[slot]);
            discAt[slot] = end + 1;
            discNext++;
            if (!discPageShown()) discPageOpen();
            logf("menu", "launcher: MGSTT_LAUNCHER_DISC%s %s: %s", slot ? "2" : "", one.c_str(),
                 discPick(one, slot) ? "taken" : "refused");
            break;
        }
    // MGSTT_LAUNCHER_BROWSE=<folder> (screenshots): the disc browser on that folder
    static const char* browseEnv = rt::envGet("MGSTT_LAUNCHER_BROWSE");
    static bool browseDone = false;
    if (browseEnv && !browseDone) {
        browseDone = true;
        discPageOpen();
        browseBegin(BrowseMode::Disc, Game, browseEnv);
    }
    if (autoEnv && double(tbNow() - openedTb) / double(kTbClock) >= atof(autoEnv)) {
        logf("menu", "launcher: MGSTT_LAUNCHER_AUTO start");
        s_launch = true;
    }
    if (s_launch && !discReady()) {  // (no game without its disc)
        s_launch = false;
        discPageOpen();
    }
    if (!s_launch) return false;
    s_launcher = s_launch = false;
    setOpen(false);
    return true;
}

// HUD anchoring: wanted by the game's state (hle_game.cpp: in play, the setting on), and applied
// while the frames shown draw the 3D scene (hudFrameEnd, from the bridge's end of frame). The
// codec opens in play but is all 2D: its portraits sit at the sides of the 4:3 frame and moved to
// the screen edges while the lines joining them to the frequency panel stayed - it keeps its 4:3
// layout. (The frame after the codec opens or closes follows one frame late.)
static bool s_hudWanted = false, s_frameWorld = false;
void setHudAnchoring(bool on) { s_hudWanted = on; }
bool frameHadWorld() { return s_frameWorld; }
void hudFrameEnd(bool world) {
    s_frameWorld = world;
    static bool last = false;
    const bool on = s_hudWanted && world;
    if (on != last) AuroraSetHudAnchoring(last = on);
    // The item window and the weapon window in play (the game's flags): laid out in the 4:3 frame
    // from its left / right edge - the list there, the description panel, LIFE and EQUIP next to
    // it - so in widescreen the whole window goes to that edge (Aurora's HUD window side), not just
    // the list.
    static int lastSide = 0;
    static bool lastOpening = false;
    bool opening = false;
    const int side = on ? hudWindowSide(&opening) : 0;
    if (side != lastSide) AuroraSetHudWindowSide(lastSide = side);
    if (opening != lastOpening) AuroraSetHudWindowOpening(lastOpening = opening);
    // Aiming in first person (the Stinger's sight): markers that follow a target go where the game
    // put them; not behind the pause screen (its map's rails are slanted lines too)
    static bool lastAim = false;
    const bool aim = on && firstPersonAim() && !gamePaused();
    if (aim != lastAim) AuroraSetHudAimView(lastAim = aim);
    // Letterbox (the setting): the bars of cutscenes and event cameras kept, left out or filled (Aurora)
    static int lastBars = -1;
    const int bars = settings::get().noLetterbox ? 1 : 0;
    if (bars != lastBars) AuroraSetNoLetterbox((lastBars = bars) != 0);
    // Cutscenes centered (the setting): the picture between the bars moved to the middle (Aurora)
    AuroraSetCenterCinematics(settings::get().centerCutscenes);
    // The heliport's night with the night sky (its package's 15%): the world's lit
    // base and the fog at that share (Aurora patch 0061; MGSTT_NIGHT_BASE=<0-63> tries another)
    static const int nightPct = [] {
        const char* e = rt::envGet("MGSTT_NIGHT_BASE");
        const int v = e && *e ? std::atoi(e) : 15;
        return v >= 0 && v < 64 ? v : 15;
    }();
    static int lastNight = -1;
    const int night = settings::get().darkSky && nightArea() ? nightPct : 0;
    if (night != lastNight) {
        AuroraSetNightBase(u8(lastNight = night));
        logf("gfx", "heliport night: %s (world base and fog at %d%%)", night ? "on" : "off", nightPct);
    }
}

// Perspective aspects the game's cameras were widened to (hle_CameraSetup): Aurora shows those
// projections as they are. The latest 8; Aurora hears of each new one once.
void noteWidenedAspect(float aspect) {
    static float list[8] = {};
    static u32 count = 0, next = 0;
    for (u32 i = 0; i < count; i++)
        if (std::abs(list[i] - aspect) < 0.0005f) return;
    list[next] = aspect;
    next = (next + 1) % 8;
    count = std::min<u32>(count + 1, 8);
    AuroraSetWidenedAspects(list, count);
    logf("wide", "widened camera aspect %.4f", aspect);
}

}  // namespace rt::gfx
