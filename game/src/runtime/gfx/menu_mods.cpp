// The settings menu: mods and texture packs.
#include "menu_internal.h"

// --- mods: texture packs, codes, importing from Dolphin -------------------------------------
namespace rt::gfx {
namespace menu_impl {

mods::DolphinScan s_dolphin;  // what Dolphin has for this game (the last scan's findings)
bool s_dolphinHave = false;  // a scan has finished
bool s_dolphinStale = true;  // scan again when the page shows next (menu opened, import done)
std::future<mods::DolphinScan> s_dolphinJob;
bool s_confirmSave = false;  // the save import asks for a second press

// Scanning Dolphin reads its folders, its texture packs file by file (and MGSTT's copy of
// them): 1.4 s for a 6 GB pack, and on the game thread the game showed no frame
// meanwhile whenever the menu opened on the MODS page. A thread of its own scans now; the page
// shows the last scan's findings, or "looking", until it is done.
void dolphinScanPoll() {
    if (s_dolphinJob.valid() && s_dolphinJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        s_dolphin = s_dolphinJob.get();
        s_dolphinHave = true;
    }
    if (s_dolphinStale && !s_dolphinJob.valid()) {
        s_dolphinStale = false;
        s_dolphinJob = std::async(std::launch::async, [] {
            const u64 t0 = tbNow();
            mods::DolphinScan s;
            try {
                s = mods::scanDolphin();
            } catch (const std::exception& e) { logf("menu", "Dolphin scan failed: %s", e.what()); }
            logf("menu", "Dolphin scan: %.0f ms, %s, %zu saves, %zu texture packs, %zu codes",
                 double(tbNow() - t0) * 1000.0 / double(kTbClock), s.found ? "found" : "not found", s.saves.size(),
                 s.packs.size(), s.codes.size());
            return s;
        });
    }
}
std::string s_modsStatus;  // the last import's outcome

std::string gigabytes(uint64_t b) {
    char t[32];
    // (binary units, as Explorer shows them)
    snprintf(t, sizeof t, b >= (1ull << 30) ? lang::t("%.1f GB") : lang::t("%.0f MB"),
             b >= (1ull << 30) ? double(b) / double(1ull << 30) : double(b) / double(1ull << 20));
    return t;
}

// a folder in the system's file manager. other platform paths start with '/', so file:// + the path (it was
// "file:///" + "/home/...": four slashes); every byte but unreserved ones and separators is
// percent-encoded ("MGSTT", non-ASCII names, '#', '%').
void openFolder(const std::string& dir) {
    std::string url = "file:///";
    static const char kHex[] = "0123456789ABCDEF";
    for (const unsigned char c : dir) {
        if (c == '\\') url += '/';
        else if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~' || c == ':')
            url += char(c);
        else {
            url += '%';
            url += kHex[c >> 4];
            url += kHex[c & 15];
        }
    }
    if (!SDL_OpenURL(url.c_str())) logf("menu", "cannot open %s: %s", url.c_str(), SDL_GetError());
    else logf("menu", "opened %s", url.c_str());
}

// text shortened with "..." to fit `w` pixels in the current font
// Trim at UTF-8 boundaries, never removing a complete preceding character.
template <class Measure>
static std::string fitTextMeasured(const std::string& text, float width, Measure&& measure) {
    if (measure(text) <= width) return text;

    std::vector<size_t> boundaries{0};
    boundaries.reserve(text.size() + 1);
    for (size_t end = 1; end <= text.size(); ++end) {
        if (end == text.size() || (static_cast<unsigned char>(text[end]) & 0xc0) != 0x80) boundaries.push_back(end);
    }

    std::string candidate;
    const auto fits = [&](size_t index) {
        candidate.assign(text.data(), boundaries[index]);
        candidate += "...";
        return measure(candidate) <= width;
    };

    // Single-line glyph advances are nonnegative. Multiline widths are not
    // necessarily monotonic when the ellipsis moves to a different line.
    if (text.find_first_of("\r\n") == std::string::npos) {
        size_t low = 0, high = boundaries.size();
        while (low + 1 < high) {
            const size_t middle = low + (high - low) / 2;
            if (fits(middle)) low = middle;
            else high = middle;
        }
        fits(low);
    } else {
        size_t index = boundaries.size() - 1;
        while (index && !fits(index)) --index;
        fits(index);
    }
    return candidate;
}

std::string fitText(const std::string& text, float w) {
    return fitTextMeasured(text, w,
                           [](const std::string& candidate) { return ImGui::CalcTextSize(candidate.c_str()).x; });
}

// --- choosing a texture pack folder ----------------------------------------------------------
BrowseMode s_browseMode = BrowseMode::Textures;
int s_browseDisc = 0;  // the disc browser: opened from disc 1's rows (0) or disc 2's (1)
int s_browseSection = 0;  // the page it is shown on (Mods / Display)
bool s_browsing = false;
std::string s_browseDir;  // the folder shown
std::string s_browseParent;  // its parent ("" at a root)
std::vector<BrowseEntry> s_browseList;  // its folders
std::vector<BrowseEntry> s_browsePlaces;  // home, Downloads, SD cards / drives
std::string s_browseNote;  // what choosing it loads
std::string s_browseError;  // why it could not be listed
int s_browseReturnRow = 0;  // the page's row to go back to
bool s_browseLeft = false;  // left this frame: the page's rows were the browser's

std::filesystem::path u8path(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }
std::string u8str(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}
// without a trailing separator, but for a root ("/", "C:\")
std::filesystem::path tidyPath(const std::string& dir) {
    std::filesystem::path p = u8path(dir).lexically_normal();
    if (!p.has_filename() && p != p.root_path()) p = p.parent_path();
    return p;
}

std::vector<BrowseEntry> browsePlaces() {
    namespace fs = std::filesystem;
    std::vector<BrowseEntry> out;
    std::vector<std::string> seen;  // canonical paths (an SD card can be reached through a link too)
    const auto add = [&](const std::string& name, const char* dir) {
        std::error_code ec;
        if (!dir || !*dir || !fs::is_directory(u8path(dir), ec)) return;
        const fs::path p = tidyPath(dir);
        const std::string key = u8str(fs::weakly_canonical(p, ec));
        for (const auto& s : seen)
            if (s == key) return;
        seen.push_back(key);
        out.push_back({name, u8str(p), false});
    };
    add(lang::t("Home"), SDL_GetUserFolder(SDL_FOLDER_HOME));
    add(lang::t("Downloads"), SDL_GetUserFolder(SDL_FOLDER_DOWNLOADS));
    add(lang::t("Desktop"), SDL_GetUserFolder(SDL_FOLDER_DESKTOP));
#if defined(_WIN32)
    for (char d = 'C'; d <= 'Z'; d++) {
        const char root[4] = {d, ':', '\\', 0};
        add(std::string(lang::t("Drive ")) + d + ":", root);
    }
#else
    add("/", "/");
    for (const char* at : {"/run/media", "/media", "/mnt"}) {  // (memory cards and other drives)
        std::error_code ec;
        for (std::filesystem::directory_iterator it(at, ec), end; !ec && it != end; it.increment(ec))
            add(it->path().filename().string(), it->path().c_str());
    }
#endif
    add(lang::t("MGSTT's folder"), mods::userDir().c_str());
    return out;
}

void browseOpen(const std::string& dir) {
    namespace fs = std::filesystem;
    const fs::path p = tidyPath(dir);
    s_browseDir = u8str(p);
    s_browseParent = p.has_relative_path() ? u8str(p.parent_path()) : std::string();
    s_browseList.clear();
    s_browseError.clear();
    std::error_code ec;
    for (fs::directory_iterator it(p, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        std::error_code e2;
        const std::string name = u8str(it->path().filename());
        if (name.empty() || name[0] == '.') continue;  // hidden
        const std::string path = u8str(it->path());
        if (!it->is_directory(e2)) {  // (links to folders count)
            // the disc browser: image files, each looked at (its header: which game it is)
            if (s_browseMode != BrowseMode::Disc || !it->is_regular_file(e2)) continue;
            std::string ext = u8str(it->path().extension());
            for (auto& ch : ext) ch = char(tolower(static_cast<unsigned char>(ch)));
            if (ext != ".iso" && ext != ".gcm" && ext != ".rvz" && ext != ".wia" && ext != ".gcz") continue;
            BrowseEntry e{name, path};
            e.file = true;
            std::string what;
            const std::string problem = discProblem(path, &what, &e.disc);
            e.ok = e.disc >= 0;  // (either disc: each is taken as the disc it is)
            e.help = e.ok ? what : problem;
            s_browseList.push_back(std::move(e));
            continue;
        }
        if (s_browseMode == BrowseMode::Disc) {
            s_browseList.push_back({name, path});
            continue;
        }
        const auto kind = mods::textureFolderKind(path);
        s_browseList.push_back({name, path, kind == mods::FolderKind::Pack || kind == mods::FolderKind::HoldsPack});
    }
    if (ec) s_browseError = lang::t("Cannot read this folder: ") + ec.message();
    // (disc images first: Twin Snakes before the rest, the disc looked for first)
    std::sort(s_browseList.begin(), s_browseList.end(), [](const BrowseEntry& a, const BrowseEntry& b) {
        if (a.file != b.file) return a.file;
        if (a.ok != b.ok) return a.ok;
        if (a.ok && a.disc != b.disc) return a.disc == s_browseDisc;
        return SDL_strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    s_rowSel[s_browseSection] = 0;
    s_scrollToSel = true;
    if (s_browseMode == BrowseMode::Disc) return;
    std::string pack;
    switch (mods::textureFolderKind(s_browseDir, &pack)) {
    case mods::FolderKind::Pack: s_browseNote = "This is a texture pack folder: its textures load."; break;
    case mods::FolderKind::HoldsPack: s_browseNote = "Holds a texture pack: " + pack + " loads."; break;
    default:
        s_browseNote = lang::t(
            "No GGSEA4 folder here: open your pack's folder, or use this one only if the pack's files are "
            "inside it.");
        break;
    }
}

// the browser on a page (the folder given, else Downloads, else home)
void browseBegin(BrowseMode mode, int section, std::string start) {
    std::error_code ec;
    s_browseMode = mode;
    s_browseSection = section;
    s_browseReturnRow = s_rowSel[section];
    s_browsePlaces = browsePlaces();
    if (start.empty() || !std::filesystem::is_directory(u8path(start), ec)) {
        const char* dl = SDL_GetUserFolder(SDL_FOLDER_DOWNLOADS);
        const char* home = SDL_GetUserFolder(SDL_FOLDER_HOME);
        start = dl && std::filesystem::is_directory(u8path(dl), ec) ? dl : home ? home : "/";
    }
    s_browsing = true;
    browseOpen(start);
}

void browseStart(const settings::Settings& s) { browseBegin(BrowseMode::Textures, Mods, s.texturesFolder); }

void browseClose() {
    if (!s_browsing) return;
    s_browsing = false;
    s_browseLeft = true;
    s_rowSel[s_browseSection] = s_browseReturnRow;
    s_scrollToSel = true;
}

// a full-width row: a name (shortened to fit) and a tag at the right; true when picked
bool folderRow(const char* text, const char* tag, const char* help, ImU32 tagCol) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float rowW = ImGui::GetContentRegionAvail().x, h = ImGui::GetFrameHeight();
    const bool sel = rowBegin("", help);
    ImGui::SetCursorScreenPos(p);
    ImGui::PushID(text);
    const bool clicked = ImGui::InvisibleButton("##folder", ImVec2(rowW, h));
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tag = lang::t(tag);
    const float tagW = ImGui::CalcTextSize(tag).x, pad = 20.f * s_ui;
    const float ty = p.y + (h - ImGui::GetFontSize()) * 0.5f;
    const std::string label = fitText(text, rowW - tagW - 3.f * pad);
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x + pad, ty), sel ? kGold : kText, label.c_str());
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x + rowW - tagW - pad, ty), sel ? kGold : tagCol, tag);
    return clicked || (sel && s_in.accept);
}

void browseChoose(settings::Settings& s) {
    s.texturesFolder = s_browseDir;
    s.customTextures = true;  // (a folder chosen: textures wanted)
    s_changed = true;
    browseClose();
    mods::setTexturesEnabled(true);  // (loads MGSTT's folder and the chosen one again)
    size_t n = 0;
    for (const auto& p : mods::loadedPacks()) n += p.chosen ? p.textures : 0;
    s_modsStatus = n ? std::to_string(n) + lang::t(" replacement textures loaded from ") + s.texturesFolder
                     : lang::t("No replacement textures found in ") + s.texturesFolder + ".";
    logf("menu", "texture folder chosen: %s (%zu textures)", s.texturesFolder.c_str(), n);
}

}  // namespace menu_impl
}  // namespace rt::gfx
