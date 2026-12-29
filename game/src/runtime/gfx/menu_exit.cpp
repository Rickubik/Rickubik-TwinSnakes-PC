// The settings menu: the exit dialog.
#include "menu_internal.h"
#include "../dev_saves.h"

// --- the exit dialog --------------------------------------------------------------------------------
// The exit dialog: closing the window (its X, Alt+F4) asks first - QUIT GAME, all unsaved
// progress will be lost, are you sure? - OK / CANCEL, CANCEL chosen at first, in the menu's face on a dark teal panel,
// the game's "!" as it opens. Left / right (or the mouse) choose, A / Enter takes it, B / Esc cancels; while it is up
// the game gets no input. A second close while it is up quits at once. Not in the launcher, not in automated runs,
// not with MGSTT_NO_EXIT_CONFIRM=1: closing quits at once.
namespace rt::gfx {
namespace menu_impl {

std::atomic<bool> s_exitOpen{false};
int s_exitSel = 1;  // 0 OK, 1 CANCEL

// false when the dialog closed (cancelled); OK quits from here
u64 s_exitQuitAt = 0;  // (OK with the PSX gunshot: when to quit)
constexpr u64 kExitFadeMs = 900;  // OK: the fade to black before closing
// the exit dialog 1:1: its 640x360
// canvas, its panel and rule, its art - EN and PT-BR in the HD main-menu face (exit_art.inc: pictures in
// ui-reference, quarter-size glows) - at its scales and places. The other languages: the same places, the menu's
// letters as tall as the art's capitals (42 rows of its 4x cell).
#include "exit_art.inc"
struct ExitArt {
    ImTextureID text = 0, glow = 0;
    int w = 0, h = 0, cap = 0, gw = 0, gh = 0;
};
ExitArt s_exitArt[2][5];
int s_exitArtState = 0;  // 0 not made, 1 ready, 2 failed
bool exitPng(const char* file, int w, int h, std::vector<unsigned char>& rgba) {
    int pw = 0, ph = 0;
    return readPng(uiReferenceDir() / file, rgba, pw, ph) && pw == w && ph == h;
}
bool exitArtReady() {
    if (s_exitArtState == 0) {
        s_exitArtState = 2;
        std::vector<unsigned char> rgba;
        bool ok = true;
        for (int l = 0; l < 2 && ok; l++)
            for (int i = 0; i < 5 && ok; i++) {
                const MgsExitArt& a = exit_art[l][i];
                ExitArt& e = s_exitArt[l][i];
                e.w = a.w, e.h = a.h, e.cap = a.cap_top, e.gw = a.gw, e.gh = a.gh;
                ok = exitPng(a.text, a.w, a.h, rgba);
                if (ok) e.text = aurora_imgui_add_texture(uint32_t(a.w), uint32_t(a.h), rgba.data());
                ok = ok && exitPng(a.glow, a.gw, a.gh, rgba);
                if (ok) e.glow = aurora_imgui_add_texture(uint32_t(a.gw), uint32_t(a.gh), rgba.data());
                ok = ok && e.text && e.glow;
            }
        if (ok) s_exitArtState = 1;
        logf("menu", "exit dialog: art %s", ok ? "ready (EN, PT-BR)" : "failed: the menu's letters");
    }
    return s_exitArtState == 1;
}

bool drawExit() {
    if (s_exitQuitAt && SDL_GetTicks() >= s_exitQuitAt) quitToDesktop();
    pollNav(true);
    if (!s_exitQuitAt) menuNavSounds(false);  // (the cursor and back; OK has its gunshot)
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 disp = io.DisplaySize;
    const float k = std::min(disp.x / 640.f, disp.y / 360.f);
    const float ox = (disp.x - 640.f * k) * 0.5f, oy = (disp.y - 360.f * k) * 0.5f;
    auto P = [&](float x, float y) { return ImVec2(ox + x * k, oy + y * k); };
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    auto fill = [&](float x, float y, float w, float h, ImU32 c) { dl->AddRectFilled(P(x, y), P(x + w, y + h), c); };
    dl->AddRectFilled(ImVec2(0, 0), disp, IM_COL32(0, 0, 0, 150));
    // the panel: dark teal glass with a thin frame, as the menu's own boxes
    const float px = 92.f, py = 98.f, pw = 456.f, ph = 166.f, line = 0.6f;
    const ImU32 edge = IM_COL32(120, 165, 165, 220);
    fill(px, py, pw, ph, IM_COL32(0, 9, 11, 222));
    fill(px, py, pw, line, edge);
    fill(px, py + ph - line, pw, line, edge);
    fill(px, py, line, ph, edge);
    fill(px + pw - line, py, line, ph, edge);
    fill(px + 3.f, py + 3.f, pw - 6.f, line * 0.5f, IM_COL32(60, 95, 95, 160));
    const std::string lc = settings::languageNow();
    const int artLang = lc == "pt-br" ? 1 : (lc.empty() || lc == "en") ? 0 : -1;
    const bool art = artLang >= 0 && exitArtReady();
    const char* words[5] = {lang::t("QUIT GAME"), lang::t("ALL UNSAVED PROGRESS WILL BE LOST."),
                            lang::t("ARE YOU SURE?"), lang::t("OK"), lang::t("CANCEL")};
    // one text centred on cx, its capitals' top on capY (canvas units); its box (canvas units) out
    auto text = [&](int i, float cx, float capY, float scale, int shade, int glowA, float room, float box[4]) {
        if (art) {
            const ExitArt& e = s_exitArt[artLang][i];
            const float x = cx - float(e.w) * scale * 0.5f, y = capY - float(e.cap) * scale;
            if (glowA)
                dl->AddImage(e.glow, P(x, y), P(x + float(e.gw) * 4.f * scale, y + float(e.gh) * 4.f * scale),
                             ImVec2(0, 0), ImVec2(1, 1), IM_COL32(150, 220, 220, glowA));
            dl->AddImage(e.text, P(x, y), P(x + float(e.w) * scale, y + float(e.h) * scale), ImVec2(0, 0), ImVec2(1, 1),
                         IM_COL32(shade, shade, shade, 255));
            if (box) box[0] = x, box[1] = y, box[2] = float(e.w) * scale, box[3] = float(e.h) * scale;
            return;
        }
        float fpx = 42.f * scale * k / kMgsCap;
        float w = textWidth(s_font, fpx, words[i]);
        if (w > room * k && w > 0.f) fpx *= room * k / w, w = room * k;
        const ImVec2 c = P(cx, capY);
        drawText(dl, s_font, fpx, ImVec2(c.x - w * 0.5f, c.y - capTop(fpx)), IM_COL32(shade, shade, shade, 255),
                 words[i], 0.f, glowA ? IM_COL32(150, 220, 220, glowA) : 0);
        if (box) box[0] = cx - w / k * 0.5f, box[1] = capY - 12.f * scale, box[2] = w / k, box[3] = 66.f * scale;
    };
    const float cx = 320.f;
    text(0, cx, 114.f, 0.25f, 255, 120, pw - 40.f, nullptr);
    fill(px + 22.f, 136.f, pw - 44.f, line, IM_COL32(90, 130, 130, 200));
    float body = 0.155f;
    if (art) {
        const float widest = float(std::max(s_exitArt[artLang][1].w, s_exitArt[artLang][2].w));
        if (widest * body > pw - 40.f) body = (pw - 40.f) / widest;
    }
    text(1, cx, 152.f, body, 214, 40, pw - 40.f, nullptr);
    text(2, cx, 172.f, body, 214, 40, pw - 40.f, nullptr);
    // the buttons: the chosen one bright with its glow and a line under it
    const float bs = 0.21f, by = 222.f, bx[2] = {240.f, 400.f};
    int clicked = -1;
    for (int i = 0; i < 2; i++) {
        const bool on = s_exitSel == i;
        float box[4];
        text(i ? 4 : 3, bx[i], by, bs, on ? 255 : 118, on ? 150 : 0, 150.f, box);
        const ImVec2 ha = P(box[0] - 12.f, box[1] - 6.f), hb = P(box[0] + box[2] + 12.f, box[1] + box[3] + 6.f);
        if ((io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f) && ImGui::IsMouseHoveringRect(ha, hb, false))
            s_exitSel = i;
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsMouseHoveringRect(ha, hb, false)) clicked = i;
        if (on) fill(box[0] + 8.f * bs, by + 41.f * bs + 4.f, box[2] - 16.f * bs, 0.8f, IM_COL32(190, 235, 235, 235));
        // pressed: a hard red pulse every 0.24 s (sharp attack, quick
        // decay), its glow spreading out of the word and its underline turning red; the fade to black closes over it
        if (i == 0 && s_exitQuitAt) {
            const float since =
                std::max(0.f, float(int64_t(SDL_GetTicks()) - (int64_t(s_exitQuitAt) - int64_t(kExitFadeMs))) / 1000.f);
            const float phase = std::fmod(since, 0.24f) / 0.24f;
            const float pulse =
                settings::get().menuFlashes ? std::exp(-phase * 5.5f) * (since < 0.75f ? 1.f : 0.55f) : 0.5f;
            static const bool tell = automatedRun() && rt::envGet("MGSTT_LOG_EXIT_PULSE");
            if (tell) logf("menu", "exit pulse %.2f at %.3f s", pulse, since);
            const ImVec2 c = P(box[0] + box[2] * 0.5f, box[1] + box[3] * 0.5f);
            const float hw = box[2] * 0.5f * k, hh = box[3] * 0.5f * k;
            for (int r = 6; r >= 1; r--) {
                const float g = float(r) * 3.2f * k * (0.55f + 0.6f * pulse);
                dl->AddRectFilled(ImVec2(c.x - hw - g, c.y - hh - g * 0.7f), ImVec2(c.x + hw + g, c.y + hh + g * 0.7f),
                                  IM_COL32(255, 28, 28, int(std::min(255.f, 62.f * pulse / float(r)))), g);
            }
            dl->AddRect(ImVec2(c.x - hw - 6.f * k, c.y - hh - 4.f * k), ImVec2(c.x + hw + 6.f * k, c.y + hh + 4.f * k),
                        IM_COL32(255, 70, 70, int(220.f * pulse)), 3.f * k, 0, 1.2f * k);
            text(3, bx[i], by, bs, 255, 0, 150.f, box);
            fill(box[0] + 8.f * bs, by + 41.f * bs + 4.f, box[2] - 16.f * bs, 1.1f,
                 IM_COL32(255, 60, 60, int(150.f + 105.f * pulse)));
        }
    }
    if (s_exitQuitAt) {  // (quitting: the gunshot plays out)
        // the picture fades to black over
        // everything, the panel too, and the program closes at the end. MGSTT_EXIT_FADE=0: the old 650 ms cut.
        const float left = float(s_exitQuitAt) - float(SDL_GetTicks());
        const float u = std::clamp(1.f - left / float(kExitFadeMs), 0.f, 1.f), e = u * u * (3.f - 2.f * u);
        ImDrawList* top = ImGui::GetForegroundDrawList();
        top->AddRectFilled(ImVec2(0, 0), disp, IM_COL32(0, 0, 0, int(255.f * e + 0.5f)));
        if (u < 0.35f)  // (the red edge of the game's menus closing in, as its own screens do)
            top->AddRectFilled(ImVec2(0, disp.y * 0.5f * (1.f - u / 0.35f) - 1.f),
                               ImVec2(disp.x, disp.y * 0.5f * (1.f - u / 0.35f) + 1.f),
                               IM_COL32(255, 40, 40, int(160.f * (1.f - u / 0.35f))));
        return true;
    }
    if (s_nav[NavLeft]) s_exitSel = 0;
    if (s_nav[NavRight]) s_exitSel = 1;
    if (s_nav[NavUp] || s_nav[NavDown]) s_exitSel ^= 1;
    if (clicked >= 0) s_exitSel = clicked;
    if (s_nav[NavBack] || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) return false;
    if (s_nav[NavAccept] || clicked >= 0 || ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
        ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) {
        if (s_exitSel == 1) return false;
        static const bool fade = !rt::envGet("MGSTT_EXIT_FADE") || atoi(rt::envGet("MGSTT_EXIT_FADE")) != 0;
        if (!s_exitQuitAt && fade) {  // (the fade to black, the PSX gunshot at its start when it is there)
            const bool shot = psxSePlay(1);
            s_exitQuitAt = SDL_GetTicks() + kExitFadeMs;
            logf("menu", "exit dialog: OK, fading out and quitting%s", shot ? " (the PSX gunshot)" : "");
        } else if (!s_exitQuitAt && psxSePlay(1)) {  // (the PSX gunshot heard first)
            s_exitQuitAt = SDL_GetTicks() + 650;
            logf("menu", "exit dialog: OK, quitting after the PSX gunshot");
        } else if (!s_exitQuitAt) {
            logf("menu", "exit dialog: OK, quitting");
            quitToDesktop();
        }
    }
    return true;
}

namespace {
// the menu's keys; true: the menu has nothing else to draw
std::optional<bool> navigate(settings::Settings& s, float t) {
    if (s_pause && !s_launcher) {  // the pause menu
        s_changed = false;
        const bool up = drawPause(s, t);
        if (s_changed) settings::save();
        return up;
    }
    if (s_prompt) {  // the unsaved-settings question owns the input: < > or up / down choose, A answers, B stays
        if (s_nav[NavBack]) {
            s_prompt = 0;
            logf("menu", "settings: the unsaved question - B, staying");
        } else if (s_nav[NavAccept]) {
            if (!promptAnswer(s)) return false;
        } else if (s_navFirst[NavLeft] || s_navFirst[NavRight] || s_navFirst[NavUp] || s_navFirst[NavDown]) {
            s_prompt = s_prompt == 1 ? 2 : 1;
        }
        for (int i = 0; i < NavCount; i++) s_nav[i] = s_navFirst[i] = false;
    }
    if (s_nav[NavBack]) {
        // (the folder browser, then the disc page: back a step; the in-game menu otherwise closes;
        // MGSTT port: opened from the pause menu, back to it; unsaved changes ask first)
        if (!menuStepBack() && !s_launcher && settingsMayLeave(false)) {
            if (!s_fromPause) return false;
            s_pause = true;
            s_secret = false;
            if (s_section >= SectionCount) s_section = Graphics;
        }
        s_nav[NavBack] = false;
    }
    if (s_launcher && !s_install && s_nav[NavStart] && !s_textEditing) {
        logf("menu", "launcher: controller START");
        if (discReady()) s_launch = true;
        else discPageOpen();
    }
    if (!s_secret && s_nav[NavPrevTab]) switchSection((s_section + SectionCount - 1) % SectionCount);
    if (!s_secret && s_nav[NavNextTab]) switchSection((s_section + 1) % SectionCount);
    if (s_secret && (s_nav[NavPrevTab] || s_nav[NavNextTab])) {
        const int way = s_nav[NavPrevTab] ? 4 : 1;
        int page = (int(s_secretPage) + way) % 5;
        if (SecretPage(page) == SecretPage::Saves && !devSavesHere()) page = (page + way) % 5;
        s_secretBackRow = page;  // (its link: the character's row comes first)
        secretSelect(SecretPage(page));
        s_footSel = -1;
    }
    return std::nullopt;
}

void moveInFooter(bool foot) {
    {
        const int count = s_rowCount[s_section];
        int& sel = s_rowSel[s_section];
        if (s_nav[NavUp] || s_nav[NavDown]) {
            const bool up = s_nav[NavUp];
            if (foot && s_footSel >= 0) {
                s_footSel = -1;
                s_footConfirm = -1;
                if (count > 0) sel = up ? count - 1 : 0;
                s_scrollToSel = true;
            } else if (foot && (count == 0 || (up ? sel == 0 : sel == count - 1))) {
                s_footSel = 1;
                s_footConfirm = -1;
            } else if (count > 0) {
                sel = (sel + (up ? count - 1 : 1)) % count;
                s_scrollToSel = true;
            }
        }
    }
}

void drawPanel(float t, ImDrawList* bg, bool translucent, float w, float h, const ImVec2& a, const ImVec2& b) {
    if (s_secret) {  // the secret menu: the alert's red, a pulse on the frame, a sweep
        const float pulse = settings::get().menuFlashes ? 0.5f + 0.5f * std::sin(t * 4.f) : 0.5f;
        bg->AddRectFilled(a, b, IM_COL32(16, 3, 5, 240));
        bg->AddRect(a, b, IM_COL32(255, 60, 60, int(90 + 120 * pulse)), 0.f, 0, 1.5f * s_ui);
        bg->AddRectFilled(a, ImVec2(b.x, a.y + 3.f * s_ui), IM_COL32(230, 30, 30, 230));
        const float sy = a.y + std::fmod(t * 0.25f, 1.f) * h;
        bg->AddRectFilledMultiColor(ImVec2(a.x, sy - 40.f * s_ui), ImVec2(b.x, sy), IM_COL32(255, 40, 40, 0),
                                    IM_COL32(255, 40, 40, 0), IM_COL32(255, 40, 40, 26), IM_COL32(255, 40, 40, 26));
        for (float y = a.y + 2.f; y < b.y; y += 4.f * s_ui)
            bg->AddLine(ImVec2(a.x + 1.f, y), ImVec2(b.x - 1.f, y), IM_COL32(255, 80, 80, 9), 1.f);
    } else {
        // the pause menu's glass:
        // a teal pane lighter at the top, a sheen over its upper part, a fine frost; the cyan rule on top, red corners
        const int op = translucent ? 112 : 235;
        bg->AddRectFilledMultiColor(a, b, IM_COL32(12, 28, 33, op), IM_COL32(12, 28, 33, op),
                                    IM_COL32(2, 9, 11, std::min(255, op + 14)),
                                    IM_COL32(2, 9, 11, std::min(255, op + 14)));
        bg->AddRectFilledMultiColor(a, ImVec2(b.x, a.y + h * 0.38f), IM_COL32(190, 235, 235, 16),
                                    IM_COL32(190, 235, 235, 16), IM_COL32(190, 235, 235, 0),
                                    IM_COL32(190, 235, 235, 0));
        {
            static float grain[420][3];
            static bool made = false;
            if (!made) {
                made = true;
                u32 r = 0x2545F491u;
                for (auto& g : grain)
                    for (float& v : g) {
                        r ^= r << 13, r ^= r >> 17, r ^= r << 5;
                        v = float(r % 10000u) / 10000.f;
                    }
            }
            const float dot = std::max(1.f, 1.2f * s_ui);
            for (const auto& g : grain) {
                const ImVec2 q(a.x + 4.f + g[0] * (w - 8.f), a.y + 4.f + g[1] * (h - 8.f));
                bg->AddRectFilled(q, ImVec2(q.x + dot, q.y + dot), IM_COL32(200, 240, 240, 8 + int(g[2] * 12.f)));
            }
        }
        if (translucent) drawSettingsWatermark(bg, a, b);
        bg->AddRect(a, b, IM_COL32(110, 165, 172, 115), 0.f, 0, 1.f);
        bg->AddRectFilled(a, ImVec2(b.x, a.y + 3.f * s_ui), IM_COL32(100, 204, 211, 217));
        const float L = 26.f * s_ui, cw = 2.6f * s_ui;
        const ImU32 red = IM_COL32(210, 30, 30, 235);
        const float xs[2] = {a.x, b.x}, ys[2] = {a.y, b.y};
        for (int cx = 0; cx < 2; cx++)
            for (int cy = 0; cy < 2; cy++) {
                const float x = xs[cx], y = ys[cy], sx = cx ? -1.f : 1.f, sy = cy ? -1.f : 1.f;
                bg->AddRectFilled(ImVec2(std::min(x, x + sx * L), std::min(y, y + sy * cw)),
                                  ImVec2(std::max(x, x + sx * L), std::max(y, y + sy * cw)), red);
                bg->AddRectFilled(ImVec2(std::min(x, x + sx * cw), std::min(y, y + sy * L)),
                                  ImVec2(std::max(x, x + sx * cw), std::max(y, y + sy * L)), red);
            }
    }
}

void drawPresetBadge(settings::Settings& s, ImDrawList* bg, const ImVec2& b, float pad, float titleY) {
    {
        // (the installer: the preset is chosen on its page - no badge)
        const std::string badge = s_install || s_secret ? std::string()
                                                        : std::string(lang::t("PRESET")) + "  " +
                                                              lang::t(kPresetNames[std::clamp(s.preset, 0, 5)]);
        const float bpx = 17.f * s_ui, bw = textWidth(s_font, bpx, badge.c_str(), 1.f * s_ui);
        const ImVec2 ba(b.x - pad - bw - 16.f * s_ui, titleY + 4.f * s_ui),
            bb(b.x - pad, titleY + 4.f * s_ui + 30.f * s_ui);
        if (!s_install && !s_secret)
            bg->AddRect(ba, bb, IM_COL32(100, 204, 211, 140), 0.f, 0, 1.f);  // (the secret menu: its title)
        drawText(bg, s_font, bpx, ImVec2(ba.x + 8.f * s_ui, ba.y + 15.f * s_ui - bpx * 0.55f),
                 IM_COL32(150, 214, 220, 255), badge.c_str(), 1.f * s_ui);
        const update::Status us = update::status();
        const bool news = us.phase == update::Phase::Available || us.phase == update::Phase::Ready;
        const std::string ver = news ? lang::t("UPDATE ") + us.latest + lang::t(" AVAILABLE")
                                     : std::string(lang::t("VERSION ")) + update::version();
        const float vpx = 13.f * s_ui;
        drawText(bg, s_font, vpx,
                 ImVec2(b.x - pad - textWidth(s_font, vpx, ver.c_str(), 1.f * s_ui), bb.y + 8.f * s_ui),
                 news ? kAlert : alpha(kDim, 170), ver.c_str(), 1.f * s_ui);
    }
}

std::optional<bool> drawFooterButtons(settings::Settings& s, bool footAct, const ImGuiIO& io, ImDrawList* bg,
                                      float kc, const ImVec2& oc) {
    const bool rb = restartBound();
    bool click = false;
    for (int i = s_secret ? 1 : 0; i < 3; i++) {
        const char* label = i == 0   ? (s_footConfirm == 0 ? lang::t("A: CONFIRM") : lang::t("RESTORE DEFAULTS"))
                            : i == 1 ? (rb ? lang::t("SAVE AND RESTART") : lang::t("SAVE"))
                                     : lang::t("BACK");
        const float bx = s_secret ? 336.f + float(i - 1) * 320.f : 176.f + float(i) * 320.f;
        const ImVec2 sa(oc.x + bx * kc, oc.y + 632.f * kc), sb(oc.x + (bx + 288.f) * kc, oc.y + 670.f * kc);
        if (!s_prompt && ImGui::IsMouseHoveringRect(sa, sb, false)) {
            if ((io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f) && s_footSel != i) {
                s_footSel = i;
                s_footConfirm = -1;
            }
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                s_footSel = i;
                click = true;
            }
        }
        const bool on = s_footSel == i;
        if (on) bg->AddRectFilled(sa, sb, s_secret ? IM_COL32(255, 65, 65, 56) : IM_COL32(100, 204, 211, 56));
        bg->AddRect(sa, sb,
                    s_secret ? IM_COL32(255, 100, 100, on ? 230 : 89) : IM_COL32(135, 226, 235, on ? 230 : 89), 0.f,
                    0, std::max(1.f, kc));
        const float lw = oldWidth(19.f, label), fit = lw > 264.f ? 264.f / lw : 1.f;
        oldText(bg, kc, oc, bx + 144.f - lw * fit * 0.5f, 641.f, 19.f, label,
                on ? IM_COL32(232, 248, 250, 255) : IM_COL32(177, 231, 239, 255), fit);
    }
    if ((footAct || click) && s_footSel >= 0) {
        if (s_footSel == 0) {
            if (s_footConfirm != 0) s_footConfirm = 0;  // (a second press restores)
            else settingsDefaults(s);
        } else if (s_footSel == 1) {
            settingsSaveNow(s);
        } else if (settingsMayLeave(false)) {
            if (!s_fromPause) return false;
            s_pause = true;
            s_secret = false;
            if (s_section >= SectionCount) s_section = Graphics;
        }
    }
    return std::nullopt;
}

// (a PlayStation controller's buttons by their names: cross, circle, square, L1 / R1, ...)
void drawControlsHint(bool foot, ImDrawList* bg, float w, const ImVec2& a, const ImVec2& b, float pad, float footY) {
    const std::string accept = padName("A", lang::t("CROSS")), back = padName("B", lang::t("CIRCLE")),
                      clear = padName("X", lang::t("SQUARE"));
    std::string hint = s_usingPad
                           ? std::string(padName(lang::t("LB / RB"), "L1 / R1")) +
                                 lang::t("  TABS      D-PAD / STICK  MOVE, CHANGE      ") + accept + lang::t("  SELECT")
                           : lang::t("Q / E  TABS      ARROWS  MOVE, CHANGE      ENTER  SELECT");
    if (s_section == Controls) hint += s_usingPad ? "      " + clear + lang::t("  CLEAR") : lang::t("      DEL  CLEAR");
    if (s_install)
        hint = s_usingPad ? lang::t("D-PAD / STICK  MOVE, CHANGE      ") + accept + lang::t("  SELECT")
                          : lang::t("ARROWS  MOVE, CHANGE      ENTER  SELECT");
    else if (s_launcher) hint += s_usingPad ? std::string("      ") + padStartName() + lang::t("  LAUNCH") : "";
    else
        hint += s_usingPad ? "      " + back + " / " + padBackName() + lang::t("  CLOSE")
                           : lang::t("      ESC / F1  CLOSE");
    if (s_browsing && s_section == s_browseSection)
        hint = s_usingPad
                   ? lang::t("D-PAD / STICK  MOVE      ") + accept + lang::t("  OPEN, SELECT      ") + clear +
                         lang::t("  PARENT FOLDER      ") + back + lang::t("  BACK")
                   : lang::t("ARROWS  MOVE      ENTER  OPEN, SELECT      BACKSPACE  PARENT FOLDER      ESC  BACK");
    {
        // the status at the right, in amber: SETTINGS SAVED / RESTART NEEDED / NOT SAVED
        const char* status = !foot && !s_secret                               ? nullptr
                             : s_savedAt && SDL_GetTicks() - s_savedAt < 1800 ? lang::t("SETTINGS SAVED")
                             : restartBound()                                 ? lang::t("RESTART NEEDED")
                             : s_unsaved                                      ? lang::t("NOT SAVED")
                                                                              : nullptr;
        float hpx = 15.f * s_ui;
        const float spx = 15.f * s_ui, sw = status ? textWidth(s_font, spx, status, 1.f * s_ui) : 0.f;
        const float hw = textWidth(s_font, hpx, hint.c_str(), 1.f * s_ui),
                    room = w - 2.f * pad - (status ? sw + 32.f * s_ui : 0.f);
        if (hw > room) hpx *= room / hw;
        drawText(bg, s_font, hpx, ImVec2(a.x + pad, footY - hpx * 0.5f), IM_COL32(120, 165, 170, 255), hint.c_str(),
                 1.f * s_ui);
        if (status) drawText(bg, s_font, spx, ImVec2(b.x - pad - sw, footY - spx * 0.5f), kAlert, status, 1.f * s_ui);
    }
}

// (a child's font scale multiplies its parent's: this window keeps 1, the page sets it)
void drawPageWindow(settings::Settings& s, float t, bool foot) {
    if (s_font) ImGui::PushFont(s_font);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.f * s_ui, 7.f * s_ui));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.f * s_ui, 10.f * s_ui));

    if (s_install) {
    }  // (the installer: one page, no tabs)
    else if (!s_secret)
        tabBar();
    else secretBar(t);

    ImGui::BeginChild("##page", ImVec2(0.f, 0.f), ImGuiChildFlags_None);
    bodyFont(24.f * s_ui);
    s_valueX = ImGui::GetContentRegionAvail().x * 0.56f;  // (the columns: labels, then the values)
    s_changed = s_display = false;
    s_row = 0;
    if (s_install) {
        if (s_browsing) pageBrowse(s);
        else pageInstall(s);
    } else {
        if (s_section != Achievements) s_achResetStep = 0;
        switch (s_section) {
        case Graphics: pageGraphics(s); break;
        case Subtitles: pageSubtitles(s); break;
        case Game: pageGame(s); break;
        case Display: pageDisplay(s); break;
        case Audio: pageAudio(s); break;
        case Controls: pageControls(); break;
        case Cheats: pageSecret(s); break;
        case Achievements: pageAchievements(s); break;
        case Mods: pageMods(s); break;
        }
    }
    ImGui::Dummy(ImVec2(0, 8.f * s_ui));
    if (!s_browseLeft) {  // (left the folder browser mid-page: keep the MODS row to return to)
        s_rowCount[s_section] = s_row;
        if (s_row > 0) s_rowSel[s_section] = std::clamp(s_rowSel[s_section], 0, s_row - 1);
    }
    s_browseLeft = false;
    if (s_touchScroll != 0.f) {  // a finger dragging the page (touch.cpp): it follows the finger
        ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() - s_touchScroll, 0.f, ImGui::GetScrollMaxY()));
        s_touchScroll = 0.f;
    }
    ImGui::EndChild();

    ImGui::PopStyleVar(2);
    if (s_font) ImGui::PopFont();
    if (s_changed) {
        // (kept until the footer's SAVE, or the question; what is as it was when the menu opened is not a change, nor is
        // the preset's name, which its row finds out from the others)
        if (foot || s_secret) {
            const bool was = s_unsaved;
            settings::Settings before = s_snap;
            before.preset = s.preset;
            s_unsaved = !(s == before);
            if (automatedRun() && s_unsaved && !was) logf("menu", "changed: %s %d", kSectionNames[s_section], s_rowSel[s_section]);
        }
        else settings::save();
    }
    if (s_display) applyDisplaySettings();
}

