// The PlayStation game's voices, a switch per character (voice_pack.h).
#include "voice_pack.h"
#include "effect_sound.h"
#include "scene_sound.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <unordered_map>

#include "runtime.h"

namespace rt::voicepack {
namespace {
namespace fs = std::filesystem;

constexpr u32 kSector = 2048;
constexpr u64 kDiscEnd = 0x57058000ull;   // the largest GameCube disc's end
constexpr u64 kModsStart = 0x60000000ull;  // where the mods' files start (file_mods.cpp kVirtualBase)
constexpr u64 kReach = 0x7FFFF800ull;      // the game reads up to 2 GiB from a file's start

u32 le32(const u8* p) { return u32(p[0]) | u32(p[1]) << 8 | u32(p[2]) << 16 | u32(p[3]) << 24; }
void putLe32(u8* p, u32 v) { p[0] = u8(v), p[1] = u8(v >> 8), p[2] = u8(v >> 16), p[3] = u8(v >> 24); }
u32 be32(const u8* p) { return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3]; }
void putBe32(u8* p, u32 v) { p[0] = u8(v >> 24), p[1] = u8(v >> 16), p[2] = u8(v >> 8), p[3] = u8(v); }
u32 sectors(u32 bytes) { return (bytes + kSector - 1) / kSector * kSector; }

u32 crc32(const u8* p, size_t n) {
    static const auto table = [] {
        std::array<std::array<u32, 256>, 4> t{};
        for (u32 i = 0; i < 256; i++) {
            u32 v = i;
            for (int bit = 0; bit < 8; bit++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            t[0][i] = v;
        }
        for (u32 i = 0; i < 256; i++)
            for (int k = 1; k < 4; k++) t[k][i] = (t[k - 1][i] >> 8) ^ t[0][t[k - 1][i] & 0xFF];
        return t;
    }();
    u32 c = ~0u;
    for (; n >= 4; p += 4, n -= 4) {  // (four bytes at a time: codec.dat has 12 MB)
        c ^= le32(p);
        c = table[3][c & 0xFF] ^ table[2][(c >> 8) & 0xFF] ^ table[1][(c >> 16) & 0xFF] ^ table[0][c >> 24];
    }
    for (; n; p++, n--) c = table[0][(c ^ *p) & 0xFF] ^ (c >> 8);
    return ~c;
}

u64 nowMs() {
    return u64(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

// who speaks in a call or a line, and which version each combination of them being switched on has (0: the game's own)
struct Cast {
    std::vector<u8> speakers, versions;
    u8 version(u32 mask) const {
        u32 k = 0;
        for (size_t i = 0; i < speakers.size(); i++) k |= (mask >> speakers[i] & 1u) << i;
        return versions[k];
    }
};
struct Call : Cast {
    struct Version {
        u64 head[2], tail;  // in voices.bin: the start (the captions in vox.dat's languages: [1] with PT-BR), the rest
        u32 headLen[2], tailLen;
        u32 size(int set) const { return headLen[set] + tailLen; }
    };
    u32 bank = 0, room = 0;  // its number; the room its versions need (0: all fit where the bank is)
    u32 at = 0, size = 0;    // the game's own, in vox.dat
    std::vector<Version> all;
};
struct Line : Cast {
    struct Version {
        u64 sound[2];
        u32 length[2];
        u64 captions[3];  // the disc's, the Korean patch's, the Brazilian translation's
    };
    std::string name;
    int files = 0;               // one, or a left and a right one
    u32 captionsAt = 0, captionsSize = 0;  // in vox.dat (0: none)
    std::vector<Version> all;
};
struct Text {
    u16 table, number, call, versions;  // shown while the call is in one of these versions
    u32 at;                             // in the pool
    u16 length, gives;                  // the texts of other languages that give up their room, from `first` on
    u32 first;
};
struct Base {  // a codec.dat and the vox.dat that goes with it
    std::string name;
    u32 codecSize, codecCrc, voxSize, voxCrc;
    u8 heads, captions;
    struct Name {
        u32 at;
        u16 call;
    };
    std::vector<Name> names;  // where a call's sector stands, by place
    struct Table {
        u32 pointers, texts, count;
    };
    std::vector<Table> tables;
    struct Language {
        std::string code;
        std::vector<Text> texts;
        std::vector<u16> giving;
    };
    std::vector<Language> languages;
};

// voices.idx, little-endian
class Reader {
public:
    Reader(const std::vector<u8>& d) : m_p(d.data()), m_n(d.size()) {}
    const u8* take(size_t n) {
        static const u8 zero[64] = {};
        if (bad || n > m_n - m_at) {
            bad = true;
            return n <= sizeof zero ? zero : nullptr;
        }
        const u8* p = m_p + m_at;
        m_at += n;
        return p;
    }
    u8 b() { return *take(1); }
    u16 h() {
        const u8* p = take(2);
        return u16(p[0] | p[1] << 8);
    }
    u32 w() { return le32(take(4)); }
    u64 d() {
        const u64 lo = w();
        return lo | u64(w()) << 32;
    }
    std::string s(size_t n) {
        const char* p = reinterpret_cast<const char*>(take(n));
        return std::string(p, strnlen(p, n));
    }
    u32 count(size_t each) {  // (a list's length: never more than the file has room for)
        const u32 n = w();
        if (u64(n) * each > m_n - m_at) bad = true;
        return bad ? 0 : n;
    }
    bool bad = false;

private:
    const u8* m_p;
    size_t m_n, m_at = 0;
};

void readCast(Reader& r, Cast& c, int speakers, int versions, size_t keys) {
    const u8* who = r.take(8);
    if (speakers > 8 || !versions) r.bad = true;
    if (r.bad) return;
    c.speakers.assign(who, who + speakers);
    for (const u8 k : c.speakers) r.bad |= k >= keys;
    const size_t n = size_t(1) << speakers;
    for (size_t i = 0; i < (n + 3) / 4 * 4 && !r.bad; i++) {
        const u8 v = r.b();
        if (i < n) c.versions.push_back(v), r.bad |= v >= versions;
    }
}

std::atomic<u32> s_wanted{0};
std::atomic<Status> s_status{Status::NotReadYet};
std::mutex s_mutex;  // the pack found, and the choice last asked for
}  // namespace

struct Pack {
    fs::path folder;
    std::vector<std::string> keys;
    std::vector<Speaker> speakers;
    std::vector<Call> calls;
    std::vector<Line> lines;
    std::vector<Base> bases;
    std::vector<u8> pool;

    bool load(const fs::path& from, std::string& error) {
        folder = from;
        std::ifstream in(from / "voices.idx", std::ios::binary);
        std::vector<u8> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (d.size() < 32 || memcmp(d.data(), "MGSTTPSX", 8) != 0) return error = "voices.idx is not one", false;
        if (le32(&d[8]) != 1) return error = "voices.idx is for another version of the port", false;
        if (crc32(d.data(), d.size() - 12) != le32(&d[d.size() - 4])) return error = "voices.idx is damaged", false;
        std::error_code ec;
        const u64 sound = fs::file_size(from / "voices.bin", ec), want = le32(&d[d.size() - 12]) | u64(le32(&d[d.size() - 8])) << 32;
        if (ec || sound != want) return error = "voices.bin is missing or incomplete", false;
        Reader r(d);
        r.take(12);
        const u32 n = r.w();
        if (n > 32) return error = "too many characters", false;
        for (u32 i = 0; i < n; i++) keys.push_back(r.s(16));
        for (u32 i = r.count(24); i; i--) {
            Call c;
            c.bank = r.h();
            const int who = r.b(), versions = r.b();
            c.room = r.w();
            c.at = r.w() * kSector;
            c.size = r.w();
            readCast(r, c, who, versions, keys.size());
            for (int v = 0; v < versions && !r.bad; v++) {
                Call::Version x;
                x.head[0] = r.d(), x.head[1] = r.d(), x.tail = r.d();
                x.headLen[0] = r.w(), x.headLen[1] = r.w(), x.tailLen = r.w();
                r.w();
                c.all.push_back(x);
            }
            calls.push_back(std::move(c));
        }
        for (u32 i = r.count(24); i; i--) {
            Line l;
            l.name = r.s(8);
            const int who = r.b(), versions = r.b();
            l.files = r.b();
            r.b();
            const u32 sector = r.w();
            l.captionsSize = r.w();
            if (sector == 0xFFFFFFFFu) l.captionsSize = 0;
            else l.captionsAt = sector * kSector;
            if (l.files < 1 || l.files > 2) r.bad = true;
            readCast(r, l, who, versions, keys.size());
            l.all.resize(1);
            for (int v = 1; v < versions && !r.bad; v++) {
                Line::Version x{};
                for (int f = 0; f < l.files; f++) x.sound[f] = r.d(), x.length[f] = r.w(), r.w();
                if (sector != 0xFFFFFFFFu)
                    for (u64& at : x.captions) at = r.d();
                l.all.push_back(x);
            }
            lines.push_back(std::move(l));
        }
        for (u32 i = r.count(40); i; i--) {
            Base b;
            b.name = r.s(12);
            b.codecSize = r.w(), b.codecCrc = r.w(), b.voxSize = r.w(), b.voxCrc = r.w();
            b.heads = r.b(), b.captions = r.b();
            r.h();
            if (b.heads > 1 || b.captions > 2) r.bad = true;
            for (u32 k = r.count(8); k; k--) {
                const u32 at = r.w();
                const u16 call = r.h();
                r.h();
                b.names.push_back({at, call});
                r.bad |= call >= calls.size() || at + 4 > b.codecSize;
            }
            for (u32 k = r.count(12); k; k--) {
                Base::Table t;
                t.pointers = r.w(), t.texts = r.w(), t.count = r.w();
                b.tables.push_back(t);
                r.bad |= !t.count || u64(t.pointers) + u64(t.count) * 4 > b.codecSize || t.texts > b.codecSize;
            }
            for (u32 k = r.count(12); k; k--) {
                Base::Language l;
                l.code = r.s(8);
                for (u32 q = r.count(20); q; q--) {
                    Text t;
                    t.table = r.h(), t.number = r.h(), t.call = r.h(), t.versions = r.h();
                    t.at = r.w();
                    t.length = r.h(), t.gives = r.h();
                    t.first = r.w();
                    r.bad |= t.table >= b.tables.size() || t.call >= calls.size() || !t.length;
                    if (r.bad) break;
                    r.bad |= t.number >= b.tables[t.table].count;
                    l.texts.push_back(t);
                }
                const u32 giving = r.count(2);
                for (u32 q = 0; q < giving; q++) l.giving.push_back(r.h());
                if (giving % 2) r.h();
                for (const Text& t : l.texts) r.bad |= u64(t.first) + t.gives > l.giving.size();
                b.languages.push_back(std::move(l));
            }
            bases.push_back(std::move(b));
        }
        const u32 text = r.count(1);
        if (const u8* p = r.take(text)) pool.assign(p, p + text);
        for (const Base& b : bases)
            for (const Base::Language& l : b.languages)
                for (const Text& t : l.texts)
                    r.bad = r.bad || u64(t.at) + t.length > pool.size() || pool[t.at + t.length - 1] != 0;
        if (r.bad || calls.empty() || bases.empty()) return error = "voices.idx does not make sense", false;
        for (size_t k = 0; k < keys.size(); k++) {
            Speaker s{keys[k]};
            const auto in = [&](const Cast& c) { return std::find(c.speakers.begin(), c.speakers.end(), u8(k)) != c.speakers.end(); };
            for (const Call& c : calls) s.calls += in(c);
            for (const Line& l : lines) s.lines += in(l);
            speakers.push_back(s);
        }
        return true;
    }

    bool sound(u64 at, u8* to, u32 n) {
        std::lock_guard lock(m_file);
        if (!m_sound.is_open()) m_sound.open(folder / "voices.bin", std::ios::binary);
        m_sound.clear();
        m_sound.seekg(std::streamoff(at));
        m_sound.read(reinterpret_cast<char*>(to), std::streamsize(n));
        const auto got = m_sound.gcount();
        if (got < std::streamsize(n)) memset(to + got, 0, n - size_t(got));
        return got == std::streamsize(n);
    }

private:
    std::mutex m_file;
    std::ifstream m_sound;
};

namespace {
std::shared_ptr<Pack> s_pack;
std::string s_folder;
bool s_damaged = false;

u32 maskOf(const std::vector<std::string>& keys, const std::string& list) {
    u32 m = 0;
    for (size_t k = 0; k < keys.size(); k++) m |= u32(listed(list, keys[k])) << k;
    return m;
}
}  // namespace

// ---------------------------------------------------------------------------------------
// the pack and the choice
// ---------------------------------------------------------------------------------------
void found(const std::string& folder) {
    std::lock_guard lock(s_mutex);
    if (folder == s_folder && (s_pack || s_damaged || folder.empty())) return;
    s_folder = folder;
    s_pack.reset();
    s_damaged = false;
    if (folder.empty()) return sceneSoundFound(folder, {}), effectSoundFound(folder, {});
    auto p = std::make_shared<Pack>();
    std::string error;
    if (!p->load(fs::path(std::u8string(folder.begin(), folder.end())), error)) {
        s_damaged = true;
        logf("voices", "%s: %s: the pack is left out", folder.c_str(), error.c_str());
        return sceneSoundFound({}, {}), effectSoundFound({}, {});
    }
    sceneSoundFound(folder, p->keys);  // (the cutscenes' part, by the same characters)
    effectSoundFound(folder, p->keys);
    for (Speaker& s : p->speakers) s.scenes = sceneSoundCues(s.key);
    std::erase_if(p->speakers, [](const Speaker& s) { return !s.calls && !s.lines && !s.scenes; });
    logf("voices", "PSX voices: %zu characters, %zu calls, %zu lines in play", p->speakers.size(), p->calls.size(),
         p->lines.size());
    s_pack = std::move(p);
}

bool installed() {
    std::lock_guard lock(s_mutex);
    return s_pack != nullptr;
}

std::vector<Speaker> speakers() {
    std::lock_guard lock(s_mutex);
    return s_pack ? s_pack->speakers : std::vector<Speaker>();
}

void want(Mode mode, const std::string& list) {
    std::lock_guard lock(s_mutex);
    static Mode mode0 = Mode::None;
    static std::string list0;
    static const Pack* pack0 = nullptr;
    if (mode == mode0 && s_pack.get() == pack0 && list == list0) return;
    mode0 = mode, list0 = list, pack0 = s_pack.get();
    const u32 every = s_pack ? u32((u64(1) << s_pack->keys.size()) - 1) : 0;
    const u32 m = !s_pack || mode == Mode::None ? 0 : mode == Mode::All ? every : maskOf(s_pack->keys, list);
    if (s_wanted.exchange(m) == m) return;
    std::string names;
    for (size_t k = 0; s_pack && k < s_pack->keys.size(); k++)
        if (m >> k & 1) names += (names.empty() ? "" : ", ") + s_pack->keys[k];
    logf("voices", "PSX voices switched on: %s", m && m == every ? "everybody" : names.empty() ? "nobody" : names.c_str());
}
unsigned wanted() { return s_wanted.load(); }

bool listed(const std::string& list, const std::string& key) {
    for (size_t a = 0; a <= list.size();) {
        const size_t b = std::min(list.find('|', a), list.size());
        if (list.compare(a, b - a, key) == 0 && b - a == key.size()) return true;
        a = b + 1;
    }
    return false;
}
std::string switched(const std::string& list, const std::string& key, bool on) {
    std::string out;
    for (size_t a = 0; a <= list.size();) {
        const size_t b = std::min(list.find('|', a), list.size());
        const std::string k = list.substr(a, b - a);
        if (!k.empty() && k != key) out += (out.empty() ? "" : "|") + k;
        a = b + 1;
    }
    if (on) out += (out.empty() ? "" : "|") + key;
    return out;
}

Status status() {
    {
        std::lock_guard lock(s_mutex);
        if (!s_pack) return s_damaged ? Status::Damaged : Status::NotInstalled;
    }
    return s_status.load();
}
void setStatus(Status s) { s_status.store(s); }

// ---------------------------------------------------------------------------------------
// the disc with the voices in it
// ---------------------------------------------------------------------------------------
std::shared_ptr<Mount> Mount::make(Disc disc, Status& why) {
    auto m = std::make_shared<Mount>();
    {
        std::lock_guard lock(s_mutex);
        m->m_pack = s_pack;
    }
    why = Status::NotInstalled;
    if (!m->m_pack) return nullptr;
    const Pack& p = *m->m_pack;
    std::vector<u8>& fst = *disc.fst;
    m->m_codecEntry = disc.entry("shared/codec.dat");
    m->m_voxEntry = disc.entry("shared/vox.dat");
    why = Status::OtherFiles;
    if (!m->m_codecEntry || !m->m_voxEntry) return nullptr;
    const u8 *ce = &fst[m->m_codecEntry * 12], *ve = &fst[m->m_voxEntry * 12];
    const u32 codecSize = be32(ce + 8);
    m->m_codecAt = be32(ce + 4);
    m->m_voxAt = disc.voxAt;
    m->m_voxSize = be32(ve + 8);
    // which codec.dat and vox.dat these are
    std::vector<u8> head(65536);
    u32 crc = 0, voxCrc = 0;
    if (std::any_of(p.bases.begin(), p.bases.end(),
                    [&](const Base& b) { return b.codecSize == codecSize && b.voxSize == m->m_voxSize; }) &&
        m->m_voxSize <= disc.voxRoom && disc.read(m->m_voxEntry, 0, head.data(), u32(head.size()))) {
        m->m_original.resize(codecSize);
        if (disc.read(m->m_codecEntry, 0, m->m_original.data(), codecSize)) {
            crc = crc32(m->m_original.data(), codecSize);
            voxCrc = crc32(head.data(), head.size());
            for (size_t i = 0; i < p.bases.size(); i++) {
                const Base& b = p.bases[i];
                if (b.codecSize == codecSize && b.codecCrc == crc && b.voxSize == m->m_voxSize && b.voxCrc == voxCrc)
                    m->m_base = int(i);
            }
        }
    }
    if (m->m_base < 0) {
        logf("voices", "codec.dat (%u bytes, %08X) and vox.dat (%u, %08X) are not ones the PSX voices are made for", codecSize,
             crc, m->m_voxSize, voxCrc);
        return nullptr;
    }
    const Base& b = p.bases[size_t(m->m_base)];
    // The places: after the disc and before the mods' files, where vox.dat stood if a mod's is read in the disc's own
    // place now, after the mods' files. A call's has to be within the game's reach from vox.dat's start.
    std::vector<std::pair<u64, u64>> rooms{{kDiscEnd, kModsStart}};
    for (const auto& r : disc.free) rooms.push_back(r);
    rooms.push_back({disc.tail, 0xFFFFFFFFull});
    const auto take = [&](u64 size, u64 from, u64 end) -> u64 {
        for (auto& r : rooms) {
            const u64 at = from + (std::max(r.first, from) - from + kSector - 1) / kSector * kSector;
            if (at + size > std::min(r.second, end)) continue;
            r.first = at + size;
            return at;
        }
        return 0;
    };
    why = Status::NoRoom;
    u64 bytes = 0;
    m->m_voxEnd = m->m_voxAt + m->m_voxSize;
    u64 voxEnd = m->m_voxEnd;
    m->m_place.assign(p.calls.size(), 0);
    for (size_t i = 0; i < p.calls.size(); i++) {
        const Call& c = p.calls[i];
        if (!c.room) {
            m->m_inside.push_back({c.at, sectors(c.size), u32(i), false});
            continue;
        }
        const u64 at = take(c.room, m->m_voxAt, m->m_voxAt + kReach);
        if (!at) return nullptr;
        m->m_place[i] = u32((at - m->m_voxAt) / kSector);
        m->m_extents.push_back({at, c.room, u32(i), 0, false});
        voxEnd = std::max(voxEnd, at + c.room);
        bytes += c.room;
    }
    size_t missing = 0;
    for (size_t i = 0; i < p.lines.size(); i++) {
        const Line& l = p.lines[i];
        LineFile files[2];
        bool all = true;
        for (int f = 0; f < l.files; f++) {
            files[f].path = "shared/audio/stream/" + l.name + (l.files == 1 ? "" : f ? "R" : "L");
            files[f].entry = disc.entry(files[f].path.c_str());
            all = all && files[f].entry;
        }
        if (!all) {
            missing++;
            continue;
        }
        for (int f = 0; f < l.files; f++) {
            const u8* e = &fst[files[f].entry * 12];
            files[f].line = u16(i);
            files[f].places.push_back({be32(e + 4), be32(e + 8)});
            for (size_t v = 1; v < l.all.size(); v++) {
                const u32 size = l.all[v].length[f];
                const u64 at = take(size, 0, 0xFFFFFFFFull);
                if (!at) return nullptr;
                files[f].places.push_back({u32(at), size});
                m->m_extents.push_back({at, size, u32(m->m_files.size()), u8(v), true});
                bytes += size;
            }
            m->m_files.push_back(std::move(files[f]));
        }
        if (l.captionsSize) m->m_inside.push_back({l.captionsAt, l.captionsSize, u32(i), true});
    }
    std::sort(m->m_extents.begin(), m->m_extents.end(), [](const Extent& x, const Extent& y) { return x.at < y.at; });
    std::sort(m->m_inside.begin(), m->m_inside.end(), [](const Inside& x, const Inside& y) { return x.at < y.at; });
    m->m_voxEnd = u32(voxEnd);
    m->m_disc = std::move(disc);
    if (m->m_disc.prepare) m->m_disc.prepare(m->m_original);
    m->m_codec = m->m_original;
    m->m_version.assign(p.calls.size(), 0);
    m->m_playing.assign(p.calls.size(), 0);
    m->follow();
    m->writeTable(fst);
    logf("voices", "PSX voices on this disc (%s): %.1f MB of places past its end%s", b.name.c_str(), double(bytes) / 1e6,
         missing ? (", " + std::to_string(missing) + " lines not on it").c_str() : "");
    why = Status::InUse;
    return m;
}

const Mount::Extent* Mount::extentAt(u64 off) const {
    auto it = std::upper_bound(m_extents.begin(), m_extents.end(), off, [](u64 a, const Extent& e) { return a < e.at; });
    if (it == m_extents.begin()) return nullptr;
    --it;
    return off < it->at + it->size ? &*it : nullptr;
}

u64 Mount::next(u64 off) const {
    u64 best = ~0ull;
    for (const u64 at : {m_codecAt, u64(m_voxAt)})
        if (at > off) best = std::min(best, at);
    const auto it = std::upper_bound(m_extents.begin(), m_extents.end(), off, [](u64 a, const Extent& e) { return a < e.at; });
    return it == m_extents.end() ? best : std::min(best, it->at);
}

u32 Mount::read(u64 off, u8* to, u32 len, bool& ok) {
    std::lock_guard lock(m_mutex);
    if (off >= m_codecAt && off < m_codecAt + m_original.size()) {
        const u32 at = u32(off - m_codecAt), n = u32(std::min<u64>(len, m_original.size() - at));
        scriptRead(at, n);
        memcpy(to, &m_codec[at], n);
        return n;
    }
    if (off >= m_voxAt && off < u64(m_voxAt) + m_voxSize) {
        const u32 at = u32(off - m_voxAt), n = std::min(len, m_voxSize - at);
        ok &= m_disc.read(m_voxEntry, at, to, n);
        ok &= insideVox(at, to, n);
        return n;
    }
    const Extent* e = extentAt(off);
    if (!e) return 0;
    const u32 at = u32(off - e->at), n = std::min(len, e->size - at);
    if (e->line) {
        const LineFile& f = m_files[e->what];
        const Line& l = m_pack->lines[f.line];
        ok &= m_pack->sound(l.all[e->version].sound[l.files == 2 && f.path.back() == 'R'] + at, to, n);
    } else {
        ok &= callBytes(e->what, m_playing[e->what], at, to, n);
    }
    return n;
}

// A script of codec.dat is being read: one that starts now follows the switches and the language, one already started
// goes on as it was; the calls it names are to be played as it says
void Mount::scriptRead(u32 at, u32 len) {
    const Base& b = m_pack->bases[size_t(m_base)];
    const u32 mask = s_wanted.load();
    const u64 now = nowMs();
    int language = -1;
    if (mask) {
        static const char* const kCodes[8][2] = {{"", ""},   {"en", ""},      {"fr", ""}, {"de", ""},
                                                 {"it", ""}, {"pt-br", "es"}, {"", ""},   {"ko", "ja"}};
        const int code = m_disc.language ? m_disc.language() : 0;
        for (const char* want : kCodes[code & 7])
            for (size_t i = 0; i < b.languages.size() && language < 0; i++)
                if (*want && b.languages[i].code == want) language = int(i);
    }
    const bool goesOn = at == m_codecNext && now - m_codecMs < 5000;
    if ((mask != m_mask || language != m_language) && !goesOn) compose(mask, language);
    m_codecNext = at + len;
    m_codecMs = now;
    auto n = std::lower_bound(b.names.begin(), b.names.end(), at, [](const Base::Name& x, u32 a) { return x.at + 3 < a; });
    for (; n != b.names.end() && n->at < at + len; ++n) m_playing[n->call] = m_version[n->call];
}

void Mount::compose(u32 mask, int language) {
    const u64 began = nowMs();
    const Pack& p = *m_pack;
    const Base& b = p.bases[size_t(m_base)];
    m_mask = mask;
    m_language = language;
    m_codec = m_original;
    size_t calls = 0;
    for (size_t i = 0; i < p.calls.size(); i++) m_version[i] = p.calls[i].version(mask), calls += m_version[i] != 0;
    // (a call left as the game has it stays where it is, unless the pack has a correction of it)
    for (const Base::Name& n : b.names)
        if (m_place[n.call] && (m_version[n.call] || (mask && p.calls[n.call].all[0].size(b.heads))))
            putLe32(&m_codec[n.at], m_place[n.call]);
    // The captions. A script has its texts in one block, a pointer each: the block is packed again from its first to its
    // last byte, equal texts once. Where the new ones do not fit, the same sentences in the other languages, which
    // nobody is reading now, give up their room and point at the new text.
    size_t texts = 0, tight = 0, left = 0;
    using Piece = std::string_view;
    if (language >= 0) {
        const Base::Language& l = b.languages[size_t(language)];
        std::vector<Piece> own, now, giving;
        std::vector<u32> pointer, order, place;
        for (size_t i = 0; i < l.texts.size();) {
            const Base::Table& t = b.tables[l.texts[i].table];
            size_t end = i;
            while (end < l.texts.size() && l.texts[end].table == l.texts[i].table) end++;
            now.assign(t.count, {});
            giving.assign(t.count, {});
            size_t active = 0;
            for (; i < end; i++) {
                const Text& x = l.texts[i];
                if (!(x.versions >> m_version[x.call] & 1)) continue;
                const Piece words(reinterpret_cast<const char*>(&p.pool[x.at]), x.length);
                now[x.number] = words;
                for (u32 k = 0; k < x.gives; k++)
                    if (const u16 g = l.giving[x.first + k]; g < t.count) giving[g] = words;
                active++;
            }
            if (!active) continue;
            own.resize(t.count), pointer.resize(t.count), order.resize(t.count), place.resize(t.count);
            u32 first = ~0u, last = 0;
            bool good = true;
            for (u32 k = 0; k < t.count; k++) {
                pointer[k] = le32(&m_original[t.pointers + k * 4]) & 0xFFFFFF;
                order[k] = k;
                const u64 at = u64(t.texts) + pointer[k];
                const void* z = at < m_original.size() ? memchr(&m_original[size_t(at)], 0, m_original.size() - size_t(at)) : nullptr;
                if (!z) {
                    good = false;
                    break;
                }
                const char* s = reinterpret_cast<const char*>(&m_original[size_t(at)]);
                own[k] = Piece(s, size_t(static_cast<const char*>(z) - s) + 1);
                first = std::min(first, pointer[k]);
                last = std::max(last, pointer[k] + u32(own[k].size()));
            }
            std::sort(order.begin(), order.end(), [&](u32 x, u32 y) { return pointer[x] != pointer[y] ? pointer[x] < pointer[y] : x < y; });
            bool done = false;
            for (int pass = 0; pass < 2 && good && !done; pass++) {
                std::unordered_map<Piece, u32> at;
                std::string block;
                for (const u32 k : order) {
                    const Piece& s = !now[k].empty() ? now[k] : pass && !giving[k].empty() ? giving[k] : own[k];
                    const auto [it, fresh] = at.try_emplace(s, first + u32(block.size()));
                    if (fresh) block += s;
                    place[k] = it->second;
                }
                if (block.size() > last - first) {
                    tight += !pass;
                    continue;
                }
                block.resize(last - first, '\0');
                memcpy(&m_codec[t.texts + first], block.data(), block.size());
                for (u32 k = 0; k < t.count; k++) {
                    u8* to = &m_codec[t.pointers + k * 4];
                    putLe32(to, (le32(to) & 0xFF000000u) | place[k]);
                }
                done = true;
            }
            if (done) texts += active;
            else left++;  // (never, for the files the pack is made for: the pack's maker tries every combination)
        }
    }
    logf("voices", "codec: %zu of %zu calls with PSX voices, %zu captions (%s) in %llu ms%s%s", calls, p.calls.size(), texts,
         language >= 0 ? b.languages[size_t(language)].code.c_str() : "-", (unsigned long long)(nowMs() - began),
         tight ? (", " + std::to_string(tight) + " scripts with other languages' room").c_str() : "",
         left ? (", " + std::to_string(left) + " SCRIPTS WITHOUT ROOM: the disc's captions stay in them").c_str() : "");
}

// a call in this version, from `at` on: its bytes, then zeros
bool Mount::callBytes(u32 call, u8 version, u32 at, u8* to, u32 len) {
    const Call& c = m_pack->calls[call];
    const int set = m_pack->bases[size_t(m_base)].heads;
    if (!version) version = m_version[call];  // (its script was not read here: a saved state)
    const Call::Version& v = c.all[version];
    bool ok = true;
    memset(to, 0, len);
    const auto piece = [&](u32 start, u32 size, auto&& get) {  // [start, start + size) of the call
        const u32 lo = std::max(start, at), hi = std::min(start + size, at + len);
        if (lo < hi) ok &= get(lo - start, to + (lo - at), hi - lo);
    };
    if (v.size(set)) {
        piece(0, v.headLen[set], [&](u32 k, u8* d, u32 n) { return m_pack->sound(v.head[set] + k, d, n); });
        piece(v.headLen[set], v.tailLen, [&](u32 k, u8* d, u32 n) { return m_pack->sound(v.tail + k, d, n); });
    } else {
        piece(0, c.size, [&](u32 k, u8* d, u32 n) { return m_disc.read(m_voxEntry, c.at + k, d, n); });
    }
    return ok;
}

// vox.dat's own room, as read at `at`: the captions of the lines in play, and the calls whose versions fit there
bool Mount::insideVox(u32 at, u8* to, u32 len) {
    bool ok = true;
    auto it = std::lower_bound(m_inside.begin(), m_inside.end(), at, [](const Inside& x, u32 a) { return x.at + x.size <= a; });
    for (; it != m_inside.end() && it->at < at + len; ++it) {
        const u32 lo = std::max(it->at, at), hi = std::min(it->at + it->size, at + len);
        if (lo >= hi) continue;
        if (it->line) {
            const Line& l = m_pack->lines[it->what];
            if (const u8 v = l.version(m_lineMask))
                ok &= m_pack->sound(l.all[v].captions[m_pack->bases[size_t(m_base)].captions] + (lo - it->at), to + (lo - at),
                                    hi - lo);
        } else if (const u8 v = m_playing[it->what]) {
            ok &= callBytes(it->what, v, lo - it->at, to + (lo - at), hi - lo);
        }
    }
    return ok;
}

bool Mount::follow() {
    std::lock_guard lock(m_mutex);
    const u32 mask = s_wanted.load();
    if (mask == m_lineMask) return false;
    m_lineMask = mask;
    for (LineFile& f : m_files) f.now = m_pack->lines[f.line].version(mask);
    return true;
}

void Mount::writeTable(std::vector<u8>& fst) const {
    std::lock_guard lock(m_mutex);
    const auto put = [&](u32 entry, u32 off, u32 size) {
        if (u64(entry) * 12 + 12 > fst.size()) return;
        putBe32(&fst[entry * 12 + 4], off);
        putBe32(&fst[entry * 12 + 8], size);
    };
    put(m_voxEntry, m_voxAt, m_voxEnd - m_voxAt);
    for (const LineFile& f : m_files) put(f.entry, f.places[f.now].first, f.places[f.now].second);
}

std::string Mount::fileAt(u64 off) const {
    const auto name = [](const std::string& path, u64 at) {
        char b[32];
        snprintf(b, sizeof b, "+0x%llX", (unsigned long long)at);
        return path + b;
    };
    if (off >= m_voxAt && off < u64(m_voxAt) + m_voxSize) return name("shared/vox.dat", off - m_voxAt);
    if (const Extent* e = extentAt(off))
        return e->line ? name(m_files[e->what].path, off - e->at) : name("shared/vox.dat", off - m_voxAt);
    for (const LineFile& f : m_files)
        if (off >= f.places[0].first && off - f.places[0].first < f.places[0].second)
            return name(f.path, off - f.places[0].first);
    return {};
}

std::vector<Mount::Span> Mount::spans() const {
    std::vector<Span> out{{m_voxAt, u64(m_voxAt) + m_voxSize, true}};
    for (const Extent& e : m_extents) {
        if (!e.line && out.back().codec && out.back().end == e.at) out.back().end += e.size;  // (calls side by side)
        else out.push_back({e.at, e.at + e.size, !e.line});
    }
    for (const LineFile& f : m_files) out.push_back({f.places[0].first, u64(f.places[0].first) + f.places[0].second, false});
    return out;
}

}  // namespace rt::voicepack
