// The game's discs: finding them, telling them apart, the second one, and the program of another region's.
#include "main_internal.h"

namespace rt {
// The two discs: the game starts from disc 1 and asks for disc 2 near the middle of the story
// (and for disc 1 again when a disc-1 save is loaded from disc 2). Both images are found without
// the player: disc 2 is the image next to disc 1 named like it with 2 for 1, else any Twin Snakes
// disc 2 image in that folder; the setting disc2_path wins when it names one.
std::string s_discPaths[2];  // "" until known
int s_discNow = 0;  // the disc in the drive (0 = disc 1)

bool discOpen(const std::string& path) {
    std::string err;
    auto img = disc::open(path, err);
    if (!img) {
        logf("disc", "%s", err.c_str());
        return false;
    }
    logf("disc", "%s image %s (%llu MiB)", img->kind(), path.c_str(), (unsigned long long)(img->size() >> 20));
    const bool ok = img->size() > 0x440;
    std::lock_guard lk(s_imageMutex);
    s_image = std::move(img);
    return ok;
}

bool discRead(u64 off, void* dst, u32 len) {
    std::lock_guard lk(s_imageMutex);
    return s_image && filemods::read(*s_image, s_discNow, off, dst, len);  // (the disc with the file mods' files)
}

// The disc number (0 = disc 1) of a Twin Snakes image (USA, revision 0), or -1 for anything else.
static int imageDiscNumber(const std::string& path) {
    std::string err;
    const auto img = disc::open(path, err);
    u8 hdr[8] = {};
    if (!img || !img->read(0, hdr, sizeof hdr) || memcmp(hdr, MGSTT_GAME_ID, 6) != 0 || hdr[7] != 0 || hdr[6] > 1)
        return -1;
    if (memcmp(hdr, "GGSJA4", 6) == 0) {
        std::string dol;
        if (!disc::readDol(*img, dol, err)) return -1;
        u64 fingerprint = 0xCBF29CE484222325ull;
        for (const char ch : dol) fingerprint = (fingerprint ^ u8(ch)) * 0x100000001B3ull;
        const bool korean = fingerprint == 0x27F71E462A5E1335ull;
#if defined(MGSTT_REGION_KOREAN)
        if (!korean) return -1;
#else
        if (korean) return -1;
#endif
    }
    return hdr[6];
}

// One directory scanner for both automatic disc selection and partner discovery.
bool discImageExtension(const std::filesystem::path& path) {
    auto ext = path.extension().string();
    for (auto& c : ext) c = char(tolower(static_cast<unsigned char>(c)));
    return ext == ".iso" || ext == ".gcm" || ext == ".rvz" || ext == ".wia" || ext == ".gcz";
}

// The other disc of the set: the same name with the disc's digit changed ("(Disc 1)" -> "(Disc 2)",
// "disc1" -> "disc2", ...), else any image in the same folder that is that disc.
std::string discFindPartner(const std::string& path, int want) {
    namespace fs = std::filesystem;
    if (path.empty() || path.rfind("fd:", 0) == 0) return {};  // (other platform: a picked document, no folder)
    const fs::path p = fs::path(std::u8string(path.begin(), path.end()));
    const std::u8string u8name = p.filename().u8string();
    const std::string name(u8name.begin(), u8name.end());
    std::string lower = name;
    for (char& c : lower) c = char(tolower(static_cast<unsigned char>(c)));
    const auto tryPath = [&](const fs::path& cand) -> std::string {
        std::error_code ec;
        if (!fs::is_regular_file(cand, ec)) return {};
        const std::u8string u = cand.u8string();
        const std::string s(u.begin(), u.end());
        return imageDiscNumber(s) == want ? s : std::string();
    };
    for (size_t at = lower.find("disc"); at != std::string::npos; at = lower.find("disc", at + 4)) {
        size_t d = at + 4;
        while (d < name.size() && (name[d] == ' ' || name[d] == '_' || name[d] == '-' || name[d] == '.')) d++;
        if (d >= name.size() || !isdigit(static_cast<unsigned char>(name[d]))) continue;
        std::string other = name;
        other[d] = char('1' + want);
        if (other == name) continue;
        if (std::string s = tryPath(p.parent_path() / fs::path(std::u8string(other.begin(), other.end()))); !s.empty())
            return s;
    }
    return scanDiscDirectory(p.parent_path(), tryPath);
}

int discNumber() { return s_discNow; }
std::string discPath(int number) { return number == 0 || number == 1 ? s_discPaths[number] : std::string(); }

// Disc 2 as the player chose it (the launcher's disc page; setting disc2_path): "" if it is disc 2
std::string discSecondProblem(const std::string& path) {
    if (path.empty()) return "No disc image chosen.";
    const int n = imageDiscNumber(path);
    if (n == 1) return {};
    if (n == 0) return "This is disc 1. Choose disc 2 here.";
    const std::string problem = discProblem(path);
    return problem.empty() ? "Disc 2 is invalid or belongs to a different edition. Choose the matching disc 2 image."
                           : problem;
}
bool discSetSecond(const std::string& path) {
    if (!discSecondProblem(path).empty()) return false;
    s_discPaths[1] = path;
    logf("disc", "disc 2: %s (chosen)", path.c_str());
    return true;
}

// Put disc number (0 = disc 1) in the drive: false if that image is not known or cannot be opened.
bool discInsert(int number) {
    if (number < 0 || number > 1 || s_discPaths[number].empty()) return false;
    if (number == s_discNow) return true;
    if (!discOpen(s_discPaths[number])) return false;
    s_discNow = number;
    loadFst();  // (the debug listing of files: the other disc's)
    u8 hdr[0x60] = {};
    if (discRead(0, hdr, sizeof hdr)) logDiscIdentity(hdr);
    return true;
}

// --disc2 <path>: disc 2 for this start (the launcher's Disc 2), before the one chosen before.
std::string s_disc2Given;

// Disc 2 for this disc 1: the one given with --disc2, else the one the player chose (setting
// disc2_path, any folder), else the image next to disc 1, else one in the usual folders (findDisc).
// *note: why the one given or chosen before is not used.
std::string discFindSecondFor(const std::string& first, std::string* note) {
    if (!s_disc2Given.empty()) {
        const std::string problem = discSecondProblem(s_disc2Given);
        if (problem.empty()) return s_disc2Given;
        if (note) *note = "The disc 2 given with --disc2 (" + s_disc2Given + ") cannot be used: " + problem;
    }
    const std::string& chosen = settings::get().disc2Path;
    if (!chosen.empty()) {
        const std::string problem = discSecondProblem(chosen);
        if (problem.empty()) return chosen;
        if (note && note->empty()) *note = "The disc 2 chosen before (" + chosen + ") cannot be used now: " + problem;
    }
    if (std::string s = discFindPartner(first, 1); !s.empty()) return s;
    return ::findDisc(1);
}

// The discs as given on the command line (MGSTT Launcher passes Disc 1 and Disc 2 as the player
// picked them): an image is taken as the disc it is, so swapped picks, or disc 2 alone, still work.
void sortGivenDiscs(std::string& d1, std::string& d2) {
    const int n1 = d1.empty() ? -2 : imageDiscNumber(d1), n2 = d2.empty() ? -2 : imageDiscNumber(d2);
    if ((n1 == 1 && (n2 == 0 || n2 == -2)) || (n2 == 0 && n1 == -2)) {
        std::swap(d1, d2);
        logf("disc", "the image given as disc %d is disc %d: taken as that disc", n1 == 1 ? 1 : 2, n1 == 1 ? 2 : 1);
    }
}

// At boot: disc 2 (discFindSecondFor), logged.
void discFindSecond() {
    std::string note;
    s_discPaths[1] = discFindSecondFor(s_discPaths[0], &note);
    if (!note.empty()) logf("disc", "%s", note.c_str());
    if (!s_discPaths[1].empty()) logf("disc", "disc 2: %s", s_discPaths[1].c_str());
    else
        logf(
            "disc",
            "disc 2 not found: the game asks for it near the middle of the story (choose it on the launcher's disc page; any folder)");
}

// The config a Twin Snakes image (revision 0) was made for, "" for anything else
static std::string discConfigName(disc::Image& image, const u8* hdr) {
    if (hdr[7] != 0) return {};
    std::string id(reinterpret_cast<const char*>(hdr), 6);
    if (id == "GGSEA4" || id == "GGSPA4") return id;
    if (id != "GGSJA4") return {};
    std::string dol, err;
    if (disc::readDol(image, dol, err)) {
        u64 h = 0xCBF29CE484222325ull;
        for (const char ch : dol) h = (h ^ u8(ch)) * 0x100000001B3ull;
        // The Korean patch (v1.11 and v1.12: the same one) is identified by its main.dol.
        if (h == 0x27F71E462A5E1335ull) return "GGSJA4-KO";
    }
    return id;
}

static std::string discConfigName(const std::string& path) {
    std::string err;
    auto image = disc::open(path, err);
    u8 hdr[8]{};
    return image && image->read(0, hdr, sizeof hdr) ? discConfigName(*image, hdr) : std::string{};
}

// MGSTT_<config>(.exe) next to this program, empty if it is not there
static std::filesystem::path regionProgram(const std::string& config) {
    namespace fs = std::filesystem;
#if defined(__ANDROID__)
    (void)config;  // (the start screen loads the edition the disc needs)
    return {};
#elif !defined(_WIN32)
    std::error_code found;
    for (const char* kind : {"", "_base"})  // (the second: any x86-64 processor's, host_linux.cpp)
        if (const fs::path other = selfPath().parent_path() / ("mgstt_" + config + kind);
            fs::is_regular_file(other, found))
            return other;
    return {};
#else
    wchar_t self[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, self, MAX_PATH)) return {};
    const fs::path p = fs::path(self).parent_path() / fs::path("MGSTT_" + config + ".exe");
    std::error_code ec;
#if defined(MGSTT_UNIFIED_MODULE) && defined(_WIN32)
    // this code is a region module (mgstt_<config>.dll) inside MGSTT.exe: another region's
    // disc starts MGSTT.exe again with that disc, and it loads that region's module (when it is next to it)
    for (const char* kind : {".dll", "_base.dll"})  // (the second: any x86-64 processor's, host.cpp)
        if (fs::is_regular_file(fs::path(self).parent_path() / fs::path("mgstt_" + config + kind), ec))
            return fs::path(self);
    return fs::path();
#endif
    return fs::is_regular_file(p, ec) ? p : fs::path();
#endif
}

