// The settings menu: the extra content (content/content.cpp), where the game installs it itself. The launcher's GAME
// page opens it, and on the first start it opens by itself: the same choices as the Windows installer's, one by one.
#include "../content/content.h"
#include "menu_internal.h"

namespace rt::gfx {
namespace menu_impl {
namespace {

bool s_page = false, s_confirmRemove = false;
int s_returnRow = 0;

const char* title(const std::string& id) {
    return id == "textures" ? lang::t("HD textures")
           : id == "mods"   ? lang::t("Translations and PS1 extras")
           : id == "audio"  ? lang::t("PS1 soundtrack and voices")
           : id == "faces"  ? lang::t("Codec faces in 4K")
                            : lang::t("Box covers and side art");
}

const char* about(const std::string& id) {
    return id == "textures" ? lang::t("The game's textures redrawn in high resolution.")
           : id == "mods"
               ? lang::t("Brazilian Portuguese, the VR Missions, the 1998 scenes and suit, the PS1 title screen, game over "
                         "and menu sounds, the 4K opening and the camera mod. Portuguese and the camera mod are made from "
                         "your own discs.")
           : id == "audio" ? lang::t("The PS1 soundtrack, and the English voices and the Spanish dub of the PS1 version, "
                                     "for the Voice option.")
           : id == "faces" ? lang::t("The Codec's portraits redrawn in 4K from the original art.")
                           : lang::t("The box covers and the side art around a 4:3 picture.");
}

std::string gb(uint64_t bytes) {
    char text[32];
    snprintf(text, sizeof text, "%.1f GB", double(bytes) / 1e9);
    return text;
}

void bar(float f) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = 26.f * s_ui;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), alpha(kAmber, 140), 0.f, 0, 1.f);
    dl->AddRectFilled(ImVec2(p.x + 3.f, p.y + 3.f), ImVec2(p.x + 3.f + (w - 6.f) * std::clamp(f, 0.f, 1.f), p.y + h - 3.f),
                      alpha(kGold, 220));
    ImGui::Dummy(ImVec2(w, h + 8.f * s_ui));
}

void note(const std::string& text, ImU32 color) {
    ImGui::PushStyleColor(ImGuiCol_Text, vec(color));
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

// MGSTT_CONTENT_TEST=<id>[,<id>...] (tests): those alone downloaded and installed by themselves, then the game quits
void contentTest(const content::Progress& p) {
    static const char* test = rt::envGet("MGSTT_CONTENT_TEST");
    static bool started = false;
    if (!test || !*test) return;
    if (p.state == content::State::Failed && !started) {  // (the list itself: no download to wait for)
        logf("content", "test: the list failed: %s", p.why.c_str());
        quitToDesktop();
        return;
    }
    if (p.state == content::State::Ready && !started) {
        logf("content", "test: the list is in, %zu items", content::items().size());
        started = true;
        const std::string wanted = std::string(",") + test + ",";
        for (const auto& item : content::items())
            content::choose(item.id, wanted.find("," + item.id + ",") != std::string::npos);
        content::start(s_discPath, discSecond().path);
    }
    if (started && (p.state == content::State::Done || p.state == content::State::Failed)) {
        logf("content", "test: %s%s", p.state == content::State::Done ? "done" : "failed: ", p.why.c_str());
        quitToDesktop();
    }
}

}  // namespace

bool contentPageShown() { return s_page; }

void contentPageOpen() {
    if (s_page || !content::here()) return;
    s_returnRow = s_rowSel[Game];
    s_page = true;
    s_confirmRemove = false;
    s_rowSel[Game] = 0;
    s_scrollToSel = true;
    s_section = Game;
    const content::State state = content::progress().state;
    if (state == content::State::Idle || state == content::State::Failed) content::list();
}

void contentOfferOnce() {
    if (!content::here() || (settings::get().contentOffered && !rt::envGet("MGSTT_CONTENT_TEST"))) return;
    settings::get().contentOffered = true;
    settings::save();
    contentPageOpen();
}

void contentPageClose() {
    if (!s_page) return;
    s_page = false;
    s_browseLeft = true;
    s_rowSel[Game] = s_returnRow;
    s_scrollToSel = true;
}

