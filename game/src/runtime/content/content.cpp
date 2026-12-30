#include "content.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include "../../common/disc_image.h"
#include "../file_mods.h"
#include "../game_id.h"
#include "../http.h"
#include "../mods.h"
#include "../runtime.h"
#include "json.h"
#include "pack_streams.h"
#include "sha256.h"
#include "vcdiff.h"

namespace rt::content {
namespace {

namespace fs = std::filesystem;

// The list this version was made with, and its checksum: no other is taken, as in the launcher. All three are game/content.json's,
// the file the Windows launcher and installer have in their packages (CMakeLists.txt)
const char* const kServer = MGSTT_CONTENT_URL;
const char* const kList = MGSTT_CONTENT_LIST;
const char* const kListSha = MGSTT_CONTENT_SHA256;

struct Part {
    std::string file, sha;
    uint64_t bytes = 0;
};
struct Expected {
    uint64_t bytes = 0;
    std::string sha;
};
struct Pack {
    std::string name, codec;
    std::vector<Part> parts;
    std::unordered_map<std::string, Expected> files;
    uint64_t unpacked = 0;
};
struct Patch {
    std::string path, sha, base, patch;
    uint64_t bytes = 0;
    int disc = 0;
};
// What the player chooses, and the server's packs it is made of. Not here: the 3D case (a web page, Windows' WebView).
struct Choice {
    const char* id;
    std::vector<std::string> packs;
    bool patches;  // the mods made from the player's disc files
};

const char* region() {
#if defined(MGSTT_REGION_KOREAN)
    return "KO";
#else
    return MGSTT_GAME_ID[3] == 'E' ? "USA" : MGSTT_GAME_ID[3] == 'P' ? "PAL" : "JAP";
#endif
}

const std::vector<Choice>& choices() {
    static const std::string cam = std::string("patch-cam-") + region(), pt = std::string("patch-pt-") + region();
    static const std::vector<Choice> list = {
        {"textures", {"hd"}, false},
        {"mods",
         {"rc1-base", "rc1-ps1", "rc1-roupas", "rc1-videos", "vr24-scenes-1998", "vr24-vr-missions", cam, pt},
         true},
        // (the soundtrack in two: the pieces of each disc, and the ones of both, which came in 2.1.15; the PlayStation's
        // voices and its effects each in a pack: the effects are small, and what changes)
        {"audio",
         {"vr24-soundtrack", "vr24-ps1-voices-2116-r3", "vr24-ps1-effects-2116-r3", "vr24-voice-es",
          "classic-ost-v14-shared-2115-r1"},
         false},
        {"faces", {"codec-hd"}, false},
        {"art", {"arte"}, false}};
    return list;
}

std::mutex s_mutex;
Progress s_progress;
std::map<std::string, Pack> s_packs;
std::unordered_set<std::string> s_kept;  // the packs that are here already, of an item that has something newer
std::vector<Patch> s_patches;
std::map<std::string, bool> s_chosen;
std::atomic<bool> s_busy{false}, s_stop{false};
std::string s_discs[2];  // (start)

fs::path u8p(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string str(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}
fs::path user() { return u8p(mods::userDir()); }
fs::path records() { return user() / "content"; }
fs::path downloads() { return records() / "download"; }

std::string server() {
    const char* other = rt::envGet("MGSTT_ART_URL");
    return other && *other ? other : kServer;
}

// where a pack's file goes, by the folder the server names
fs::path destination(const std::string& path) {
    const auto under = [&](const char* folder) { return path.rfind(folder, 0) == 0; };
    const auto rest = [&](size_t n) { return u8p(path.substr(n)); };
    if (under("mods/")) return u8p(filemods::modsDir()) / rest(5);
    if (under("textures/")) return u8p(mods::texturesDir()) / rest(9);
    if (under("texmods/")) {
        const char* given = rt::envGet("MGSTT_TEXMODS_DIR");
        return (given && *given ? u8p(given) : user() / "texmods") / rest(8);
    }
    if (under("arte/")) return user() / "arte" / rest(5);
    if (under("Config/")) return user() / "Config" / rest(7);
    return {};
}

// a placed file as the records have it: from the user folder, with "/" on every system
std::string inRecord(const fs::path& to) {
    const std::u8string s = to.lexically_relative(user()).generic_u8string();
    return std::string(s.begin(), s.end());
}

std::string version(const Choice& c) {  // (the parts' checksums: a new pack is a new version)
    std::string v;
    for (const auto& name : c.packs)
        if (const auto it = s_packs.find(name); it != s_packs.end())
            for (const auto& p : it->second.parts) v += p.sha.substr(0, 16);
    return v;
}

std::string recorded(const std::string& id) {
    std::ifstream in(records() / (id + ".txt"));
    std::string first;
    std::getline(in, first);
    return first;
}

// A pack the item's last version brought and this one still has, with each of its files there. One with patches has none of
// its own: what they make is made again.
bool stillHere(const std::string& had, const Pack& pack) {
    constexpr size_t kEach = 16;  // (version: so much of each part's checksum)
    for (const auto& p : pack.parts) {
        size_t at = 0;
        while (at < had.size() && had.compare(at, kEach, p.sha, 0, kEach) != 0) at += kEach;
        if (at >= had.size()) return false;
    }
    std::error_code ec;
    for (const auto& [path, f] : pack.files)
        if (fs::file_size(destination(path), ec) != f.bytes || ec) return false;
    return !pack.files.empty();
}
// (with s_mutex held) looked at when the list comes and when something changed, not at every picture of the page
void lookAtWhatIsHere() {
    s_kept.clear();
    for (const auto& c : choices()) {
        const std::string had = recorded(c.id);
        for (const auto& name : c.packs)
            if (const auto it = s_packs.find(name); it != s_packs.end() && stillHere(had, it->second))
                s_kept.insert(name);
    }
}

void setProgress(State state, const std::string& doing = {}, const std::string& why = {}) {
    std::lock_guard lock(s_mutex);
    s_progress.state = state;
    s_progress.doing = doing;
    if (!why.empty() || state != State::Failed) s_progress.why = why;
}
void add(int64_t bytes) {
    std::lock_guard lock(s_mutex);
    s_progress.done = uint64_t(std::max<int64_t>(0, int64_t(s_progress.done) + bytes));
}

std::string shaOf(const fs::path& p) {
    Sha256 sha;
    std::ifstream in(p, std::ios::binary);
    std::vector<char> b(size_t(1) << 20);
    while (in.read(b.data(), std::streamsize(b.size())) || in.gcount() > 0) sha.add(b.data(), size_t(in.gcount()));
    return sha.hex();
}

bool placeFile(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::remove(to, ec);
    fs::rename(from, to, ec);
    return !ec;
}

// --- the list ---------------------------------------------------------------------------------------------------

bool readList(std::string& why) {
    logf("content", "the list of this version: %s, %s", kList,
         kListSha);  // (whole in the program: pack.py looks for it)
    http::Request rq;
    rq.url = server() + "/" + kList;
    rq.userAgent = "MGSTT";
    rq.timeoutSeconds = 60;
    const http::Response res = http::fetch(rq);
    Json list;
    if (!res.ok || res.status != 200) {
        why = "The list of downloads could not be read: check the internet connection.";
        return false;
    }
    Sha256 sha;
    sha.add(res.body.data(), res.body.size());
    if (sha.hex() != kListSha || !Json::parse(res.body, list) || list["packs"].kind != Json::List) {
        why = "The server's list of downloads is damaged.";
        return false;
    }
    std::map<std::string, Pack> packs;
    for (const Json& p : list["packs"].list) {
        Pack pack;
        pack.name = p["name"].text;
        pack.codec = p["codec"].text.empty() ? "zstd" : p["codec"].text;
        pack.unpacked = p["unpacked"].size();
        for (const Json& part : p["parts"].list)
            pack.parts.push_back({part["file"].text, part["sha256"].text, part["bytes"].size()});
        for (const Json& f : p["files"].list) pack.files[f["path"].text] = {f["bytes"].size(), f["sha256"].text};
        packs[pack.name] = std::move(pack);
    }
    std::vector<Patch> patches;
    for (const Json& e : list["patches"].list)
        for (const Json& from : e["from"].list)
            if (from["region"].text == region())
                patches.push_back({e["path"].text, e["sha256"].text, from["base"].text, from["patch"].text,
                                   e["bytes"].size(), int(from["disc"].number)});
    std::lock_guard lock(s_mutex);
    s_packs = std::move(packs);
    s_patches = std::move(patches);
    for (const auto& c : choices())
        if (!s_chosen.count(c.id)) s_chosen[c.id] = true;  // (as the Windows installer: everything, unless unticked)
    lookAtWhatIsHere();
    return true;
}

// --- the work -----------------------------------------------------------------------------------------------------

// one part: kept from before, else downloaded (on from where a stopped download ended), and checked
bool fetchPart(const Part& part, std::string& why) {
    const fs::path to = downloads() / u8p(part.file), partial = fs::path(to) += ".baixando";
    std::error_code ec;
    if (fs::file_size(to, ec) == part.bytes && !ec && shaOf(to) == part.sha) return add(int64_t(part.bytes)), true;
    for (int attempt = 0; attempt < 6 && !s_stop; attempt++) {
        uint64_t have = fs::exists(partial, ec) ? fs::file_size(partial, ec) : 0;
        if (have > part.bytes) fs::remove(partial, ec), have = 0;
        add(int64_t(have));
        uint64_t counted = have;
        if (have < part.bytes) {
            FILE* f = fopen(str(partial).c_str(), have ? "ab" : "wb");
            if (!f) {
                why = "Cannot write the download.";
                return false;
            }
            http::Request rq;
            rq.url = server() + "/" + part.file;
            rq.userAgent = "MGSTT";
            rq.timeoutSeconds = 0;
            rq.file = f;
            if (have) rq.headers.push_back("Range: bytes=" + std::to_string(have) + "-");
            uint64_t last = 0;
            rq.progress = [&](uint64_t got, uint64_t) {
                add(int64_t(got - last));
                counted += got - last;
                last = got;
                return !s_stop;
            };
            const http::Response res = http::fetch(rq);
            fclose(f);
            if (have && res.status == 200) fs::remove(partial, ec);  // (the server sent it all again: it was appended)
        }
        if (fs::file_size(partial, ec) == part.bytes && !ec && shaOf(partial) == part.sha && placeFile(partial, to))
            return true;
        add(-int64_t(counted));
        if (fs::file_size(partial, ec) >= part.bytes) fs::remove(partial, ec);  // (whole but wrong: from the start)
        logf("content", "download of %s stopped (try %d)", part.file.c_str(), attempt + 1);
        for (int i = 0; i < 20 * (attempt + 1) && !s_stop; i++) SDL_Delay(100);
    }
    why = s_stop ? "Stopped." : "A download failed: check the internet connection and try again.";
    if (!s_stop) logf("content", "download of %s failed", part.file.c_str());
    return false;
}

// a pack that is here already: every file read, as a size says little of what is in it
bool whole(const Pack& pack, std::vector<std::string>& placed) {
    std::vector<std::string> files;
    uint64_t read = 0;
    for (const auto& [path, f] : pack.files) {
        const fs::path at = destination(path);
        if (s_stop) return false;
        if (shaOf(at) != f.sha) {
            logf("content", "pack %s: %s is not as it came: the pack is fetched again", pack.name.c_str(),
                 path.c_str());
            add(-int64_t(read));
            return false;
        }
        files.push_back(inRecord(at));
        add(int64_t(f.bytes));
        read += f.bytes;
    }
    placed.insert(placed.end(), files.begin(), files.end());
    return true;
}

bool unpack(const Pack& pack, const fs::path& patchFolder, std::vector<std::string>& placed, std::string& why) {
    std::vector<fs::path> parts;
    parts.reserve(pack.parts.size());
    for (const auto& p : pack.parts) parts.push_back(downloads() / u8p(p.file));
    PackReader reader(openParts(parts, pack.codec, downloads()));
    if (!reader.begin()) {
        why = "A downloaded pack is damaged: try again.";
        logf("content", "pack %s: not a pack", pack.name.c_str());
        return false;
    }
    std::vector<char> buffer(size_t(1) << 20);
    std::string path;
    uint64_t size = 0;
    size_t count = 0;
    std::error_code ec;
    while (!s_stop && reader.next(path, size)) {
        const bool patch = path.rfind("patch/", 0) == 0;
        const auto expected = pack.files.find(path);
        const fs::path to = patch ? patchFolder / u8p(path.substr(6)) : destination(path);
        if (to.empty() || (!patch && (expected == pack.files.end() || expected->second.bytes != size))) {
            why = "A downloaded pack is damaged: try again.";
            logf("content", "pack %s: %s is not in its list", pack.name.c_str(), path.c_str());
            return false;
        }
        fs::create_directories(to.parent_path(), ec);
        const fs::path partial = fs::path(to) += ".part";
        Sha256 sha;
        {
            std::ofstream out(partial, std::ios::binary | std::ios::trunc);
            for (uint64_t left = size; left;) {
                const size_t n = size_t(std::min<uint64_t>(left, buffer.size()));
                if (!reader.data(buffer.data(), n)) {
                    why = "A downloaded pack is damaged: try again.";
                    logf("content", "pack %s: cut short in %s", pack.name.c_str(), path.c_str());
                    return false;
                }
                sha.add(buffer.data(), n);
                out.write(buffer.data(), std::streamsize(n));
                left -= n;
                add(int64_t(n));
            }
            if (!out) {
                why = "A file could not be written: is the storage full?";
                logf("content", "cannot write %s", str(to).c_str());
                return false;
            }
        }
        if ((!patch && sha.hex() != expected->second.sha) || !placeFile(partial, to)) {
            fs::remove(partial, ec);
            why = "A downloaded pack is damaged: try again.";
            logf("content", "pack %s: %s does not check out", pack.name.c_str(), path.c_str());
            return false;
        }
        if (!patch) placed.push_back(inRecord(to)), count++;
    }
    if (s_stop) return why = "Stopped.", false;
    if (reader.damaged() || count != pack.files.size()) {
        why = "A downloaded pack is damaged: try again.";
        logf("content", "pack %s: incomplete", pack.name.c_str());
        return false;
    }
    return true;
}

// the mods made from the player's own disc files and the patches
bool makeFromDiscs(const fs::path& patchFolder, std::vector<std::string>& placed, std::string& why) {
    std::unique_ptr<disc::Image> images[2];
    std::error_code ec;
    for (const Patch& p : s_patches) {
        if (s_stop) return why = "Stopped.", false;
        const int n = std::clamp(p.disc, 1, 2) - 1;
        if (!images[n]) {
            const std::string path = s_discs[n].empty() ? discPath(n) : s_discs[n];
            std::string error;
            if (!path.empty()) images[n] = disc::open(path, error);
            if (!images[n]) {
                why = n ? "Disc 2 is needed to make the mods: choose it on the GAME DISCS page."
                        : "Disc 1 could not be read.";
                return false;
            }
        }
        uint64_t at = 0, size = 0;
        std::string error, program;
        const bool dol = p.base == "main.dol";  // (the disc's program: not in its file table)
        if (dol ? !disc::readDol(*images[n], program, error) : !disc::findFile(*images[n], p.base, at, size, error)) {
            why = "Your disc is not the one these mods are made from: is the image a full, unchanged dump?";
            logf("content", "%s not on disc %d", p.base.c_str(), n + 1);
            return false;
        }
        const fs::path patchFile = patchFolder / u8p(p.patch.rfind("patch/", 0) == 0 ? p.patch.substr(6) : p.patch);
        const fs::path to = destination(p.path), partial = fs::path(to) += ".part";
        FILE* patch = fopen(str(patchFile).c_str(), "rb");
        if (!patch || to.empty()) {
            if (patch) fclose(patch);
            why = "A downloaded pack is damaged: try again.";
            logf("content", "patch %s missing", p.patch.c_str());
            return false;
        }
        if (dol) size = program.size();
        fs::create_directories(to.parent_path(), ec);
        Sha256 sha;
        uint64_t written = 0;
        bool ok = false;
        {
            std::ofstream out(partial, std::ios::binary | std::ios::trunc);
            disc::Image& image = *images[n];
            ok = applyPatch(
                [&](uint64_t offset, void* into, size_t bytes) {
                    if (!dol) return image.read(at + offset, into, uint32_t(bytes));
                    if (offset > program.size() || bytes > program.size() - offset) return false;
                    return memcpy(into, program.data() + offset, bytes), true;
                },
                size, patch, fs::file_size(patchFile, ec),
                [&](const uint8_t* data, size_t bytes) {
                    sha.add(data, bytes);
                    out.write(reinterpret_cast<const char*>(data), std::streamsize(bytes));
                    written += bytes;
                    add(int64_t(bytes));
                    return !s_stop && bool(out);
                },
                why);
        }
        fclose(patch);
        if (!ok || written != p.bytes || sha.hex() != p.sha || !placeFile(partial, to)) {
            fs::remove(partial, ec);
            if (s_stop) why = "Stopped.";
            else {
                logf("content", "%s from disc %d: %s", p.path.c_str(), n + 1, ok ? "does not check out" : why.c_str());
                why = "Your disc is not the one these mods are made from: is the image a full, unchanged dump?";
            }
            return false;
        }
        placed.push_back(inRecord(to));
    }
    return true;
}

// files an item put in place (its record, or what it no longer has), and the folders they leave empty
void drop(const std::vector<std::string>& files) {
    std::error_code ec;
    for (const auto& file : files) {
        if (!safeRelative(file) || !fs::remove(user() / u8p(file), ec)) continue;
        for (fs::path folder = u8p(file).parent_path(); folder.has_parent_path(); folder = folder.parent_path())
            if (!fs::remove(user() / folder, ec)) break;  // (one that still has something stays)
    }
}

std::vector<std::string> placedBefore(const std::string& id) {
    std::vector<std::string> files;
    std::ifstream in(records() / (id + ".txt"));
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line)) {
#if defined(_WIN32)
        std::replace(line.begin(), line.end(), '\\', '/');  // (as Windows' records had them before 2.1.13)
#endif
        files.push_back(line);
    }
    return files;
}

// what the item's last version put in place and the packs no longer have: a renamed mod would stay next to its new self
std::vector<std::string> outOfDate(const Choice& c, const std::vector<std::string>& placed) {
    std::unordered_set<std::string> now(placed.begin(), placed.end());
    for (const auto& [name, pack] : s_packs)  // (a file that is another item's now stays)
        for (const auto& [path, expected] : pack.files) now.insert(inRecord(destination(path)));
    for (const auto& p : s_patches) now.insert(inRecord(destination(p.path)));
    std::vector<std::string> old;
    for (auto& file : placedBefore(c.id))
        if (!now.count(file)) old.push_back(std::move(file));
    return old;
}

bool install(const Choice& c, std::string& why) {
    const fs::path patchFolder = downloads() / "patches";
    std::error_code ec;
    std::vector<std::string> placed;
    for (const auto& name : c.packs) {
        const auto it = s_packs.find(name);
        if (it == s_packs.end()) {
            why = "The server's list of downloads is damaged.";
            logf("content", "the server does not list %s", name.c_str());
            return false;
        }
        setProgress(State::Working, c.id);
        if (s_kept.count(name)) {
            if (whole(it->second, placed)) continue;
            if (s_stop) return why = "Stopped.", false;
            std::lock_guard lock(s_mutex);
            for (const auto& part : it->second.parts) s_progress.total += part.bytes;
        }
        for (const auto& part : it->second.parts)
            if (!fetchPart(part, why)) return false;
        if (!unpack(it->second, patchFolder, placed, why)) return false;
    }
    if (c.patches && !makeFromDiscs(patchFolder, placed, why)) return false;
    fs::remove_all(patchFolder, ec);
    for (const auto& name : c.packs)  // (kept until the whole item is in: a failure later does not download them again)
        for (const auto& part : s_packs.at(name).parts) fs::remove(downloads() / u8p(part.file), ec);
    drop(outOfDate(c, placed));
    std::ofstream record(records() / (std::string(c.id) + ".txt"), std::ios::trunc);
    record << version(c) << '\n';
    for (const auto& p : placed) record << p << '\n';
    return bool(record);
}

uint64_t roomOf(const Choice& c, bool more = false) {  // more: without what is here already
    uint64_t room = 0;
    for (const auto& name : c.packs)
        if (const auto it = s_packs.find(name); it != s_packs.end() && !(more && s_kept.count(name)))
            room += it->second.unpacked;
    if (c.patches)
        for (const auto& p : s_patches) room += p.bytes;
    return room;
}

uint64_t downloadOf(const Choice& c) {
    uint64_t bytes = 0;
    std::error_code ec;
    for (const auto& name : c.packs)
        if (const auto it = s_packs.find(name); it != s_packs.end() && !s_kept.count(name))
            for (const auto& p : it->second.parts)
                if (fs::file_size(downloads() / u8p(p.file), ec) != p.bytes || ec) bytes += p.bytes;
    return bytes;
}

void work() {
    std::vector<const Choice*> todo;
    uint64_t total = 0, need = 0;
    {
        std::lock_guard lock(s_mutex);
        for (const auto& c : choices())
            if (s_chosen[c.id] && recorded(c.id) != version(c)) {
                todo.push_back(&c);
                need += downloadOf(c) + roomOf(c, true);
                for (const auto& name : c.packs)
                    if (const auto it = s_packs.find(name); it != s_packs.end() && !s_kept.count(name))
                        for (const auto& p : it->second.parts) total += p.bytes;
                total += roomOf(c);
            }
        s_progress.done = 0;
        s_progress.total = total;
    }
    std::error_code ec;
    fs::create_directories(downloads(), ec);
    std::string why;
    if (need > freeRoom()) {
        why = "Not enough free room on the disk for what is ticked.";
        logf("content", "%.1f GB needed, %.1f GB free", double(need) / 1e9, double(freeRoom()) / 1e9);
    }
    for (const Choice* c : todo) {
        if (!why.empty()) break;
        logf("content", "installing %s", c->id);
        if (install(*c, why)) {
            logf("content", "%s in place", c->id);
            std::lock_guard lock(s_mutex);
            s_progress.changed = true;
        }
    }
    {
        std::lock_guard lock(s_mutex);
        lookAtWhatIsHere();
    }
    if (why.empty()) {
        fs::remove_all(downloads(), ec);
        setProgress(State::Done);
    } else {
        logf("content", "stopped: %s", why.c_str());
        setProgress(State::Failed, {}, why);
    }
    s_stop = false;
    s_busy = false;
}

}  // namespace

