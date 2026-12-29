// The settings menu: the installer.
#include "menu_installer_internal.h"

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

}  // namespace menu_impl
}  // namespace rt::gfx
