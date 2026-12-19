// The optional art: the box covers (caixa/<box>/), the side art (bezels/) and the 3D box (caixa3d) are not part
// of the installer (they are the game's published art, not ours to ship with it). They are optional packs on the
// same server as the game's data packs: the installer offers them ticked ("optional, recommended"), and the game
// downloads the missing ones itself from the PC menu (Select + Start opens it on that row).
//
// The server's arte.txt lists them (tools/pacotes/montar_pacote_arte.py writes it next to dados.json):
//   pack <name> <codec: none | zstd> <where: data | store>
//   part <file> <bytes> <sha256>
//   file <path> <bytes> <sha256>
// Each part is downloaded and checked, then read as one RKPK1 stream ("RKPK1\n", then per file a JSON line
// {"p": path, "n": bytes} and its bytes; zstd-compressed for "zstd"), and each file written beside its place and moved
// there once its SHA-256 checks out. "data" files go under <install>/Data (arte/caixa/..., arte/bezels/...);
// "store" ones (caixa3d/...) where the launcher keeps the 3D box (MGSTT_CASE3D_DIR, else <install>/rt/case3d);
// "texmods" ones (texmods/codec-4k/...) with the other texture mods (MGSTT_TEXMODS_DIR, else the user folder's texmods).
// MGSTT_ART_URL=<https url> another server.
#include "art_pack.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>
#include <zstd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#include "../http.h"
#include "../mods.h"
#include "../runtime.h"
#include "../settings.h"

namespace rt::gfx {
namespace {

namespace fs = std::filesystem;

constexpr const char* kArtUrl = "https://pub-10c9057c482d4cf6b14bb340a2b75caf.r2.dev";

fs::path u8p(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

fs::path baseDir() {
    const char* b = SDL_GetBasePath();
    return u8p(b ? b : "");
}
fs::path installRoot() { return (baseDir() / "..").lexically_normal(); }

// --- SHA-256 (FIPS 180-4) -----------------------------------------------------------------------------------------
struct Sha256 {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t buf[64];
    size_t used = 0;
    uint64_t bits = 0;
    static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void block(const uint8_t* p) {
        static const uint32_t k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
            0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        uint32_t w[64];
        for (int i = 0; i < 16; i++)
            w[i] = uint32_t(p[i * 4]) << 24 | uint32_t(p[i * 4 + 1]) << 16 | uint32_t(p[i * 4 + 2]) << 8 | p[i * 4 + 3];
        for (int i = 16; i < 64; i++) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++) {
            const uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
            const uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            hh = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
        }
        h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g, h[7] += hh;
    }
    void add(const void* data, size_t n) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        bits += uint64_t(n) * 8;
        while (n) {
            const size_t k = std::min(n, size_t(64) - used);
            memcpy(buf + used, p, k);
            used += k, p += k, n -= k;
            if (used == 64) block(buf), used = 0;
        }
    }
    std::string hex() {
        const uint64_t total = bits;
        const uint8_t one = 0x80, zero = 0;
        add(&one, 1);
        while (used != 56) add(&zero, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; i++) len[i] = uint8_t(total >> (56 - 8 * i));
        add(len, 8);
        static const char* digits = "0123456789abcdef";
        std::string s;
        for (uint32_t v : h)
            for (int i = 28; i >= 0; i -= 4) s += digits[(v >> i) & 15];
        return s;
    }
};

std::string shaFile(const fs::path& p) {
    Sha256 s;
    std::ifstream in(p, std::ios::binary);
    std::vector<char> b(1 << 20);
    while (in.read(b.data(), std::streamsize(b.size())) || in.gcount() > 0) s.add(b.data(), size_t(in.gcount()));
    return s.hex();
}

// --- the index ----------------------------------------------------------------------------------------------------
struct Entry {
    std::string name;
    uint64_t bytes = 0;
    std::string sha;
};
struct ArtPack {
    std::string name, codec, where;
    std::vector<Entry> parts, files;
};

std::vector<ArtPack> parseIndex(const std::string& text) {
    std::vector<ArtPack> packs;
    std::istringstream in(text);
    std::string line;
    bool magic = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!magic) {
            if (line != "RKART1") return {};
            magic = true;
            continue;
        }
        std::istringstream ls(line);
        std::string kind;
        ls >> kind;
        if (kind == "pack") {
            ArtPack p;
            ls >> p.name >> p.codec >> p.where;
            packs.push_back(p);
        } else if ((kind == "part" || kind == "file") && !packs.empty()) {
            Entry e;
            ls >> e.name >> e.bytes >> e.sha;
            (kind == "part" ? packs.back().parts : packs.back().files).push_back(e);
        }
    }
    return packs;
}