bool here() {
#if defined(_WIN32)
    // the Windows installer puts it in place (installation.json next to bin\); a copy without it (the RecompLauncher's
    // zip, a portable folder) gets the page as on Linux, or it would never get the mods, translations and HD textures
    static const bool portable = [] {
        const char* b = SDL_GetBasePath();
        if (!b) return false;
        std::error_code ec;
        return !fs::exists((u8p(b) / ".." / "installation.json").lexically_normal(), ec);
    }();
    return portable;
#else
    return true;
#endif
}

void list() {
    if (s_busy.exchange(true)) return;
    setProgress(State::Listing);
    std::thread([] {
        std::string why;
        if (readList(why)) setProgress(State::Ready);
        else setProgress(State::Failed, {}, why);
        s_busy = false;
    }).detach();
}

std::vector<Item> items() {
    std::lock_guard lock(s_mutex);
    std::vector<Item> out;
    if (s_packs.empty()) return out;
    for (const auto& c : choices()) {
        Item i;
        i.id = c.id;
        const std::string have = recorded(c.id), now = version(c);
        i.installed = !have.empty() && have == now;
        i.outdated = !have.empty() && have != now;
        i.chosen = s_chosen[c.id];
        i.download = downloadOf(c);
        i.room = roomOf(c);
        i.more = roomOf(c, true);
        out.push_back(i);
    }
    return out;
}

