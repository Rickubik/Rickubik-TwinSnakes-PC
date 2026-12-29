// MGSTT: boots the recompiled game.
//
//   MGSTT.exe [--disc <GGSEA4.iso>] [--trace] [--import-dolphin[=saves,textures,codes]]
//
// Environment: MGSTT_IO_LOG=1 (every hardware register access), MGSTT_DVD_LOG=1, MGSTT_DSP_LOG=1,
// MGSTT_ARAM_LOG=1, MGSTT_TRACE=1 (record guest function entries; ring dumped on fatal errors).
#include "../../config/addresses.h"
#include "main_internal.h"

namespace rt {
// --- logging ----------------------------------------------------------------------------
static std::mutex s_logMu;
u64 s_t0Tb = 0;

void logf(const char* tag, const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    std::lock_guard lk(s_logMu);
    const double t = double(tbNow() - s_t0Tb) / double(kTbClock);
    fprintf(stderr, "[%9.3f %-6s] %s\n", t, tag, buf);
    fflush(stderr);
}

void fatal(const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n[%9.3f] FATAL: %s\n", double(tbNow() - s_t0Tb) / double(kTbClock), buf);
    fprintf(stderr, "%s", guestBacktrace().c_str());
    if (g_trace) {
        fprintf(stderr, "recent guest functions (oldest first):\n");
        printTraceRing(stderr, 40);
    }
    fflush(stderr);
    quit(1);
}

// Ends the process at once. ExitProcess runs DLL teardown (Dawn/D3D12, SDL) while other host
// threads may hold locks, which can leave a dead, unclosable window behind.
void quit(int code) {
    fflush(stdout);
    rt::cpuspeed::restore(false);  // (SteamOS: the CPU governor found at start)
    if (code == 0) rt::gfx::msaaCheckCleanExit();  // (no freeze at the game's first pictures)
    if (logw::active()) logw::finish(code);  // the last line ("exit <code> after h:mm:ss"), all of it in the file
    fflush(stderr);
#if defined(_WIN32)
    TerminateProcess(GetCurrentProcess(), UINT(code));
    __assume(false);  // (terminating this process does not return)
#else
#if defined(__ANDROID__)
    if (code == 0) android::leave();
#endif
    _exit(code);
#endif
}

#if !defined(_WIN32)
std::vector<std::string> s_commandLine;
std::filesystem::path selfPath() {
    std::error_code ec;
    return std::filesystem::read_symlink("/proc/self/exe", ec);
}
#endif

static std::string s_restartProgram;  // an update put a new program in place: restart into it
void setRestartProgram(const std::string& path) { s_restartProgram = path; }

void quitToDesktop() {
    state::finishWrites();  // a save state still being written
    cardFlushNow();         // (written once a retrace: the last one's writes may be pending)
    quit(0);
}

// After a save import: the game read its save at boot, so a new instance (same program, same
// arguments, same working folder) takes over and this one quits.
void restartGame(bool toLauncher, bool toTitle) {
    // the new instance: straight into the game (a reset, a save import) or to the launcher
    os::setEnv("MGSTT_LAUNCHER", toLauncher ? "1" : "0");
    // (the pause menu's "back to the main menu" went through the loading bar again) toTitle: the
    // new instance goes past the loading scene, the logos and the intro to the title screen (hle_game.cpp bootSkipTick)
    os::setEnv("MGSTT_BOOT_TO_TITLE", toTitle ? "1" : "0");
#if defined(__ANDROID__)
    logf("main", "restarting");
    android::restart(toTitle, toLauncher);
    logf("main", "restart failed");
#elif !defined(_WIN32)
    const std::string program = s_restartProgram.empty() ? selfPath().string() : s_restartProgram;
    std::vector<char*> args;
    for (std::string& a : s_commandLine) args.push_back(a.data());
    args.push_back(nullptr);
    logf("main", "restarting");
    if (logw::active()) logw::finish(0);
    logw::handOver();
    cpuspeed::restore(true);  // (SteamOS: the new instance asks again)
    execv(program.c_str(), args.data());  // (the same process goes on as the new instance)
    logf("main", "restart failed (%s)", strerror(errno));
#else
    wchar_t exe[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return;
    if (!s_restartProgram.empty())  // (an update: the new MGSTT.exe; this one is now MGSTT.exe.old)
        MultiByteToWideChar(CP_UTF8, 0, s_restartProgram.c_str(), -1, exe, MAX_PATH);
    std::wstring cmd = GetCommandLineW();
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        logf("main", "restart failed (error %lu)", GetLastError());
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    logf("main", "restarting");
    quit(0);
#endif
}

const char* envGet(const char* name) {
    static const bool dev = [] {
        const char* v = getenv("MGSTT_DEV");
        return v && *v && strcmp(v, "0") != 0;
    }();
    if (!dev && !strncmp(name, "MGSTT_", 6)) {
        bool player = false;
        for (const char* k : kPlayerKeys) player = player || !strcmp(name, k);
        if (!player) return nullptr;
    }
    return getenv(name);
}

bool isTestCard(const std::string& path) {
    const char* card = envGet("MGSTT_TEST_CARD");
    return card && *card && !path.empty() && path == card;
}

static bool envFlagRead(const char* name) {
    const char* v = envGet(name);
    return v && *v && strcmp(v, "0") != 0;
}

bool envFlag(const char* name) {
    static const bool cacheOn = [] {
        const char* v = envGet("MGSTT_ENV_CACHE");
        return !v || atoi(v) != 0;
    }();
    if (!cacheOn) return envFlagRead(name);

    // Stable call-site addresses, bounded probing, and the original 512-entry limit.
    struct Entry {
        const char* name = nullptr;
        signed char value = 0;  // -1 means a live setting
    };
    struct Cache {
        Entry slots[1024]{};
        unsigned count = 0;
    };
    thread_local Cache cache;
    auto key = reinterpret_cast<std::uintptr_t>(name);
    key ^= key >> 10;
    key ^= key >> 20;
    unsigned slot = static_cast<unsigned>(key) & 1023u;
    while (const auto* stored = cache.slots[slot].name) {
        const auto& entry = cache.slots[slot];
        if (stored == name) return entry.value < 0 ? envFlagRead(name) : entry.value != 0;
        slot = (slot + 1u) & 1023u;
    }

    const bool value = envFlagRead(name);
    if (cache.count == 512) return value;
    static constexpr const char* live[] = {"MGSTT_LAUNCHER", "MGSTT_BOOT_TO_TITLE", "MGSTT_RELAUNCHED",
                                           "MGSTT_RESTART_TEST", "MGSTT_CPU_GOVERNOR_RESTORE"};
    const bool refresh =
        std::any_of(std::begin(live), std::end(live), [name](const char* flag) { return strcmp(name, flag) == 0; });
    cache.slots[slot] = {name, static_cast<signed char>(refresh ? -1 : value ? 1 : 0)};
    ++cache.count;
    return value;
}

const char* symName(u32 addr) {
    // The recompiler emits symbols from an ordered map, followed by a null sentinel.
    static const auto* end = [] {
        const auto* p = g_symNames;
        while (p->name) ++p;
        return p;
    }();
    const auto* hit =
        std::lower_bound(g_symNames, end, addr, [](const SymName& symbol, u32 value) { return symbol.addr < value; });
    return hit != end && hit->addr == addr ? hit->name : nullptr;
}

std::string describeAddr(u32 addr) {
    char buf[96];
    if (const char* n = symName(addr)) snprintf(buf, sizeof buf, "%08X (%s)", addr, n);
    else snprintf(buf, sizeof buf, "%08X", addr);
    return buf;
}

// --- disc -----------------------------------------------------------------------------

// The disc: an ISO/GCM, RVZ/WIA or GCZ image (src/common/disc_image.cpp).
std::unique_ptr<disc::Image> s_image;
std::mutex s_imageMutex;  // (the drive reads on the game thread; a swap may come from the menu's)

bool logDiscIdentity(const u8* hdr) {
    const char region = char(hdr[3]);
    const char* rname = region == 'E'   ? "USA"
                        : region == 'P' ? "Europe"
                        : region == 'J' ? "Japan"
                        : region == 'K' ? "Korea"
                                        : "?";
    char title[0x41] = {};
    memcpy(title, hdr + 0x20, 0x40);
    logf("disc", "%.6s \"%s\", %s, disc %u, revision %u", reinterpret_cast<const char*>(hdr), title, rname, hdr[6] + 1u,
         hdr[7]);
    if (!s_image) return true;
    // (with file mods: the files the game loads, a mod's module included)
    std::string data, err, all = "main.dol", differ;
    if (!discReadDolData(data, err) || fnv1a64(reinterpret_cast<const u8*>(data.data()), data.size()) != g_dolHash)
        differ = "main.dol";
    for (const RelModule* m = g_relModules; m->path; m++) {
        all += std::string(", ") + m->path;
        if (!discReadFileData(m->path, data, err) ||
            fnv1a64(reinterpret_cast<const u8*>(data.data()), data.size()) != m->hash)
            differ += (differ.empty() ? "" : ", ") + std::string(m->path);
    }
    if (differ.empty()) logf("disc", "the recompiled code was made from this disc (%s match)", all.c_str());
    else
        logf("disc",
             "this disc's %s %s not the one%s this build was made from%s%s: the functions that differ run in the "
             "interpreter (a patched disc or a file mod?)",
             differ.c_str(), differ.find(',') == std::string::npos ? "is" : "are",
             differ.find(',') == std::string::npos ? "" : "s", err.empty() ? "" : ": ", err.c_str());
    return differ.empty();
}

// Load main.dol and set up low memory the way the IPL and apploader leave it.
// Validate the complete boot layout before copying into mapped guest memory.
static bool bootMemRange(u32 addr, u32 size) {
    if (!isMem1(addr)) return false;
    const u32 offset = addr & 0x1fffffffu;
    return size <= kMem1Mapped - offset;
}

struct BootSection {
    u32 off, addr, size;
};

static BootSection bootSection(const u8* header, int i) {
    return {be32(header + 4 * i), be32(header + 0x48 + 4 * i), be32(header + 0x90 + 4 * i)};
}

static bool validBootSection(BootSection section, u64 sourceSize) {
    return !section.size || (section.off >= 0x100 && bootMemRange(section.addr, section.size) &&
                             u64(section.off) + section.size <= sourceSize);
}

static bool bootFstLayout(u32 top, u32 size, u32 maximum, u32& fst, u32& bi2) {
    constexpr u32 base = 0x80000000u;
    if (top <= base || top - base > kMem1Mapped || size < 12 || size > maximum || maximum > top - base) return false;
    fst = (top - maximum) & ~0x1fu;
    if (fst < base + 0x2000 || !bootMemRange(fst, size)) return false;
    bi2 = (fst - 0x2000) & ~0x1fu;
    return bootMemRange(bi2, 0x2000);
}

static u32 bootDisc() {
    u8 hdr[0x440];
    if (!discRead(0, hdr, sizeof hdr)) fatal("cannot read the disc header");
    if (memcmp(hdr, MGSTT_GAME_ID, 6) != 0)
        fatal("this is not Metal Gear Solid: The Twin Snakes (%s, %s): game ID %.6s", MGSTT_REGION_NAME, MGSTT_GAME_ID,
              (const char*)hdr);
    if (hdr[7] != 0) fatal("unsupported disc revision %u (rev 0 is supported)", hdr[7]);
    // (MGSTT_BOOT_DISC2: a test of the disc change the other way round - booted from disc 2, the game
    // asks for disc 1 when a new game starts at the dock)
    if (hdr[6] != s_discNow) fatal("this is disc %u of The Twin Snakes: the game starts from disc 1", hdr[6] + 1u);
    filemods::gameStarted();
    codepatch::boot(logDiscIdentity(hdr));
    const u32 dolOff = be32(hdr + 0x420), fstOff = be32(hdr + 0x424), fstSize = be32(hdr + 0x428),
              fstMax = be32(hdr + 0x42C);

    u8 dh[0x100]{};
    // a mod's main.dol (the camera mod's) instead of the disc's
    std::string modDol, modName;
    const bool useMod = filemods::mainDol(modDol, &modName);
    if (useMod) {
        if (modDol.size() < sizeof dh) fatal("the mod's main.dol header is cut short");
        logf("mods", "main.dol from the mod %s (%zu bytes)", modName.c_str(), modDol.size());
        memcpy(dh, modDol.data(), sizeof dh);
        filemods::setBootDol(modName, modDol);
    } else if (!discRead(dolOff, dh, sizeof dh)) {
        fatal("cannot read DOL header");
    }

    // FST at the top of MEM1, as the apploader puts it
    // (VR Missions) the VR Missions need more than 24 MiB (on the GameCube line, Dolphin's 48): with the mod on the
    // game is told 32 MiB, which the port maps anyway (runtime.h kMem1Mapped). MGSTT_VR_MEM32=0: 24 MiB.
    // With a playable character too, 27.5: the last 4.5 are theirs (cpu.cpp residentRoom).
    const u32 memTop = !filemods::vrMissionsMem32() ? addr::kMem1End
                       : filemods::characterOn()    ? addr::kMem1EndCharacter
                                                    : addr::kMem1EndMissions;
    if (memTop != addr::kMem1End)
        logf("vr", "VR Missions: the game told %.1f MiB of memory", (memTop - 0x80000000u) / 1048576.);
    u32 fstAddr = 0, bi2Addr = 0;
    if (!bootFstLayout(memTop, fstSize, fstMax, fstAddr, bi2Addr)) fatal("invalid FST memory layout");

    const u64 sourceSize = useMod ? u64(modDol.size()) : ~u64(0);
    BootSection sections[18];
    for (int i = 0; i < 18; ++i) {
        sections[i] = bootSection(dh, i);
        if (!validBootSection(sections[i], sourceSize)) fatal("invalid DOL section %d", i);
    }
    const u32 entry = be32(dh + 0xE0);
    if (!bootMemRange(entry, 4) || (entry & 3u)) fatal("invalid DOL entry point");

    // BSS is cleared by __init_data, after the initialised data has been loaded.
    for (int i = 0; i < 18; ++i) {
        const auto [off, addr, size] = sections[i];
        if (!size) continue;
        if (useMod) memcpy(hp(addr), modDol.data() + off, size);
        else if (!discRead(u64(dolOff) + off, hp(addr), size)) fatal("cannot read DOL section %d", i);
    }
    if (!discRead(fstOff, hp(fstAddr), fstSize)) fatal("cannot read the FST");
    if (!discRead(0x440, hp(bi2Addr), 0x2000)) fatal("cannot read BI2");

    memcpy(hp(0x80000000), hdr, 0x20);  // disc ID
    wr32(addr::kBootMagic, 0x0D15EA5E);  // boot magic
    wr32(addr::kBootVersion, 1);
    wr32(addr::kMemorySize, memTop - 0x80000000u);  // physical memory size
    wr32(addr::kConsoleType, 3);  // console type: retail
    wr32(addr::kArenaLow, 0);  // arena low: from the linker symbol
    wr32(addr::kArenaHigh, bi2Addr);  // arena high: below bi2/FST
    wr32(addr::kFileTable, fstAddr);
    wr32(addr::kFileTableMax, fstMax);
    wr32(addr::kVideoMode, 0);  // video mode: NTSC
    wr32(addr::kAramSize, 0x01000000);  // ARAM size
    wr32(addr::kDebugMonitor, memTop);  // debug monitor top (none)
    wr32(addr::kSimulatedMemory, memTop - 0x80000000u);  // simulated memory size
    wr32(addr::kBi2, bi2Addr);
    wr32(addr::kBusClockWord, u32(kBusClock));
    wr32(addr::kCpuClockWord, u32(kCpuClock));
    logf("boot", "DOL entry %08X, FST at %08X, arena high %08X", entry, fstAddr, bi2Addr);
    return entry;
}

}  // namespace rt

// Every play session writes a log of its own: user\logs\MGSTT_<date>_<time>.log next to
// the program (an install without a user folder: the user data folder's logs), the newest 10
// kept, so a later start never overwrites the one with the problem. It is written whether the
// game was started from Steam, a desktop shortcut, a terminal or MGSTT Launcher: whatever stderr
// there was gets the same lines (log_writer.cpp, which also stamps, cleans and caps them).
// Automated test runs (MGSTT_BACKGROUND / MGSTT_HEADLESS / MGSTT_INPUT) log only to their captured
// stderr, unless MGSTT_LOG_DIR names a folder: they run from the build folder the player may also
// play from, and must not rotate the player's logs away.
static std::string s_sessionLog;

static bool automatedRun() {
    return rt::envGet("MGSTT_BACKGROUND") || rt::envGet("MGSTT_HEADLESS") || rt::envGet("MGSTT_INPUT");
}

static void setupLogOutput(int argc, char** argv) {
    namespace fs = std::filesystem;
#if defined(_WIN32)
    bool console = false;
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--console")) console = true;
    if (console && (AttachConsole(ATTACH_PARENT_PROCESS) || AllocConsole())) {
        // (the console takes the plain lines, the session log the stamped ones)
        freopen("CONOUT$", "w", stderr);
        SetStdHandle(STD_ERROR_HANDLE, HANDLE(_get_osfhandle(_fileno(stderr))));
    }
#else
    (void)argc, (void)argv;
#endif
    std::error_code ec;
    if (rt::envGet("MGSTT_LOG_STDERR")) return;
    std::string dir;
    if (const char* d = rt::envGet("MGSTT_LOG_DIR"); d && *d) {
        dir = d;
        fs::create_directory(dir, ec);
    } else if (automatedRun()) {
        return;
    } else if (const std::string u = rt::mods::userDir(); !u.empty()) {  // (the portable folder or %APPDATA%\MGSTT)
        dir = u + "logs";
        fs::create_directory(dir, ec);
        if (!fs::is_directory(dir, ec)) dir.clear();
    }
    if (dir.empty()) {
        s_sessionLog = "MGSTT.log";
    } else {
        // keep the newest 9 old ones, 10 with this one (names sort by time)
        std::vector<fs::path> old;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string file = it->path().filename().string();
            if (file.starts_with("MGSTT_") && file.ends_with(".log")) old.push_back(it->path());
        }
        std::sort(old.begin(), old.end());
        for (size_t i = 0; i + 9 < old.size(); i++) fs::remove(old[i], ec);
        const tm now = rt::os::localTime(time(nullptr));
        char name[64];
        strftime(name, sizeof name, "MGSTT_%Y-%m-%d_%H-%M-%S.log", &now);
        s_sessionLog = (fs::path(dir) / name).string();
    }
    rt::logw::start(s_sessionLog);
}