// --- state --------------------------------------------------------------------------------------------------------
std::mutex s_mutex;
ArtProgress s_progress;
std::atomic<bool> s_running{false};
std::atomic<uint32_t> s_generation{0};

void setState(ArtState st, const std::string& msg = {}) {
    std::lock_guard lock(s_mutex);
    s_progress.state = st;
    if (!msg.empty() || st == ArtState::Done) s_progress.message = msg;
}
void addGot(uint64_t n) {
    std::lock_guard lock(s_mutex);
    s_progress.got += n;
}

// --- reading the packs --------------------------------------------------------------------------------------------
// the parts one after another, decompressed when they are zstd
struct PackReader {
    std::vector<fs::path> parts;
    size_t next = 0;
    std::ifstream cur;
    bool zstd = false;
    ZSTD_DStream* ds = nullptr;
    std::vector<char> inBuf = std::vector<char>(1 << 20);
    ZSTD_inBuffer zin{nullptr, 0, 0};
    bool rawEnd = false;
    ~PackReader() {
        if (ds) ZSTD_freeDStream(ds);
    }
    size_t rawRead(char* dst, size_t n) {  // the parts' bytes as they are
        while (true) {
            if (!cur.is_open()) {
                if (next >= parts.size()) return 0;
                cur.open(parts[next++], std::ios::binary);
                if (!cur) return 0;
            }
            cur.read(dst, std::streamsize(n));
            const size_t got = size_t(cur.gcount());
            if (got) return got;
            cur.close();
        }
    }
    bool read(char* dst, size_t n) {  // exactly n bytes, or false
        while (n) {
            size_t got = 0;
            if (!zstd) {
                got = rawRead(dst, n);
            } else {
                if (!ds) {
                    ds = ZSTD_createDStream();
                    ZSTD_DCtx_setParameter(ds, ZSTD_d_windowLogMax, 31);  // (packed with --long=31)
                }
                ZSTD_outBuffer out{dst, n, 0};
                while (out.pos == 0) {
                    if (zin.pos == zin.size) {
                        if (rawEnd) return false;
                        const size_t k = rawRead(inBuf.data(), inBuf.size());
                        if (!k) rawEnd = true;
                        zin = {inBuf.data(), k, 0};
                    }
                    if (ZSTD_isError(ZSTD_decompressStream(ds, &out, &zin))) return false;
                    if (rawEnd && zin.pos == zin.size && out.pos == 0) return false;
                }
                got = out.pos;
            }
            if (!got) return false;
            dst += got, n -= got;
        }
        return true;
    }
    bool line(std::string& s) {
        s.clear();
        for (char c;;) {
            if (!read(&c, 1)) return !s.empty();
            if (c == '\n') return true;
            s += c;
            if (s.size() > 4096) return false;
        }
    }
};