void pageContent() {
    const content::Progress p = content::progress();
    contentTest(p);
    heading(lang::t("EXTRA CONTENT"));
    note(lang::t("The same extras as the Windows installer, from the project's server. Choose what to download: each "
                 "file is checked before it is used, and a stopped download goes on from where it was."),
         kDim);
    if (p.state == content::State::Working) {
        const float f = p.total ? float(double(p.done) / double(p.total)) : 0.f;
        bar(f);
        char text[96];
        snprintf(text, sizeof text, "%d%%  (%.1f / %.1f GB)", int(f * 100.f + .5f), double(p.done) / 1e9,
                 double(p.total) / 1e9);
        infoRow(lang::t("Progress"), text, nullptr, kText);
        if (!p.doing.empty()) infoRow(lang::t("Now"), title(p.doing), nullptr, kDim);
        if (buttonRow(lang::t("Stop"), lang::t("STOP"),
                      lang::t("Stops the download: what came already is kept, and it goes on from there next time.")))
            content::cancel();
        return;
    }
    if (p.state == content::State::Listing || p.state == content::State::Idle) {
        infoRow(lang::t("Server"), lang::t("READING THE LIST..."), nullptr, kDim);
        return;
    }
    const auto items = content::items();
    if (items.empty()) {
        if (!p.why.empty()) note(lang::t(p.why.c_str()), kAmber);
        if (buttonRow(lang::t("Try again"), lang::t("RETRY"), lang::t("Reads the server's list again.")))
            content::list();
        if (buttonRow(lang::t("Back"), lang::t("DONE"), lang::t("Back to the rest of this page (B / Esc too).")))
            contentPageClose();
        return;
    }
    if (p.state == content::State::Failed && !p.why.empty()) note(lang::t(p.why.c_str()), kAmber);
    if (p.state == content::State::Done) note(lang::t("Everything chosen is in place."), kGold);
    uint64_t download = 0, room = 0, freed = 0;
    for (const auto& item : items) {
        bool on = item.chosen;
        const std::string help = std::string(about(item.id)) + " " + lang::t("Download: ") + gb(item.download) + ", " +
                                 lang::t("on the disk: ") + gb(item.room) + ".";
        std::string label = title(item.id);
        if (item.installed) label += lang::t(" (installed)");
        else if (item.outdated) label += lang::t(" (new version)");
        if (toggleRow(label.c_str(), on, help.c_str())) content::choose(item.id, on);
        if (on && !item.installed) download += item.download, room += item.room;
        if (!on && (item.installed || item.outdated)) freed += item.room;
    }
    heading(lang::t("DOWNLOAD"));
    infoRow(lang::t("To download"), gb(download), nullptr, kText);
    const uint64_t free = content::freeRoom();
    infoRow(lang::t("Free on the disk"), gb(free), nullptr, free < download + room ? kAmber : kText);
    if (download + room > 0 &&
        buttonRow(lang::t("Download and install"), lang::t("START"),
                  lang::t("Downloads what is ticked and not in place yet, checks it and puts it in place. The game can "
                          "be played meanwhile; a restart takes it up."),
                  kAmber))
        content::start(s_discPath, discSecond().path);
    if (freed > 0 && confirmRow((lang::t("Remove what is unticked: ") + gb(freed)).c_str(), lang::t("REMOVE"),
                                lang::t("PRESS AGAIN: REMOVE"), s_confirmRemove,
                                lang::t("Deletes the files of the installed extras that are unticked. They can be "
                                        "downloaded again here.")))
        for (const auto& item : items)
            if (!item.chosen && (item.installed || item.outdated)) content::remove(item.id);
    if (p.changed && buttonRow(lang::t("Restart to use them"), lang::t("RESTART"),
                               lang::t("The game starts again with what was installed or removed."), kAmber))
        restartGame(s_launcher);
    if (buttonRow(lang::t("Back"), lang::t("DONE"), lang::t("Back to the rest of this page (B / Esc too).")))
        contentPageClose();
}

}  // namespace menu_impl
}  // namespace rt::gfx