#if defined(MGSTT_UNIFIED_MODULE)
extern "C" IMAGE_DOS_HEADER __ImageBase;  // this region module
#endif
// The session log's first lines: which build this is and how it was started (the settings
// follow from settings::load).
static void logSessionHeader(int argc, char** argv) {
    using rt::logf;
#if !defined(_WIN32)
    const auto stamp = [](time_t t) {
        const tm at = rt::os::localTime(t);
        char b[32];
        strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &at);
        return std::string(b);
    };
    const std::filesystem::path program = rt::selfPath();
    std::error_code ec;
    const auto written = std::chrono::file_clock::to_sys(std::filesystem::last_write_time(program, ec));
    std::string line;
    for (int i = 1; i < argc; i++) line += std::string(" ") + argv[i];
    logf("session", "MGSTT %s started %s; program %s (file written %s)%s", rt::update::version(),
         stamp(time(nullptr)).c_str(), program.c_str(),
         ec ? "?"
            : stamp(std::chrono::system_clock::to_time_t(
                        std::chrono::time_point_cast<std::chrono::system_clock::duration>(written)))
                  .c_str(),
         line.c_str());
    logf("session", "working directory %s%s%s", std::filesystem::current_path(ec).c_str(),
         s_sessionLog.empty() ? "" : "; log ", s_sessionLog.c_str());