void choose(const std::string& id, bool chosen) {
    std::lock_guard lock(s_mutex);
    s_chosen[id] = chosen;
}

uint64_t freeRoom() {
    std::error_code ec;
    const auto space = fs::space(user(), ec);
    return ec ? 0 : space.available;
}

void start(const std::string& disc1, const std::string& disc2) {
    if (s_busy.exchange(true)) return;
    s_discs[0] = disc1;
    s_discs[1] = disc2;
    s_stop = false;
    setProgress(State::Working);
    std::thread(work).detach();
}

void cancel() { s_stop = true; }

void remove(const std::string& id) {
    if (s_busy) return;
    std::unordered_set<std::string>
        others;  // (the packs were dealt out anew in 2.1.13: an old record may list a file of these)
    for (const auto& c : choices())
        if (c.id != id)
            for (auto& file : placedBefore(c.id)) others.insert(std::move(file));
    std::vector<std::string> files = placedBefore(id);
    std::erase_if(files, [&](const std::string& file) { return others.count(file) > 0; });
    drop(files);
    std::error_code ec;
    fs::remove(records() / (id + ".txt"), ec);
    logf("content", "%s removed", id.c_str());
    std::lock_guard lock(s_mutex);
    s_progress.changed = true;
    lookAtWhatIsHere();
}

Progress progress() {
    std::lock_guard lock(s_mutex);
    return s_progress;
}

bool anyInstalled() {
    std::error_code ec;
    for (const auto& c : choices())
        if (fs::exists(records() / (std::string(c.id) + ".txt"), ec)) return true;
    return false;
}

void init() {
    if (!here() || rt::envGet("SDL_GAMECONTROLLERCONFIG_FILE")) return;
    const fs::path mappings = user() / "Config" / "gamecontrollerdb.saved.txt";
    std::error_code ec;
    if (fs::exists(mappings, ec)) SDL_SetHint(SDL_HINT_GAMECONTROLLERCONFIG_FILE, str(mappings).c_str());
}

}  // namespace rt::content