static int relaunchDepth() {
    const char* e = rt::envGet("MGSTT_RELAUNCHED");
    return e ? atoi(e) : 0;
}

// The program for this disc when the disc is another region's (*config: that region, even when its
// program is missing); empty when it is this program's region or not Twin Snakes
static std::filesystem::path otherRegionProgram(const std::string& disc, std::string* config = nullptr,
                                                disc::Image* image = nullptr, const u8* hdr = nullptr) {
    if (disc.empty() || disc.rfind("fd:", 0) == 0 || relaunchDepth() >= 2) return {};
    const std::string c = image && hdr ? discConfigName(*image, hdr) : discConfigName(disc);
    if (c.empty() || c == kConfigName) return {};
    if (config) *config = c;
    return regionProgram(c);
}

// A disc of another region: its program runs the game (this process waits for it and ends with its
// exit code). play: straight into the game (this program's launcher already chose the disc).
void relaunchForRegion(const std::string& disc, bool play) {
    std::string config;
    const std::filesystem::path prog = otherRegionProgram(disc, &config);
    if (prog.empty()) {
        if (!config.empty())
            logf("disc", "%s is Twin Snakes %s, but MGSTT_%s is not next to this program: it runs here", disc.c_str(),
                 config.c_str(), config.c_str());
        return;
    }
    const std::u8string u8prog = prog.u8string();
    logf("disc", "%s is Twin Snakes %s: starting %s", disc.c_str(), config.c_str(),
         std::string(u8prog.begin(), u8prog.end()).c_str());
    const std::string depth = std::to_string(relaunchDepth() + 1);
    os::setEnv("MGSTT_RELAUNCHED", depth.c_str());  // (the CRT's and the process's environment: the new program's)
#if defined(__ANDROID__)
    (void)play;
#elif !defined(_WIN32)
    std::vector<std::string> line = s_commandLine;
    line[0] = prog.string();
    line.insert(line.end(), {"--disc", disc});
    if (play) line.push_back("--play");
    std::vector<char*> args;
    args.reserve(line.size() + 1);
    for (std::string& a : line) args.push_back(a.data());
    args.push_back(nullptr);
    rt::logw::handOver();
    cpuspeed::restore(true);
    execv(prog.c_str(), args.data());  // (this process goes on as that edition's program)
    logf("disc", "starting it failed (%s): it runs here", strerror(errno));
    os::setEnv("MGSTT_RELAUNCHED", "");
#else
    const auto quote = [](const std::wstring& s) {
        std::wstring q = L"\"";
        for (size_t i = 0; i < s.size(); i++) {
            size_t bs = 0;
            while (i < s.size() && s[i] == L'\\') i++, bs++;
            if (i == s.size()) {
                q.append(bs * 2, L'\\');
                break;
            }
            if (s[i] == L'"') q.append(bs * 2 + 1, L'\\');
            else q.append(bs, L'\\');
            q += s[i];
        }
        return q + L"\"";
    };
    std::wstring cmd = quote(prog.wstring());
    int n = 0;
    if (LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &n)) {
        for (int i = 1; i < n; i++) cmd += L" " + quote(wargv[i]);
        LocalFree(wargv);
    }
    const std::filesystem::path wdisc(std::u8string(disc.begin(), disc.end()));
    cmd += L" --disc " + quote(wdisc.wstring());
    if (play) cmd += L" --play";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    const HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE),
                 errh = GetStdHandle(STD_ERROR_HANDLE);
    const bool stdio = (out && out != INVALID_HANDLE_VALUE) || (errh && errh != INVALID_HANDLE_VALUE);
    if (stdio) {  // (a log file or pipe this program was given: the new program writes to it)
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = in;
        si.hStdOutput = out;
        si.hStdError = errh;
    }
    // The new program in a job that ends with this process: closed from outside (a launcher, the Task
    // Manager, a test's time limit), this one takes it along instead of leaving the game running.
    // Its own restarts (a reset, back to the launcher) start inside the job: this process waits for
    // the job to be empty, not only for the first program.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(prog.c_str(), cmd.data(), nullptr, nullptr, stdio ? TRUE : FALSE, CREATE_SUSPENDED, nullptr,
                        nullptr, &si, &pi)) {
        logf("disc", "starting it failed (error %lu): it runs here", GetLastError());
        _putenv_s("MGSTT_RELAUNCHED", "");
        if (job) CloseHandle(job);
        return;
    }
    if (job && !AssignProcessToJobObject(job, pi.hProcess)) {  // (already in a job that forbids it: no job)
        CloseHandle(job);
        job = nullptr;
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    int count = 0;  // (this program's window, if its launcher was up: away)
    if (SDL_Window** ws = SDL_GetWindows(&count)) {
        for (int i = 0; i < count; i++) SDL_HideWindow(ws[i]);
        SDL_free(ws);
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    for (;;) {  // (a restart of it still running: wait for that one too)
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION ai{};
        if (!job || !QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &ai, sizeof ai, nullptr) ||
            ai.ActiveProcesses == 0)
            break;
        Sleep(250);
        code = 0;
    }
    quit(int(code));
#endif
}

