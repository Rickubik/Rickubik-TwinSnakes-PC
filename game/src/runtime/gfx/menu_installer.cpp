// The settings menu: the installer.
#include "art_pack.h"
#include "menu_internal.h"
#include "../cover.h"
#include "../dpad_keys.h"
#include "../weapon_wheel.h"

// --- The installer (--install: "Instalar MGS Twin Snakes.exe") ----------------------
// Installer requirements: vanilla GC / Next Gen / mix presets, any supported dump (compressed, or an
// extracted folder), every language, our UI. This menu, before any game, on one page: the language, the discs
// (the disc page's own rows: any image MGSTT reads - ISO/GCM/NKit, RVZ/WIA, GCZ, CISO or an
// extracted disc's folder -, or a .zip / .7z / .rar holding one, unpacked into the installation), the preset,
// the folder and the shortcuts. INSTALL copies this package there on a thread of its own (the two programs,
// bin\ with the four regions' programs, the mods, the texture packs; not this program's own settings, saves
// or logs), unpacks the archives, writes the installation's settings (the preset, the language, the discs;
// straight into the game) and makes the shortcuts (the Desktop, the Start menu).
namespace rt::gfx {
namespace menu_impl {

bool s_install = false;
// the system's language among ours (Windows' preferred ones, in order): empty if none
std::string systemLanguage() {
    int n = 0;
    std::string out;
    if (SDL_Locale** l = SDL_GetPreferredLocales(&n)) {
        for (int i = 0; i < n && out.empty() && l[i]; i++) {
            const std::string code = l[i]->language ? l[i]->language : "";
            if (code == "pt") out = "pt-br";
            else if (code == "en" || code == "fr" || code == "de" || code == "it" || code == "es" || code == "ja" ||
                     code == "ko")
                out = code;
        }
        SDL_free(l);
    }
    return out;
}
struct Install {
    std::string dest;
    std::string archive[2];  // a disc in a .zip / .7z / .rar (unpacked when installing)
    int preset = 3;
    bool desktop = true, startMenu = true;
    std::atomic<int> state{0};  // 0 choosing, 1 working, 2 done, 3 failed
    std::atomic<unsigned long long> done{0}, total{0};
    std::mutex m;
    std::string now, error;  // (under m)
};
Install s_inst;

std::filesystem::path
installSource() {  // the package: this program's bin\ folder's parent (MGSTT_INSTALL_SOURCE: tests)
    if (const char* e = rt::envGet("MGSTT_INSTALL_SOURCE"); e && *e) return u8path(e);
    const char* base = SDL_GetBasePath();
    return base ? u8path(base).parent_path().parent_path() : std::filesystem::path();
}

void installNow(const std::string& what) {
    std::lock_guard lk(s_inst.m);
    s_inst.now = what;
}
void installFail(const std::string& why) {
    {
        std::lock_guard lk(s_inst.m);
        s_inst.error = why;
    }
    logf("menu", "installer: FAILED: %s", why.c_str());
    s_inst.state = 3;
}

// a program run and waited for (no window): its exit code, -1 if it could not start (installer_win.cpp)
int installRun(const std::wstring& cmd) { return installRunHidden(cmd); }

bool isArchive(const std::string& p) {
    std::string e = u8str(u8path(p).extension());
    for (char& c : e) c = char(std::tolower(static_cast<unsigned char>(c)));
    return e == ".zip" || e == ".7z" || e == ".rar";
}

// Preflight the package before touching the destination. Errors must not look
// like a successful partial enumeration.
struct InstallItem {
    std::filesystem::path from, to;
    unsigned long long bytes;
};

static bool installExcluded(std::string relative) {
    for (char& ch : relative) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    if (relative.rfind("instalar", 0) == 0 && relative.find('/') == std::string::npos) return true;
    constexpr const char* files[] = {"bin/user/settings.ini", "bin/user/imgui.ini", "bin/user/input.json"};
    constexpr const char* prefixes[] = {"bin/user/saves/", "bin/user/logs/", "bin/user/dawn_cache",
                                        "bin/user/pipeline_cache", "bin/build/"};
    for (const char* file : files)
        if (relative == file) return true;
    for (const char* prefix : prefixes)
        if (relative.rfind(prefix, 0) == 0) return true;
    return false;
}

static bool installContains(const std::filesystem::path& parent, std::filesystem::path child, std::error_code& ec) {
    namespace fs = std::filesystem;
    child = fs::weakly_canonical(child, ec);
    if (ec) return false;
    while (!child.empty()) {
        const bool exists = fs::exists(child, ec);
        if (ec) return false;
        if (exists && fs::equivalent(parent, child, ec)) return true;
        if (ec) return false;
        const auto next = child.parent_path();
        if (next == child) break;
        child = next;
    }
    return false;
}

static bool collectInstallItems(const std::filesystem::path& src, const std::filesystem::path& dst,
                                std::vector<InstallItem>& items, unsigned long long& total, std::error_code& ec) {
    namespace fs = std::filesystem;
    items.clear();
    total = 0;
    if (!fs::is_directory(src, ec)) {
        if (!ec) ec = std::make_error_code(std::errc::not_a_directory);
        return false;
    }
    if (installContains(src, dst, ec)) {
        ec = std::make_error_code(std::errc::invalid_argument);
        return false;
    }
    if (ec) return false;

    std::vector<fs::path> ancestors{fs::canonical(src, ec)};
    if (ec) return false;
    for (fs::recursive_directory_iterator it(src, fs::directory_options::follow_directory_symlink, ec), end;
         !ec && it != end; it.increment(ec)) {
        const auto depth = size_t(it.depth());
        ancestors.resize(depth + 1);
        if (it->is_directory(ec)) {
            const auto target = fs::canonical(it->path(), ec);
            if (ec) return false;
            // Follow valid directory links, but never recurse into an ancestor.
            for (const auto& ancestor : ancestors) {
                const bool same = fs::equivalent(target, ancestor, ec);
                if (ec) return false;
                if (same) {
                    ec = std::make_error_code(std::errc::too_many_symbolic_link_levels);
                    return false;
                }
            }
            ancestors.push_back(target);
            continue;
        }
        if (ec) return false;
        if (!it->is_regular_file(ec)) {
            if (ec) return false;
            continue;
        }
        const auto rel = it->path().lexically_relative(src);
        const auto utf8 = rel.generic_u8string();
        if (installExcluded(std::string(utf8.begin(), utf8.end()))) continue;
        const auto size = it->file_size(ec);
        if (ec) return false;
        if (size > ~0ull - total) {
            ec = std::make_error_code(std::errc::value_too_large);
            return false;
        }
        items.push_back({it->path(), dst / rel, size});
        total += size;
    }
    return !ec && !items.empty();
}

static FILE* installOpen(const std::filesystem::path& path, bool writing) {
#ifdef _WIN32
    return _wfopen(path.c_str(), writing ? L"wb" : L"rb");
#else
    return fopen(path.c_str(), writing ? "wb" : "rb");
#endif
}

// Write to a unique sibling staging directory. Keep an existing destination
// intact until the entire file is read, flushed and checked against the manifest.
template <class Progress>
static bool copyInstallItem(const InstallItem& item, std::vector<char>& buffer, Progress&& progress) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (buffer.empty()) return false;
    fs::create_directories(item.to.parent_path(), ec);
    if (ec) return false;
    const auto size = fs::file_size(item.from, ec);
    if (ec || size != item.bytes) return false;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    fs::path stage;
    for (unsigned attempt = 0; attempt < 64; ++attempt) {
        const auto path =
            item.to.parent_path() / (".mgstt-copy-" + std::to_string(stamp) + "-" + std::to_string(attempt));
        if (fs::create_directory(path, ec)) {
            stage = path;
            break;
        }
        if (ec) return false;
    }
    if (stage.empty()) return false;

