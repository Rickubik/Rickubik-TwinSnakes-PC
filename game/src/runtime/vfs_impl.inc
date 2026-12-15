// vfs.h's implementation, compiled inside mods.cpp (the build links the base's object list:
// a new .cpp would need a new link). See vfs.h and rkpak_core.h.
#include "rkpak_core.h"
#include "vfs.h"

#include <map>
#include <mutex>
#include <unordered_map>

namespace rt::vfs {
namespace {

// The resource packages' master key is a private build input (CMake MGSTT_RKPAK_KEY_DIR, the folder
// with rkpak_key.inc: kRkA and kRkB, XORed together at run time). Without it the build still runs
// everything from loose files; packages then fail their index check and are skipped.
#if __has_include("rkpak_key.inc")
#include "rkpak_key.inc"
#else
static const unsigned char kRkA[32] = {};
static const unsigned char kRkB[32] = {};
#endif

using Handle = HANDLE;
const Handle kNoHandle = INVALID_HANDLE_VALUE;
Handle openRead(const fs::path& p) {
    return CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
}
void closeHandle(Handle h) {
    if (h != kNoHandle) CloseHandle(h);
}
// positional read on an overlapped handle (each thread its own event): true when all n bytes came
bool pread(Handle h, uint64_t at, void* dst, size_t n) {
    thread_local HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    auto* p = static_cast<uint8_t*>(dst);
    while (n) {
        const DWORD want = n > (1u << 30) ? (1u << 30) : DWORD(n);
        OVERLAPPED o{};
        o.Offset = DWORD(at), o.OffsetHigh = DWORD(at >> 32), o.hEvent = ev;
        ResetEvent(ev);
        DWORD got = 0;
        if (!ReadFile(h, p, want, &got, &o)) {
            if (GetLastError() != ERROR_IO_PENDING || !GetOverlappedResult(h, &o, &got, TRUE)) return false;
        }
        if (!got) return false;
        p += got, at += got, n -= got;
    }
    return true;
}

struct Pack {
    fs::path file, dir;
    Handle h = kNoHandle;
    uint8_t salt[16]{};
    rkpak::Key key{};
    struct E {
        uint64_t off = 0, size = 0;
        std::string rel;
    };
    std::vector<E> entries;
    ~Pack() { closeHandle(h); }
};

struct Loc {
    uint32_t pack = 0, entry = 0;
};

std::vector<std::unique_ptr<Pack>> s_packs;
std::unordered_map<std::string, Loc> s_files;                      // normalized (lower-case) path -> entry
std::unordered_map<std::string, std::map<std::string, Child>> s_dirs;  // normalized folder -> its children by lower name
std::once_flag s_once;
std::string s_note = "no packages";

std::string lowerAscii(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}
fs::path fromU8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string toU8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}
std::string norm(const fs::path& p) {
    std::error_code ec;
    fs::path a = p.is_absolute() ? p : fs::absolute(p, ec);
    std::string s = toU8(a.lexically_normal());
    while (s.size() > 3 && s.back() == '/') s.pop_back();
    return lowerAscii(s);
}

void masterKey(uint8_t out[32]) {
    volatile const unsigned char* a = kRkA;
    volatile const unsigned char* b = kRkB;
    for (int i = 0; i < 32; i++) out[i] = uint8_t(a[i] ^ b[i]);
}

bool mountOne(const fs::path& file, std::string& why) {
    auto pk = std::make_unique<Pack>();
    pk->file = file;
    pk->dir = file.parent_path();
    pk->h = openRead(file);
    if (pk->h == kNoHandle) return why = "cannot open", false;
    uint8_t hd[rkpak::kHeaderSize];
    if (!pread(pk->h, 0, hd, sizeof hd) || memcmp(hd, "RKPK", 4) || rkpak::le32(hd + 4) != rkpak::kVersion)
        return why = "not a package", false;
    const uint32_t count = rkpak::le32(hd + 8);
    const uint64_t indexOff = rkpak::le64(hd + 16), indexSize = rkpak::le64(hd + 24);
    memcpy(pk->salt, hd + 32, 16);
    const uint32_t check = rkpak::le32(hd + 48);
    if (indexSize > (256u << 20)) return why = "index too big", false;
    std::vector<uint8_t> idx(static_cast<size_t>(indexSize));
    if (!pread(pk->h, indexOff, idx.data(), idx.size())) return why = "short index", false;
    uint8_t mk[32];
    masterKey(mk);
    pk->key = rkpak::packKey(mk, pk->salt);
    memset(mk, 0, sizeof mk);
    rkpak::crypt(pk->key, pk->salt, rkpak::kIndexNonce, 0, idx.data(), idx.size());
    if (rkpak::fnv1a(idx.data(), idx.size()) != check) return why = "index does not open (another key?)", false;
    size_t at = 0;
    pk->entries.reserve(count);
    for (uint32_t i = 0; i < count; i++) {
        if (at + 18 > idx.size()) return why = "index cut short", false;
        Pack::E e;
        e.off = rkpak::le64(&idx[at]), e.size = rkpak::le64(&idx[at + 8]);
        const size_t n = size_t(idx[at + 16]) | size_t(idx[at + 17]) << 8;
        at += 18;
        if (at + n > idx.size()) return why = "index cut short", false;
        e.rel.assign(reinterpret_cast<const char*>(&idx[at]), n);
        at += n;
        pk->entries.push_back(std::move(e));
    }
    const uint32_t packNo = uint32_t(s_packs.size());
    const std::string base = norm(pk->dir);
    for (uint32_t i = 0; i < pk->entries.size(); i++) {
        const Pack::E& e = pk->entries[i];
        const std::string key = base + "/" + lowerAscii(e.rel);
        if (!s_files.emplace(key, Loc{packNo, i}).second) continue;  // (an earlier package has it)
        // the folders above it, up to the package's own folder
        std::string child = key;
        std::string name = e.rel.substr(e.rel.rfind('/') == std::string::npos ? 0 : e.rel.rfind('/') + 1);
        bool dir = false;
        uint64_t size = e.size;
        std::string relLeft = e.rel;
        while (true) {
            const size_t cut = child.rfind('/');
            if (cut == std::string::npos || child.size() <= base.size()) break;
            const std::string parent = child.substr(0, cut);
            auto& kids = s_dirs[parent];
            const std::string lname = lowerAscii(name);
            if (!kids.count(lname)) kids[lname] = Child{name, dir, dir ? 0 : size};
            if (parent.size() <= base.size()) break;
            child = parent;
            const size_t rcut = relLeft.rfind('/');
            relLeft = rcut == std::string::npos ? std::string() : relLeft.substr(0, rcut);
            name = relLeft.substr(relLeft.rfind('/') == std::string::npos ? 0 : relLeft.rfind('/') + 1);
            dir = true;
        }
    }
    s_packs.push_back(std::move(pk));
    return true;
}

void mountAll() {
    if (rt::envGet("MGSTT_RKP_OFF") && atoi(rt::envGet("MGSTT_RKP_OFF")) != 0) {  // (the loose files only)
        s_note = "packages off (MGSTT_RKP_OFF)";
        return;
    }
    std::vector<fs::path> dirs;
    if (const char* b = SDL_GetBasePath()) {
        dirs.push_back(fromU8(b));
        dirs.push_back(fromU8(b) / ".." / "Data");
    }
    for (const char* v : {"MGSTT_MODS_DIR", "MGSTT_TEXTURES_DIR", "MGSTT_TEXMODS_DIR"})
        if (const char* e = rt::envGet(v); e && *e) dirs.push_back(fromU8(e).parent_path());
    std::vector<std::string> seen;
    std::string names;
    size_t files = 0;
    for (const fs::path& d : dirs) {
        std::error_code ec;
        if (!fs::is_directory(d, ec)) continue;
        std::vector<fs::path> found;
        for (const auto& e : fs::directory_iterator(d, ec))
            if (e.is_regular_file(ec) && lowerAscii(toU8(e.path().extension())) == ".rkp") found.push_back(e.path());
        std::sort(found.begin(), found.end());
        for (const fs::path& f : found) {
            const std::string k = norm(f);
            if (std::find(seen.begin(), seen.end(), k) != seen.end()) continue;
            seen.push_back(k);
            std::string why;
            const size_t before = s_files.size();
            if (!mountOne(f, why)) {
                logf("vfs", "package %s: %s", toU8(f).c_str(), why.c_str());
                continue;
            }
            files += s_files.size() - before;
            names += (names.empty() ? "" : ", ") + toU8(f.filename()) + " " + std::to_string(s_packs.back()->entries.size());
        }
    }
    if (!s_packs.empty())
        s_note = std::to_string(s_packs.size()) + " packages, " + std::to_string(files) + " files (" + names + ")";
    logf("vfs", "%s", s_note.c_str());
}

void ensure() { std::call_once(s_once, mountAll); }

const Loc* findPacked(const fs::path& p) {
    ensure();
    if (s_files.empty()) return nullptr;
    const auto it = s_files.find(norm(p));
    return it == s_files.end() ? nullptr : &it->second;
}

}  // namespace