// on up to four lines of 17, smaller only where it needs more. Japanese and Korean letters are dense and their
// texts short: as large as that room takes
void drawHelp(ImDrawList* bg, float w, const ImVec2& a, float pad, float helpY) {
    const float avail = w - 2.f * pad, tr = 0.5f * s_ui, base = 17.f * s_ui;
    static std::string text;
    static float forWidth = 0.f, px = 0.f;
    static std::vector<std::string> lines;
    if (text != s_help || forWidth != avail) {
        text = s_help, forWidth = avail;
        const bool asian = std::any_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) >= 0xE3; });
        lines = wrapText(text, px = asian ? 26.f * s_ui : base, avail, tr);
        while (px > base && float(lines.size()) * px > 4.f * base)
            lines = wrapText(text, px = std::max(base, px * 0.96f), avail, tr);
        while (lines.size() > 4 && px > 11.f * s_ui) lines = wrapText(text, px *= 0.92f, avail, tr);
    }
    const float lh = px * 1.15f, room = 4.f * 1.15f * std::min(px, base),
                top = helpY - 8.f * s_ui + (room - float(std::min<size_t>(lines.size(), 4)) * lh) * 0.5f;
    for (size_t k = 0; k < lines.size() && k < 4; k++)
        drawText(bg, s_font, px, ImVec2(a.x + pad, top + float(k) * lh),
                 s_secret ? IM_COL32(255, 205, 205, 255) : IM_COL32(177, 231, 239, 255), lines[k].c_str(), tr);
}