// {"p":"path","n":123} (the packing tools' json.dumps: \uXXXX for anything past ASCII)
bool parseHeader(const std::string& l, std::string& path, uint64_t& n) {
    const size_t p = l.find("\"p\":\""), q = l.find("\"n\":");
    if (p == std::string::npos || q == std::string::npos) return false;
    path.clear();
    for (size_t i = p + 5; i < l.size() && l[i] != '"'; i++) {
        if (l[i] != '\\' || i + 1 >= l.size()) {
            path += l[i];
            continue;
        }
        const char e = l[++i];
        if (e == 'u' && i + 4 < l.size()) {
            unsigned cp = unsigned(strtoul(l.substr(i + 1, 4).c_str(), nullptr, 16));
            i += 4;
            if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < l.size() && l[i + 1] == '\\' && l[i + 2] == 'u') {
                const unsigned lo = unsigned(strtoul(l.substr(i + 3, 4).c_str(), nullptr, 16));
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                i += 6;
            }
            if (cp < 0x80) path += char(cp);
            else if (cp < 0x800) path += char(0xC0 | (cp >> 6)), path += char(0x80 | (cp & 0x3F));
            else if (cp < 0x10000)
                path += char(0xE0 | (cp >> 12)), path += char(0x80 | ((cp >> 6) & 0x3F)),
                    path += char(0x80 | (cp & 0x3F));
            else
                path += char(0xF0 | (cp >> 18)), path += char(0x80 | ((cp >> 12) & 0x3F)),
                    path += char(0x80 | ((cp >> 6) & 0x3F)), path += char(0x80 | (cp & 0x3F));
        } else {
            path += e == 'n' ? '\n' : e == 't' ? '\t' : e;
        }
    }
    n = strtoull(l.c_str() + q + 4, nullptr, 10);
    return !path.empty();
}

bool safeRelative(const std::string& rel) {
    if (rel.empty() || rel[0] == '/' || rel[0] == '\\' || rel.find(':') != std::string::npos) return false;
    for (const auto& c : u8p(rel)) {
        const std::u8string s = c.u8string();
        if (s == u8".." || s == u8".") return false;
    }
    return true;
}

fs::path storeDir() {
    if (const char* e = rt::envGet("MGSTT_CASE3D_DIR"); e && *e) return u8p(e);
    return installRoot() / "rt" / "case3d";
}

fs::path texmodsDir() {
    if (const char* e = rt::envGet("MGSTT_TEXMODS_DIR"); e && *e) return u8p(e);
    return u8p(mods::userDir()) / "texmods";  // (as mods.cpp looks for them)
}

// one pack's files into place
bool unpack(const ArtPack& pack, const std::vector<fs::path>& parts, std::string& why) {
    PackReader r;
    r.parts = parts;
    r.zstd = pack.codec == "zstd";
    std::string l;
    if (!r.line(l) || l != "RKPK1") {
        why = "not a pack: " + pack.name;
        return false;
    }
    std::map<std::string, const Entry*> want;
    for (const auto& f : pack.files) want[f.name] = &f;
    size_t placed = 0;
    std::vector<char> buf(1 << 20);
    while (r.line(l)) {
        std::string rel;
        uint64_t n = 0;
        if (!parseHeader(l, rel, n) || !safeRelative(rel)) {
            why = "a bad entry in " + pack.name;
            return false;
        }
        const auto it = want.find(rel);
        if (it == want.end() || it->second->bytes != n) {
            why = "an entry the index does not list: " + rel;
            return false;
        }
        fs::path dst;
        if (pack.where == "store") {
            const std::string prefix = "caixa3d/";
            dst = storeDir() / u8p(rel.compare(0, prefix.size(), prefix) == 0 ? rel.substr(prefix.size()) : rel);
        } else if (pack.where == "texmods") {
            const std::string prefix = "texmods/";
            dst = texmodsDir() / u8p(rel.compare(0, prefix.size(), prefix) == 0 ? rel.substr(prefix.size()) : rel);
        } else {
            dst = installRoot() / "Data" / u8p(rel);
        }
        std::error_code ec;
        fs::create_directories(dst.parent_path(), ec);
        fs::path tmp = dst;
        tmp += ".part";
        Sha256 sha;
        {
            std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
            if (!o) {
                why = "cannot write " + rel;
                return false;
            }
            for (uint64_t left = n; left;) {
                const size_t k = size_t(std::min<uint64_t>(left, buf.size()));
                if (!r.read(buf.data(), k)) {
                    why = "the pack " + pack.name + " is cut short";
                    return false;
                }
                sha.add(buf.data(), k);
                o.write(buf.data(), std::streamsize(k));
                left -= k;
            }
        }
        if (sha.hex() != it->second->sha) {
            fs::remove(tmp, ec);
            why = "a file does not check out: " + rel;
            return false;
        }
        fs::rename(tmp, dst, ec);
        if (ec) {
            fs::remove(dst, ec);
            fs::rename(tmp, dst, ec);
        }
        if (ec) {
            why = "cannot place " + rel;
            return false;
        }
        placed++;
    }
    if (placed != pack.files.size()) {
        why = "the pack " + pack.name + " is incomplete";
        return false;
    }
    return true;
}