std::string discProblem(const std::string& path, std::string* what, int* number) {
    if (number) *number = -1;
    if (path.empty()) return "No disc image chosen.";
    std::string err;
    const auto img = disc::open(path, err);
    if (!img) return "Cannot read it as a disc image (.iso, .gcm, .rvz, .wia or .gcz): " + err;
    u8 hdr[0x60] = {};
    if (!img->read(0, hdr, sizeof hdr)) return "Cannot read it: the file is too short or damaged.";
    // (the GameCube disc magic word at 0x1C)
    if (hdr[0x1C] != 0xC2 || hdr[0x1D] != 0x33 || hdr[0x1E] != 0x9F || hdr[0x1F] != 0x3D)
        return "This is not a GameCube disc image.";
    const std::string id(reinterpret_cast<const char*>(hdr), 6);
    std::string name(reinterpret_cast<const char*>(hdr + 0x20),
                     strnlen(reinterpret_cast<const char*>(hdr + 0x20), 0x40));
    while (!name.empty() && (name.back() == ' ' || u8(name.back()) < 0x20)) name.pop_back();
    for (char& ch : name)
        if (u8(ch) < 0x20 || u8(ch) > 0x7E) ch = '?';
    if (what) {
        char size[32];
        snprintf(size, sizeof size, "%.2f GiB", double(img->size()) / double(1ull << 30));
        *what = (name.empty() ? std::string("a disc") : name) + " (" + id +
                (hdr[7] ? ", revision " + std::to_string(hdr[7]) : "") + "), " + img->kind() + " image, " + size;
    }
    const auto checkBootDisc = [&]() -> std::string {
        if (hdr[7] != 0)
            return "This is revision " + std::to_string(hdr[7]) + " of the disc; MGSTT was made from revision 0.";
        if (number && hdr[6] <= 1) *number = hdr[6];
        if (hdr[6] != 0)
            return "This is disc " + std::to_string(hdr[6] + 1) + ". Choose disc 1: the game starts from it.";
        return {};
    };
    if (id == MGSTT_GAME_ID) return checkBootDisc();
    if (id.compare(0, 3, "GGS") == 0) {
        // another region's disc: fine when its program is next to this one (it runs the game)
        std::string config;
        if (!otherRegionProgram(path, &config, img.get(), hdr).empty()) return checkBootDisc();
        if (!config.empty())
            return "This is Twin Snakes for another region (" + config + "), and its program (MGSTT_" + config +
                   ") is not next to this one.";
        return "This is Twin Snakes for another region (" + id + "); this program runs the " +
               std::string(MGSTT_REGION_NAME) + " release (" + MGSTT_GAME_ID + ").";
    }
    return "This is " + (name.empty() ? std::string("another game") : name) + " (" + id + "), not Twin Snakes.";
}