std::optional<bool> drawPrompt(settings::Settings& s, const ImGuiIO& io, const ImVec2& disp) {
    const float k = std::min(disp.x / 1280.f, disp.y / 720.f);
    const ImVec2 o((disp.x - 1280.f * k) * 0.5f, (disp.y - 720.f * k) * 0.5f);
    auto P = [&](float x, float y) { return ImVec2(o.x + x * k, o.y + y * k); };
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    fg->AddRectFilled(ImVec2(0, 0), disp, IM_COL32(0, 0, 0, 191));
    fg->AddRectFilled(P(290.f, 236.f), P(990.f, 450.f), IM_COL32(0, 10, 14, 255));
    fg->AddRectFilled(P(290.f, 236.f), P(990.f, 239.f), IM_COL32(100, 204, 211, 230));
    fg->AddRect(P(290.f, 236.f), P(990.f, 450.f), IM_COL32(163, 215, 232, 240), 0.f, 0, std::max(1.f, k));
    const char* l1 = lang::t("UNSAVED SETTINGS.");
    const char* l2 = lang::t(restartBound() ? "SAVE AND RESTART" : "SAVE THEM?");
    float h1 = 22.f, h2 = 22.f;
    if (oldWidth(h1, l1) > 636.f) h1 *= 636.f / oldWidth(h1, l1);
    if (oldWidth(h2, l2) > 636.f) h2 *= 636.f / oldWidth(h2, l2);
    oldText(fg, k, o, 640.f - oldWidth(h1, l1) * 0.5f, 276.f, h1, l1, IM_COL32(214, 240, 242, 255));
    oldText(fg, k, o, 640.f - oldWidth(h2, l2) * 0.5f, 318.f, h2, l2, IM_COL32(177, 231, 239, 255));
    const char* ys = lang::t("YES");
    const char* no = lang::t("NO");
    const float yw = oldWidth(24.f, ys), nw = oldWidth(24.f, no), yx = 640.f - 90.f - yw * 0.5f,
                nx = 640.f + 90.f - nw * 0.5f;
    const ImVec2 ya = P(yx - 14.f, 376.f), yb = P(yx + yw + 14.f, 414.f), na = P(nx - 14.f, 376.f),
                 nb = P(nx + nw + 14.f, 414.f);
    bool clicked = false;
    for (int c = 1; c <= 2; c++) {
        const ImVec2 &ca = c == 1 ? ya : na, &cb = c == 1 ? yb : nb;
        if (!ImGui::IsMouseHoveringRect(ca, cb, false)) continue;
        if (io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f) s_prompt = c;
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            s_prompt = c;
            clicked = true;
        }
    }
    const bool yes = s_prompt == 1;
    fg->AddRectFilled(yes ? ya : na, yes ? yb : nb, IM_COL32(100, 204, 211, 61));
    fg->AddRect(yes ? ya : na, yes ? yb : nb, IM_COL32(135, 226, 235, 204), 0.f, 0, std::max(1.f, k));
    oldText(fg, k, o, yx, 382.f, 24.f, ys, yes ? IM_COL32(232, 248, 250, 255) : IM_COL32(95, 132, 137, 255));
    oldText(fg, k, o, nx, 382.f, 24.f, no, !yes ? IM_COL32(232, 248, 250, 255) : IM_COL32(95, 132, 137, 255));
    // (a window over the menu: its rows take no mouse under the question)
    ImGui::SetNextWindowPos(ImVec2(0.f, 0.f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(disp, ImGuiCond_Always);
    ImGui::SetNextWindowFocus();
    ImGui::Begin("##rickubik_twinsnakes_prompt", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoMove);
    ImGui::End();
    if (clicked && !promptAnswer(s)) return false;
    return std::nullopt;
}
}  // namespace

