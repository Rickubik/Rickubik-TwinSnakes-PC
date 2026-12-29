// The menu's pages for playing and choosing: PLAY, MODS, the folders, touch controls.
#include "menu_installer_internal.h"

namespace rt::gfx {
namespace menu_impl {
// the Game discs row's value: which are ready (or what is wrong)
std::string discRowText() {
    if (s_discPath.empty()) return lang::t("CHOOSE");
    if (!s_discProblem.empty()) return lang::t("DISC 1 NOT USABLE: CHOOSE");
    return discSecondFound() ? lang::t("DISC 1 AND 2 READY") : lang::t("DISC 2 NOT FOUND");
}

// main.cpp (through gx_bridge.cpp): the disc the game starts with, and why the launcher asks for one
void discSet(const std::string& path, const std::string& note) {
    s_discPath = path;
    s_discNote = note;
    s_discWhat.clear();
    s_discProblem = path.empty() ? std::string() : discProblem(path, &s_discWhat);
    s_discEdit = path;
}

// B / Esc inside the menu: out of the folder browser, then off the disc page (true: handled)
bool menuStepBack() {
    if (s_achList) {  // the achievement list: back to the ACHIEVEMENTS page
        s_achList = false;
        return true;
    }
    if (s_secret && s_secretPage != SecretPage::Main) {
        secretSelect(SecretPage::Main, s_secretBackRow);
        return true;
    }
    if (s_browsing) {
        browseClose();
        return true;
    }
    if (contentPageShown()) {
        contentPageClose();
        return true;
    }
    if (scenePageShown()) {
        scenePageClose();
        return true;
    }
    if (s_discPage && (!s_launcher || discReady())) {
        discPageClose();
        return true;
    }
    return false;
}

void pageBrowse(settings::Settings& s) {
    const bool disc = s_browseMode == BrowseMode::Disc;
    heading(!disc          ? lang::t("CHOOSE A TEXTURE PACK FOLDER")
            : s_browseDisc ? lang::t("FIND DISC 2")
                           : lang::t("FIND DISC 1"));
    ImGui::PushStyleColor(ImGuiCol_Text, vec(kHolo));
    ImGui::TextWrapped("%s", s_browseDir.c_str());
    ImGui::PopStyleColor();
    std::string go;  // (opened after the rows: they read the list)
    if (!disc && folderRow(lang::t("Use this folder"), lang::t("SELECT"), s_browseNote.c_str(), kAmber)) {
        browseChoose(s);
        return;
    }
    if (disc) {  // an extracted disc's folder (sys\boot.bin, or GCRebuilder's &&systemdata): the disc itself
        std::error_code ec;
        const std::filesystem::path here = u8path(s_browseDir);
        if ((std::filesystem::is_regular_file(here / "sys" / "boot.bin", ec) ||
             std::filesystem::is_regular_file(here / "&&systemdata" / "ISO.hdr", ec)) &&
            folderRow(
                lang::t("Use this folder"), lang::t("EXTRACTED DISC"),
                lang::t("This folder is an extracted disc (sys and files inside it): MGSTT reads it as the disc."),
                kAmber) &&
            discPick(s_browseDir, s_browseDisc)) {
            browseClose();
            return;
        }
    }
    if (!s_browseParent.empty() &&
        folderRow(lang::t(".. (parent folder)"), lang::t("UP"), lang::t("Back up one folder (X / Backspace too).")))
        go = s_browseParent;
    size_t images = 0;
    for (const BrowseEntry& e : s_browseList) images += e.file;
    if (disc) {
        heading(lang::t("DISC IMAGES"));
        if (!images) ImGui::TextDisabled("%s", lang::t("No .iso, .gcm, .rvz, .wia or .gcz files here."));
        if (!s_discError.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, vec(kAmber));
            ImGui::TextWrapped("%s", s_discError.c_str());
            ImGui::PopStyleColor();
        }
    }
    for (size_t i = 0; i < s_browseList.size(); i++) {
        const BrowseEntry& e = s_browseList[i];
        if (!e.file) continue;
        ImGui::PushID(int(i));
        // (the disc looked for in amber, the other disc of the set in green: it is taken as itself)
        const bool picked = folderRow(e.name.c_str(),
                                      !e.ok    ? lang::t("NOT THIS ONE")
                                      : e.disc ? lang::t("DISC 2")
                                               : lang::t("DISC 1"),
                                      e.help.c_str(),
                                      !e.ok                    ? kDim
                                      : e.disc == s_browseDisc ? kAmber
                                                               : kHolo);
        ImGui::PopID();
        if (picked && discPick(e.path, s_browseDisc)) {
            browseClose();
            return;
        }
    }
    heading(lang::t("FOLDERS"));
    if (s_browseList.size() == images)
        ImGui::TextDisabled("%s", s_browseError.empty() ? lang::t("No folders here.") : s_browseError.c_str());
    for (size_t i = 0; i < s_browseList.size(); i++) {
        const BrowseEntry& e = s_browseList[i];
        if (e.file) continue;
        ImGui::PushID(int(i));
        if (folderRow(e.name.c_str(), e.pack ? lang::t("TEXTURE PACK") : lang::t("OPEN"),
                      e.pack ? lang::t("A Twin Snakes texture pack (GGSEA4): open it, then Use this folder.")
                             : lang::t("Open this folder."),
                      e.pack ? kAmber : kDim))
            go = e.path;
        ImGui::PopID();
    }
    heading(lang::t("PLACES"));
    for (size_t i = 0; i < s_browsePlaces.size(); i++) {
        const BrowseEntry& e = s_browsePlaces[i];
        ImGui::PushID(int(1000 + i));
        if (folderRow(e.name.c_str(), lang::t("GO"), e.path.c_str(), kDim)) go = e.path;
        ImGui::PopID();
    }
    if (s_in.clear && !s_browseParent.empty()) go = s_browseParent;
    if (!go.empty()) browseOpen(go);
}

// a texture pack copy finished (the menu may be closed by then): load what it brought
void modsPoll() {
    mods::CopyProgress& copy = mods::packCopy();
    if (!copy.done.exchange(false)) return;
    s_modsStatus = copy.message;
    if (!copy.failed) mods::reloadTextures();
    s_dolphinStale = true;  // (now up to date)
}

// GAME > GAMEPLAY: the guards' sight, the pause, the loading
void playRows(settings::Settings& s) {
    {  // the guards' sight (guards.cpp)
        static const char* const kSights[] = {"ORIGINAL", "ADAPTIVE", "SHARP"};
        const char* text = lang::t("Enemy sight");
        const bool sel = rowBegin(
            text, lang::t("How the guards see Snake. ORIGINAL: the game's own. ADAPTIVE: with the camera mod on, in "
                          "any camera, they see farther, notice from the corner of the eye, take a moment to be sure "
                          "and search longer. SHARP: more of it, with or without the camera mod."));
        const int cur = std::clamp(s.enemySight, 0, 2);
        const int next = choiceStep(cur, 3, selector(text, lang::t(kSights[cur]), cur > 0, cur < 2, sel), sel);
        if (next != cur) {
            s.enemySight = next;
            s_changed = true;
        }
    }
    if (toggleRow(
            lang::t("Pause in this menu"), s.pauseInMenu,
            lang::t("The game holds still while this menu is open in play: no time passes for it, sound stops, and it "
                    "goes on where it was when the menu closes. Off: the game keeps running behind the menu.")))
        s_changed = true;
    if (toggleRow(
            lang::t("Fast loading"), s.fastDisc,
            lang::t("Disc reads at SSD speed instead of the GameCube drive's 3 MB/s: areas load sooner. What the game "
                    "streams as it plays (cutscenes, the credits' movie, music and voices) still comes at the drive's "
                    "speed: the game is timed for it (faster, it crashed in the credits).")))
        s_changed = true;
}
// GAME > CINEMATICS: the PlayStation's boot, title and change of discs
void cinemaModRows() {
    ourModRow(
        "intro-4k", lang::t("PSX boot"),
        lang::t("The PlayStation game's boot, remade at 60 a second (Brazilian Portuguese or English; other languages: "
                "the game's own)."));
    ourModRow("ps1-title", lang::t("PSX title screen"),
              lang::t("The PlayStation title screen redrawn in HD in place of The Twin Snakes' own."));
    ourModRow("disc-change", lang::t("Disc change animation"),
              lang::t("The PlayStation disc change, the disc turning, in place of the game's own screen."));
    {  // the disc change's media (intro4k.cpp discMedia, disc-media.ini)
        const bool sel =
            rowBegin(lang::t("Disc change media"),
                     lang::t("The discs in the disc change animation (HD textures on). Automatic: your game's "
                             "region. Premium Package: the silver Japanese limited edition, only when chosen."));
        static const char* const kNames[] = {
            "AUTOMATIC", "USA", "EUROPE", "JAPAN",
            "PREMIUM PACKAGE"};  // (the silver one is the Japanese Premium Package, DOL-S-PLQGS; never automatic)
        const int cur = std::clamp(discMedia(), 0, 4);
        const int next = choiceStep(cur, 5, selector("discmedia", kNames[cur], cur > 0, cur < 4, sel), sel);
        if (next != cur) setDiscMedia(next);
        // the animation
        // of the media above, played over this menu (intro4k.cpp discChangePreview); any press ends it
        if (buttonRow(lang::t("Disc change preview"), "PREVIEW",
                      lang::t("Plays the disc change animation with the media chosen above, with its sound. Any button "
                              "ends it.")))
            if (discChangePreview()) s_previewFrame = ImGui::GetFrameCount();
    }
}

namespace {
// the mods folder's other mods (none of ours: shown only when there are)
void otherMods() {
    {
        filemods::refresh();  // (before the game starts: folders added since)
        const auto fm = filemods::list();
        bool headed = false;
        for (size_t i = 0; i < fm.size(); i++) {
            const filemods::Mod& m = fm[i];
            {  // shown elsewhere: the dubs and the PSX voices (AUDIO)
                std::string l = m.name;
                for (char& ch : l) ch = char(std::tolower(static_cast<unsigned char>(ch)));
                if (l.rfind("voice-", 0) == 0 || l.rfind("ps1-codec-", 0) == 0 || l == "ps1-ninja-voices") continue;

                // a language's mod follows GAME > Language; the named mods have their rows above
                if (l.rfind("lang-", 0) == 0 || ourModLabel(m.name)) continue;
            }
            if (!headed) heading(lang::t("OTHER MODS")), headed = true;
            ImGui::PushID(int(20000 + i));
            std::string help = std::to_string(m.files) + (m.files == 1 ? lang::t(" file") : lang::t(" files")) + " (" +
                               gigabytes(m.bytes) + ")";
            if (m.replacing) help += ", " + std::to_string(m.replacing) + lang::t(" of them in place of the disc's");
            help += lang::t(". In the mods folder: ") + m.name + ".";
            if (filemods::changedSinceStart() || !s_launcher)
                help += lang::t(" Switching it takes effect the next time the game starts.");
            bool v = m.on;
            const char* label = ourModLabel(m.name);  // (our mods by name)
            if (toggleRow(label ? lang::t(label) : m.name.c_str(), v, help.c_str())) filemods::setOn(m.name, v);
            ImGui::PopID();
        }
        if (filemods::changedSinceStart())
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAmber), "%s",
                               lang::t("Restart the game to play with the mods as switched."));
        // no Mods folder button (OPEN): the package's own mods
    }
}
}  // namespace