#else
    char exe[MAX_PATH] = "";
    GetModuleFileNameA(nullptr, exe, sizeof exe);
    std::string built = "?";
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (GetFileAttributesExA(exe, GetFileExInfoStandard, &fa)) {
        FILETIME local;
        SYSTEMTIME st;
        FileTimeToLocalFileTime(&fa.ftLastWriteTime, &local);
        FileTimeToSystemTime(&local, &st);
        char b[64];
        snprintf(b, sizeof b, "%04u-%02u-%02u %02u:%02u:%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
                 st.wSecond);
        built = b;
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    std::string args;
    for (int i = 1; i < argc; i++) args += std::string(" ") + argv[i];
    char cwd[MAX_PATH] = "";
    GetCurrentDirectoryA(sizeof cwd, cwd);
    logf("session", "MGSTT %s started %04u-%02u-%02u %02u:%02u:%02u; exe %s (file written %s)%s", rt::update::version(),
         now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, exe, built.c_str(), args.c_str());
    logf("session", "working directory %s%s%s", cwd, s_sessionLog.empty() ? "" : "; log ", s_sessionLog.c_str());
#if defined(MGSTT_UNIFIED_MODULE)
    {  // the region module running inside MGSTT.exe
        char mod[MAX_PATH] = "";
        GetModuleFileNameA(reinterpret_cast<HMODULE>(&__ImageBase), mod, sizeof mod);
        logf("session", "unified MGSTT: region module %s (%s)", mod, rt::kConfigName);
    }
#endif
#endif
}