// returns false when the menu closed
bool drawMenu(settings::Settings& s, float t) {
    // input first: B closes, LB / RB switch tabs, up / down move the selection
    const bool rebinding = rebindingNow();
    pollNav(!rebinding && !s_textEditing);  // (typing: the text field takes the keys)
    menuNavSounds();  // the game's menu sounds on every action
    if (auto done = navigate(s, t)) return *done;
    // footer: down from the last row (up from the first) reaches
    // its strips, < > choose among them, up / down go back to the rows
    const bool foot = footerMode() && !(s_browsing && s_section == s_browseSection);
    if (!foot) s_footSel = -1;
    moveInFooter(foot);
    s_in = {};
    s_in.dx = (s_nav[NavRight] ? 1 : 0) - (s_nav[NavLeft] ? 1 : 0);
    s_in.dxFirst = (s_navFirst[NavRight] ? 1 : 0) - (s_navFirst[NavLeft] ? 1 : 0);
    s_in.accept = s_nav[NavAccept];
    s_in.clear = s_nav[NavClear];
    bool footAct = false;
    if (s_footSel >= 0) {  // (the rows take nothing meanwhile)
        if (s_in.dxFirst) {
            s_footSel = s_secret ? (s_footSel == 1 ? 2 : 1) : (s_footSel + (s_in.dxFirst < 0 ? 2 : 1)) % 3;
            s_footConfirm = -1;
        }
        footAct = s_in.accept;
        s_in = {};
    }

    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 disp = io.DisplaySize;
    const float boost = touchUiBoost(disp);
    s_ui = std::clamp(disp.y / 1080.f, 0.6f, 3.f) * boost;
    // with the game at 4:3 the panel (1.62 wide) went over the sides
    // (bars, bezel art): now the whole panel scaled down, same layout, inside the 4:3 picture. MGSTT_MENU_43=0: as before.
    static const bool fit43 = !rt::envGet("MGSTT_MENU_43") || atoi(rt::envGet("MGSTT_MENU_43")) != 0;
    float fit = 1.f;
    if (fit43 && !s_launcher && !s_install && settings::get().aspect == settings::Aspect::R4_3) {
        const float full = std::min(disp.x * 0.91f, disp.y * 1.62f),
                    pic = std::min(disp.x, disp.y * 4.f / 3.f) * 0.965f;
        if (pic < full) fit = pic / full;
    }
    s_ui *= fit;
    ImDrawList* bg = ImGui::GetBackgroundDrawList();

    // the game behind steps back (the launcher: nothing behind yet)
    // over the game's own
    // Options screen the glass is not a window on the game but a menu on a menu: opaque then. MGSTT_OPT_COVER_GLASS=1: as before.
    // the glass and the fox again by default: the
    // native Options labels under it are left out by the GX bridge (nativeOptionsLayer). MGSTT_OPT_COVER_GLASS=0: opaque.
    static const bool coverGlass =
        !rt::envGet("MGSTT_OPT_COVER_GLASS") || atoi(rt::envGet("MGSTT_OPT_COVER_GLASS")) != 0;
    const bool translucent = !s_launcher && !s_secret && (coverGlass || !s_coverNativeOptions);
    bg->AddRectFilled(ImVec2(0, 0), disp, IM_COL32(0, 5, 8, s_launcher ? 255 : translucent ? 60 : 204));
    if (s_launcher) radarBackdrop(bg, disp, t);

    // the panel: deep teal, a thin frame, a cyan rule along the top
    const float w = std::min(disp.x * 0.91f, disp.y * 1.62f) * fit, h = disp.y * 0.905f * fit;
    const ImVec2 a((disp.x - w) * 0.5f, (disp.y - h) * 0.5f), b(a.x + w, a.y + h);
    drawPanel(t, bg, translucent, w, h, a, b);

    // the title, and the preset as a badge on the right
    const float pad = 40.f * s_ui;
    const float titlePx = 42.f * s_ui;
    const float titleY = a.y + 26.f * s_ui;
    if (s_secret)
        drawText(bg, s_fontBig, titlePx, ImVec2(a.x + pad, titleY), IM_COL32(255, 90, 90, 255), lang::t("SECRET CODES"),
                 3.f * s_ui, IM_COL32(255, 30, 30, 60));
    else
        drawText(bg, s_fontBig, titlePx, ImVec2(a.x + pad, titleY), IM_COL32(214, 240, 242, 255),
                 s_install    ? lang::t("INSTALL TWIN SNAKES")
                 : s_launcher ? lang::t("TWIN SNAKES")
                              : lang::t("SETTINGS"),
                 3.f * s_ui, alpha(kHolo, 30));
    drawPresetBadge(s, bg, b, pad, titleY);
    const float headerBottom = titleY + titlePx * 0.9f + 30.f * s_ui;

    // footer: a rule, the selected row's description, then the controls. with its
    // The footer strips (RESTORE DEFAULTS, SAVE, BACK) at its own places: its 1280x720 canvas laid on this panel (its
    // panel: 56,34 1168x652), the controls under the panel as there
    const float kc = w / 1168.f;
    const ImVec2 oc(a.x - 56.f * kc, b.y - 686.f * kc);
    const float footY = foot ? oc.y + 703.f * kc : b.y - 30.f * s_ui;
    const float helpY = foot ? oc.y + 632.f * kc - 90.f * s_ui : footY - 86.f * s_ui;
    bg->AddLine(ImVec2(a.x + pad, helpY - 16.f * s_ui), ImVec2(b.x - pad, helpY - 16.f * s_ui), kLine, 1.f);
    if (foot) {
        if (auto done = drawFooterButtons(s, footAct, io, bg, kc, oc)) return *done;
    }
    drawControlsHint(foot, bg, w, a, b, pad, footY);

    // the interactive part: an invisible window over the panel body
    const float top = headerBottom;
    ImGui::SetNextWindowPos(ImVec2(a.x + pad, top), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w - 2.f * pad, helpY - 24.f * s_ui - top), ImGuiCond_Always);
    if (s_focus) ImGui::SetNextWindowFocus();
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                                       ImGuiWindowFlags_NoScrollWithMouse;
    s_help = nullptr;
    if (ImGui::Begin("##rickubik_twinsnakes_menu", nullptr, flags)) {
        drawPageWindow(s, t, foot);
    }
    ImGui::End();
    if (foot && s_footSel >= 0) s_help = footerHelp();
    if (s_help) {
        drawHelp(bg, w, a, pad, helpY);
    }
    if (s_prompt) {  // question, on its 1280x720 canvas, 1:1
        if (auto done = drawPrompt(s, io, disp)) return *done;
    }
    s_focus = false;
    if (s_captureRow < 0 && s_navBackTb && tbNow() >= s_navBackTb) s_navBackTb = 0;
    if (s_secret) secretIntro(t);
    return true;
}