void pageMods(settings::Settings& s) {
    modsPoll();
    if (s_browsing && s_browseMode == BrowseMode::Textures) {
        pageBrowse(s);
        return;
    }
    // the last import's / folder choice's outcome (also when Dolphin is not there: the page ends early then)
    const auto status = [] {
        if (s_modsStatus.empty()) return;
        ImGui::Dummy(ImVec2(0, 4.f * s_ui));
        ImGui::PushStyleColor(ImGuiCol_Text, vec(kHolo));
        ImGui::TextWrapped("%s", s_modsStatus.c_str());
        ImGui::PopStyleColor();
    };

    // TEXTURE PACKS left: HD textures is in GRAPHICS > PICTURE, Prefetch in GRAPHICS > PERFORMANCE
    // the USA base's Texture pack folder (CHOOSE) and textures folder (OPEN) left out, at
    // the package's own packs only (a texture_folder already in settings.ini still loads)

    // texture mods over every pack (mods.cpp loadTexMods): the Solid Pliskin face
    modsPlayRows(s);
    heading(lang::t("TEXTURE MODS"));
    if (toggleRow(
            lang::t("Solid Pliskin face"), s.pliskinFace,
            lang::t("Snake's face as Iroquois Pliskin's (the Solid Pliskin mod, from ModDB): only his face "
                    "changes, over any texture pack. With the HD textures on, a 4K version made to match them (the HD "
                    "pack's own body kept); off, the GameCube-sized one. Takes effect at once."))) {
        s_changed = true;
        mods::reloadTexMods();
    }
    {
        // the Codec's faces: the game's, or its pictures upscaled to 4K
        static const char* const kFaces[] = {"ORIGINAL", "CODEC 4K"};
        const char* text = lang::t("Codec faces");
        const bool sel = rowBegin(
            text, lang::t("The faces in the Codec, every frame of their animation. CODEC 4K: the game's own pictures "
                          "upscaled to 4K. With the HD textures on. Takes effect at once. The first time, they are "
                          "downloaded (45 MB)."));
        const int cur = std::clamp(s.codecFaces, 0, 1);
        // the pictures are a download of their own: chosen while they are not here, they come and go in at once
        std::string caption = lang::t(kFaces[cur]);
        if (cur == 1) {
            const ArtProgress pr = artProgress();
            if (pr.state == ArtState::Index || pr.state == ArtState::Download || pr.state == ArtState::Unpack)
                caption += "  " + std::to_string(pr.total ? int(double(pr.got) * 100.0 / double(pr.total)) : 0) + "%";
            else if (pr.state == ArtState::Failed && !artFacesHere()) caption = lang::t("DOWNLOAD FAILED");
        }
        const int next = choiceStep(cur, 2, selector(text, caption.c_str(), cur > 0, cur < 1, sel), sel);
        if (next != cur) {
            s.codecFaces = next;
            s_changed = true;
            mods::reloadTexMods();
            if (next == 1 && !artFacesHere()) artDownloadStart("codec-hd");
        }
    }
    // the 1998 Homage pack as we edited it, the suit only
    if (toggleRow(
            lang::t("Snake's 1998 suit"), s.skin1998,
            lang::t(
                "Snake in his 1998 sneaking suit (our edit of the 1998 Homage texture pack): only the suit changes, his "
                "hair and face stay the game's. Works with the Solid Pliskin face too. Takes effect at once."))) {
        s_changed = true;
        mods::reloadTexMods();
    }
    // (its look and its cover are the controls' and this group's; what else changes the play: GAME > GAMEPLAY)
    heading(lang::t("CAMERA"));
    ourModRow(
        "camera", lang::t("Camera mod"),
        lang::t("A free camera behind Snake in place of the game's fixed views. While playing, R3 (V on the keyboard) "
                "switches between it and the game's own."));
    if (s_launcher ? ourModState("camera") == 0 : !input::cameraModOn() && ourModState("camera") >= 0)
        ImGui::TextDisabled("%s", lang::t("The camera mod is off: the settings below need it."));
    {  // the camera mod's camera reshaped (camera_style.cpp)
        static const char* const kStyles[] = {"CLASSIC", "DYNAMIC", "OVER THE SHOULDER", "FIRST PERSON"};
        const char* text = lang::t("Camera style");
        const bool sel = rowBegin(
            text, lang::t("How the camera mod's camera follows Snake. CLASSIC: the mod's own. DYNAMIC: nearer standing "
                          "still, farther running, turning behind him as he runs. OVER THE SHOULDER: near, beside his "
                          "shoulder. FIRST PERSON: at his eyes, the right stick looks around. Needs the camera mod."));
        const int cur = std::clamp(s.cameraStyle, 0, 3);
        const int next = choiceStep(cur, 4, selector(text, lang::t(kStyles[cur]), cur > 0, cur < 3, sel), sel);
        if (next != cur) {
            s.cameraStyle = next;
            s_changed = true;
            if (!s_launcher) cameraPick(kCameraMod, "camera style");  // (the one chosen is the one seen)
        }
    }
    if (toggleRow(lang::t("Aim over the shoulder"), s.cameraAim,
                  lang::t("With the weapon raised (its button held) the camera goes over Snake's shoulder and narrows "
                          "a little. Needs the camera mod.")))
        s_changed = true;
    if (toggleRow(lang::t("FAMAS: aim over the shoulder"), s.famasShoulderAim,
                  lang::t("With the FAMAS, holding the aim button brings the camera in behind Snake's shoulder: he "
                          "still walks, faces where the camera looks and the Weapon button fires. Off: the aim button "
                          "is the first person view. Needs the camera mod's camera; with the game's camera it is "
                          "always the first person view.")))
        s_changed = true;
    {
        static const char* const kSides[] = {"RIGHT", "LEFT"};
        const char* text = lang::t("Shoulder");
        const bool sel =
            rowBegin(text, lang::t("The shoulder the camera looks over. While playing, L3 (with the weapon "
                                   "down) or X on the keyboard switches it."));
        const int cur = std::clamp(s.cameraShoulder, 0, 1);
        const int next = choiceStep(cur, 2, selector(text, lang::t(kSides[cur]), cur > 0, cur < 1, sel), sel);
        if (next != cur) {
            s.cameraShoulder = next;
            s_changed = true;
        }
    }
    if (percentRow(lang::t("Field of view"), s.cameraFov, lang::t("How wide the camera mod's camera sees."), 70, 130,
                   5))
        s_changed = true;
    if (percentRow(lang::t("Camera distance"), s.cameraDistance, lang::t("How far the camera stays from Snake."), 50,
                   200, 10))
        s_changed = true;
    if (percentRow(lang::t("Camera height"), s.cameraHeight, lang::t("The camera higher or lower around Snake."), -100,
                   100, 10))
        s_changed = true;
    if (percentRow(lang::t("Camera speed"), s.cameraSensitivity, lang::t("How fast the right stick turns the camera."),
                   25, 300, 25))
        s_changed = true;
    if (percentRow(lang::t("Camera smoothing"), s.cameraSmoothing,
                   lang::t("How softly the camera follows Snake. 0: no smoothing."), 0, 100, 10))
        s_changed = true;
    if (toggleRow(lang::t("Keep out of walls"), s.cameraCollision,
                  lang::t("The camera stops at the walls instead of going through them, and goes back as there is "
                          "room again.")))
        s_changed = true;
    if (ourModState("vr-missions") >= 0) {
        heading(lang::t("VR MISSIONS"));
        ourModRow("vr-missions", lang::t("VR Missions"),
                  lang::t("The PlayStation game's 300 VR Missions, in the title menu, with Snake, Gray Fox, Ocelot and Psycho "
                          "Mantis. Off: the title menu without them."));
    }
    otherMods();

    status();
}

