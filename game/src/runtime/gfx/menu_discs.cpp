// The settings menu: the game discs.
#include "menu_internal.h"

// --- the game discs (DISPLAY: the launcher's first page) -----------------------------------
// The game starts from disc 1 and asks for disc 2 near the middle of the story, and the port
// changes to disc 2 by itself then (hw.cpp diWantDisc). Disc 1: --disc, else the one chosen here
// before (setting disc_path), else one found next to the program or in the user folder (main.cpp).
// Disc 2: the one chosen here (setting disc2_path), else the image next to disc 1, else one in
// those folders (discFindSecondFor). The two can be in different folders.
// Without a usable disc 1 the launcher opens on the disc page and the game cannot start until one
// is chosen; without disc 2 it opens there too (Start game on top: one press still starts). Each
// disc has its rows: a path typed or pasted, the system's file dialog, or the browser (folders and
// disc images; it works with a controller and in the Steam Deck's Game Mode, where no system
// dialog shows). Either disc is taken as the disc it is, whichever rows picked it. In game a new
// disc 1 applies from the next start, a new disc 2 at once.
namespace rt::gfx {
namespace menu_impl {

std::string s_discPath;  // disc 1 (the launcher: the one the game will start with)
std::string s_discWhat;  // what it is (discProblem)
std::string s_discProblem;  // why s_discPath cannot be used ("" if it can)
std::string s_discNote;  // why the launcher asks (main.cpp: a chosen disc that went away, ...)
std::string s_discError;  // the last choice that was refused, and why
std::string s_discInfo;  // what the last choice did when it was not the obvious ("that image is disc 2 ...")
std::string s_discEdit;  // disc 1's path row
std::string s_disc2Edit;  // disc 2's path row
bool s_discPage = false;  // the disc page instead of DISPLAY's rows
bool s_discChanged = false;  // disc 1 chosen in game: for the next start
int s_discReturnRow = 0;

bool discReady() { return !s_discPath.empty() && s_discProblem.empty(); }

DiscSecond s_disc2;
const DiscSecond& discSecond() {
    const std::string key = s_discPath + "|" + settings::get().disc2Path;
    if (s_disc2.key != key) {
        s_disc2 = {};
        s_disc2.key = key;
        s_disc2.path = discFindSecondFor(s_discPath, &s_disc2.note);
        if (!s_disc2.path.empty()) discProblem(s_disc2.path, &s_disc2.what);
        s_disc2Edit = s_disc2.path;
    }
    return s_disc2;
}
bool discSecondFound() { return !discSecond().path.empty(); }

// the folder of a disc's image ("" if none): where its dialog and browser start
std::string discFolder(int slot) {
    const std::string& p = slot ? discSecond().path : s_discPath;
    return p.empty() || p.rfind("fd:", 0) == 0 ? std::string() : u8str(u8path(p).parent_path());
}

void discPageOpen() {
    if (s_discPage) return;
    s_discReturnRow = s_rowSel[Game];
    s_discPage = true;
    s_discError.clear();
    s_discInfo.clear();
    s_discEdit = s_discPath;
    s_disc2Edit = discSecond().path;
    s_rowSel[Game] = 0;
    s_scrollToSel = true;
    s_section = Game;
}

void discPageClose() {
    s_discPage = false;
    s_browseLeft = true;  // (DISPLAY's own rows again next frame)
    s_rowSel[Game] = s_discReturnRow;
    s_scrollToSel = true;
    if (s_launcher && discReady()) contentOfferOnce();  // (the first start: the extras next)
}

std::string trimPath(std::string p) {
    while (!p.empty() && (p.back() == ' ' || p.back() == '"')) p.pop_back();  // (a pasted "quoted path")
    while (!p.empty() && (p.front() == ' ' || p.front() == '"')) p.erase(p.begin());
    return p;
}

// disc 1 taken (checked): remembered for the next starts
void discTakeFirst(const std::string& p, const std::string& what) {
    const bool changed = p != s_discPath;
    s_discPath = p;
    s_discWhat = what;
    s_discProblem.clear();
    s_discNote.clear();
    settings::get().discPath = p;
    settings::save();
    if (changed && !s_launcher) s_discChanged = true;
    logf("menu", "disc 1 chosen: %s (%s)", p.c_str(), what.c_str());
}

// disc 2 taken (checked): remembered, and put in at once when the game is waiting for it
void discTakeSecond(const std::string& p) {
    settings::get().disc2Path = p;
    settings::save();
    logf("menu", "disc 2 chosen: %s", p.c_str());
    if (!s_launcher && discSetSecond(p)) diDiscChosen();
}

// An image the player pointed to on disc `slot`'s rows (0 = disc 1). Either disc of the set is
// taken as the disc it is; disc 2 with no disc 1 yet also takes disc 1 when it is next to it.
bool discPick(const std::string& path, int slot) {
    const std::string p = trimPath(path);
    std::string what;
    int number = -1;
    const std::string problem = discProblem(p, &what, &number);
    s_discInfo.clear();
    if (number < 0) {
        s_discError = p + ": " + problem;
        logf("menu", "disc %d refused: %s", slot + 1, s_discError.c_str());
        return false;
    }
    s_discError.clear();
    if (number == 0) {
        discTakeFirst(p, what);
    } else {
        discTakeSecond(p);
        if (!discReady())
            if (const std::string first = discFindPartner(p, 0); !first.empty()) {
                std::string w;
                if (discProblem(first, &w).empty()) {
                    discTakeFirst(first, w);
                    s_discInfo = lang::t("Disc 1 was found next to it.");
                }
            }
    }
    if (number != slot)
        s_discInfo = lang::t("That image is disc ") + std::to_string(number + 1) +
                     lang::t(", so it was taken as disc ") + std::to_string(number + 1) + "." +
                     (s_discInfo.empty() ? "" : " " + s_discInfo);
    s_discEdit = s_discPath;
    s_disc2Edit = discSecond().path;
    if (s_launcher && discReady()) s_rowSel[Game] = 0;  // (Start game, at the top of the disc page)
    return true;
}
bool discChoose(const std::string& path) { return discPick(path, 0); }

// the system's file dialog (Windows' own, a desktop portal on other platform): its answer comes on another
// thread
std::mutex s_dialogMutex;
bool s_dialogOpen = false, s_dialogDone = false, s_dialogFailed = false;
int s_dialogDisc = 0;  // the disc whose rows opened it
std::string s_dialogFile, s_dialogErrorText;

void discDialogOpen(int slot) {
    if (s_dialogOpen) return;
    static const SDL_DialogFileFilter filters[] = {
        {"GameCube disc images (.iso, .gcm, .nkit.iso, .rvz, .wia, .gcz, .ciso)", "iso;gcm;rvz;wia;gcz;ciso"},
        {lang::t("All files"), "*"}};
    // (in that disc's folder, else the other disc's, else Downloads)
    std::string start = discFolder(slot);
    if (start.empty()) start = discFolder(1 - slot);
    if (start.empty()) {
        const char* dl = SDL_GetUserFolder(SDL_FOLDER_DOWNLOADS);
        start = dl ? dl : "";
    }
    s_dialogOpen = true;
    s_dialogDisc = slot;
    logf("menu", "disc %d: file dialog", slot + 1);
    const std::string title =
        lang::t("Choose disc ") + std::to_string(slot + 1) + lang::t(" of Metal Gear Solid: The Twin Snakes");
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, const_cast<SDL_DialogFileFilter*>(filters));
    SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, 2);
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, aurora_get_window());
    if (!start.empty()) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, start.c_str());
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, title.c_str());
    SDL_ShowFileDialogWithProperties(
        SDL_FILEDIALOG_OPENFILE,
        [](void*, const char* const* files, int) {
            std::lock_guard lk(s_dialogMutex);
            s_dialogDone = true;
            s_dialogFailed = files == nullptr;
            if (!files) s_dialogErrorText = SDL_GetError();
            else s_dialogFile = files[0] ? files[0] : "";
        },
        nullptr, props);
    SDL_DestroyProperties(props);  // (read by the call: SDL_ShowOpenFileDialog does the same)
}