// The disc image when none was given (--disc): the usual names in the working folder and
// orig/, then every .iso / .gcm / .rvz / .wia / .gcz in the folders a player keeps it in - this
// program's, the other platform's, the user data folder (%APPDATA%\MGSTT, ~/.local/share/MGSTT),
// and on other platform EmuDeck's (~/Emulation/roms/gc) - whose disc ID is GGSEA4 and disc number `number`
// (0 = disc 1).
std::string findDisc(int number) {
    namespace fs = std::filesystem;
    if (number == 0)
        for (const char* p :
             {"orig/" MGSTT_GAME_ID ".iso", "orig/" MGSTT_GAME_ID ".rvz", MGSTT_GAME_ID ".rvz", MGSTT_GAME_ID ".iso"})
            if (FILE* f = fopen(p, "rb")) {
                fclose(f);
                return p;
            }
    std::vector<fs::path> dirs = {fs::current_path()};
    if (const char* base = SDL_GetBasePath()) dirs.push_back(fs::path(std::u8string(base, base + strlen(base))));
    // The portable user folder.
    if (const std::string u = rt::mods::userDir(); !u.empty())
        dirs.push_back(fs::path(std::u8string(u.begin(), u.end())));
    return rt::scanDiscDirectories(dirs, [number](const fs::path& candidate) -> std::string {
        const auto utf8 = candidate.u8string();
        const std::string path(utf8.begin(), utf8.end());
        std::string err;
        auto img = disc::open(path, err);
        char id[8]{};
        if (img && img->read(0, id, sizeof id) && !memcmp(id, MGSTT_GAME_ID, 6) && id[6] == number && id[7] == 0)
            return path;
        return {};
    });
}