// a touch screen to play on: a phone or tablet, a Windows touch screen (MGSTT_TOUCH=1: any)
bool touchScreen() {
    static const bool forced = envFlag("MGSTT_TOUCH");
    int n = 0;
    SDL_TouchID* ids = SDL_GetTouchDevices(&n);
    SDL_free(ids);
    return forced || n > 0;
}

// CONTROLS: the on-screen touch controls (gfx/touch.cpp)
void pageTouch() {
    settings::Settings& st = settings::get();
    heading(lang::t("TOUCH CONTROLS"));
    if (toggleRow(
            lang::t("On-screen controls"), st.touchControls,
            lang::t(
                "Buttons over the picture for playing by touch. They show when the screen is touched and hide while a "
                "controller or the keyboard is used.")))
        s_changed = true;
    if (percentRow(
            lang::t("Size"), st.touchSize,
            lang::t("How big the on-screen controls are (each one can be sized on its own in Arrange controls)."), 60,
            160, 10))
        s_changed = true;
    if (percentRow(lang::t("Opacity"), st.touchOpacity,
                   lang::t("How much of the picture shows through the on-screen controls."), 20, 100, 5))
        s_changed = true;
    if (toggleRow(
            "Sticks on the screen's halves", st.touchHalves,
            "On: a touch on no button in the left half of the screen is the control stick, in the right half the "
            "C-stick (the corner view), each centered where the thumb lands. Off: the stick only near its place."))
        s_changed = true;
    if (s_launcher) {
        infoRow(
            lang::t("Arrange controls"), lang::t("IN GAME"),
            lang::t(
                "Start the game, then open this page with the menu button: the controls are arranged over the picture."),
            kDim);
    } else if (
        buttonRow(
            lang::t("Arrange controls"), lang::t("ARRANGE"),
            lang::t(
                "Move, size or hide each control over the picture: drag one to move it; tap one, then SMALLER, BIGGER or "
                "HIDE. DONE (or Back) keeps the layout."))) {
        setOpen(false);
        touchEditStart();
    }
    if (buttonRow(lang::t("Default layout"), st.touchLayout.empty() ? lang::t("AS IS") : lang::t("RESET"),
                  lang::t("Every on-screen control back where it started, at its first size, and shown."))) {
        if (!st.touchLayout.empty()) {
            touchLayoutReset();
            toast(lang::t("TOUCH CONTROLS: THE DEFAULT LAYOUT"));
        }
    }
}

}  // namespace menu_impl
}  // namespace rt::gfx