bool fetchText(const std::string& url, std::string& out) {
    http::Request rq;
    rq.url = url;
    rq.userAgent = "MGSTT";
    rq.timeoutSeconds = 30;
    const http::Response res = http::fetch(rq);
    if (!res.ok || res.status != 200) return false;
    out = res.body;
    return true;
}

bool fetchPart(const std::string& url, const fs::path& dst, const Entry& e, std::string& why) {
    std::error_code ec;
    if (fs::exists(dst, ec) && fs::file_size(dst, ec) == e.bytes && shaFile(dst) == e.sha) {  // (from a try before)
        addGot(e.bytes);
        return true;
    }
    for (int attempt = 0; attempt < 4; attempt++) {
        FILE* f = nullptr;
#if defined(_WIN32)
        _wfopen_s(&f, dst.wstring().c_str(), L"wb");
#else
        f = fopen(dst.string().c_str(), "wb");
#endif
        if (!f) {
            why = "cannot write the download";
            return false;
        }
        uint64_t last = 0;
        http::Request rq;
        rq.url = url;
        rq.userAgent = "MGSTT";
        rq.timeoutSeconds = 0;
        rq.file = f;
        rq.progress = [&](uint64_t got, uint64_t) {
            addGot(got - last);
            last = got;
            return true;
        };
        const http::Response res = http::fetch(rq);
        fclose(f);
        {
            std::lock_guard lock(s_mutex);
            s_progress.got -= last;  // (counted again below once it checks out, or on the next try)
        }
        if (res.ok && res.status == 200 && fs::file_size(dst, ec) == e.bytes && shaFile(dst) == e.sha) {
            addGot(e.bytes);
            return true;
        }
        logf("art", "download of %s failed (status %d, try %d)", e.name.c_str(), res.status, attempt + 1);
        SDL_Delay(Uint32(2000 * (attempt + 1)));
    }
    why = "the download of " + e.name + " failed";
    return false;
}

// every picture in (a download that stopped halfway does not count)
bool facesComplete() {
    std::error_code ec;
    size_t n = 0;
    for (const auto& e : fs::directory_iterator(texmodsDir() / "codec-4k" / "hd", ec))
        if (e.path().extension() == ".png") n++;
    return n >= 241;
}