    const auto temporary = stage / "payload";
    bool ok = false;
    unsigned long long copied = 0;
    {
        std::unique_ptr<FILE, decltype(&fclose)> input(installOpen(item.from, false), &fclose);
        std::unique_ptr<FILE, decltype(&fclose)> output(installOpen(temporary, true), &fclose);
        ok = input && output;
        while (ok) {
            const size_t count = fread(buffer.data(), 1, buffer.size(), input.get());
            if (!count) {
                ok = !ferror(input.get());
                break;
            }
            if (count > item.bytes - copied || fwrite(buffer.data(), 1, count, output.get()) != count) {
                ok = false;
                break;
            }
            copied += count;
            progress(count);
        }
        if (output && fclose(output.release()) != 0) ok = false;
    }
    if (ok && copied == item.bytes) {
        fs::rename(temporary, item.to, ec);
        ok = !ec;
    } else ok = false;

    // Only remove the file and directory created by this copy.
    std::error_code cleanup;
    fs::remove(temporary, cleanup);
    fs::remove(stage, cleanup);
    return ok;
}

void installWork(std::filesystem::path src, std::filesystem::path dst) {
    namespace fs = std::filesystem;
    std::error_code ec;
    logf("menu", "installer: %s -> %s, preset %d", u8str(src).c_str(), u8str(dst).c_str(), s_inst.preset);
    // 1. The package's files; leave local settings, saves, logs and caches behind.
    const bool here = fs::equivalent(src, dst, ec);
    ec.clear();
    if (!here) {
        installNow(lang::t("Looking at the package..."));
        std::vector<InstallItem> items;
        unsigned long long total = 0;
        if (!collectInstallItems(src, dst, items, total, ec)) {
            const auto reason = ec ? ": " + ec.message() : std::string();
            return installFail(lang::t("The package next to the installer is empty or cannot be read.") + reason);
        }
        s_inst.total = total;
        std::vector<char> buffer(8u << 20);
        for (const auto& item : items) {
            installNow(u8str(item.to.lexically_relative(dst)));
            if (!copyInstallItem(item, buffer, [](size_t bytes) { s_inst.done += bytes; }))
                return installFail(lang::t("Could not copy ") + u8str(item.from) +
                                   lang::t(" (is there room on the disk?)"));
        }
    }
    fs::create_directories(dst / "bin" / "user" / "saves", ec);
    if (ec) return installFail(std::string(lang::t("Could not write the settings.")) + ": " + ec.message());
    // 2. the discs in archives: unpacked into <installation>\discos (Windows' own tar reads .zip, .7z and .rar)
    for (int slot = 0; slot < 2; slot++) {
        if (s_inst.archive[slot].empty()) continue;
        const fs::path into = dst / "discos";
        fs::create_directories(into, ec);
        installNow(lang::t("Unpacking ") + u8str(u8path(s_inst.archive[slot]).filename()) + "...");
        const std::wstring cmd = L"\"" + installSystemDir() + L"\\tar.exe\" -xf \"" +
                                 u8path(s_inst.archive[slot]).wstring() + L"\" -C \"" + into.wstring() + L"\"";
        const int rc = installRun(cmd);
        logf("menu", "installer: tar -xf %s: %d", s_inst.archive[slot].c_str(), rc);
        if (rc != 0) return installFail(lang::t("Could not unpack ") + s_inst.archive[slot]);
        bool found = false;
        for (auto it = fs::recursive_directory_iterator(into, ec); it != fs::recursive_directory_iterator();
             it.increment(ec)) {
            if (ec) break;
            const bool candidate = it->is_regular_file(ec) ? !isArchive(u8str(it->path()))
                                                           : fs::is_regular_file(it->path() / "sys" / "boot.bin", ec);
            if (!candidate) continue;
            std::string what;
            int number = -1;
            const std::string p = u8str(it->path());
            discProblem(p, &what, &number);
            if (number >= 0) {
                discPick(p, number);
                found = true;
            }
        }
        if (!found) return installFail(s_inst.archive[slot] + lang::t(": no Twin Snakes disc inside."));
    }
    // 3. the installation's settings: the preset, the language, the discs; straight into the game
    installNow(lang::t("Settings and shortcuts..."));
    settings::Settings& s = settings::get();
    applyPreset(s, s_inst.preset);
    s.launcher = false;
    s.checkUpdates = false;
    s.discPath = s_discPath;  // (the discs as chosen here, however they came: the dialog, the browser, an archive)
    s.disc2Path = discSecond().path;
    if (!settings::saveTo(u8str(dst / "bin" / "user" / "settings.ini")))
        return installFail(lang::t("Could not write the settings."));
    // 4. the shortcuts (Windows' shell, through PowerShell: no window)
    // (the Start menu's: in a folder of their own, MGS Twin Snakes; the Desktop's: on it)
    // (installer audit) a path goes into PowerShell's single quotes: a ' in the folder the player
    // chose (C:\Jogos\Twin Snakes's) ended the string - the shortcut failed (or ran the rest as a command). '' is PowerShell's.
    auto psq = [](std::wstring s) {
        for (size_t i = 0; (i = s.find(L'\'', i)) != std::wstring::npos; i += 2) s.insert(i, 1, L'\'');
        return s;
    };
    auto link = [&](const char* folder, const char* name, const char* exe) {
        const bool own = std::string(folder) == "Programs";
        const std::wstring at = std::wstring(L"($d+'") + (own ? L"\\MGS Twin Snakes" : L"") + L"')";
        const std::wstring ps =
            L"powershell -NoProfile -ExecutionPolicy Bypass -Command \"$w=New-Object -ComObject WScript.Shell; $d=[Environment]::GetFolderPath('" +
            u8path(folder).wstring() + L"'); " +
            (own ? L"New-Item -ItemType Directory -Force -Path " + at + L" | Out-Null; " : L"") +
            L"$s=$w.CreateShortcut(" + at.substr(0, at.size() - 2) + L"\\" + u8path(name).wstring() +
            L".lnk'); $s.TargetPath='" + psq((dst / u8path(exe)).wstring()) + L"'; $s.WorkingDirectory='" +
            psq(dst.wstring()) + L"'; $s.IconLocation='" + psq((dst / u8path(exe)).wstring()) + L",0'; $s.Save()\"";
        logf("menu", "installer: shortcut %s\\%s: %d", folder, name, installRun(ps));
    };
    // (the game, and apart from it its settings program: requirements review)
    if (s_inst.desktop) {
        link("Desktop", "MGS Twin Snakes", "MGS Twin Snakes.exe");
        link("Desktop", "MGS Twin Snakes - Configura\303\247\303\265es", "MGS Twin Snakes - Launcher.exe");
    }
    if (s_inst.startMenu) {
        link("Programs", "MGS Twin Snakes", "MGS Twin Snakes.exe");
        link("Programs", "MGS Twin Snakes - Configura\303\247\303\265es", "MGS Twin Snakes - Launcher.exe");
    }
    installNow("");
    logf("menu", "installer: done (%llu bytes)", s_inst.done.load());
    s_inst.state = 2;
}

// the folder dialog for the installation, and the file dialog for a disc in an archive
std::mutex s_instDialogMutex;
std::string s_instDialogResult;
int s_instDialogKind = -1;  // 0 folder, 1/2 archive for disc 1/2 (while open); -1 none
bool s_instDialogDone = false;

void installDialog(int kind) {
    if (s_instDialogKind >= 0) return;
    s_instDialogKind = kind;
    auto cb = [](void*, const char* const* files, int) {
        std::lock_guard lk(s_instDialogMutex);
        s_instDialogDone = true;
        s_instDialogResult = files && files[0] ? files[0] : "";
    };
    if (kind == 0) {
        SDL_ShowOpenFolderDialog(cb, nullptr, aurora_get_window(), s_inst.dest.c_str(), false);
    } else {
        static const SDL_DialogFileFilter filters[] = {{"Archives (.zip, .7z, .rar)", "zip;7z;rar"},
                                                       {"All files", "*"}};
        SDL_ShowOpenFileDialog(cb, nullptr, aurora_get_window(), filters, 2, nullptr, false);
    }
}

void installDialogPoll() {
    std::string r;
    int kind;
    {
        std::lock_guard lk(s_instDialogMutex);
        if (!s_instDialogDone) return;
        s_instDialogDone = false;
        r = s_instDialogResult;
        kind = s_instDialogKind;
        s_instDialogKind = -1;
    }
    if (r.empty()) return;
    if (kind == 0) s_inst.dest = u8str(u8path(r) / "MGS Twin Snakes");
    else s_inst.archive[kind - 1] = r;
}

void pageInstall(settings::Settings& s) {
    installDialogPoll();
    // MGSTT_INSTALL_TEST=<folder> (tests): installs there by itself once disc 1 is ready (MGSTT_INSTALL_PRESET=1/2/3; no
    // shortcuts), then quits
    static const char* test = rt::envGet("MGSTT_INSTALL_TEST");
    if (test && *test && s_inst.state == 0 && discReady()) {
        s_inst.dest = test;
        s_inst.desktop = s_inst.startMenu = false;
        if (const char* p = rt::envGet("MGSTT_INSTALL_PRESET")) s_inst.preset = std::clamp(atoi(p), 1, 5);
        if (const char* a = rt::envGet("MGSTT_INSTALL_ARCHIVE")) s_inst.archive[0] = a;
        s_inst.state = 1;
        std::thread(installWork, installSource(), u8path(s_inst.dest)).detach();
    }
    if (test && *test && s_inst.state >= 2) {
        static u64 doneAt = SDL_GetTicks();
        if (SDL_GetTicks() - doneAt > 3000) quitToDesktop();
    }
    const int state = s_inst.state;
    if (state == 0) {
        // no language or preset here: they are the
        // settings program's (MGS Twin Snakes - Configurações, --launcher); the installation starts in the system's
        // language with the default preset
        if (s.language.empty()) s.language = systemLanguage();
        heading(lang::t("GAME DISCS"));
        discDialogPoll();
        discCard(0);
        discCard(1);
        if (!s_discError.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, vec(kAmber));
            ImGui::TextWrapped("%s", s_discError.c_str());
            ImGui::PopStyleColor();
        }
        for (int slot = 0; slot < 2; slot++) {
            ImGui::PushID(100 + slot);
            const std::string n = std::to_string(slot + 1);
            if (buttonRow(
                    (lang::t("Disc ") + n + lang::t(": image file")).c_str(),
                    s_dialogOpen && s_dialogDisc == slot ? lang::t("OPEN...") : lang::t("BROWSE"),
                    lang::t(
                        "An image of the disc, as Dolphin or a dumping tool made it: .iso, .gcm, .nkit.iso, .rvz, .wia, .gcz or "
                        ".ciso. Any region: Europe, USA, Japan or the Korean patch.")))
                discDialogOpen(slot);
            if (buttonRow(
                    (lang::t("Disc ") + n + lang::t(": extracted folder")).c_str(), lang::t("FIND"),
                    lang::t("A disc extracted to a folder (Dolphin's Extract Entire Disc: sys and files inside it; or "
                            "GCRebuilder's): look for it here and pick Use this folder."))) {
                s_browseDisc = slot;
                std::string start = discFolder(slot);
                if (start.empty()) start = discFolder(1 - slot);
                browseBegin(BrowseMode::Disc, s_section, start);
            }
            const std::string& a = s_inst.archive[slot];
            if (buttonRow(
                    (lang::t("Disc ") + n + lang::t(": in an archive")).c_str(),
                    a.empty() ? lang::t("BROWSE")
                              : fitText(u8str(u8path(a).filename()).c_str(), s_valueX * 0.7f).c_str(),
                    lang::t(
                        "A .zip, .7z or .rar holding the disc image: it is unpacked into the installation's discos folder."),
                    a.empty() ? kText : kAmber))
                installDialog(slot + 1);
            ImGui::PopID();
        }
        heading(lang::t("WHERE"));
        if (s_inst.dest.empty()) {
            const char* la = rt::envGet("LOCALAPPDATA");
            s_inst.dest = la ? u8str(u8path(la) / "Programs" / "MGS Twin Snakes") : "C:\\MGS Twin Snakes";
        }
        if (buttonRow(
                lang::t("Folder"), fitText(s_inst.dest.c_str(), s_valueX * 0.8f).c_str(),
                lang::t(
                    "Where MGS Twin Snakes goes (about 7 GB): choose a folder and it is installed in MGS Twin Snakes "
                    "inside it.")))
            installDialog(0);
        toggleRow(lang::t("Desktop shortcut"), s_inst.desktop,
                  lang::t("MGS Twin Snakes and its settings program on the Desktop."));
        toggleRow(lang::t("Start menu shortcuts"), s_inst.startMenu,
                  lang::t("MGS Twin Snakes and its settings program in the Start menu."));
        const bool canGo = discReady() || !s_inst.archive[0].empty();
        if (buttonRow(
                lang::t("Install"), canGo ? lang::t("INSTALL") : lang::t("CHOOSE DISC 1 FIRST"),
                lang::t(
                    "Copies MGS Twin Snakes into the folder with the discs chosen. The language, the preset and every "
                    "other setting are in MGS Twin Snakes - Configura\303\247\303\265es."),
                canGo ? kAmber : kDim) &&
            canGo) {
            s_inst.state = 1;
            s_inst.done = s_inst.total = 0;
            std::thread(installWork, installSource(), u8path(s_inst.dest)).detach();
        }
        return;
    }
    // working, done or failed
    heading(state == 1 ? lang::t("INSTALLING") : state == 2 ? lang::t("INSTALLED") : lang::t("INSTALLATION FAILED"));
    std::string now, error;
    {
        std::lock_guard lk(s_inst.m);
        now = s_inst.now;
        error = s_inst.error;
    }
    const unsigned long long total = s_inst.total, done = s_inst.done;
    const float f = total ? float(double(done) / double(total)) : (state == 2 ? 1.f : 0.f);
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, h = 26.f * s_ui;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRect(p, ImVec2(p.x + w, p.y + h), alpha(kAmber, 140), 0.f, 0, 1.f);
        dl->AddRectFilled(ImVec2(p.x + 3.f, p.y + 3.f),
                          ImVec2(p.x + 3.f + (w - 6.f) * std::clamp(f, 0.f, 1.f), p.y + h - 3.f),
                          state == 3 ? kAlert : alpha(kGold, 220));
        ImGui::Dummy(ImVec2(w, h + 8.f * s_ui));
    }
    char pct[64];
    snprintf(pct, sizeof pct, "%d%%  (%.1f / %.1f GB)", int(f * 100.f + 0.5f), double(done) / 1e9, double(total) / 1e9);
    infoRow(lang::t("Progress"), pct, nullptr, kText);
    if (!now.empty()) infoRow(lang::t("Now"), fitText(now.c_str(), s_valueX * 0.8f), nullptr, kDim);
    if (state == 3) {
        ImGui::PushStyleColor(ImGuiCol_Text, vec(kAlert));
        ImGui::TextWrapped("%s", error.c_str());
        ImGui::PopStyleColor();
        if (buttonRow(lang::t("Back"), lang::t("TRY AGAIN"), lang::t("Back to the choices."))) s_inst.state = 0;
    }
    if (state == 2) {
        infoRow(lang::t("Installed in"), fitText(s_inst.dest.c_str(), s_valueX * 0.8f), nullptr, kGold);
        if (buttonRow(lang::t("Play"), lang::t("START"), lang::t("Starts MGS Twin Snakes from the installation."),
                      kAmber)) {
            installStart((u8path(s_inst.dest) / "MGS Twin Snakes.exe").wstring(), u8path(s_inst.dest).wstring());
            quitToDesktop();
        }
        if (buttonRow(lang::t("Close"), lang::t("CLOSE"), lang::t("Closes the installer."))) quitToDesktop();
    }
}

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