// the launcher's setup step (mgsttlauncher.json "prepare", --prepare --disc1=<path> [--disc2=<path>]):
// checks the discs the player picked, remembers them (settings disc_path / disc2_path, for a start
// without the launcher too) and writes settings.ini, with this device's first-start defaults (a Steam
// Deck's) if it is new, before the launcher edits it. No window, no session log. stdout: "progress
// <0..1> <text>" and, for a disc that cannot be used, "wrong-input <disc1|disc2> <reason>". Exit 0
// ready, 1 a disc cannot be used or the settings cannot be written, 2 no disc given.
static int prepareForLauncher(std::string d1, std::string d2) {
    using namespace rt;
    const auto progress = [](double f, const char* text) {
        printf("progress %.2f %s\n", f, text);
        fflush(stdout);
    };
    const auto wrong = [](const char* id, const std::string& why) {
        printf("wrong-input %s %s\n", id, why.c_str());
        fflush(stdout);
        logf("setup", "%s: %s", id, why.c_str());
    };
    if (d1.empty() && d2.empty()) {
        fprintf(stderr, "--prepare needs your disc images: --disc1=<disc 1 image> [--disc2=<disc 2 image>]\n");
        return 2;
    }
    progress(0.1, "Checking your discs");
    const std::string pickedAsFirst = d1;
    sortGivenDiscs(d1, d2);
    if (d1.empty()) {  // (disc 2 alone: disc 1 next to it)
        d1 = discFindPartner(d2, 0);
        if (d1.empty()) {
            wrong("disc1", pickedAsFirst.empty() ? "Choose your disc 1 image."
                                                 : "This is disc 2. Choose disc 1 here (disc 2 goes under Disc 2).");
            return 1;
        }
        logf("setup", "disc 1 found next to disc 2: %s", d1.c_str());
    }
    std::string what;
    if (const std::string problem = discProblem(d1, &what); !problem.empty()) {
        wrong("disc1", problem);
        return 1;
    }
    logf("setup", "disc 1: %s, %s", d1.c_str(), what.c_str());
    if (!d2.empty()) {
        if (const std::string problem = discSecondProblem(d2); !problem.empty()) {
            wrong("disc2", problem);
            return 1;
        }
        logf("setup", "disc 2: %s", d2.c_str());
    } else if (const std::string next = discFindPartner(d1, 1); !next.empty()) {
        logf("setup", "disc 2 not chosen; found next to disc 1: %s", next.c_str());
    } else {
        logf("setup",
             "disc 2 not chosen: the game asks for it near the middle of the story (choose it in MGSTT Launcher)");
    }
    progress(0.6, "Saving your settings");
    settings::load();  // (none yet: this device's first-start defaults)
    settings::Settings& s = settings::get();
    s.discPath = d1;
    if (!d2.empty()) s.disc2Path = d2;
    if (!settings::save()) {
        printf("Cannot write the settings file in %s\n", mods::userDir().c_str());
        fflush(stdout);
        return 1;
    }
    progress(0.95, "Ready");
    return 0;
}

