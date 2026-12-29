// The settings menu: the GAME page and updates.
#include "menu_internal.h"
#include "art_pack.h"
#include "../content/content.h"
#include "../characters.h"
#include "../scene_remake.h"
#include "../dev_saves.h"

// ---------------------------------------------------------------------------------------
// pages
// ---------------------------------------------------------------------------------------
namespace rt::gfx {
namespace menu_impl {

bool s_changed = false, s_display = false;
float s_touchScroll = 0.f;  // points a finger dragged the page since the last frame (menuTouchScroll)
bool s_confirmQuit = false;   // quitting asks for a second press
bool s_confirmReset = false;  // so does resetting
bool s_confirmLauncher = false;  // and going back to the launcher

// a button that asks for a second press (the selection moving away cancels it)
bool confirmRow(const char* text, const char* caption, const char* again, bool& armed, const char* help) {
    const int row = s_row;
    const bool pressed = buttonRow(text, armed ? again : caption, help, armed ? kAmber : kText);
    if (s_rowSel[s_section] != row) armed = false;
    if (!pressed) return false;
    if (!armed) {
        armed = true;
        return false;
    }
    armed = false;
    return true;
}

// --- updates (update.cpp): a newer release, its download and install, the restart into it ---
void openUrl(const std::string& url) {
    if (!SDL_OpenURL(url.c_str())) logf("menu", "cannot open %s: %s", url.c_str(), SDL_GetError());
    else logf("menu", "opened %s", url.c_str());
}

bool s_confirmUpdateRestart = false;

void restartIntoUpdate() {
    logf("menu", "restarting into MGSTT %s", update::status().latest.c_str());
    setRestartProgram(update::restartProgram());
    if (s_launcher) restartGame(true);  // (returns only if it could not start the new version)
    else resetGame(true);
}

// a bar that only shows progress (not a value to change)
void progressRow(const char* text, float fraction, const std::string& caption, const char* help) {
    rowBegin(text, help);
    const float w = valueWidth() - 160.f * s_ui, h = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float x0 = p.x + 14.f * s_ui, x1 = p.x + w - 14.f * s_ui, cy = p.y + h * 0.5f, th = 10.f * s_ui;
    dl->AddRectFilled(ImVec2(x0, cy - th * 0.5f), ImVec2(x1, cy + th * 0.5f), IM_COL32(40, 70, 75, 255), th * 0.3f);
    const float fx = x0 + (x1 - x0) * std::clamp(fraction, 0.f, 1.f);
    if (fx > x0)
        dl->AddRectFilledMultiColor(ImVec2(x0, cy - th * 0.5f), ImVec2(fx, cy + th * 0.5f), alpha(kAmber, 200), kGold,
                                    kGold, alpha(kAmber, 200));
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(lang::t(caption.c_str()));
}

void updateSection() {
    using P = update::Phase;
    const update::Status u = update::status();
    if (u.phase != P::Available && u.phase != P::Downloading && u.phase != P::Installing && u.phase != P::Ready &&
        u.phase != P::Failed && u.phase != P::Updated)
        return;
    heading(lang::t("UPDATE"));
    char buf[192];
    switch (u.phase) {
    case P::Available:
        snprintf(buf, sizeof buf, "MGSTT %s is out (you have %s)", u.latest.c_str(), update::version());
        infoRow(lang::t("New version"), buf, lang::t("A newer MGSTT is on GitHub. Its release notes say what changed."),
                kAmber);
        if (u.canInstall) {
            if (buttonRow(
                    lang::t("Update"), lang::t("DOWNLOAD AND INSTALL"),
                    lang::t(
                        "Downloads the new version, checks it and puts it in place of this one; then MGSTT restarts "
                        "into it. Your settings, controls, memory card, save states and texture packs stay as they are "
                        "(save states only load into the version that made them)."),
                    kAmber))
                update::install();
        } else if (buttonRow(
                       lang::t("Update"), lang::t("OPEN THE DOWNLOAD PAGE"),
                       lang::t(
                           "This copy of MGSTT cannot replace itself (built from source, or not the release download): "
                           "get the new version from its release page."),
                       kAmber)) {
            openUrl(u.pageUrl);
        }
        break;
    case P::Downloading: {
        const float frac = u.total ? float(double(u.got) / double(u.total)) : 0.f;
        snprintf(buf, sizeof buf, lang::t("%.0f / %.0f MB"), double(u.got) / 1e6, double(u.total) / 1e6);
        progressRow(lang::t("Downloading"), frac, buf,
                    lang::t("The new version is downloading. You can keep playing meanwhile."));
        break;
    }
    case P::Installing:
        infoRow("Installing", "Checking the download and putting it in place...", "Almost done.", kText);
        break;
    case P::Ready:
        snprintf(buf, sizeof buf, "RESTART INTO %s", u.latest.c_str());
        if (s_launcher
                ? buttonRow(lang::t("Update installed"), buf, lang::t("MGSTT restarts into the new version."), kAmber)
                : confirmRow(
                      lang::t("Update installed"), buf, lang::t("PRESS AGAIN: RESTART"), s_confirmUpdateRestart,
                      lang::t("MGSTT restarts into the new version, in the launcher. What the game saved to its "
                              "memory card and your save states are kept; progress since the last save is not. Or keep "
                              "playing: the next start is the new version.")))
            restartIntoUpdate();
        break;
    case P::Failed: {
        ImGui::PushStyleColor(ImGuiCol_Text, vec(kAmber));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
        ImGui::TextUnformatted((std::string(lang::t("The update did not work. ")) + lang::t(u.error.c_str())).c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        if (buttonRow(lang::t("Update"), lang::t("TRY AGAIN"), lang::t("Download and install the new version again."),
                      kAmber))
            update::install();
        break;
    }
    case P::Updated:
        snprintf(buf, sizeof buf, "MGSTT %s (updated from %s)", u.latest.c_str(), u.from.c_str());
        infoRow(lang::t("Updated"), buf, lang::t("This is the new version. Its release notes say what changed."),
                kGold);
        break;
    default: break;
    }
    if (!u.pageUrl.empty() && buttonRow(lang::t("What's new"), lang::t("RELEASE NOTES"),
                                        lang::t("Opens the release's page on GitHub in your browser.")))
        openUrl(u.pageUrl);
}

// MGSTT_UPDATE_TEST=install (tests): restart into the update as soon as it is in place
void updatePoll() {
    artPoll();
    static const bool autoRestart =
        rt::envGet("MGSTT_UPDATE_TEST") && !strcmp(rt::envGet("MGSTT_UPDATE_TEST"), "install");
    static bool done = false;
    if (autoRestart && !done && update::status().phase == update::Phase::Ready) {
        done = true;
        restartIntoUpdate();
    }
}

bool s_artFocus = false;

// (issue #7) the optional art - the box covers, the 3D box and its manual, the side art: the game's published art,
// not part of the installer. Downloaded here (art_pack.cpp); Back + Start opens the menu on this row while it is
// missing.
void artRow() {
    if (s_artFocus) {
        s_rowSel[s_section] = s_row;
        s_scrollToSel = true;
        s_artFocus = false;
    }
    const char* label = lang::t("Box covers, 3D box and side art");
    const char* help = lang::t(
        "The game's box covers, the 3D case with its manual and the side art are not part of the installer: they are "
        "an optional download (about 0.9 GB). Select + Start opens this row.");
    const ArtProgress pr = artProgress();
    char buf[64];
    if (pr.state == ArtState::Index || pr.state == ArtState::Download || pr.state == ArtState::Unpack) {
        if (pr.state == ArtState::Unpack) snprintf(buf, sizeof buf, "%s", lang::t("INSTALLING..."));
        else
            snprintf(buf, sizeof buf, "%s %d%%", lang::t("DOWNLOADING"),
                     pr.total ? int(double(pr.got) * 100.0 / double(pr.total)) : 0);
        infoRow(label, buf, help, kAmber);
    } else if (artCoversHere() && artBoxHere()) {
        infoRow(label, lang::t("INSTALLED"), help, kText);
    } else if (buttonRow(label, pr.state == ArtState::Failed ? lang::t("TRY AGAIN") : lang::t("DOWNLOAD"),
                         pr.state == ArtState::Failed ? lang::t("The download failed. Check the connection and try "
                                                                "again.")
                                                      : help,
                         kAmber)) {
        artDownloadStart();
    }
}

// The problem report: the launcher next to the game makes it (MGSTT.exe --report-bug: its window asks what to send, puts
// it in a .zip and opens the GitHub form filled in). During a game the moment is kept first, as a save state the window
// offers to attach. Only in an installation, where that launcher is.
const std::filesystem::path& reportLauncher() {
    static const std::filesystem::path launcher = [] {
        const std::filesystem::path p = artInstallRoot() / "MGSTT.exe";
        std::error_code ec;
        return std::filesystem::exists(p, ec) ? p : std::filesystem::path();
    }();
    return launcher;
}
bool reportPossible() { return !reportLauncher().empty(); }
void reportStart() {
    logf("menu", "problem report asked for");
    if (!s_launcher) state::saveForReport();
    installStart(reportLauncher().wstring(), reportLauncher().parent_path().wstring(), L"--report-bug");
}
void reportRow() {
    if (!reportPossible()) return;
    if (buttonRow(
            lang::t("Report a problem"), lang::t("CREATE REPORT"),
            lang::t("Keeps this moment of the game and opens a window that puts it in a .zip with the log, without "
                    "folders or names, and fills in the GitHub form. Nothing is sent by itself. Here while "
                    "the game is in beta."))) {
        reportStart();
    }
}

// The memory card on several computers (save_sync.h): the switch asks for the folder the first time
std::mutex s_syncFolderMutex;
std::optional<std::string> s_syncFolderPicked;
void saveSyncRows(settings::Settings& s) {
    const auto choose = [&] {
        SDL_ShowOpenFolderDialog(
            [](void*, const char* const* files, int) {
                std::lock_guard lock(s_syncFolderMutex);
                s_syncFolderPicked = files && files[0] ? files[0] : "";
            },
            nullptr, aurora_get_window(), s.saveSyncFolder.empty() ? nullptr : s.saveSyncFolder.c_str(), false);
    };
    {
        std::lock_guard lock(s_syncFolderMutex);
        if (s_syncFolderPicked && !s_syncFolderPicked->empty()) {
            s.saveSyncFolder = *s_syncFolderPicked;
            s.saveSync = s_changed = true;
        }
        s_syncFolderPicked.reset();
    }
    bool on = s.saveSync && !s.saveSyncFolder.empty();
    if (toggleRow(lang::t("Sync saves"), on,
                  lang::t("Keeps the memory card the same on your computers through a folder you choose, one that "
                          "OneDrive, Google Drive, Dropbox or a network already syncs. MGSTT itself sends nothing over "
                          "the internet. Every card replaced is kept in the backups. From the next start."))) {
        if (on && s.saveSyncFolder.empty()) choose();
        else s.saveSync = on, s_changed = true;
    }
    if (!s.saveSync || s.saveSyncFolder.empty()) return;
    if (buttonRow(lang::t("Sync folder"), s.saveSyncFolder.c_str(),
                  lang::t("The folder the saves go through. Choose the same one on every computer.")))
        choose();
    if (const std::string status = cardSyncStatus(); !status.empty())
        infoRow(lang::t("Last sync"), lang::t(status.c_str()),
                lang::t("What the last sync did. With changes on two computers, the saves of both are joined and the "
                        "newer one stays for each save."),
                status == "UP TO DATE" ? kText : kAmber);
}

// SAVES AND STATES: the game kept as it is at any moment, by itself on entering an area or when asked (the save states), and
// the memory card kept the same on several computers. The one place for all of them; the pause menu has SAVE STATE, LOAD
// STATE and SLOT at hand while they are on, CONTROLS the hotkeys
bool s_confirmState = false;
void savesRows(settings::Settings& s) {
    heading(lang::t("SAVES AND STATES"));
    // (roadmap 10) the autosave: a save state on entering each area (savestate.cpp autosaveTick)
    if (toggleRow(lang::t("Autosave (BETA)"), s.autosave,
                  lang::t("On entering each area, once the game is quiet there (no alert, no Codec, no pause), the "
                          "game is saved as it is into one of three autosave slots. The game's own saves through the "
                          "Codec stay as they are.")))
        s_changed = true;
    if (!s_launcher && state::autosaveLatest()) {
        const std::string when = state::slotInfo(state::autosaveLatest());
        if (buttonRow(lang::t("Load the last autosave"), when.c_str(),
                      lang::t("Puts the game back the way it was at the last autosave."))) {
            state::request(state::Op::Load, state::autosaveLatest());
            s_resumeAsked = true;
        }
    }
    if (toggleRow(
            lang::t("Save states"), s.saveStates,
            lang::t("Save and load the game as it is at any moment, in 8 slots: here, in the pause menu and with the "
                    "hotkeys (CONTROLS). A state opens only in the version that made it, with the same mods on.")))
        s_changed = true;
    if (s.saveStates && !s_launcher) {
        const bool sel = rowBegin(lang::t("State slot"),
                                  lang::t("The slot the save state hotkeys use (the next / previous slot hotkeys "
                                          "change it too). States are kept in your MGSTT folder, states."));
        const std::string info = state::slotInfo(s.stateSlot);
        char buf[256];
        snprintf(buf, sizeof buf, lang::t("SLOT %d   %s"), s.stateSlot, info.empty() ? lang::t("EMPTY") : info.c_str());
        const int cur = s.stateSlot - 1;
        const int next =
            choiceStep(cur, state::kSlots, selector("slot", buf, cur > 0, cur < state::kSlots - 1, sel), sel);
        if (next != cur) {
            s.stateSlot = next + 1;
            s_changed = true;
        }
        const std::string saves = std::string(lang::t("Saves the game as it is right now into the slot.")) + "  " +
                                  hotkeys::label(settings::HkSaveState, true) + "  /  " +
                                  hotkeys::label(settings::HkSaveState, false),
                          loads = std::string(lang::t("Puts the game back the way it was saved in the slot.")) + "  " +
                                  hotkeys::label(settings::HkLoadState, true) + "  /  " +
                                  hotkeys::label(settings::HkLoadState, false);
        const bool taken = state::slotTaken(s.stateSlot);
        if (taken ? confirmRow(lang::t("Save state now"), lang::t("SAVE"), lang::t("PRESS AGAIN: REPLACE"),
                               s_confirmState, saves.c_str())
                  : buttonRow(lang::t("Save state now"), lang::t("SAVE"), saves.c_str()))
            state::request(state::Op::Save, s.stateSlot);
        if (taken && buttonRow(lang::t("Load state now"), lang::t("LOAD"), loads.c_str())) {
            state::request(state::Op::Load, s.stateSlot);
            s_resumeAsked = true;
        }
    }
    saveSyncRows(s);
}

// CINEMATICS: how the cutscenes play (scene_remake.h), all of them or each one as its own page says
bool s_scenePage = false;
int s_scenePageRow = 0;
bool s_confirmScenes = false;
const char* const kSceneModes[] = {"VANILLA", "REDUCED", "1998", "CUSTOM"};
bool scenePageShown() { return s_scenePage; }
void scenePageOpen(int row) {
    s_scenePage = true;
    s_scenePageRow = row;
    s_rowSel[Game] = 0;
    s_rowCount[Game] = 0;
    s_confirmScenes = false;
    s_scrollToSel = true;
}
void scenePageClose() {
    if (!s_scenePage) return;
    s_scenePage = false;
    s_browseLeft = true;
    s_rowSel[Game] = s_scenePageRow;
    s_scrollToSel = true;
}
// a choice among the ways a scene can play here, one after the other
int sceneModeRow(const char* id, const char* text, const char* help, int mode, bool reduced, bool ps1, bool custom) {
    int ways[4], n = 0, cur = 0;
    for (int k = 0; k < 4; k++)
        if (k == kSceneVanilla || k == mode || (k == kSceneReduced && reduced) || (k == kScenePs1 && ps1) ||
            (k == kSceneCustom && custom))
            cur = k == mode ? n : cur, ways[n++] = k;
    const bool sel = rowBegin(text, help);
    return ways[choiceStep(cur, n, selector(id, lang::t(kSceneModes[ways[cur]]), cur > 0, cur < n - 1, sel), sel)];
}
void sceneRows(settings::Settings& s) {
    bool reduced = false, ps1 = false;
    for (int i = 0; i < kSceneChoices; i++) reduced |= sceneHas(i, kSceneReduced), ps1 |= sceneHas(i, kScenePs1);
    if (!reduced && !ps1) return;  // (no pack of them here, and nothing to leave out)
    const int row = s_row;
    const std::string help =
        std::string(lang::t(
            "How the remake's cutscenes play. VANILLA: The Twin Snakes' own. REDUCED: without their most "
            "over-the-top seconds (the screen goes black while they pass). 1998: the scenes made again with the "
            "PlayStation game's direction. CUSTOM: each one as you choose below.")) +
        (ps1 ? ""
             : lang::t(" The 1998 scenes are a pack of their own (scenes-1998 in the mods folder): it is not here.")) +
        lang::t(
            " Twelve scenes have other versions (CUSTOM lists them); all the others, the DARPA chief's among them, are the game's "
            "own in every setting. It can be changed at any moment of the story: a scene already playing goes on as it began.");
    const int mode = std::clamp(s.exaggeratedScenes, 0, int(kSceneCustom)),
              next = sceneModeRow("cutscenes", lang::t("Cutscenes"), help.c_str(), mode, reduced, ps1, true);
    if (next != mode) s.exaggeratedScenes = next, s_changed = true;
    if (s.exaggeratedScenes != kSceneCustom) return;
    int own = 0;
    for (int i = 0; i < kSceneChoices; i++) own += s.sceneModes[i] != kSceneVanilla && sceneHas(i, s.sceneModes[i]);
    char count[64];
    snprintf(count, sizeof count, lang::t("%d OF %d CHANGED"), own, kSceneChoices);
    if (buttonRow(lang::t("Choose the scenes"), count, lang::t("The list of the scenes, each with its own choice.")))
        scenePageOpen(row + 1);
}
void pageScenes(settings::Settings& s) {
    heading(lang::t("SCENE BY SCENE"));
    if (buttonRow(lang::t("Back"), lang::t("DONE"), lang::t("Back to the rest of this page (B / Esc too)."))) {
        scenePageClose();
        return;
    }
    bool reduced = false, ps1 = false;
    int same = -1;  // what all of them have, -2: not the same
    for (int i = 0; i < kSceneChoices; i++) {
        reduced |= sceneHas(i, kSceneReduced), ps1 |= sceneHas(i, kScenePs1);
        same = same == -1 || same == s.sceneModes[i] ? s.sceneModes[i] : -2;
    }
    {  // all of them at once
        const bool sel = rowBegin(
            lang::t("All the scenes"),
            lang::t("The same choice for every scene of the list at once (a scene without it stays as in the game)."));
        int ways[3] = {kSceneVanilla}, n = 1, cur = -1;
        if (reduced) ways[n++] = kSceneReduced;
        if (ps1) ways[n++] = kScenePs1;
        for (int k = 0; k < n; k++)
            if (ways[k] == same) cur = k;
        const int step = choiceStep(std::max(cur, 0), n,
                                    selector("allscenes", cur < 0 ? lang::t("MIXED") : lang::t(kSceneModes[ways[cur]]),
                                             cur != 0, cur < n - 1, sel),
                                    sel);
        if (step != std::max(cur, 0) || (cur < 0 && sel && (s_in.accept || s_in.dxFirst))) {
            for (int& mode : s.sceneModes) mode = ways[step];
            s_changed = true;
        }
    }
    for (int disc = 0; disc < 2; disc++) {
        heading(lang::t(disc ? "DISC 2" : "DISC 1"));
        for (int i = 0; i < kSceneChoices; i++) {
            const SceneChoice& c = kSceneList[i];
            if (c.disc != disc) continue;
            const bool less = sceneHas(i, kSceneReduced), old = sceneHas(i, kScenePs1);
            const std::string help =
                std::string(lang::t("VANILLA: The Twin Snakes' own.")) +
                (less ? lang::t(" REDUCED: without its most over-the-top seconds.") : "") +
                (old ? lang::t(" 1998: with the PlayStation game's direction.") : "") +
                (old && !sceneFits(i)
                     ? lang::t(" (The pack's version is for another edition of this disc: the game's own plays.)")
                     : "") +
                lang::t(" In the story and in the DEMO THEATER, from the next time it plays.");
            const int next = sceneModeRow(c.key, lang::t(c.title), help.c_str(), s.sceneModes[i], less, old, false);
            if (next != s.sceneModes[i]) s.sceneModes[i] = next, s_changed = true;
        }
    }
    if (confirmRow(lang::t("Restore defaults"), lang::t("RESTORE"), lang::t("PRESS AGAIN: RESTORE"), s_confirmScenes,
                   lang::t("Every scene of the list as in the game again."))) {
        for (int& mode : s.sceneModes) mode = kSceneVanilla;
        s_changed = true;
    }
}

namespace {
void launcherRows(bool sessionRows) {
    if (s_launcher) {
        if (buttonRow(
                lang::t("Start game"), discReady() ? lang::t("LAUNCH") : lang::t("CHOOSE THE DISC FIRST"),
                lang::t(
                    "Start Twin Snakes with these settings. The controller's START button does this from any page."),
                kAmber)) {
            if (discReady()) {
                logf("menu", "launcher: start");
                s_launch = true;
            } else {
                discPageOpen();
            }
        }
    } else if (sessionRows) {
        // the pause menu: back to the game and the save states first, then the session's ends
        if (buttonRow(lang::t("Return to the game"), lang::t("RESUME"),
                      lang::t("Close this menu and play on (B on the controller and Esc do the same)."), kAmber))
            s_resumeAsked = true;
        if (confirmRow(
                lang::t("Reset game"), lang::t("RESET"), lang::t("PRESS AGAIN: RESET"), s_confirmReset,
                lang::t(
                    "Start the game over from the boot screen, like the console's reset button. What the game saved to "
                    "its memory card and your save states are kept; progress since the last save is not."))) {
            logf("menu", "reset");
            resetGame();
        }
        if (confirmRow(
                lang::t("Back to launcher"), lang::t("RESTART"), lang::t("PRESS AGAIN: RESTART"), s_confirmLauncher,
                lang::t("Start over in the launcher, where every setting can be changed before the game starts. The "
                        "memory card and your save states are kept; progress since the last save is not."))) {
            logf("menu", "back to launcher");
            resetGame(true);
        }
    }
}

// (settings codec_live; realtime_codec.cpp, its pictures codec_hud.cpp) read as each call opens, and under one
void gameplayRows(settings::Settings& s) {
    {
        const bool sel = rowBegin(
            lang::t("Codec"),
            lang::t(
                "CLASSIC CODEC: the game's own Codec screen, and the game waits for the call. LIVE CODEC: calls happen "
                "while you play, the caller's card at the side and the lines at the bottom in your language; they "
                "cannot be skipped, and the Codec you open yourself starts as the classic one. During a call L3 + R3 "
                "(F8 on the keyboard) switch between the two; CONTROLS > D-PAD has another button for it."));
        const int cur = s.codecHud ? 1 : 0;
        const char* text = cur ? lang::t("LIVE CODEC") : lang::t("CLASSIC CODEC");
        if (const int next = choiceStep(cur, 2, selector("codec", text, cur > 0, cur < 1, sel), sel); next != cur) {
            s.codecHud = next == 1;
            s_changed = true;
        }
    }
    if (toggleRow(
            lang::t("Auto-answer Codec calls"), s.codecAutoAnswer,
            lang::t("Every call Snake gets is answered by itself after a moment's ring, on the Codec chosen above. "
                    "Off: SELECT (View) answers a call, and opens the pause menu when there is none.")))
        s_changed = true;
    // Vent silhouette is in the secret menu now (pageSecret, GAMEPLAY); the Camera mod in MODS > CAMERA.
    // Psycho Mantis (hle_game.cpp hle_MantisReadCard; input.cpp: the port)
    {
        const bool sel =
            rowBegin(lang::t("Controller port"),
                     lang::t("The GameCube port your controller and keyboard are plugged into. The game is played "
                             "on port 1, but Psycho Mantis reads the mind of a player there: when the game hints "
                             "at it, move to port 2 (3 and 4 work too), and back to port 1 after the fight. "
                             "Every start is on port 1."));
        static const char* const kNames[] = {"PORT 1", "PORT 2", "PORT 3", "PORT 4"};
        const int cur = std::clamp(s.controllerPort, 1, 4) - 1;
        const int next = choiceStep(cur, 4, selector("ctrlport", kNames[cur], cur > 0, cur < 3, sel), sel);
        if (next != cur) {
            s.controllerPort = next + 1;
            s_changed = true;
        }
    }
    {
        const bool sel =
            rowBegin(lang::t("Card Mantis reads"),
                     lang::t("Psycho Mantis looks at your memory card and talks about the games he finds saves "
                             "of: Super Smash Bros. Melee, Super Mario Sunshine, The Wind Waker and Eternal "
                             "Darkness. Choose what he finds, or no memory card at all (he has a line for that "
                             "too). As on the card: what this port's memory card holds."));

        // EVERY GAME comes right after AS ON THE CARD: a card with saves of all four games he knows (the game's own
        // reading, 7F04E08C, then speaks of each one in turn). Shown in this order; the setting keeps its values.
        static const int kOrder[] = {-1, 4, 0, 1, 2, 3, 5};
        static const char* const kNames[] = {"AS ON THE CARD", "EVERY GAME HE KNOWS", "SMASH BROS. MELEE",
                                             "MARIO SUNSHINE", "THE WIND WAKER",      "ETERNAL DARKNESS",
                                             "NO MEMORY CARD"};
        static_assert(std::size(kNames) == settings::kMantisCardCount &&
                      std::size(kOrder) == settings::kMantisCardCount);
        const int n = settings::kMantisCardCount;
        const int value = std::clamp(s.mantisCard, -1, n - 2);
        int cur = 0;
        for (int i = 0; i < n; i++)
            if (kOrder[i] == value) cur = i;
        const int next = choiceStep(cur, n, selector("mantiscard", kNames[cur], cur > 0, cur < n - 1, sel), sel);
        if (next != cur) {
            s.mantisCard = kOrder[next];
            s_changed = true;
        }
    }
    {
        const bool sel =
            rowBegin(lang::t("Saves Mantis counts"),
                     lang::t("Psycho Mantis also says how often you save: more than 8 saves is one thing, 8 or "
                             "fewer another. As played: the game's own count. The count the end-of-game rank "
                             "uses stays as it is."));
        static const char* const kNames[] = {"AS PLAYED", "FEW (8 OR FEWER)", "MANY (MORE THAN 8)"};
        const int cur = std::clamp(s.mantisSaves, -1, 1) + 1;
        const int next = choiceStep(cur, 3, selector("mantissaves", kNames[cur], cur > 0, cur < 2, sel), sel);
        if (next != cur) {
            s.mantisSaves = next - 1;
            s_changed = true;
        }
    }
    // (the frequency written here gave the game's joke away) a hint, and the case itself in 3D
    // (case_viewer.cpp): turn it over, the answer is where it always was. MGSTT_MERYL_ROW=1: the old row.
    if (envFlag("MGSTT_MERYL_ROW")) {
        infoRow(
            lang::t("Meryl's frequency"), "140.15",
            lang::t(
                "Meryl's codec frequency, printed on the back of the game's case: when the game asks you to contact "
                "her, tune the codec to 140.15 and call."),
            kText);
    } else {
        artRow();
        // (issue #7) without the optional art there is no case to show: the row says so and points to the art's
        const bool caseHere = artBoxHere() || !artDir("caixa").empty();
        if (buttonRow(lang::t("The game case"), caseHere ? lang::t("PREVIEW") : lang::t("NOT DOWNLOADED"),
                      caseHere ? lang::t("Some of what this game asks of you was never on the disc. The answer is in "
                                         "your hands: take a good look at the case.")
                               : lang::t("The case's covers were not downloaded. Download the optional art on the "
                                         "row above (Select + Start opens it)."),
                      caseHere ? kText : kAmber)) {
            if (caseHere) caseViewerOpen();
            else s_artFocus = true;
        }
    }
}
}  // namespace

void pageGame(settings::Settings& s) {
    if (discBrowserShown()) {
        pageBrowse();
        return;
    }
    if (discPageShown()) {
        pageDisc();
        return;
    }
    if (contentPageShown()) {
        pageContent();
        return;
    }
    if (scenePageShown()) {
        pageScenes(s);
        return;
    }
    updateSection();
    // During gameplay, session actions belong to the pause panel: in the game
    // the page has no Return to the game / Reset game / Back to launcher / Quit to desktop rows any more: the pause panel
    // (Select) has its own. MGSTT_MENU_SESSION_ROWS=1: as before.
    static const bool sessionRows = envFlag("MGSTT_MENU_SESSION_ROWS");
    if (s_launcher || sessionRows) heading(lang::t("GAME"));
    launcherRows(sessionRows);
    // the discs, the language, the launcher, updates: in the launcher here; in the pause
    // menu at the end of the page (SYSTEM), after what is changed while playing
    const auto systemRows = [&] {
        if (buttonRow(
                lang::t("Game discs"), discRowText().c_str(),
                s_launcher
                    ? lang::t("Your Twin Snakes disc images, disc 1 and disc 2: where they are, or choose others. They "
                              "can be in different folders.")
                    : lang::t(
                          "Your Twin Snakes disc images, disc 1 and disc 2: where they are, or choose others (disc 1 "
                          "from the next start, disc 2 at once)."),
                discReady() && discSecondFound() ? kText : kAmber))
            discPageOpen();
        if (content::here() &&
            buttonRow(lang::t("Extra content"), content::anyInstalled() ? lang::t("CHANGE") : lang::t("CHOOSE"),
                      lang::t("HD textures, translations, the PS1 extras and the art: downloaded from the project's "
                              "server, as the Windows installer does.")))
            contentPageOpen();
        {
            const bool found = discSecondFound();
            const bool sel = rowBegin(
                lang::t("Disc at start"),
                found ? lang::t("The disc the game starts from, from the next start. A save made on the other "
                                "disc still loads: the game asks for that disc and it goes in by itself.")
                      : lang::t("The disc the game starts from, from the next start. Disc 2 has not been found "
                                "(GAME > Game discs): until it is, the game starts from disc 1."));
            const int cur = s.startDisc == 2 ? 1 : 0;
            const char* text = cur == 0 ? lang::t("DISC 1") : found ? lang::t("DISC 2") : lang::t("DISC 2 (NOT FOUND)");
            const int next = choiceStep(cur, 2, selector("startdisc", text, cur > 0, cur < 1, sel), sel);
            if (next != cur) {
                s.startDisc = next + 1;
                s_changed = true;
            }
        }
        if (toggleRow(
                lang::t("Show launcher at start"), s.launcher,
                s_launcher
                    ? lang::t("Off: from the next start MGSTT goes straight into the game. The launcher comes back "
                              "with this switch in the in-game menu (F1 or the controller's Back).")
                    : lang::t("On: MGSTT opens the launcher before the game starts. Off: straight into the game.")))
            s_changed = true;
        if (update::releaseBuild()) {  // (a Linux AppImage: it updates itself from GitHub)
            if (toggleRow(lang::t("Updates"), s.checkUpdates,
                          lang::t("On: at each start MGSTT looks on GitHub for a newer version and offers it here. "
                                  "Off: it never asks."))) {
                s_changed = true;
                if (s.checkUpdates) update::check();
            }
        } else {
            s.checkUpdates = false;
            infoRow(lang::t("Updates"), "MGSTT 2.1 / LOCAL",
                    lang::t("Updates are installed manually from verified MGSTT packages."), kText);
        }
        {
            const std::string help =
                std::string(lang::t(
                    "Shows on your Discord profile that you are playing MGSTT, the area Snake is in and for how long. Needs the Discord app open on this PC; nothing else is sent. ")) +
                lang::t(presence::statusText());
            if (toggleRow(lang::t("Discord Rich Presence"), s.discordPresence, help.c_str())) s_changed = true;
        }
    };
    if (s_launcher) {
        systemRows();
        if (confirmRow(
                lang::t("Quit to desktop"), lang::t("QUIT"), lang::t("PRESS AGAIN: QUIT"), s_confirmQuit,
                lang::t(
                    "Close MGSTT. What the game saved to its memory card and your save states are kept; progress since the "
                    "last save is not."))) {
            logf("menu", "quit to desktop");
            quitToDesktop();
        }
    } else if (sessionRows) {
        if (confirmRow(
                lang::t("Quit to desktop"), lang::t("QUIT"), lang::t("PRESS AGAIN: QUIT"), s_confirmQuit,
                lang::t(
                    "Close MGSTT. What the game saved to its memory card and your save states are kept; progress since the "
                    "last save is not."))) {
            logf("menu", "quit to desktop");
            quitToDesktop();
        }
    }
    heading(lang::t("GAMEPLAY"));
    gameplayRows(s);
    playRows(s);
    savesRows(s);
    heading(lang::t("CINEMATICS"));
    sceneRows(s);
    if (toggleRow(
            lang::t("Skip intro logos"), s.skipLogos,
            lang::t("The game starts on the title screen: the logos and the intro movie are skipped. The memory card "
                    "check still asks if your card needs it. (Start skips cutscenes in the game itself.)")))
        s_changed = true;
    cinemaModRows();
    if (!s_launcher) {
        heading(lang::t("SYSTEM"));
        systemRows();
        reportRow();
    }
}

SecretPage s_secretPage = SecretPage::Main;
int s_secretBackRow = 0;
void secretSelect(SecretPage page, int backRow) {
    s_secretPage = page;
    s_rowSel[Cheats] = backRow;
    s_rowCount[Cheats] = 0;
    s_scrollToSel = true;
}
void secretCheats(settings::Settings& s) {
    heading(lang::t("FAMOUS CODES"));
    if (toggleRow(
            lang::t("Bandana (infinite ammo)"), s.bandana,
            lang::t("Snake gets the bandana, the game's reward for finishing it: infinite ammo while it is equipped. "
                    "Turning this off leaves it with him (and in a save made meanwhile).")))
        s_changed = true;
    if (toggleRow(
            lang::t("Stealth camouflage (never seen)"), s.stealthSuit,
            lang::t(
                "Snake gets the stealth camouflage, the game's other reward: equipped, guards and cameras cannot see "
                "him. Turning this off leaves it with him (and in a save made meanwhile).")))
        s_changed = true;
    if (toggleRow(
            lang::t("Infinite health"), s.invincible,
            lang::t(
                "Snake's life is filled again right after every hit. A fall or a scripted death still ends the game.")))
        s_changed = true;
    if (toggleRow(
            lang::t("Infinite ammo"), s.infiniteAmmo,
            lang::t(
                "Every weapon Snake has stays at the most ammo it can hold (reloading a magazine still takes its time).")))
        s_changed = true;
    pageCheats(s);
}
void secretTests(settings::Settings& s) {
    heading(lang::t("BETA"));
    infoRow(
        lang::t("Katana (BETA)"), lang::t("IN DEVELOPMENT"),
        lang::t("The Cyborg Ninja's katana for Snake (its own attacks, the blood): it is still being made and will be "
                "switched on here."),
        kAlert);
    heading(lang::t("GAMEPLAY"));
    if (toggleRow(
            lang::t("Vent silhouette"), s.crawlShade,
            lang::t("Crawling into a vent or under a wall, the game darkens the first-person view toward the edges of "
                    "the screen with a soft dark ring. Off: the ring is removed and the view stays clear.")))
        s_changed = true;
    // (always on by default) out of GRAPHICS, here for whoever wants them off
    heading(lang::t("PERFORMANCE"));
    if (toggleRow(lang::t("Prefetch textures"), s.prefetchTextures,
                  s_launcher
                      ? lang::t("Loads the texture packs into memory before the game starts (up to half the RAM, as "
                                "Dolphin): textures appear sharp the first time.")
                      : lang::t("Loads the texture packs into memory before the game starts (up to half the RAM, as "
                                "Dolphin): textures appear sharp the first time. Takes effect at the next start."))) {
        s_changed = true;
        if (s_launcher) mods::reloadTextures();  // (the game has not started: this start gets it)
    }
    if (toggleRow(
            lang::t("Prepare shaders at start"), s.precompileShaders,
            s_launcher
                ? lang::t("Before the game starts, compiles every shader it has used on this device (PREPARING "
                          "SHADERS). Off: the game starts at once and objects may pop in while their shaders compile.")
                : lang::t("Before the game starts, compiles every shader it has used on this device (PREPARING "
                          "SHADERS). Off: the game starts at once and objects may pop in while their shaders "
                          "compile. From the next start.")))
        s_changed = true;
    if (toggleRow(
            lang::t("Ubershaders"), s.ubershaders,
            lang::t(
                "A shader seen for the first time is drawn with a generic one while it compiles: no pop-in, but more "
                "GPU work.")))
        s_changed = s_display = true;
    heading(lang::t("DEBUG"));
    if (toggleRow(
            lang::t("Debug overlay"), s.debugMode,
            lang::t("In a corner while playing: frames per second and frame times (with a graph), the stage's code and "
                    "area, the internal resolution and the graphics API.")))
        s_changed = true;
    // (no option twice) not "HD textures" again: GRAPHICS has that one (the pack on / off)
    if (buttonRow(
            lang::t("Compare HD textures"), mods::texturesHidden() ? lang::t("SHOW") : lang::t("HIDE"),
            lang::t("Hides the texture packs at once to compare with the game's own textures, and shows them again.")))
        toast(mods::toggleTexturesShown(), 2.0);
}
void secretSaves(settings::Settings& s) {
    heading(lang::t("DEV SAVES"));
    if (toggleRow(lang::t("Dev saves"), s.devSaves,
                  lang::t("Shows only read-only DEV saves in Load Game. Personal saves are hidden, never erased.")))
        s_changed = true;
}
// who is played in Snake's place: here only (it was in GAME > GAMEPLAY)
void characterRow(settings::Settings& s) {
    const bool sel = rowBegin(
        lang::t("Character"),
        lang::t("Who you play as. The others are the game's own people, taken from your disc, with Snake's moves, "
                "equipment and saves; the cutscenes and the Codec keep Snake. From the next start of the game."));
    const int cur = std::clamp(s.character, 0, characters::kCount - 1);
    const int next = choiceStep(
        cur, characters::kCount,
        selector("character", lang::t(characters::name(cur)), cur > 0, cur < characters::kCount - 1, sel), sel);
    if (next != cur) {
        s.character = next;
        s_changed = true;
        filemods::characterChanged();
    }
}
void pageSecret(settings::Settings& s) {
    if (s_secretPage == SecretPage::Main) {
        heading(lang::t("GAMEPLAY"));
        characterRow(s);
        heading(lang::t("SECRET MENU"));
        struct Link {
            SecretPage page;
            const char* label;
            const char* help;
        };
        static constexpr Link links[] = {
            {SecretPage::Account, "Account", "Manage the RetroAchievements account and sync."},
            {SecretPage::Saves, "Dev saves",
             "Shows only read-only DEV saves in Load Game. Personal saves are hidden, never erased."},
            {SecretPage::CheatsPage, "Cheats", "Open game cheats."},
            {SecretPage::Tests, "Tests and performance", "Experimental features and diagnostics."},
        };
        for (int i = 0; i < int(std::size(links)); ++i) {
            const auto& link = links[i];
            if (link.page == SecretPage::Saves && !devSavesHere()) continue;
            if (buttonRow(lang::t(link.label), lang::t("OPEN"), lang::t(link.help))) {
                s_secretBackRow = s_row - 1;  // (this row)
                secretSelect(link.page);
                return;
            }
        }
    } else {
        if (buttonRow(lang::t("Back"), lang::t("BACK"), lang::t("Back to the secret menu."))) {
            menuStepBack();
            return;
        }
        switch (s_secretPage) {
        case SecretPage::Account: {
            const ra::Status st = ra::status();
            // (no option twice: the toasts and the list are on the ACHIEVEMENTS page)
            heading(lang::t("Account"));
            raMoreRows(s, st);
            raAccountRows(s);
            break;
        }
        case SecretPage::Saves: secretSaves(s); break;
        case SecretPage::CheatsPage: secretCheats(s); break;
        case SecretPage::Tests: secretTests(s); break;
        case SecretPage::Main: break;
        }
    }
    // Save and Back use the common PC Settings footer below. No duplicate row.
}

// the secret menu's strip where the tabs are: a blinking "!" and the code
void secretBar(float t) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float avail = ImGui::GetContentRegionAvail().x, h = 44.f * s_ui;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float blink = 0.5f + 0.5f * std::sin(t * 6.f);
    const float px = 24.f * s_ui;
    drawText(dl, s_fontBig, 40.f * s_ui, ImVec2(p.x + 6.f * s_ui, p.y + h * 0.5f - 22.f * s_ui),
             IM_COL32(255, 40, 40, int(120 + 135 * blink)), "!");
    drawText(dl, s_font, px, ImVec2(p.x + 44.f * s_ui, p.y + h * 0.5f - px * 0.55f), IM_COL32(255, 200, 200, 255),
             lang::t("KONAMI CODE ACCEPTED"), 2.f * s_ui, IM_COL32(255, 30, 30, 50));
    const char* seq = "^ ^ v v < > < > B A";
    const float sw = textWidth(s_font, px * 0.8f, seq, 2.f * s_ui);
    drawText(dl, s_font, px * 0.8f, ImVec2(p.x + avail - sw, p.y + h * 0.5f - px * 0.44f), IM_COL32(200, 90, 90, 255),
             seq, 2.f * s_ui);
    const float ruleY = p.y + h + 10.f * s_ui;
    dl->AddLine(ImVec2(p.x, ruleY), ImVec2(p.x + avail, ruleY), IM_COL32(255, 60, 60, 110), 1.f);
    static const char* tabs[] = {"SECRET MENU", "Account", "DEV SAVES", "Cheats", "Tests and performance"};
    const int shown = devSavesHere() ? 5 : 4;
    const float y = ruleY + 8.f * s_ui, th = 36.f * s_ui, cell = avail / float(shown);
    for (int i = 0, at = 0; i < 5; ++i) {
        if (SecretPage(i) == SecretPage::Saves && shown < 5) continue;
        const ImVec2 a(p.x + cell * at + 2.f * s_ui, y), b(p.x + cell * (at + 1) - 2.f * s_ui, y + th);
        ++at;
        const bool active = i == int(s_secretPage);
        const bool hover = ImGui::IsMouseHoveringRect(a, b, false);
        dl->AddRectFilled(a, b,
                          active  ? IM_COL32(92, 13, 22, 190)
                          : hover ? IM_COL32(58, 17, 23, 180)
                                  : IM_COL32(22, 9, 15, 190),
                          3.f * s_ui);
        dl->AddRect(a, b, IM_COL32(255, 70, 80, active ? 190 : 65), 3.f * s_ui);
        const char* label = lang::t(tabs[i]);
        float size = 18.f * s_ui, tw = textWidth(s_font, size, label, 0.45f * s_ui);
        if (tw > cell - 12.f * s_ui) size *= std::max(.45f, (cell - 12.f * s_ui) / tw);
        tw = textWidth(s_font, size, label, 0.45f * s_ui);
        drawText(dl, s_font, size, ImVec2((a.x + b.x - tw) * .5f, y + (th - size) * .5f),
                 active ? IM_COL32(255, 230, 230, 255) : IM_COL32(208, 145, 150, 255), label, .45f * s_ui);
        if (active) {
            const float sheen = .5f + .5f * std::sin(t * 2.f);
            dl->AddLine(ImVec2(a.x + 5.f * s_ui, b.y - 2.f * s_ui), ImVec2(b.x - 5.f * s_ui, b.y - 2.f * s_ui),
                        IM_COL32(255, 75, 90, int(150 + 80 * sheen)), 2.f * s_ui);
        }
        if (hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !active) {
            s_secretBackRow = i;  // (its link: the character's row comes first)
            secretSelect(SecretPage(i));
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, y + th + 10.f * s_ui));
}

}  // namespace menu_impl
}  // namespace rt::gfx