struct DiscFile {
    std::string path;
    u32 off, size;
};
static std::vector<DiscFile> s_files;
static bool s_filesOrdered = false;

static bool orderDiscFiles(std::vector<DiscFile>& files) {
    files.erase(std::remove_if(files.begin(), files.end(), [](const DiscFile& f) { return f.size == 0; }), files.end());
    auto sorted = files;
    std::sort(sorted.begin(), sorted.end(), [](const DiscFile& a, const DiscFile& b) { return a.off < b.off; });
    for (size_t i = 1; i < sorted.size(); ++i) {
        const auto& prev = sorted[i - 1];
        if (u64(prev.off) + prev.size > sorted[i].off) return false;
    }
    files.swap(sorted);
    return true;
}

static const DiscFile* lookupDiscFile(const std::vector<DiscFile>& files, bool ordered, u64 off) {
    if (!ordered) {
        // stage.dat's length grows over all the files after it, to the packs past the disc's end (file_mods_build.cpp): of
        // those that hold the place, the one that starts last is the file
        const DiscFile* at = nullptr;
        for (const auto& f : files)
            if (off >= f.off && off - f.off < f.size && (!at || f.off > at->off)) at = &f;
        return at;
    }
    auto it = std::upper_bound(files.begin(), files.end(), off, [](u64 pos, const DiscFile& f) { return pos < f.off; });
    if (it == files.begin()) return nullptr;
    --it;
    return off - it->off < it->size ? &*it : nullptr;
}