struct LaunchOptions {
    std::string disc1, disc2;
    bool prepare = false;
};

template <class SetData, class EnableTrace>
static LaunchOptions parseLaunchOptions(int argc, char** argv, SetData&& setData, EnableTrace&& enableTrace) {
    LaunchOptions options;
    // --prepare is recognised anywhere, including arguments consumed as values.
    for (int i = 1; i < argc; ++i)
        if (std::string_view(argv[i]) == "--prepare") options.prepare = true;

    enum class Target { Data, Disc1, Disc2 };
    struct Argument {
        std::string_view name;
        Target target;
    };
    constexpr Argument arguments[] = {
        {"--data", Target::Data}, {"--disc", Target::Disc1}, {"--disc1", Target::Disc1}, {"--disc2", Target::Disc2}};
    for (int i = 1; i < argc; ++i) {
        const std::string_view token(argv[i]);
        if (token == "--trace") {
            enableTrace();
            continue;
        }
        const auto equals = token.find('=');
        const auto key = token.substr(0, equals);
        for (const auto& arg : arguments) {
            if (key != arg.name) continue;
            const char* value = nullptr;
            if (equals != std::string_view::npos) value = argv[i] + equals + 1;
            else if (i + 1 < argc) value = argv[++i];
            if (!value) break;
            switch (arg.target) {
            case Target::Data: setData(value); break;
            case Target::Disc1: options.disc1 = value; break;
            case Target::Disc2: options.disc2 = value; break;
            }
            break;
        }
    }
    return options;
}

