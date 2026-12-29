// The settings menu: RetroAchievements.
#include "menu_internal.h"
#include "../achievements_vr.h"
#include "../vr/vr.h"
#include "../vr/vr_awards_set.h"

// --- achievements: RetroAchievements (achievements.cpp) ---------------------------------------
// A text value: A / Enter starts typing (a keyboard; Steam Deck's on-screen keyboard comes up
// with SDL's text input), Enter or the controller's A ends it, Esc or B cancels.
namespace rt::gfx {
namespace menu_impl {

bool s_textEditing = false;
int s_textRow = -1, s_textSection = -1, s_textFrames = 0;
char s_textBuf[256] = {};

bool textRow(const char* text, std::string& value, bool password, const char* help) {
    const bool sel = rowBegin(text, help);
    const int idx = s_row - 1;
    const float w = valueWidth(), h = ImGui::GetFrameHeight();
    const bool editing = s_textEditing && s_textRow == idx && s_textSection == s_section;
    ImGui::PushID(text);
    bool changed = false;
    if (editing) {
        ImGui::SetNextItemWidth(w);
        if (s_textFrames++ == 0) ImGui::SetKeyboardFocusHere();
        const ImGuiInputTextFlags flags = ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll |
                                          (password ? ImGuiInputTextFlags_Password : 0);
        const bool enter = ImGui::InputText("##text", s_textBuf, sizeof s_textBuf, flags);
        const bool lost = s_textFrames > 2 && !ImGui::IsItemActive();
        if (enter || s_padPress[NavAccept]) {
            value = s_textBuf;
            changed = true;
            s_textEditing = false;
        } else if (lost || s_padPress[NavBack] || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            s_textEditing = false;
        }
        if (!s_textEditing) memset(s_textBuf, 0, sizeof s_textBuf);
    } else {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool clicked = ImGui::InvisibleButton("##textbox", ImVec2(w, h));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        valueFrame(dl, p, ImVec2(p.x + w, p.y + h), sel, ImGui::IsItemHovered());
        std::string shown = value.empty() ? std::string(sel ? lang::t("PRESS A / ENTER TO TYPE") : "-")
                            : password    ? std::string(std::min<size_t>(value.size(), 24), '*')
                                          : value;
        // a long value (a path) shows its end: "...\The Twin Snakes (USA).rvz"
        const float room = w - 28.f * s_ui;
        if (ImGui::CalcTextSize(shown.c_str()).x > room) {
            size_t cut = 0;
            while (cut < shown.size() && ImGui::CalcTextSize(("..." + shown.substr(cut)).c_str()).x > room) do
                    cut++;
                while (cut < shown.size() && (u8(shown[cut]) & 0xC0) == 0x80);  // (whole UTF-8 characters)
            shown = "..." + shown.substr(cut);
        }
        const ImVec2 ts = ImGui::CalcTextSize(shown.c_str());
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x + 14.f * s_ui, p.y + (h - ts.y) * 0.5f),
                    value.empty() ? kDim : (sel ? kGold : kText), shown.c_str());
        if (clicked || (sel && s_in.accept)) {
            s_textEditing = true;
            s_textRow = idx;
            s_textSection = s_section;
            s_textFrames = 0;
            snprintf(s_textBuf, sizeof s_textBuf, "%s", value.c_str());
        }
    }
    ImGui::PopID();
    return changed;
}

void progressBar(float f, ImU32 color) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = 26.f * s_ui;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), alpha(kAmber, 140), 0.f, 0, 1.f);
    dl->AddRectFilled(ImVec2(p.x + 3.f, p.y + 3.f),
                      ImVec2(p.x + 3.f + (w - 6.f) * std::clamp(f, 0.f, 1.f), p.y + h - 3.f), color);
    ImGui::Dummy(ImVec2(w, h + 8.f * s_ui));
}

// a row that only shows something
void infoRow(const char* text, const std::string& value, const char* help, ImU32 col) {
    const bool sel = rowBegin(text, help);
    ImGui::PushStyleColor(ImGuiCol_Text, sel ? vec(kGold) : vec(col));
    ImGui::TextUnformatted(lang::t(value.c_str()));
    ImGui::PopStyleColor();
}