void pageMods(settings::Settings& s) {
    modsPoll();
    if (s_browsing && s_browseMode == BrowseMode::Textures) {
        pageBrowse(s);
        return;
    }
    const mods::CopyProgress& copy = mods::packCopy();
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
    heading(lang::t("SAVE MENU"));
    bool nextGen = nextGenSaveMenu();
    if (toggleRow(
            lang::t("Next Gen save menu"), nextGen,
            lang::t(
                "Animated title background, glass, pages and save actions. Off: original save menu. Takes effect at the next start."))) {
        nextGenSaveMenuSet(s.modsOff, nextGen);
        s.preset = 0;
        s_changed = true;
    }
    bool snakes = saveMenuSnakesOwn();
    if (toggleRow(
            lang::t("Save menu over the snakes (low)"), snakes,
            lang::t(
                "The game's own save list over the title's animated snakes and glass, with or without HD textures (no pages or save actions). Used when the Next Gen save menu is off. Off: the original black screen. Takes effect at the next start."))) {
        saveMenuSnakesSet(s.modsOff, snakes);
        s.preset = 0;
        s_changed = true;
    }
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
    // the mods folder's other mods (none of ours: shown only when there are)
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

// The weapon wheel, and which weapon has which place on it (weapon_wheel.h)
void wheelRows() {
    settings::Settings& st = settings::get();
    if (toggleRow(lang::t("Weapon wheel"), st.weaponWheel,
                  lang::t("The weapons on a wheel instead of in the game's window, with the game in slow motion behind it. "
                          "Hold the D-pad direction that has WEAPONS, or the wheel's own button or key; point with the "
                          "right stick or the mouse, then let the stick go back or let go of what you hold. A hit closes "
                          "it. OFF: the game's own window.")))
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
        const bool sel = rowBegin(label, lang::t("Left and right choose the weapon for this place; the one that was here "
                                                 "goes where that one was."));
        const int cur = int(std::find(wheel::kUsual.begin(), wheel::kUsual.end(), order[size_t(i)]) - wheel::kUsual.begin());
        const char* name = "";
        for (const auto& w : cheats::kWeapons)
            if (w.slot == order[size_t(i)]) name = w.label;
        const int next = choiceStep(cur, wheel::kPlaces, selector(label, lang::t(name), cur > 0, cur < wheel::kPlaces - 1, sel), sel);
        if (next != cur) {
            std::swap(order[size_t(i)], *std::find(order.begin(), order.end(), wheel::kUsual[size_t(next)]));
            wheel::setOrder(order);
            s_changed = true;
        }
    }
    if (!st.wheelOrder.empty() && buttonRow(lang::t("Usual order"), lang::t("RESET"), lang::t("Back to the order of the game's own window."))) {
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
            if (taken) help = std::string(lang::t("Another action or hotkey of yours has this direction, and it comes first. ")) + help;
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
            lang::t("What switches a call between the classic and the live Codec; on the keyboard F8 always does. "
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
    dpadRows();
    heading(lang::t("CONTROL STICK"));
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
        if (toggleRow(
                lang::t("Invert Y axis"), st.invertY,
                lang::t("First-person view (RB held, or the GameCube Z button): stick up looks down and down looks up. "
                        "Walking, crawling and menus keep up = up. (Gyro aiming has its own Invert setting.)")))
            s_changed = true;
        stickMeter(true);
    }
    heading(lang::t("C-STICK"));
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
    heading(lang::t("GYRO AIMING"));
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
        const int next = n ? choiceStep(cur, n, selector("gyrobutton", lang::t(label), cur > 0, cur < n - 1, sel), sel) : cur;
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
            taken ? lang::t("The camera mod's own switch (above) or another control has this button or key, and it comes "
                            "first: choose another one here. ")
            : i == settings::KbmCover
                ? lang::t("Next to a wall, with one of the camera mod's cameras: flat against it, and away from it "
                          "again. ")
                : "";
        const std::string help =
            what + lang::t("Enter or A (or a click), then the new key or mouse button. Delete or a "
                           "right-click on the row: nothing. Esc cancels.");
        const bool own = !st.kbmBinds[size_t(i)].empty();
        const bool idle = !rebindingNow();
        const bool pressed =
            buttonRow(lang::t(input::kbmActionLabel(i)), text.c_str(), help.c_str(),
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
            if (!st.aimMouse || (i != settings::KbmWeapon && i != settings::KbmLower)) kbmRow(i);  // (the mouse has them)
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
        return;
    }
    // the controller in the MGS2 layout: a row per action (its A, B, X, Y, Z and Start rows below are
    // the layout's, so they are left out there)
    const bool mgs2Pad = s_padDevice && settings::get().buttonLayout == 0;
    if (!mgs2Pad) heading(lang::t("GAMECUBE CONTROLLER"));
    if (!s_padDevice) kbmRow(settings::KbmCover);
    if (s_padDevice) {
        if (mgs2Pad) heading(lang::t("CONTROLLER: MGS2 LAYOUT"));
        static constexpr int kOrder[] = {
            settings::PadWeapon, settings::PadAim,   settings::PadAimMove, settings::PadPunch,
            settings::PadCrawl,  settings::PadAction, settings::PadFirst,  settings::PadItems,
            settings::PadWeapons, settings::PadCover, settings::PadPause, settings::PadCodec, settings::PadWheel};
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
                    ? lang::t("With the M9 and the SOCOM: held, it keeps the weapon up and the Weapon button fires at "
                              "once; let go without firing to put it down. With the FAMAS: held, it is the first "
                              "person view, where the Weapon button (held) fires. The other weapons use the Weapon "
                              "button alone. ")
                : i == settings::PadItems || i == settings::PadWeapons
                    ? lang::t("A tap switches the item / weapon, holding opens the window; against a wall it peeks "
                              "around the corner. ")
                : taken ? lang::t("The camera mod's own switch (above) or another control has this button or key, and it comes "
                                  "first: choose another one here. ")
                : i == settings::PadCover
                    ? lang::t("Next to a wall, with one of the camera mod's cameras: flat against it, and away from it "
                              "again. It may share its button with Move with the weapon up: that one is with the weapon "
                              "raised, this one without. ")
                    : "";
            const std::string help =
                what + lang::t("Press ") + padName("A", lang::t("Cross")) +
                lang::t(" (or click), then the button or trigger for it. One bound here leaves the action that had "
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
    if (mgs2Pad) heading(lang::t("GAMECUBE CONTROLLER: STICKS, D-PAD"));
    // what each GameCube button does in play (the GameCube layout and the keyboard's GameCube keys)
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

}  // namespace menu_impl
}  // namespace rt::gfx