void discDialogPoll() {
    std::string file;
    {
        std::lock_guard lk(s_dialogMutex);
        if (!s_dialogDone) return;
        s_dialogDone = s_dialogOpen = false;
        if (s_dialogFailed) {
            s_discError = lang::t("No file dialog here (") + s_dialogErrorText + lang::t("): use Find it below.");
            logf("menu", "disc: file dialog failed: %s", s_dialogErrorText.c_str());
            return;
        }
        file = s_dialogFile;
    }
    if (!file.empty()) discPick(file, s_dialogDisc);  // (empty: canceled)
}

// a disc drawn next to the status: gold when ready
void drawDiscIcon(ImDrawList* dl, ImVec2 c, float r, bool ready) {
    const ImU32 col = ready ? kGold : alpha(kDim, 160);
    dl->AddCircleFilled(c, r, ready ? IM_COL32(18, 46, 30, 255) : IM_COL32(16, 26, 20, 255), 48);
    for (int i = 1; i <= 3; i++) dl->AddCircle(c, r * (0.45f + 0.17f * float(i)), alpha(col, 40 + 25 * i), 48, 1.f);
    dl->PathArcTo(c, r * 0.82f, -2.4f, -1.3f, 16);
    dl->PathStroke(alpha(kText, ready ? 120 : 50), 0, 3.f * s_ui);  // (a highlight)
    dl->AddCircle(c, r, col, 48, 2.f * s_ui);
    dl->AddCircleFilled(c, r * 0.18f, IM_COL32(4, 12, 8, 255), 24);
    dl->AddCircle(c, r * 0.3f, alpha(col, 160), 24, 1.5f * s_ui);
}