#if defined(__ANDROID__)
int mgsttMain(int argc, char** argv) {  // (SDL_main, android/app.cpp, calls it)
#else
int main(int argc, char** argv) {
#endif
    using namespace rt;
#if !defined(_WIN32)
    s_commandLine.assign(argv, argv + argc);
#endif
    // The command line: --disc <path> (or --disc1, --disc=, --disc1=: disc 1 for this start),
    // --disc2 <path> (disc 2), --play (straight into the game: the launcher's Play,
    // gx_bridge launcherWanted), --prepare (the launcher's setup step, above), --data <folder>
    // (everything of the player's there: mods::userDir; MGSTT Launcher passes MGSTTLAUNCHER_DATA),
    // --trace.
    auto options =
        parseLaunchOptions(argc, argv, [](const char* value) { mods::setDataDir(value); }, [] { g_trace = true; });
    const bool prepare = options.prepare;
    std::string disc = std::move(options.disc1);
    s_disc2Given = std::move(options.disc2);
    if (!prepare) setupLogOutput(argc, argv);  // (the setup step: its lines go to MGSTT Launcher only)
    if (envFlag("MGSTT_TRACE")) g_trace = true;
#if !defined(_WIN32)
    {
        struct sigaction crash{};
        crash.sa_sigaction = onHostCrash;
        crash.sa_flags = SA_SIGINFO | SA_ONSTACK;
        for (const int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE}) sigaction(sig, &crash, nullptr);
        struct sigaction stop{};
        stop.sa_handler = [](int) { quit(0); };
        for (const int sig : {SIGINT, SIGTERM, SIGHUP}) sigaction(sig, &stop, nullptr);
        prctl(PR_SET_TIMERSLACK, 50000);  // (50 us: the pacing and the guest's timer wake on time)
    }
#else
    // A crash must end the process, not wait behind an error-reporting dialog.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    // A game: no EcoQoS. Windows 11 otherwise throttles the process (efficiency cores, coarse
    // timers) whenever its window is in the background or covered, e.g. on a second screen.
    {
        PROCESS_POWER_THROTTLING_STATE pt{};
        pt.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        pt.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
        pt.StateMask = 0;
        SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pt, sizeof pt);
    }
    SetUnhandledExceptionFilter(onHostCrash);
#endif
    signal(SIGABRT, onAbort);
#if defined(_WIN32)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    std::set_terminate([] { onAbort(SIGABRT); });
#if defined(_WIN32)
    SetConsoleCtrlHandler(
        [](DWORD) -> BOOL {
            quit(0);
            return TRUE;
        },
        TRUE);  // Ctrl+C / console closed