void mount() { ensure(); }
std::string mountNote() {
    ensure();
    return s_note;
}
bool anyPackage() {
    ensure();
    return !s_packs.empty();
}

bool isFile(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec) || findPacked(p);
}
bool isDir(const fs::path& p) {
    std::error_code ec;
    if (fs::is_directory(p, ec)) return true;
    ensure();
    return !s_dirs.empty() && s_dirs.count(norm(p));
}
bool packed(const fs::path& p) {
    std::error_code ec;
    return !fs::is_regular_file(p, ec) && findPacked(p);
}
bool fileSize(const fs::path& p, uint64_t& size) {
    std::error_code ec;
    if (fs::is_regular_file(p, ec)) {
        size = fs::file_size(p, ec);
        return !ec;
    }
    if (const Loc* l = findPacked(p)) {
        size = s_packs[l->pack]->entries[l->entry].size;
        return true;
    }
    return false;
}

std::vector<Child> list(const fs::path& dir) {
    std::vector<Child> out;
    std::vector<std::string> have;
    std::error_code ec;
    if (fs::is_directory(dir, ec))
        for (const auto& e : fs::directory_iterator(dir, ec)) {
            Child c;
            c.name = toU8(e.path().filename());
            c.dir = e.is_directory(ec);
            if (!c.dir) c.size = e.file_size(ec);
            have.push_back(lowerAscii(c.name));
            out.push_back(std::move(c));
        }
    ensure();
    if (const auto it = s_dirs.find(norm(dir)); it != s_dirs.end())
        for (const auto& [lname, c] : it->second)
            if (std::find(have.begin(), have.end(), lname) == have.end()) out.push_back(c);
    return out;
}