std::string s_raUser, s_raPassword;  // typed into the login rows (the password is never stored)
bool s_raUserInit = false;
std::string s_raNote;  // the menu's own message (Dolphin's login)
bool s_confirmLogout = false;
int s_raDolphin = -1;  // Dolphin has a login: -1 not looked yet

int s_achResetStep = 0;
std::string s_achResetMessage;
bool s_achList = false;  // the ACHIEVEMENTS page shows the list with the icons
int s_achKind =
    0;  // and which: 0 the campaign's, 1 the VR Missions', 2 RetroAchievements' own of those (achievements_vr.cpp)
int s_vrResetStep = 0;
std::string s_vrResetMessage;

std::string vrSays(vraw::Say what) {
    const std::string l = settings::languageNow();
    for (int i = 0; i < 8; i++)
        if (l == settings::kLanguages[i]) return vraw::kSays[what].t[i];
    return vraw::kSays[what].t[0];
}

// every achievement of the loaded sets
// on a card: its icon (the locked one in grey), its name, what it asks, its points; unlocked: in colour, a gold frame with
// a glow, the gold check. B or the button at the top: back to the page.
void achListPage(settings::Settings& s, const ra::Status& st) {
    (void)s;
    heading(lang::t("ACHIEVEMENT LIST"));
    if (buttonRow(lang::t("Back"), lang::t("BACK"), lang::t("Back to the achievement settings."))) {
        s_achList = false;
        return;
    }
    const int kinds = vraw::here() ? 1 + vraw::lists() : 1;
    s_achKind = std::clamp(s_achKind, 0, kinds - 1);
    if (kinds > 1) {
        const std::string which =
            vrSays(s_achKind ? s_achKind == 1 ? vraw::sMissions : vraw::sReference : vraw::sCampaign);
        const bool sel = rowBegin(vrSays(vraw::sCategory).c_str(), vrSays(vraw::sCategoryHelp).c_str());
        s_achKind = choiceStep(s_achKind, kinds,
                               selector("##achkind", which.c_str(), s_achKind > 0, s_achKind < kinds - 1, sel), sel);
    }
    const bool ofVr = s_achKind > 0;
    if (!st.enabled || (!ofVr && !st.gameLoaded)) {
        infoRow(lang::t("Achievements"),
                !st.enabled ? lang::t("Off")
                : st.busy   ? lang::t("Loading...")
                            : "-",
                lang::t("The list appears once the game's achievements are loaded."), kDim);
        return;
    }
    char sum[96];
    vraw::Count own{st.unlocked, st.total, st.points, st.pointsTotal};
    std::vector<ra::Achievement> campaign;
    if (!ofVr) campaign = ra::achievements();
    const std::vector<ra::Achievement>& all = ofVr ? vraw::list(s_achKind - 1, own) : std::as_const(campaign);
    snprintf(sum, sizeof sum, "%u / %u  -  %u / %u", own.had, own.total, own.points, own.pointsTotal);
    static std::string about;
    about = ofVr ? vrSays(s_achKind == 1 ? vraw::sWhoHelp : vraw::sReferenceHelp) : st.game;
    infoRow(lang::t("Progress"), sum, about.c_str(), kAmber);
    if (ofVr) infoRow(vrSays(vraw::sWho).c_str(), vraw::player(), about.c_str(), kText);
    const float t = float(SDL_GetTicks()) / 1000.f;
    for (const ra::Achievement& a : all) {
        static std::string help;
        {
            char hp[48];
            snprintf(hp, sizeof hp, lang::t("%u POINTS"), a.points);
            help = a.hidden || !a.points ? a.description : a.title + ": " + a.description + "  (" + hp + ")";
        }
        // Use the entire card as the selection and interaction row.
        // The highlight, the red bar, the mouse and
        // the scrolling take the whole card; the card sits inside it with a margin; no points on it (in the help line)
        const float rowH = ImGui::GetFrameHeight(), padY = ImGui::GetStyle().ItemSpacing.y * 0.5f;
        const float cardH = rowH * 2.5f, icon = cardH - 16.f * s_ui;
        const ImVec2 rs = ImGui::GetCursorScreenPos();
        const float x1 = rs.x + ImGui::GetContentRegionAvail().x;
        s_rowTallH = cardH + 2.f * padY;
        const bool sel = rowBegin("", help.c_str());
        s_rowTallH = 0.f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 ca(rs.x + 10.f * s_ui, rs.y - padY + 3.f * s_ui),
            cb(x1 - 4.f * s_ui, rs.y + cardH + padY - 3.f * s_ui);
        const ImU32 gold = IM_COL32(255, 200, 90, 255);
        // the card
        dl->AddRectFilled(ca, cb, a.unlocked ? IM_COL32(28, 22, 8, 200) : IM_COL32(10, 14, 18, 190), 7.f * s_ui);
        if (a.unlocked) {
            const float pulse = 0.5f + 0.5f * std::sin(t * 2.5f);
            dl->AddRectFilledMultiColor(ImVec2(ca.x + 1.f, ca.y + 1.f), ImVec2(ca.x + (cb.x - ca.x) * 0.5f, cb.y - 1.f),
                                        IM_COL32(255, 190, 70, 40), IM_COL32(255, 190, 70, 0),
                                        IM_COL32(255, 190, 70, 0), IM_COL32(255, 190, 70, 40));
            dl->AddRect(ca, cb, IM_COL32(255, 200, 90, int(150 + 80 * pulse)), 7.f * s_ui, 0,
                        (sel ? 2.4f : 1.6f) * s_ui);
        } else {
            dl->AddRect(ca, cb, sel ? IM_COL32(150, 190, 200, 160) : IM_COL32(90, 110, 118, 70), 7.f * s_ui, 0,
                        (sel ? 2.f : 1.f) * s_ui);
        }
        // the icon
        const ImVec2 ia(ca.x + 10.f * s_ui, ca.y + (cb.y - ca.y - icon) * 0.5f), ib(ia.x + icon, ia.y + icon);
        if (a.unlocked)
            for (int k = 3; k >= 1; k--)
                dl->AddRect(ImVec2(ia.x - k * 2.f * s_ui, ia.y - k * 2.f * s_ui),
                            ImVec2(ib.x + k * 2.f * s_ui, ib.y + k * 2.f * s_ui), IM_COL32(255, 200, 90, 40 / k),
                            6.f * s_ui, 0, 2.f * s_ui);
        dl->AddRectFilled(ia, ib, IM_COL32(4, 6, 8, 255), 5.f * s_ui);
        if (void* tex = ra::image(a.badgeUrl))
            dl->AddImageRounded(ImTextureID(uintptr_t(tex)), ImVec2(ia.x + 2.f * s_ui, ia.y + 2.f * s_ui),
                                ImVec2(ib.x - 2.f * s_ui, ib.y - 2.f * s_ui), ImVec2(0, 0), ImVec2(1, 1),
                                a.unlocked ? IM_COL32_WHITE : IM_COL32(150, 150, 150, 210), 4.f * s_ui);
        dl->AddRect(ia, ib, a.unlocked ? gold : IM_COL32(80, 92, 98, 200), 5.f * s_ui, 0,
                    (a.unlocked ? 2.f : 1.f) * s_ui);
        if (!a.unlocked) {  // a small lock
            const ImVec2 lc(ib.x - 9.f * s_ui, ib.y - 9.f * s_ui);
            dl->AddRectFilled(ImVec2(lc.x - 6.f * s_ui, lc.y - 2.f * s_ui),
                              ImVec2(lc.x + 6.f * s_ui, lc.y + 6.f * s_ui), IM_COL32(170, 180, 186, 230), 2.f * s_ui);
            dl->AddCircle(ImVec2(lc.x, lc.y - 3.f * s_ui), 4.f * s_ui, IM_COL32(170, 180, 186, 230), 16, 2.f * s_ui);
        } else {  // the gold check
            const ImVec2 cc(ib.x - 8.f * s_ui, ib.y - 8.f * s_ui);
            dl->AddCircleFilled(cc, 8.f * s_ui, gold);
            dl->AddLine(ImVec2(cc.x - 4.f * s_ui, cc.y), ImVec2(cc.x - 1.f * s_ui, cc.y + 3.f * s_ui),
                        IM_COL32(30, 18, 4, 255), 2.f * s_ui);
            dl->AddLine(ImVec2(cc.x - 1.f * s_ui, cc.y + 3.f * s_ui), ImVec2(cc.x + 4.5f * s_ui, cc.y - 3.5f * s_ui),
                        IM_COL32(30, 18, 4, 255), 2.f * s_ui);
        }
        // the text (the points are in the help line)
        const float tx = ib.x + 16.f * s_ui, px = 21.f * s_ui, dpx = 16.f * s_ui;
        const float maxW = cb.x - tx - 18.f * s_ui;
        auto fit = [&](const std::string& in, float fpx, const std::string& tail = {}) {  // (the tail is never cut)
            if (textWidth(s_font, fpx, (in + tail).c_str(), 0.f) <= maxW) return in + tail;
            std::string o = in;
            while (!o.empty() && textWidth(s_font, fpx, (o + "..." + tail).c_str(), 0.f) > maxW) {
                while (o.size() > 1 && (o.back() & 0xC0) == 0x80) o.pop_back();  // (a letter whole)
                o.pop_back();
            }
            return o + "..." + tail;
        };
        const float ty0 = ca.y + (cb.y - ca.y - (px + 8.f * s_ui + dpx)) * 0.5f;
        drawText(dl, s_font, px, ImVec2(tx, ty0),
                 a.unlocked ? IM_COL32(255, 236, 180, 255)
                 : sel      ? kText
                            : IM_COL32(150, 165, 170, 255),
                 fit(a.title, px).c_str(), 0.f);
        drawText(dl, s_font, dpx, ImVec2(tx, ty0 + px + 8.f * s_ui),
                 a.unlocked ? IM_COL32(220, 210, 180, 255) : IM_COL32(120, 135, 140, 255),
                 fit(a.description, dpx, a.progress.empty() || a.unlocked ? "" : "  (" + a.progress + ")").c_str(),
                 0.f);
        ImGui::Dummy(ImVec2(1.f, cardH));
    }
}