// one disc's status: a disc drawn, DISC N and its state, what it is (or what is wrong), where
void discCard(int slot) {
    const DiscSecond& second = discSecond();
    const bool ready = slot ? !second.path.empty() : discReady();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = 96.f * s_ui, r = 34.f * s_ui;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(8, 22, 14, 200), 6.f * s_ui);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), alpha(ready ? kGold : kAmber, ready ? 110 : 70), 6.f * s_ui, 0, 1.f);
    drawDiscIcon(dl, ImVec2(p.x + 20.f * s_ui + r, p.y + h * 0.5f), r, ready);
    const float tx = p.x + 40.f * s_ui + 2.f * r, tw = w - (tx - p.x) - 16.f * s_ui;
    std::string title = slot ? lang::t("DISC 2   ") : lang::t("DISC 1   ");
    title += ready                ? lang::t("READY")
             : slot               ? lang::t("NOT FOUND YET")
             : s_discPath.empty() ? lang::t("NOT CHOSEN YET")
                                  : lang::t("NOT THIS DISC");
    drawText(dl, s_fontBig ? s_fontBig : s_font, 26.f * s_ui, ImVec2(tx, p.y + 12.f * s_ui), ready ? kGold : kAmber,
             title.c_str(), 3.f * s_ui);
    std::string line1, line2;
    if (slot == 0) {
        line1 = ready                ? s_discWhat
                : s_discPath.empty() ? std::string(lang::t("The game starts from it: choose it below."))
                                     : s_discProblem;
        line2 = s_discPath;
    } else if (ready) {
        line1 = second.what;
        line2 = second.path;
    } else {
        line1 = lang::t("Needed near the middle of the story. It can be in another folder than disc 1.");
        line2 = second.note;
    }
    const float px1 = ImGui::GetFontSize() * 0.8f, px2 = ImGui::GetFontSize() * 0.7f;
    dl->AddText(ImGui::GetFont(), px1, ImVec2(tx, p.y + 46.f * s_ui), kText,
                fitText(line1.c_str(), tw * ImGui::GetFontSize() / px1).c_str());
    dl->AddText(ImGui::GetFont(), px2, ImVec2(tx, p.y + 70.f * s_ui), kDim,
                fitText(line2.c_str(), tw * ImGui::GetFontSize() / px2).c_str());
    ImGui::Dummy(ImVec2(w, h + 6.f * s_ui));
}