#endif
    debugInit();
    if (const char* w = rt::envGet("MGSTT_WATCHDOG")) {
        const int secs = atoi(w) > 0 ? atoi(w) : 2;
        g_trace = true;
        std::thread([secs] {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::seconds(secs));
                logf("watch", "%s", traceRing(12).c_str());
                dumpThreads();
            }
        }).detach();
    }
    traceFlagsApply();
    eventsInit();
    if (prepare) quit(prepareForLauncher(disc, s_disc2Given));
    logSessionHeader(argc, argv);
    rt::sysinfo::logStart();
    settings::load();  // after eventsInit: logging needs the time base
    content::init();  // (Linux, Android: the controller mappings the extra content brought)
    // --import-dolphin[=saves,textures,codes]: bring this game's things over from Dolphin, exit
    for (int i = 1; i < argc; i++) {
        if (!strncmp(argv[i], "--import-dolphin", 16) && (argv[i][16] == 0 || argv[i][16] == '='))
            quit(mods::importCommandLine(argv[i][16] ? argv[i] + 17 : ""));
    }
    mods::codesInit();  // cheat codes (codes.ini), applied every retrace
    filemods::init();  // file mods (user/mods): the disc's files they replace
    rt::gfx::launcherPresetEarly();  // the launcher's preset before anything reads the mods
    rt::update::init();  // a newer release on GitHub? (setting check_updates; a worker thread)
    rt::presence::start();  // Discord Rich Presence (setting discord_presence; a worker thread)
    rt::cpuspeed::init();  // SteamOS: full CPU speed while the game runs (setting full_cpu_speed)
    viSetRate(settings::appliedFps(settings::get().fps));
    profilerStart();
    diagStart();  // stall reports and perf lines in the log (profiler.cpp)
    s_t0Tb = tbNow();
    if (!memInit()) fatal("could not reserve the guest address space");
    tableInit();
    // The disc: --disc, else the one chosen in the launcher before (setting disc_path), else the
    // usual places (findDisc: next to the program, the user folder, ...). None, or one that is not
    // Twin Snakes (USA, revision 0): the launcher (gfx::init) asks for it before anything boots.
    const bool gfxOn = !envFlag("MGSTT_NO_GFX");
    std::string discNote;  // why the launcher asks
    sortGivenDiscs(disc, s_disc2Given);
    if (!disc.empty()) {
        if (const std::string problem = discProblem(disc); !problem.empty()) {
            logf("disc", "--disc %s: %s", disc.c_str(), problem.c_str());
            if (!gfxOn) fatal("--disc %s: %s", disc.c_str(), problem.c_str());
            discNote = "The disc image given with --disc (" + disc + ") cannot be used: " + problem;
            disc.clear();
        }
    } else if (const std::string saved = settings::get().discPath; !saved.empty()) {
        if (const std::string problem = discProblem(saved); problem.empty()) {
            disc = saved;
        } else {
            logf("disc", "the disc chosen before, %s: %s", saved.c_str(), problem.c_str());
            discNote = "The disc image chosen before (" + saved + ") cannot be used now: " + problem;
        }
    }
    if (disc.empty() && !s_disc2Given.empty() &&
        discSecondProblem(s_disc2Given).empty())  // (only disc 2 given: disc 1 next to it)
        disc = discFindPartner(s_disc2Given, 0);
    if (disc.empty()) disc = findDisc();
    if (disc.empty())  // (only disc 2 chosen before: disc 1 next to it)
        if (const std::string d2 = settings::get().disc2Path; !d2.empty() && discSecondProblem(d2).empty())
            disc = discFindPartner(d2, 0);
    if (disc.empty() && !gfxOn) fatal("no disc image: pass --disc <your Twin Snakes .iso or .rvz>");
    relaunchForRegion(disc, false);  // (another region's disc - its program, before any window)
    ra::init(disc);  // RetroAchievements: logs in meanwhile, hashes the disc once it is known (if enabled)
    // the window first: its launcher asks for the disc if there is none (and the game boots after it)
    if (gfxOn) {
        if (!gfx::init(argc, argv, disc, discNote) && disc.empty()) fatal("no window, and no disc image to start");
        relaunchForRegion(disc, true);  // (the launcher chose another region's disc)
        ra::setDisc(disc);  // (the launcher's choice)
    } else {
        input::init(false);  // scripted input still works without a renderer
    }
    if (!discOpen(disc)) fatal("cannot open the disc image %s", disc.c_str());
    s_discPaths[0] = disc;
    // MGSTT_CRASH_TEST=host|abort (tests): a crash right here, to see what the log says about one
    if (const char* c = rt::envGet("MGSTT_CRASH_TEST")) {
        if (!strcmp(c, "abort")) abort();
        if (!strcmp(c, "host")) *static_cast<volatile int*>(nullptr) = 1;
    }
    discFindSecond();
    // Disc at start (setting start_disc, GAME > GAMEPLAY; MGSTT_BOOT_DISC2 in tests): disc 2 when its
    // image is found. The game asks for the other disc when it needs it (a save from disc 1, the story
    // moving on) and the drive gets it by itself (hle DVDChangeDiskAsync).
    if (envFlag("MGSTT_BOOT_DISC2") || settings::get().startDisc == 2) {
        if (discInsert(1))
            logf("disc", "starting from disc 2 (%s)",
                 envFlag("MGSTT_BOOT_DISC2") ? "MGSTT_BOOT_DISC2" : "the setting Disc at start");
        else if (envFlag("MGSTT_BOOT_DISC2")) fatal("MGSTT_BOOT_DISC2: no disc 2 image");
        else logf("disc", "Disc at start is disc 2, but no disc 2 image was found: starting from disc 1");
    }
    loadFst();
    Ctx* boot = nullptr;
    threadsInit(boot);
    Ctx& c = *boot;
    const u32 entry = bootDisc();
    if (envFlag("MGSTT_RESTART_TEST")) {  // the save importer's restart, once (the new instance runs on)
        os::setEnv("MGSTT_RESTART_TEST", "");
        restartGame();
    }
    audio::init();
    hwInit();
    c.msr = 0x2032;  // FP, IR, DR, RI; interrupts off until the OS enables them
    // the codes once before the game starts, as a Gecko loader applies them on the console (some
    // change code that runs before the first retrace), and the code they changed checked at once
    mods::codesBoot();
    codepatch::checkNow();
    logf("boot", "%u recompiled functions; jumping to %s", g_funcCount, describeAddr(entry).c_str());
    threadsRun(entry);  // the boot fiber runs the game; this thread only takes save states now
}