void pageAchievements(settings::Settings& s) {
    const ra::Status st = ra::status();
    if (s_achList) {
        achListPage(s, st);
        return;
    }
    // (achievements inside the game without logging in; the site optional) the achievements
    // first - kept on this computer by the local server (achievements.cpp) -, the retroachievements.org account below
    heading(lang::t("ACHIEVEMENTS"));
    static const bool raHere = envFlag("MGSTT_RA_IN_ACHIEVEMENTS");
    if (toggleRow(
            lang::t("Achievements"), s.achievements,
            raHere
                ? lang::t("Achievements inside the game, kept on this computer: no login needed. Logging in to "
                          "retroachievements.org (below, optional) adds the official set and sends your unlocks there.")
                : lang::t("Achievements inside the game, kept on this computer: no login needed."))) {
        s_changed = true;
        ra::setEnabled(s.achievements);
    }
    // the toasts on / off, then each kind (achievements.cpp popup: ra_toast_mask)
    if (toggleRow(lang::t("Toasts"), s.raNotifications,
                  lang::t("Shows or hides every achievement toast on the screen.")))
        s_changed = true;
    if (s.raNotifications) {
        static const struct {
            const char* name;
            const char* help;
            int bit;
        } kKinds[] = {
            {"Achievement unlocked", "The toast with the achievement's icon when you get one.", 1},
            {"Progress at the start", "Achievements and points so far, as the game starts.", 0},
            {"Leaderboards", "Leaderboard attempts started, failed and sent.", 2},
            {"Set complete", "When every achievement of the game is unlocked.", 3},
            {"Connection", "Login and connection to retroachievements.org.", 4},
        };
        for (const auto& k : kKinds) {
            bool on = (s.raToastMask >> k.bit) & 1;
            if (toggleRow(lang::t(k.name), on, lang::t(k.help))) {
                s.raToastMask = on ? (s.raToastMask | (1 << k.bit)) : (s.raToastMask & ~(1 << k.bit));
                s_changed = true;
            }
        }
    }
    // the toast's corner, its sound (heard as it is chosen) and the list
    {
        static const char* const kPos[] = {"Opposite the FPS counter", "Top left", "Top right", "Bottom left",
                                           "Bottom right"};
        const bool sel = rowBegin(
            lang::t("Toast position"),
            lang::t(
                "Where the achievement toast appears. Opposite the FPS counter: top left when the counter is at the right, and the other way round."));
        const int cur = std::clamp(s.raToastPos, 0, 4);
        const int next = choiceStep(cur, 5, selector("##toastpos", kPos[cur], cur > 0, cur < 4, sel), sel);
        if (next != cur) {
            s.raToastPos = next;
            s_changed = true;
        }
    }
    {
        static const char* const kSnd[] = {"No sound", "PlayStation", "Xbox", "Steam", "Switch"};
        const bool sel = rowBegin(lang::t("Achievement sound"),
                                  lang::t("The sound the achievement toast plays: you hear it as you choose."));
        const int cur = std::clamp(s.raSound, 0, 4);
        const int next = choiceStep(cur, 5, selector("##achsound", kSnd[cur], cur > 0, cur < 4, sel), sel);
        achSoundsPreload();
        if (next != cur) {
            s.raSound = next;
            s_changed = true;
            achSoundPlay(next);
        }
    }
    if (buttonRow(
            lang::t("Achievement list"), lang::t("OPEN"),
            lang::t(
                "Every achievement with its icon: in grey until you get it, in colour with a bright frame once you have it."),
            kAmber)) {
        s_achList = true;
        if (vr::inPlay()) s_achKind = 1;
    }
    // the page is that one row; the player, notifications, Encore, status, the account and the
    // game's list are in the secret menu (pageSecret). MGSTT_RA_IN_ACHIEVEMENTS=1: everything here as before.
    if (raHere) {
        raMoreRows(s, st);
        raAccountRows(s);
        gameAchievementRows(s, st);
    }
    const int row = s_row;
    if (s_rowSel[s_section] != row) s_achResetStep = 0;
    const bool playing = gameInPlay();
    if (playing) s_achResetStep = 0;
    const char* caption = s_achResetStep == 0   ? lang::t("RESET")
                          : s_achResetStep == 1 ? lang::t("Confirm 1 of 2")
                                                : lang::t("Confirm 2 of 2");
    if (buttonRow(lang::t("Reset local achievements"), caption,
                  playing ? lang::t("Return to the title to reset local achievements.")
                          : lang::t("Clears this profile's Journey save. Campaign saves and the RA account are kept."),
                  kAmber) &&
        !playing && ++s_achResetStep == 3) {
        s_achResetStep = 0;
        ra::resetJourney(s_achResetMessage);
    }
    if (!s_achResetMessage.empty()) infoRow(lang::t("Status"), s_achResetMessage.c_str(), "", kDim);
    if (!vraw::here()) return;
    // the VR Missions' apart, in the same three steps
    const bool inOne = playing || vr::inPlay();
    if (s_rowSel[s_section] != s_row || inOne) s_vrResetStep = 0;
    const char* const again[] = {lang::t("RESET"), lang::t("Confirm 1 of 2"), lang::t("Confirm 2 of 2")};
    if (buttonRow(
            vrSays(vraw::sReset).c_str(), again[s_vrResetStep],
            inOne ? lang::t("Return to the title to reset local achievements.") : vrSays(vraw::sResetHelp).c_str(),
            kAmber) &&
        !inOne && ++s_vrResetStep == 3) {
        s_vrResetStep = 0;
        vraw::reset(s_vrResetMessage);
    }
    if (!s_vrResetMessage.empty()) infoRow(lang::t("Status"), s_vrResetMessage.c_str(), "", kDim);
}