void pageDisc() {
    discDialogPoll();
    const bool ready = discReady();
    heading(lang::t("GAME DISCS"));
    discCard(0);
    discCard(1);
    const std::string message = !s_discError.empty()  ? s_discError
                                : !s_discInfo.empty() ? s_discInfo
                                : s_discChanged ? std::string(lang::t("MGSTT starts with this disc 1 from the next "
                                                                      "start (Back to launcher restarts now)."))
                                                : s_discNote;
    if (!message.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, vec(!s_discError.empty() ? kAmber : kHolo));
        ImGui::TextWrapped("%s", message.c_str());
        ImGui::PopStyleColor();
    }
    if (s_launcher && ready &&
        buttonRow(lang::t("Start game"), lang::t("LAUNCH"),
                  lang::t("Start Twin Snakes with these discs. The controller's START button does this "
                          "from any page."),
                  kAmber)) {
        logf("menu", "launcher: start (disc page)");
        s_launch = true;
    }
    // each disc's rows (the same names: their own ImGui IDs)
    for (int slot = 0; slot < 2; slot++) {
        const std::string n = std::to_string(slot + 1);
        ImGui::PushID(slot);
        heading(slot ? lang::t("DISC 2") : lang::t("DISC 1"));
        std::string& edit = slot ? s_disc2Edit : s_discEdit;
        const std::string pathHelp = lang::t("Type or paste the full path of your disc ") + n +
                                     lang::t(" image (Ctrl+V), then Enter. Quotes around it are fine.") +
                                     (slot ? lang::t(" It can be in another folder than disc 1.") : "");
        if (textRow(lang::t("Path"), edit, false, pathHelp.c_str())) discPick(edit, slot);
        const std::string dialogHelp = lang::t("Pick disc ") + n +
                                       lang::t(
                                           " in your system's file dialog. On a Steam Deck in Game Mode "
                                           "use Find it below.");
        if (buttonRow(lang::t("Choose the file"),
                      s_dialogOpen && s_dialogDisc == slot ? lang::t("OPEN...") : lang::t("BROWSE"),
                      dialogHelp.c_str()))
            discDialogOpen(slot);
        const std::string findHelp = lang::t(
            "Look through your folders here, with the controller or the keyboard: Twin Snakes "
            "images are marked with their disc number.");
        if (buttonRow(lang::t("Find it"), lang::t("OPEN"), findHelp.c_str())) {
            s_browseDisc = slot;
            std::string start = discFolder(slot);
            if (start.empty()) start = discFolder(1 - slot);
            browseBegin(BrowseMode::Disc, Game, start);
        }
        ImGui::PopID();
    }
    if ((!s_launcher || ready) && buttonRow(s_launcher ? lang::t("Other settings") : lang::t("Back"), lang::t("DONE"),
                                            lang::t("Back to the rest of this page (B / Esc too).")))
        discPageClose();
    ImGui::Dummy(ImVec2(0, 8.f * s_ui));
    ImGui::PushStyleColor(ImGuiCol_Text, vec(kDim));
    ImGui::TextWrapped(
        "%s",
        lang::t(
            "MGSTT plays from your own disc images of Metal Gear Solid: The Twin Snakes for the "
            "GameCube (any region: Europe, USA, Japan or the Korean patch): .iso, .gcm, .rvz, .wia or .gcz files, as Dolphin uses them. The game "
            "starts from disc 1 and asks for disc 2 near the middle of the story; MGSTT changes to "
            "it by itself. The two can be in different folders. Choose them once; MGSTT remembers "
            "where they are."));
    ImGui::PopStyleColor();
}

bool discPageShown() { return s_discPage; }
bool discBrowserShown() { return s_browsing && s_browseMode == BrowseMode::Disc; }

}  // namespace menu_impl
}  // namespace rt::gfx