// MGSTT_MENU_BIND_TEST=1 (with MGSTT_MENU=1 MGSTT_MENU_SECTION=3, automated runs only: their bindings
// live in build/test_cache): rebinds A and STICK UP on the keyboard through synthetic key
// presses, logs the results, then resets the keyboard profile.
void pushKey(SDL_Scancode sc) {
    for (int down = 1; down >= 0; down--) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.timestamp = SDL_GetTicksNS();
        e.key.windowID = aurora_get_window() ? SDL_GetWindowID(aurora_get_window()) : 0;
        e.key.scancode = sc;
        e.key.key = SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, false);
        e.key.down = down != 0;
        SDL_PushEvent(&e);
    }
}
// MGSTT_MENU_NAV="<seconds>:<key>,..." (automated runs): presses into this port's menus at
// those times, seconds from the first frame - SDL scancode names (Up, Down, Left, Right, Return, Escape, A, B, F1)
// as key events; pad_back, pad_a, pad_b and pad_<direction> are controller events (the Back tap needs
// MGSTT_HOTKEY_TEST, as the controller's hotkeys do in automated runs)
void menuNavScript() {
    struct Step {
        double at;
        std::string key;
    };
    static std::vector<Step> steps;
    static size_t next = 0;
    static bool parsed = false;
    static u64 t0 = 0;
    static SDL_Joystick* testPad = nullptr;
    static SDL_GamepadButton held = SDL_GAMEPAD_BUTTON_INVALID;
    static double releaseAt = 0;
    if (!parsed) {
        parsed = true;
        t0 = SDL_GetTicks();
        const char* s = automatedRun() ? rt::envGet("MGSTT_MENU_NAV") : nullptr;
        while (s && *s) {
            char* end;
            const double at = strtod(s, &end);
            if (*end != ':') break;
            s = end + 1;
            std::string k;
            while (*s && *s != ',') k += *s++;
            while (*s == ',') s++;
            steps.push_back({at, k});
        }
        if (!steps.empty()) logf("menu", "%zu scripted menu presses (MGSTT_MENU_NAV)", steps.size());
        if (!steps.empty() && envFlag("MGSTT_KONAMI_PAD_TEST")) {
            SDL_VirtualJoystickDesc desc;
            SDL_INIT_INTERFACE(&desc);
            desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
            desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
            desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
            desc.name = "Konami sequence test controller";
            const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
            testPad = id ? SDL_OpenJoystick(id) : nullptr;
            logf("konami", "virtual controller %u %s", unsigned(id), testPad ? "attached" : SDL_GetError());
        }
    }
    const double now = double(SDL_GetTicks() - t0) / 1000.0;
    // MGSTT_MENU_NAV_FILE=<file> (automated runs): the same presses, one a line, as they are added to that file - for a
    // page that opens at a moment no script knows (the DEMO THEATER's cards: the game itself is held meanwhile)
    if (static const char* const live = automatedRun() ? rt::envGet("MGSTT_MENU_NAV_FILE") : nullptr; live) {
        static u64 looked = 0;
        static long read = 0;
        if (SDL_GetTicks() - looked > 50) {
            looked = SDL_GetTicks();
            if (FILE* f = fopen(live, "rb")) {
                char line[64];
                fseek(f, read, SEEK_SET);
                while (fgets(line, sizeof line, f) && strchr(line, '\n')) {
                    read = ftell(f);
                    line[strcspn(line, "\r\n")] = 0;
                    if (line[0]) steps.push_back({now, line});
                }
                fclose(f);
            }
        }
    }
    if (testPad && held != SDL_GAMEPAD_BUTTON_INVALID && now >= releaseAt) {
        SDL_SetJoystickVirtualButton(testPad, held, false);
        held = SDL_GAMEPAD_BUTTON_INVALID;
    }
    while (next < steps.size() && now >= steps[next].at) {
        const std::string& k = steps[next++].key;
        logf("menu", "MGSTT_MENU_NAV: %s", k.c_str());
        if (k.rfind("pad_", 0) == 0) {
            static const std::pair<const char*, SDL_GamepadButton> buttons[] = {
                {"pad_back", SDL_GAMEPAD_BUTTON_BACK},        {"pad_a", SDL_GAMEPAD_BUTTON_SOUTH},
                {"pad_b", SDL_GAMEPAD_BUTTON_EAST},           {"pad_up", SDL_GAMEPAD_BUTTON_DPAD_UP},
                {"pad_down", SDL_GAMEPAD_BUTTON_DPAD_DOWN},   {"pad_left", SDL_GAMEPAD_BUTTON_DPAD_LEFT},
                {"pad_right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
            };
            const auto found = std::find_if(std::begin(buttons), std::end(buttons),
                                            [&](const auto& entry) { return k == entry.first; });
            if (found == std::end(buttons)) continue;
            if (testPad) {
                if (held != SDL_GAMEPAD_BUTTON_INVALID) SDL_SetJoystickVirtualButton(testPad, held, false);
                held = found->second;
                releaseAt = now + 0.09;
                SDL_SetJoystickVirtualButton(testPad, held, true);
                continue;
            }
            const auto source = aurora::pad::port_controller(0);
            const SDL_JoystickID id = source ? aurora::input::gamepad_for_source(source) : 0;
            for (int down = 1; down >= 0; down--) {
                SDL_Event e{};
                e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
                e.gbutton.timestamp = SDL_GetTicksNS();
                e.gbutton.which = id;
                e.gbutton.button = Uint8(found->second);
                e.gbutton.down = down != 0;
                SDL_PushEvent(&e);
            }
        } else if (const SDL_Scancode sc = SDL_GetScancodeFromName(k.c_str()); sc != SDL_SCANCODE_UNKNOWN) {
            pushKey(sc);
        }
    }
}
// MGSTT_MENU_TEXT_TEST=1 (with MGSTT_MENU=1 MGSTT_MENU_SECTION=5 MGSTT_MENU_ROW=1 and MGSTT_INPUT set): types
// into the achievements page's user name row through synthetic key and text events
void pushText(const char* text) {
    SDL_Event e{};
    e.type = SDL_EVENT_TEXT_INPUT;
    e.text.timestamp = SDL_GetTicksNS();
    e.text.windowID = aurora_get_window() ? SDL_GetWindowID(aurora_get_window()) : 0;
    e.text.text = SDL_strdup(text);  // (SDL keeps it for the event's lifetime; a test, leaked)
    SDL_PushEvent(&e);
}
void textSelfTest() {
    static const bool on = envFlag("MGSTT_MENU_TEXT_TEST") && rt::envGet("MGSTT_INPUT");
    if (!on) return;
    static int k = 0;
    switch (++k) {
    case 30:
        logf("menu", "text test: user '%s', editing %d", s_raUser.c_str(), s_textEditing);
        pushKey(SDL_SCANCODE_RETURN);
        break;
    case 40:
        logf("menu", "text test: editing %d after Enter", s_textEditing);
        pushText("Wedge");
        break;
    case 50: pushText("Antilles"); break;
    case 60: pushKey(SDL_SCANCODE_RETURN); break;
    case 70:
        logf("menu", "text test: user '%s', editing %d", s_raUser.c_str(), s_textEditing);
        pushKey(SDL_SCANCODE_RETURN);
        break;
    case 80: pushText("x"); break;
    case 90: pushKey(SDL_SCANCODE_ESCAPE); break;
    case 100:
        logf("menu", "text test: after Esc: user '%s', editing %d, menu open %d", s_raUser.c_str(), s_textEditing,
             s_open);
        break;
    }
}

// MGSTT_MENU_CHEAT_TEST=1 (with MGSTT_MENU=1 MGSTT_MENU_SECTION=4 MGSTT_MENU_ROW=11, the PSG1, and MGSTT_INPUT set):
// the softlock warning's second press - Enter once (warned, not given), again (given), again (off);
// then Every weapon: Enter (warned), down and back up (canceled), Enter (warned), Enter (all given)
void cheatSelfTest() {
    static const bool on = envFlag("MGSTT_MENU_CHEAT_TEST") && rt::envGet("MGSTT_INPUT");
    if (!on) return;
    static int k = 0;
    const unsigned w = settings::get().cheatWeapons;
    switch (++k) {
    case 30: pushKey(SDL_SCANCODE_RETURN); break;
    case 60: logf("menu", "cheat test: PSG1 pressed once: weapons %X", w); break;
    case 120: pushKey(SDL_SCANCODE_RETURN); break;
    case 150:
        logf("menu", "cheat test: PSG1 pressed again: weapons %X", w);
        pushKey(SDL_SCANCODE_RETURN);
        break;
    case 180: logf("menu", "cheat test: PSG1 pressed a third time: weapons %X", w); break;
    case 200:
    case 205:
    case 210: pushKey(SDL_SCANCODE_UP); break;
    case 240:
        logf("menu", "cheat test: on row %d", s_rowSel[s_section]);
        pushKey(SDL_SCANCODE_RETURN);
        break;
    case 270:
        logf("menu", "cheat test: Every weapon pressed once: weapons %X", w);
        pushKey(SDL_SCANCODE_DOWN);
        break;
    case 290: pushKey(SDL_SCANCODE_UP); break;
    case 310: pushKey(SDL_SCANCODE_RETURN); break;
    case 340:
        logf("menu", "cheat test: after moving off and back, pressed once: weapons %X", w);
        pushKey(SDL_SCANCODE_RETURN);
        break;
    case 370: logf("menu", "cheat test: pressed again: weapons %X", w); break;
    }
}

void bindSelfTest() {
    textSelfTest();
    cheatSelfTest();
    static const bool on = envFlag("MGSTT_MENU_BIND_TEST") && rt::envGet("MGSTT_INPUT");
    if (!on) return;
    static int k = 0;
    const auto rows = controlRows();
    auto show = [&](const char* when) {
        logf("menu", "bind test %s: A = %s, STICK UP = %s, STICK DOWN = %s", when, bindingText(rows[0]).c_str(),
             bindingText(rows[12]).c_str(), bindingText(rows[13]).c_str());
    };
    switch (++k) {
    case 30:
        s_padDevice = false;
        show("before");
        startCapture(0);
        break;
    case 40: pushKey(SDL_SCANCODE_K); break;
    case 60:
        show("after A=K");
        startCapture(12);
        break;
    case 70: pushKey(SDL_SCANCODE_I); break;
    case 90:
        show("after STICK UP=I");
        startCapture(1);
        break;
    case 100: pushKey(SDL_SCANCODE_ESCAPE); break;
    case 120:
        show("after Esc (B unchanged)");
        logf("menu", "bind test: B = %s, menu open %d", bindingText(rows[1]).c_str(), s_open);
        break;
    case 130:
        aurora::pad::reset_to_defaults(profileTarget());
        aurora::pad::save_profiles();
        show("after reset");
        break;
    default: break;
    }
}

// MGSTT_MENU_PADBIND_TEST=1 (with MGSTT_MENU=1 MGSTT_MENU_SECTION=4 MGSTT_MENU_PAD=1 MGSTT_BG_PADS=1, automated runs): a virtual
// gamepad as port 1's controller; at 2 s the MGS2 layout's Weapon row listens (as after A on it), at
// 2.5 s LB goes down: Weapon takes LB and "Move with the weapon up" loses it; the log says so
void padBindSelfTest() {
    static const bool on = envFlag("MGSTT_MENU_PADBIND_TEST") && automatedRun();
    if (!on) return;
    static SDL_Joystick* joy = nullptr;
    static const u64 t0 = tbNow();
    static int stage = 0;
    if (!joy && stage == 0) {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = "MGSTT bind test pad";
        const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
        joy = id ? SDL_OpenJoystick(id) : nullptr;
        logf("menu", "padbind test: virtual gamepad %s", joy ? "attached" : SDL_GetError());
        stage = joy ? 1 : 9;
        return;
    }
    const double t = double(tbNow() - t0) / double(kTbClock);
    static double stageAt = 0.0;  // (each step a while after the last: the first calls come late, at boot)
    const auto binds = [] {
        std::string s;
        for (int i = 0; i < settings::kPadActionCount; i++)
            s += std::string(settings::kPadActionKeys[i]) + "=" +
                 (settings::get().padBinds[size_t(i)].empty() ? "-" : settings::get().padBinds[size_t(i)]) + " ";
        return s;
    };
    // =2: the triggers - Aim takes LT (a light rest and a half pull first: neither may bind), Weapon RT, then
    // the item and weapon windows LB and RB; =3: what a restart kept, and each change from then on
    static const int mode = atoi(rt::envGet("MGSTT_MENU_PADBIND_TEST"));
    const auto pull = [](SDL_GamepadAxis axis, double part) {
        SDL_SetJoystickVirtualAxis(joy, axis, Sint16(part * 65535.0 - 32768.0));
    };
    if (mode == 2) {
        static const struct {
            int action, button;
            bool trigger;
        } steps[] = {{settings::PadAim, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, true},
                     {settings::PadWeapon, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, true},
                     {settings::PadItems, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false},
                     {settings::PadWeapons, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, false}};
        static size_t step = 0;
        if (stage == 1) pull(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 0.0), pull(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0.0);
        if (stage == 1 && t < 2.0) return;
        if (step >= std::size(steps)) return;
        const auto& s = steps[step];
        const auto axis = SDL_GamepadAxis(s.button);
        if (stage == 1) {
            if (step == 0) logf("menu", "padbind test: before %s", binds().c_str());
            s_padPending = s.action;
            stage = 2, stageAt = t;
        } else if (stage == 2 && s_padCaptureRow == s.action && t >= stageAt + 0.3) {
            if (s.trigger) pull(axis, 0.45);
            stage = 3, stageAt = t;
        } else if (stage == 3 && t >= stageAt + 0.3) {
            if (s.trigger) logf("menu", "padbind test: at 45%% still listening %d", s_padCaptureRow == s.action);
            if (s.trigger) pull(axis, 1.0);
            else SDL_SetJoystickVirtualButton(joy, s.button, true);
            stage = 4, stageAt = t;
        } else if (stage == 4 && t >= stageAt + 0.3) {
            if (s.trigger) pull(axis, 0.0);
            else SDL_SetJoystickVirtualButton(joy, s.button, false);
            stage = 5, stageAt = t;
        } else if (stage == 5 && t >= stageAt + 0.8) {
            logf("menu", "padbind test: listening %d; %s", s_padCaptureRow, binds().c_str());
            step++, stage = 1;
            if (step == std::size(steps)) s_rowSel[s_section] = 44, s_scrollToSel = true;
        }
        return;
    }
    if (mode == 3) {
        static std::string last;
        if (const std::string now = binds(); now != last) {
            logf("menu", "padbind test: %s %s", last.empty() ? "after a restart" : "changed to", now.c_str());
            last = now;
        }
        return;
    }
    if (stage == 1 && t >= 2.0) {
        s_padPending = settings::PadWeapon;
        logf("menu", "padbind test: Weapon row asked to listen; %s", binds().c_str());
        stage = 2, stageAt = t;
    } else if (stage == 2 && s_padCaptureRow == settings::PadWeapon && t >= stageAt + 0.3) {
        logf("menu", "padbind test: capturing row %d; LB down", s_padCaptureRow);
        SDL_SetJoystickVirtualButton(joy, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
        stage = 3, stageAt = t;
    } else if (stage == 3 && t >= stageAt + 1.0) {
        SDL_SetJoystickVirtualButton(joy, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false);
        stage = 4, stageAt = t;
    } else if (stage == 4 && t >= stageAt + 0.5) {
        logf("menu", "padbind test: capturing row %d; %s", s_padCaptureRow, binds().c_str());
        // (down to the controller's rows, for a screenshot: MGSTT_MENU_PADBIND_ROW)
        s_rowSel[s_section] = rt::envGet("MGSTT_MENU_PADBIND_ROW") ? atoi(rt::envGet("MGSTT_MENU_PADBIND_ROW")) : 46;
        s_scrollToSel = true;
        stage = 5;
    }
}

// MGSTT_MENU_PAD_TEST=1 (with MGSTT_MENU=1, automated runs): an SDL virtual gamepad - the same path
// as a real controller - switches tabs, moves, changes the volume, toggles, then closes the
// menu with B; the log shows where each step got to.
void padSelfTest() {
    if (!padTest()) return;
    static SDL_Joystick* joy = nullptr;
    static int k = 0;
    if (!joy) {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = lang::t("MGSTT test pad");
        const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
        joy = id ? SDL_OpenJoystick(id) : nullptr;
        logf("menu", "pad test: virtual gamepad %u %s", unsigned(id), joy ? "attached" : SDL_GetError());
        if (!joy) return;
    }
    const settings::Settings& s = settings::get();
    auto show = [&](const char* step) {
        logf("menu", "pad test %-22s: open %d tab %s row %d volume %d background %d", step, s_open,
             kSectionNames[s_section], s_rowSel[s_section], s.volume, s.backgroundAudio);
    };
    auto press = [&](int at, SDL_GamepadButton b) {
        if (k == at) SDL_SetJoystickVirtualButton(joy, b, true);
        if (k == at + 4) SDL_SetJoystickVirtualButton(joy, b, false);
    };
    auto stick = [&](int at, SDL_GamepadAxis a, Sint16 v) {
        if (k == at) SDL_SetJoystickVirtualAxis(joy, a, v);
        if (k == at + 4) SDL_SetJoystickVirtualAxis(joy, a, 0);
    };
    k++;
    press(40, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);  // Game -> Display
    press(60, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);  // -> Audio
    press(80, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);  // -> Display
    press(100, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);  // -> Audio
    stick(120, SDL_GAMEPAD_AXIS_LEFTY, 32767);  // stick down: row 1
    press(140, SDL_GAMEPAD_BUTTON_DPAD_UP);  // row 0, master volume
    press(160, SDL_GAMEPAD_BUTTON_DPAD_LEFT);  // 95
    stick(180, SDL_GAMEPAD_AXIS_LEFTX, -32768);  // 90
    press(200, SDL_GAMEPAD_BUTTON_DPAD_DOWN);  // row 1
    press(220, SDL_GAMEPAD_BUTTON_SOUTH);  // A: sound in background off
    press(260, SDL_GAMEPAD_BUTTON_EAST);  // B: close (the launcher stays)
    static bool launcherStart = false;  // the launcher (MGSTT_LAUNCHER=1): START starts the game
    if (k == 300 && s_launcher) SDL_SetJoystickVirtualButton(joy, SDL_GAMEPAD_BUTTON_START, launcherStart = true);
    if (k == 304 && launcherStart) SDL_SetJoystickVirtualButton(joy, SDL_GAMEPAD_BUTTON_START, false);
    switch (k) {
    case 30: show("start"); break;
    case 55: show("RB"); break;
    case 75: show("RB"); break;
    case 95: show("LB"); break;
    case 115: show("RB"); break;
    case 135: show("stick down"); break;
    case 155: show("d-pad up"); break;
    case 175: show("d-pad left"); break;
    case 195: show("stick left"); break;
    case 215: show("d-pad down"); break;
    case 235: show("A"); break;
    case 275: show("B"); break;
    case 310:
        if (launcherStart)
            logf("menu", "pad test START: launcher %s", s_launcher ? "still open" : "closed, game started");
        break;
    default: break;
    }
}

void setOpen(bool open) {
    s_coverNativeOptions = false;
    if (!open) cancelCapture();
    if (!open) browseClose();
    if (!open && s_discPage) discPageClose();
    if (!open) contentPageClose(), scenePageClose();
    if (open) s_dolphinStale = true;  // Dolphin's files may have changed meanwhile
    s_confirmSave = false;
    s_confirmQuit = false;
    s_confirmReset = false;
    s_confirmLauncher = false;
    s_confirmLogout = false;
    s_achResetStep = 0;
    s_achResetMessage.clear();
    s_textEditing = false;
    if (open) s_raDolphin = -1;  // (Dolphin may have logged in meanwhile)
    if (open) s_padPsPressed = false;  // (the hints name port 1's controller's buttons until a press)
    s_open = open;
    s_focus = open;
    s_navFresh = true;
    s_scrollToSel = open;
    // opening shows the pause menu (the launcher and test runs: the full menu)
    s_pause = open;
    s_secret = false;
    s_fromPause = false;
    s_pauseConfirm = -1;
    s_konamiKeys = {};
    s_konamiPads.clear();
    if (s_section >= SectionCount) s_section = Graphics;
    // the full menu's footer starts from what is there now; the pause menu's CODEC and MAP
    // are sent as it closes (the game gets no input while it is up)
    if (open) {
        settingsSnapshot();
        s_codecAsked = false;
        s_mapAsked = false;
    } else {
        s_prompt = 0;
        if (s_codecAsked) {
            s_codecAsked = false;
            logf("menu", "pause: CODEC");
            input::codecPress();
        }
        if (s_mapAsked) {
            s_mapAsked = false;
            logf("menu", "pause: MAP");
            input::pausePress();
            s_mapTransitionAt = ImGui::GetTime();
        }
    }
}

}  // namespace menu_impl
}  // namespace rt::gfx