// the achievements' other rows: in the secret menu (or on the ACHIEVEMENTS page with MGSTT_RA_IN_ACHIEVEMENTS=1)
void raMoreRows(settings::Settings& s, const ra::Status& st) {
    if (st.local)
        infoRow(lang::t("Player"), lang::t("Local (no login)"),
                lang::t("Your unlocks are kept on this computer. The official set appears here after one login."),
                kDim);
    if (toggleRow(lang::t("Encore mode"), s.raEncore,
                  lang::t("Achievements you already have can trigger (and pop up) again. Takes effect when the game's "
                          "achievements load: at the next start or login.")))
        s_changed = true;
    {
        const std::string note = !s_raNote.empty() ? s_raNote : st.message;
        if (!note.empty()) infoRow(lang::t("Status"), note, note.c_str(), kAmber);
    }
}

// the retroachievements.org account's rows: in the secret menu (the Konami code)
void raAccountRows(settings::Settings& s) {
    const ra::Status st = ra::status();
    heading(lang::t("RETROACHIEVEMENTS.ORG (OPTIONAL)"));
    if (!st.loggedIn) {
        if (!s_raUserInit) {
            s_raUser = s.raUser;
            s_raUserInit = true;
        }
        {
            // ra_web_login.cpp: the same login on a page in the browser, where a password
            // manager or the browser's own can fill it in (and offers it again: the page keeps its address)
            const bool web = ra::webLoginRunning();
            if (buttonRow(
                    lang::t("Log in in your browser"), web ? lang::t("OPEN THE PAGE AGAIN") : lang::t("OPEN BROWSER"),
                    web ? lang::t("Waiting for you to sign in on the page MGSTT opened in your browser (it "
                                  "stays open for 10 minutes). This button opens it again.")
                        : lang::t(
                              "Opens a sign-in page in your web browser: your password manager or browser can fill in "
                              "your retroachievements.org name and password there, and save them for next time. The "
                              "page comes from MGSTT on this computer; it keeps only the login token. (On "
                              "a Steam Deck in Game Mode, type them below instead.)"),
                    kAmber)) {
                std::string url, err;
                if (ra::webLoginStart(url, err)) {
                    if (!s.achievements) {
                        s.achievements = true;  // (signing in means using them)
                        ra::setEnabled(true);
                        s_changed = true;
                    }
                    openUrl(url);
                    s_raNote = lang::t("Sign in on the page in your browser.");
                } else {
                    s_raNote = err;
                }
            }
        }
        textRow(lang::t("Username"), s_raUser, false, lang::t("Your retroachievements.org user name."));
        textRow(
            lang::t("Password"), s_raPassword, true,
            lang::t("Only sent to log in: MGSTT keeps the login token the server answers with, never the password."));
        if (buttonRow(lang::t("Log in"), st.busy ? lang::t("LOGGING IN...") : lang::t("LOG IN"),
                      lang::t("Log in to retroachievements.org with the name and password above.")) &&
            !st.busy) {
            if (s_raUser.empty() || s_raPassword.empty()) {
                s_raNote = lang::t("Type your user name and password first.");
            } else {
                if (!s.achievements) {
                    s.achievements = true;
                    s_changed = true;
                }
                s_raNote.clear();
                ra::login(s_raUser, s_raPassword);
                s_raPassword.clear();
            }
        }
        // (no Dolphin import on the settings' surface) the row
        // stays in the code, off; MGSTT_RA_DOLPHIN_IMPORT=1 shows it again
        static const bool dolphinImport = envFlag("MGSTT_RA_DOLPHIN_IMPORT");
        if (dolphinImport && s_raDolphin < 0) s_raDolphin = ra::dolphinLoginAvailable() ? 1 : 0;
        if (dolphinImport && s_raDolphin == 1 &&
            buttonRow(lang::t("Dolphin's login"), lang::t("IMPORT"),
                      lang::t("Dolphin is logged in to RetroAchievements on this computer: use the same "
                              "account (its login token from RetroAchievements.ini)."))) {
            ra::importDolphinLogin(s_raNote);
            s_changed = false;  // (saved by the import)
        }
    } else {
        s_raNote.clear();  // (logged in: the Account row says it)
        char b[160];
        snprintf(b, sizeof b, lang::t("%s  (%u points)"), st.user.c_str(), st.score);
        infoRow(lang::t("Account"), b, lang::t("The retroachievements.org account unlocks go to (softcore points)."));
        if (confirmRow(lang::t("Log out"), lang::t("LOG OUT"), lang::t("PRESS AGAIN: LOG OUT"), s_confirmLogout,
                       lang::t("Forget this account's login on this computer.")))
            ra::logout();
        // the official achievements unlocked here without a login: sent only when the player asks
        if (st.unsent) {
            char c[64];
            snprintf(c, sizeof c, lang::t("SEND (%u)"), st.unsent);
            if (buttonRow(
                    lang::t("Send to the site"), c,
                    lang::t(
                        "Sends the official achievements you unlocked on this computer without a login to this account."),
                    kAmber))
                ra::sendToSite(s_raNote);
        }
    }
}