// The debug file index is optional; reject malformed tables without affecting the drive.
static constexpr u32 kFstLimit = 32u << 20;

static bool parseFst(const std::vector<u8>& fst, std::vector<DiscFile>& files) {
    files.clear();
    constexpr u32 stride = 12;
    if (fst.size() < stride || fst[0] != 1) return false;
    const u32 count = be32(fst.data() + 8);
    if (!count || count > fst.size() / stride) return false;
    const size_t tableSize = size_t(count) * stride;
    const char* names = reinterpret_cast<const char*>(fst.data() + tableSize);
    const size_t namesSize = fst.size() - tableSize;
    struct Directory {
        u32 end;
        size_t prefix;
    };
    std::vector<Directory> dirs{{count, 0}};
    std::vector<DiscFile> index;
    index.reserve(std::min<size_t>(count, 65536));
    std::string path;
    size_t pathBudget = 64u << 20;
    for (u32 i = 1; i < count; ++i) {
        while (dirs.size() > 1 && i >= dirs.back().end) {
            path.resize(dirs.back().prefix);
            dirs.pop_back();
        }
        const u8* e = fst.data() + size_t(i) * stride;
        const u32 nameOff = be32(e) & 0xffffffu;
        if (nameOff >= namesSize || e[0] > 1) return false;
        const char* name = names + nameOff;
        const auto* end = static_cast<const char*>(memchr(name, 0, namesSize - nameOff));
        if (!end || end == name) return false;
        const size_t prefix = path.size(), length = size_t(end - name);
        if (prefix + length >= 4096) return false;
        path.append(name, length);
        const u32 off = be32(e + 4), size = be32(e + 8);
        if (e[0]) {
            if (size <= i || size > dirs.back().end) return false;
            path += '/';
            dirs.push_back({size, prefix});
        } else {
            if (path.size() > pathBudget) return false;
            pathBudget -= path.size();
            index.push_back({path, off, size});
            path.resize(prefix);
        }
    }
    files = std::move(index);
    return true;
}