void walk(const fs::path& root, const std::function<void(const fs::path&, uint64_t)>& fn) {
    std::vector<std::string> have;
    std::error_code ec;
    if (fs::is_directory(root, ec))
        for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
             it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) break;
            if (!it->is_regular_file(ec)) continue;
            if (anyPackage()) have.push_back(norm(it->path()));
            fn(it->path(), it->file_size(ec));
        }
    ensure();
    if (s_files.empty()) return;
    std::sort(have.begin(), have.end());
    const std::string pre = norm(root) + "/";
    // (sorted by path, as a folder walk would give them in order)
    std::vector<std::pair<std::string, const Loc*>> hits;
    for (const auto& [k, l] : s_files)
        if (k.size() > pre.size() && !k.compare(0, pre.size(), pre) && !std::binary_search(have.begin(), have.end(), k))
            hits.emplace_back(k, &l);
    std::sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [k, l] : hits) {
        const Pack& pk = *s_packs[l->pack];
        const Pack::E& e = pk.entries[l->entry];
        fn(pk.dir / fromU8(e.rel), e.size);
    }
}

struct Reader::Impl {
    fs::path path;
    uint64_t size = 0;
    Handle h = kNoHandle;  // a loose file's own
    const Pack* pack = nullptr;
    uint32_t entry = 0;
    ~Impl() { closeHandle(h); }
};

Reader::Reader() = default;
Reader::~Reader() = default;
Reader::Reader(Reader&&) noexcept = default;
Reader& Reader::operator=(Reader&&) noexcept = default;

bool Reader::open(const fs::path& p) {
    close();
    auto i = std::make_unique<Impl>();
    i->path = p;
    std::error_code ec;
    if (fs::is_regular_file(p, ec)) {
        i->h = openRead(p);
        if (i->h == kNoHandle) return false;
        i->size = fs::file_size(p, ec);
    } else if (const Loc* l = findPacked(p)) {
        i->pack = s_packs[l->pack].get();
        i->entry = l->entry;
        i->size = i->pack->entries[l->entry].size;
    } else {
        return false;
    }
    m = std::move(i);
    return true;
}
void Reader::close() { m.reset(); }
bool Reader::isOpen() const { return bool(m); }
uint64_t Reader::size() const { return m ? m->size : 0; }
const fs::path& Reader::path() const {
    static const fs::path none;
    return m ? m->path : none;
}
bool Reader::readAt(uint64_t at, void* dst, size_t n) const {
    if (!m) return false;
    auto* d = static_cast<uint8_t*>(dst);
    size_t ok = 0;
    if (at < m->size) ok = size_t(std::min<uint64_t>(n, m->size - at));
    bool good = ok == n;
    if (ok) {
        if (m->pack) {
            const Pack::E& e = m->pack->entries[m->entry];
            if (!pread(m->pack->h, e.off + at, d, ok)) ok = 0, good = false;
            else rkpak::crypt(m->pack->key, m->pack->salt, m->entry, at, d, ok);
        } else if (!pread(m->h, at, d, ok)) {
            ok = 0, good = false;
        }
    }
    if (ok < n) memset(d + ok, 0, n - ok);
    return good;
}

bool readAll(const fs::path& p, std::vector<uint8_t>& out) {
    Reader r;
    if (!r.open(p)) return false;
    out.resize(size_t(r.size()));
    return out.empty() || r.readAt(0, out.data(), out.size());
}

}  // namespace rt::vfs