void worker(const std::string only) {
    const char* env = rt::envGet("MGSTT_ART_URL");
    const std::string url = env && *env ? std::string(env) : std::string(kArtUrl);
    std::string why;
    setState(ArtState::Index);
    std::string text;
    if (!fetchText(url + "/arte.txt", text)) {
        setState(ArtState::Failed, "the server's list of art could not be read");
        logf("art", "no art index at %s/arte.txt", url.c_str());
        s_running = false;
        return;
    }
    std::vector<ArtPack> need;
    for (auto& p : parseIndex(text))
        if ((only.empty() || p.name == only) &&
            ((p.name == "arte" && !artCoversHere()) || (p.name == "caixa3d" && !artBoxHere()) ||
             (p.name == "codec-hd" && !facesComplete())))
            need.push_back(p);
    if (need.empty() && !only.empty() && !(only == "codec-hd" && facesComplete())) {
        setState(ArtState::Failed, "the server does not list " + only);
        logf("art", "failed: the server does not list %s", only.c_str());
        s_running = false;
        return;
    }
    uint64_t total = 0;
    for (const auto& p : need)
        for (const auto& x : p.parts) total += x.bytes;
    {
        std::lock_guard lock(s_mutex);
        s_progress.got = 0;
        s_progress.total = total;
    }
    const fs::path tmp = installRoot() / "Data" / ".baixando-arte";
    std::error_code ec;
    fs::create_directories(tmp, ec);
    logf("art", "downloading %zu pack(s), %.1f MB, from %s", need.size(), double(total) / 1e6, url.c_str());
    for (const auto& p : need) {
        setState(ArtState::Download);
        std::vector<fs::path> parts;
        for (const auto& x : p.parts) {
            if (!safeRelative(x.name)) {
                why = "a bad part name";
                break;
            }
            const fs::path dst = tmp / u8p(x.name);
            if (!fetchPart(url + "/" + x.name, dst, x, why)) break;
            parts.push_back(dst);
        }
        if (parts.size() != p.parts.size()) {
            setState(ArtState::Failed, why);
            logf("art", "failed: %s", why.c_str());
            s_running = false;
            return;
        }
        setState(ArtState::Unpack);
        if (!unpack(p, parts, why)) {
            setState(ArtState::Failed, why);
            logf("art", "failed: %s", why.c_str());
            s_running = false;
            return;
        }
        for (const auto& x : parts) fs::remove(x, ec);
        logf("art", "pack %s placed: %zu files", p.name.c_str(), p.files.size());
        s_generation++;  // (each pack shows as soon as it is in)
        if (p.where == "store" && !rt::envGet("MGSTT_CASE3D_DIR")) {  // (the 3D box finds it from now on)
            const std::string d = storeDir().string();
#if defined(_WIN32)
            _putenv_s("MGSTT_CASE3D_DIR", d.c_str());
#endif
            SDL_setenv_unsafe("MGSTT_CASE3D_DIR", d.c_str(), 1);
        }
    }
    fs::remove_all(tmp, ec);
    setState(ArtState::Done);
    logf("art", "the optional art is in place");
    s_running = false;
}

}  // namespace

fs::path artDir(const char* name) {
    std::error_code ec;
    for (const fs::path& d : {baseDir() / name, installRoot() / "Data" / "arte" / name})
        if (fs::is_directory(d, ec) && !fs::is_empty(d, ec)) return d;
    return {};
}

fs::path artInstallRoot() { return installRoot(); }

bool artCoversHere() { return !artDir("caixa").empty() && !artDir("bezels").empty(); }

bool artBoxHere() {
    std::error_code ec;
    if (const char* e = rt::envGet("MGSTT_CASE3D_DIR"); e && *e && fs::exists(u8p(e) / "index-mgstt.html", ec))
        return true;
    for (const fs::path& d : {baseDir() / ".." / "Data" / "caixa3d", baseDir() / "caixa3d", storeDir()})
        if (fs::exists(d / "index-mgstt.html", ec)) return true;
    return false;
}

ArtProgress artProgress() {
    std::lock_guard lock(s_mutex);
    return s_progress;
}

// (the menu asks every frame: the folder is looked at again once a second, or when a pack came)
bool artFacesHere() {
    static bool here = false;
    static uint32_t gen = 0;
    static Uint64 next = 0;
    const Uint64 now = SDL_GetTicks();
    if (now >= next || gen != artGeneration()) {
        gen = artGeneration();
        next = now + 1000;
        here = facesComplete();
    }
    return here;
}

void artPoll() {
    static uint32_t seen = 0;
    static bool faces = facesComplete();
    // MGSTT_ART_TEST=<pack> (tests): that pack's download starts by itself
    static bool asked = false;
    if (!asked) {
        asked = true;
        if (const char* t = rt::envGet("MGSTT_ART_TEST"); t && *t) artDownloadStart(t);
        // (chosen before, and the download never finished: it goes on)
        else if (settings::get().codecFaces > 0 && !faces) artDownloadStart("codec-hd");
    }
    const uint32_t now = artGeneration();
    if (now == seen) return;
    seen = now;
    if (!faces && facesComplete()) {
        faces = true;
        mods::reloadTexMods();
        logf("art", "the Codec's faces are in use from now on");
    }
}

void artDownloadStart(const std::string& only) {
    if (s_running.exchange(true)) return;
    {
        std::lock_guard lock(s_mutex);
        s_progress = ArtProgress{};
        s_progress.state = ArtState::Index;
    }
    std::thread(worker, only).detach();
}

uint32_t artGeneration() { return s_generation.load(); }

}  // namespace rt::gfx
