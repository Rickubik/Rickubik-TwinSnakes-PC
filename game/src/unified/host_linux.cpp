// MGSTT on Linux: one command for every edition of Twin Snakes. Each edition is a program of its own next to this one
// (mgstt_GGSEA4, mgstt_GGSPA4, mgstt_GGSJA4, mgstt_GGSJA4-KO), at a fixed address, as save states need. This one reads
// the discs on the command line, refuses the ones that are not Twin Snakes or not a pair, and goes on as that edition's
// program. mgstt_<edition>_base is the same one for any x86-64 processor.
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "../common/edition.h"
#include "../common/environment.h"
#include "build_info.h"

namespace fs = std::filesystem;

namespace {

int refuse(int code, const std::string& text) {
    fprintf(stderr, "MGSTT: %s\n", text.c_str());
    return code;
}

// Run from an AppImage: a menu entry for it, so the game shows in the desktop's menu and in Steam's "Add a Non-Steam
// Game" list (a Steam Deck's Desktop Mode). It points at the AppImage where the player keeps it, and is written again
// when the AppImage moves. MGSTT_NO_DESKTOP_ENTRY=1: none.
void desktopEntry() {
    const char* image = getenv("APPIMAGE");
    const char* appdir = getenv("APPDIR");
    if (!image || !*image || !appdir || !*appdir || environment::on("MGSTT_NO_DESKTOP_ENTRY")) return;
    std::string data;
    if (const char* x = getenv("XDG_DATA_HOME"); x && *x) data = x;
    else if (const char* home = getenv("HOME"); home && *home) data = std::string(home) + "/.local/share";
    if (data.empty()) return;
    std::string exec = "\"";  // (the desktop entry's quoting: \ " ` $ escaped)
    for (const char* p = image; *p; p++) {
        if (strchr("\\\"`$", *p)) exec += '\\';
        exec += *p;
    }
    exec += "\"";
    const std::string text =
        "[Desktop Entry]\nType=Application\nName=MGS Twin Snakes\n"
        "Comment=Metal Gear Solid: The Twin Snakes on PC\nExec=" +
        exec + "\nIcon=mgstt\nTerminal=false\nCategories=Game;\nStartupWMClass=MGSTT\n";
    std::error_code ec;
    const fs::path apps = fs::path(data) / "applications", icons = fs::path(data) / "icons/hicolor/256x256/apps";
    const fs::path entry = apps / "mgstt.desktop";
    if (FILE* f = fopen(entry.c_str(), "r")) {
        std::string old(4096, '\0');
        old.resize(fread(old.data(), 1, old.size(), f));
        fclose(f);
        if (old == text) return;
    }
    fs::create_directories(apps, ec);
    fs::create_directories(icons, ec);
    fs::copy_file(fs::path(appdir) / "mgstt.png", icons / "mgstt.png", fs::copy_options::overwrite_existing, ec);
    if (FILE* f = fopen(entry.c_str(), "w")) {
        fputs(text.c_str(), f);
        fclose(f);
    }
}

bool lacksModernCpu() {
#if defined(__x86_64__)
    return !(__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma") && __builtin_cpu_supports("bmi") &&
             __builtin_cpu_supports("bmi2"));
#else
    return false;
#endif
}

}  // namespace

int main(int argc, char** argv) {
    std::string disc1, disc2;
    bool identify = false;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        const auto value = [&](const std::string& name, std::string& to) {
            if (a == name && i + 1 < argc) to = argv[++i];
            else if (!a.compare(0, name.size() + 1, name + "=")) to = a.substr(name.size() + 1);
            else return false;
            return true;
        };
        if (a == "--version") return puts("MGSTT " MGSTT_VERSION " (" MGSTT_GIT_COMMIT ", " MGSTT_GIT_DATE ")"), 0;
        if (a == "--data" && i + 1 < argc) i++;
        else if (a == "--identificar") identify = true;
        else if (!value("--disc", disc1) && !value("--disc1", disc1)) value("--disc2", disc2);
    }
    std::string config = "GGSEA4";  // (no disc given: this one looks for it and starts the right one)
    if (!disc1.empty() || !disc2.empty()) {
        const disc::Edition a = disc1.empty() ? disc::Edition{} : disc::edition(disc1),
                            b = disc2.empty() ? disc::Edition{} : disc::edition(disc2);
        if (!disc1.empty() && a.config.empty()) return refuse(2, disc1 + ": " + a.error);
        if (!disc2.empty() && b.config.empty()) return refuse(2, disc2 + ": " + b.error);
        if (!a.config.empty() && !b.config.empty() && a.config != b.config)
            return refuse(3, "the two discs are of different editions (" + a.config + " and " + b.config + ")");
        if (!a.config.empty() && !b.config.empty() && a.number == b.number)
            return refuse(3, "both discs are disc " + std::to_string(a.number + 1));
        config = a.config.empty() ? b.config : a.config;
    }
    std::error_code ec;
    const fs::path folder = fs::read_symlink("/proc/self/exe", ec).parent_path();
    fs::path program = folder / ("mgstt_" + config);
    const fs::path base = folder / ("mgstt_" + config + "_base");
    const bool asked = environment::on("MGSTT_CPU_BASE");
    if ((lacksModernCpu() || asked || !fs::exists(program, ec)) && fs::exists(base, ec)) program = base;
    if (!fs::exists(program, ec)) return refuse(4, program.string() + " is missing: install MGSTT again");
    if (identify) {
        printf("%s\n", config.c_str());
        return 0;
    }
    desktopEntry();
    argv[0] = const_cast<char*>(program.c_str());
    execv(program.c_str(), argv);
    return refuse(4, "cannot start " + program.string() + ": " + strerror(errno));
}