// the game's own achievements (the ACHIEVEMENTS page, below its switches)
void gameAchievementRows(settings::Settings& s, const ra::Status& st) {
    (void)s;
    heading(lang::t("THIS GAME"));
    if (!st.enabled) {
        infoRow(lang::t("Achievements"), lang::t("Off"), lang::t("Switch achievements on above."), kDim);
        return;
    }
    if (!st.gameLoaded) {
        infoRow(lang::t("Achievements"), st.busy ? lang::t("Loading...") : "-", nullptr, kDim);
        return;
    }
    char sum[160];
    // (two short rows - the one line was cut at the value column)
    snprintf(sum, sizeof sum, "%u / %u", st.unlocked, st.total);
    infoRow(lang::t("Progress"), sum, st.game.c_str());
    snprintf(sum, sizeof sum, "%u / %u", st.points, st.pointsTotal);
    infoRow(lang::t("Points"), sum, st.game.c_str());
    // The list's badge and points sit at the panel's right edge: the names (some long) get most of
    // the width, and fitLabel cuts only what still does not fit.
    const float savedValueX = s_valueX;
    {
        const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        const float valueW =
            ImGui::GetFrameHeight() + ImGui::CalcTextSize(lang::t("UNLOCKED  -  100 POINTS")).x + 24.f * s_ui;
        s_valueX = std::max(savedValueX, right - valueW);
    }
    struct Restore {
        float v;
        ~Restore() { s_valueX = v; }
    } restore{savedValueX};
    for (const ra::Achievement& a : ra::achievements()) {
        static std::string help;
        // (a name cut short in the list is whole in the help line)
        help = labelTooLong(a.title.c_str()) ? a.title + ": " + a.description : a.description;
        const bool sel = rowBegin(a.title.c_str(), help.c_str());
        const float h = ImGui::GetFrameHeight();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (void* tex = ra::image(a.badgeUrl))
            dl->AddImage(ImTextureID(uintptr_t(tex)), p, ImVec2(p.x + h, p.y + h), ImVec2(0, 0), ImVec2(1, 1),
                         a.unlocked ? IM_COL32_WHITE : IM_COL32(150, 150, 150, 200));
        ImGui::Dummy(ImVec2(h, h));
        ImGui::SameLine();
        char v[96];
        if (a.unlocked) snprintf(v, sizeof v, lang::t("UNLOCKED  -  %u POINTS"), a.points);
        else if (!a.progress.empty()) snprintf(v, sizeof v, lang::t("%s  -  %u POINTS"), a.progress.c_str(), a.points);
        else snprintf(v, sizeof v, lang::t("%u POINTS"), a.points);
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, a.unlocked ? vec(kGold) : sel ? vec(kText) : vec(kDim));
        ImGui::TextUnformatted(v);
        ImGui::PopStyleColor();
    }
}

}  // namespace menu_impl
}  // namespace rt::gfx