void loadFst() {
    s_files.clear();
    s_filesOrdered = false;
    u8 hdr[0x440];
    if (!discRead(0, hdr, sizeof hdr)) return;
    const u32 off = be32(hdr + 0x424), size = be32(hdr + 0x428);
    if (size < 12 || size > kFstLimit) {
        logf("disc", "debug file index skipped: invalid FST size %u", size);
        return;
    }
    std::vector<u8> fst(size);
    if (!discRead(off, fst.data(), size) || !parseFst(fst, s_files)) {
        logf("disc", "debug file index skipped: unreadable or malformed FST");
        return;
    }
    for (auto& f : s_files) f.size = filemods::fileLength(s_discNow, f.path, f.size);
    s_filesOrdered = orderDiscFiles(s_files);
}

bool discReadDolData(std::string& out, std::string& err) {
    if (!s_image) {
        err = "no disc";
        return false;
    }
    if (filemods::mainDol(out)) return true;  // (a mod's main.dol, as bootDisc loaded it)
    return disc::readDol(*s_image, out, err);
}
bool discReadFileData(const std::string& path, std::string& out, std::string& err) {
    if (!s_image) {
        err = "no disc";
        return false;
    }
    if (filemods::replacement(s_discNow, path, out)) return true;  // (the game loads a mod's file)
    return disc::readFile(*s_image, path, out, err);
}

std::string discFileAt(u64 off) {
    if (std::string f = filemods::voiceFileAt(s_discNow, off); !f.empty()) return f;  // (the PSX voices' places)
    const auto* file = lookupDiscFile(s_files, s_filesOrdered, off);
    if (!file) return {};
    char suffix[32];
    snprintf(suffix, sizeof suffix, "+0x%llX", (unsigned long long)(off - file->off));
    return file->path + suffix;
}

}  // namespace rt
