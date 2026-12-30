// What a replaced file is as the game reads it: the calls' new places, the save prompt, and which bytes of the disc are sound.
#include "file_mods_internal.h"

namespace rt::filemods {
bool readReplaced(const Replaced& r, u64 at, u8* dst, u32 len) {
    if (r.vr) return vr::readPack(r.vr - 1, at, dst, len);
    if (r.made) {
        const size_t n = at < r.made->size() ? std::min<size_t>(len, r.made->size() - size_t(at)) : 0;
        memcpy(dst, r.made->data() + (n ? size_t(at) : 0), n);
        memset(dst + n, 0, len - n);
        return n == len;
    }
    Open* o = nullptr;
    for (auto& p : s_open)
        if (p->path == r.file) o = p.get();
    if (!o) {
        if (s_open.size() >= 8) {
            auto oldest =
                std::min_element(s_open.begin(), s_open.end(), [](auto& a, auto& b) { return a->used < b->used; });
            s_open.erase(oldest);
        }
        auto n = std::make_unique<Open>();
        n->path = r.file;
        n->in.open(r.file, std::ios::binary);
        if (!n->in) {
            logf("mods", "cannot open %s", u8str(r.file).c_str());
            return false;
        }
        o = n.get();
        s_open.push_back(std::move(n));
    }
    o->used = ++s_useClock;
    o->in.clear();
    o->in.seekg(std::streamoff(at));
    o->in.read(reinterpret_cast<char*>(dst), len);
    const std::streamsize got = o->in.gcount();
    if (got < std::streamsize(len)) memset(dst + got, 0, len - size_t(got));
    return got == std::streamsize(len);
}

bool readMounted(disc::Image& img, const Replaced& r, u64 at, u8* dst, u32 len) {
    if (r.disc) return img.read(r.origOff + at, dst, len);
    return eachPiece(r.fromDisc, at, len, [&](bool fromDisc, u64 from, u32 n) {
        u8* to = dst + (from - at);
        return fromDisc ? img.read(r.origOff + from, to, n) : readReplaced(r, from, to, n);
    });
}

namespace {
// Regression: disc 2, Communication Tower A, Otacon 141.12; Codec call closes immediately.
// The PT-BR translation's codec.dat is 15,824 bytes smaller than the disc's and its calls moved; the game still asks
// for some of them where the disc's file has them (the place comes from the stage's scripts): that call is read at
// 0x92E800, where the disc's file starts it on a sector, but the translation's file has other data there (it put the
// call at 0x92C094) - the codec opens on nothing and closes. A read of a replaced codec.dat that starts on a sector
// where the two files differ, while the replacement has there something that starts none of the disc file's sectors,
// is a stale place: it is read from where the replacement has the disc's block (its first 128 bytes, the nearest
// place). Reads that go on from there keep the shift. Any call, either disc. MGSTT_CODEC_REMAP=0: as it is.
struct CodecFiles {
    std::vector<u8> disc, mod;
    bool tried = false;
    u64 lastFrom = 0, lastTo = 0, lastEnd = 0;  // the last shift: [from, end) read from to
    std::map<u64, u64> known;
} s_codecFiles;

}  // namespace

u64 codecRemap(disc::Image& img, const Replaced& r, u64 at, u32 len) {
    // (this guess missed block starts by 0x14/0xC bytes and would move disc 1's right reads; the real fix
    // is disc 2's stage.dat with its 409 references moved. Only a diagnosis now: =1)
    static const bool off = !(rt::envGet("MGSTT_CODEC_REMAP") && !strcmp(rt::envGet("MGSTT_CODEC_REMAP"), "1"));
    if (off || lower(r.path) != "shared/codec.dat" || !r.origSize) return at;
    CodecFiles& c = s_codecFiles;
    if (!c.tried) {
        c.tried = true;
        c.disc.resize(r.origSize);
        if (!img.read(r.origOff, c.disc.data(), r.origSize)) c.disc.clear();
        std::ifstream in(r.file, std::ios::binary);
        c.mod.resize(size_t(r.size));
        if (!in.read(reinterpret_cast<char*>(c.mod.data()), std::streamsize(r.size))) c.mod.clear();
        logf(
            "mods",
            "codec.dat replaced (%u bytes on the disc, %llu in the mod): stale call places are read where the mod has them",
            r.origSize, (unsigned long long)r.size);
    }
    if (c.disc.empty() || c.mod.empty()) return at;
    if (c.lastEnd && at == c.lastEnd && at - c.lastFrom + c.lastTo + len <= c.mod.size()) {  // (the same read going on)
        c.lastEnd = at + len;
        return at - c.lastFrom + c.lastTo;
    }
    constexpr size_t kCmp = 128;
    if ((at & 0x7FF) || at + kCmp > c.disc.size() || at + kCmp > c.mod.size()) {
        c.lastEnd = 0;
        return at;
    }
    c.lastEnd = 0;
    if (const auto k = c.known.find(at); k != c.known.end()) {
        c.lastFrom = at, c.lastTo = k->second, c.lastEnd = at + len;
        return k->second;
    }
    const u8* want = &c.disc[at];
    if (!memcmp(want, &c.mod[at], kCmp)) return at;  // (the same data: nothing moved here)
    // the mod's data here: does it start one of the disc file's sectors (a block the mod moved here)?
    for (size_t s = 0; s + kCmp <= c.disc.size(); s += 0x800)
        if (!memcmp(&c.disc[s], &c.mod[at], kCmp)) return at;
    // where the mod has the disc's block that starts here (the nearest)
    u64 best = ~0ull;
    for (auto it = c.mod.begin(); (it = std::search(it, c.mod.end(), want, want + kCmp)) != c.mod.end(); ++it) {
        const u64 y = u64(it - c.mod.begin());
        if (best == ~0ull || (y > at ? y - at : at - y) < (best > at ? best - at : at - best)) best = y;
    }
    if (best == ~0ull || best + len > c.mod.size()) return at;
    c.known[at] = best;
    c.lastFrom = at, c.lastTo = best, c.lastEnd = at + len;
    logf("mods",
         "codec.dat: a call asked at 0x%llX (the disc's place) is read at 0x%llX (where the mod has it; %u bytes)",
         (unsigned long long)at, (unsigned long long)best, len);
    return best;
}

// (the stamps: the disc's file's first word and the mod's, read once per file)
void codecStamp(disc::Image& img, const Replaced& r, u64 at, u8* d, u32 n) {
    static fs::path forFile;
    static u8 disc[4], mod[4];
    static bool differ = false;
    if (forFile != r.file) {
        forFile = r.file;
        differ = false;
        std::ifstream in(r.file, std::ios::binary);
        if (img.read(r.origOff, disc, 4) && in.read(reinterpret_cast<char*>(mod), 4))
            differ = memcmp(disc, mod, 4) != 0;
        logf("mods", "codec.dat's stamp (the saves'): the mod's %02X%02X%02X%02X %s the disc's %02X%02X%02X%02X",
             mod[3], mod[2], mod[1], mod[0], differ ? "reads as" : "is", disc[3], disc[2], disc[1], disc[0]);
    }
    if (!differ) return;
    for (u64 p = (16 - (at & 15)) & 15; p + 4 <= n; p += 16)
        if (!memcmp(d + p, mod, 4)) memcpy(d + p, disc, 4);
}

// Mei Ling's save prompt in PT-BR read "GUARDAR / NO GUARDAR": the
// codec.dat's choice tables hold one pair per European language (SAVE, SAUVEGARDER, SPEICHERN, SALVA, GUARDAR), the
// PT-BR translation was made over the Spanish slot and left that pair in Spanish. Reads of the lang-pt-br codec.dat
// get "Salvar / Agora não" in its place, the same 19 bytes (ã: 0x1F 0x0C, as in every line of the translation), so
// nothing after it moves. The second choice is read from where NO GUARDAR starts (+9 past the pair's 0), not after
// the first's end: "Salvar" keeps a spare 0 so the second starts there, which leaves it 10 bytes - "Não salvar" takes
// 11 (lab 18/12: it lost its first letter). The places are found once in the mod's file, then patched in every read that covers any part of them
// (a read may cut a pair). MGSTT_PTBR_SAVE_PROMPT=0: as the mod has it.
void ptbrSavePrompt(const Replaced& r, u64 at, u8* d, u32 n) {
    static const bool off = rt::envGet("MGSTT_PTBR_SAVE_PROMPT") && !strcmp(rt::envGet("MGSTT_PTBR_SAVE_PROMPT"), "0");
    static const char kEs[] = "\0GUARDAR\0NO GUARDAR\0";  // (the leading 0 ends the Italian pair)
    static const char kPt[] = "\0Salvar\0\0Agora n\x1F\x0Co\0";
    static_assert(sizeof(kEs) == sizeof(kPt), "the pair must keep its length");
    constexpr size_t kLen = sizeof(kEs) - 1;
    static std::mutex mu;
    static std::map<fs::path, std::vector<u64>> places;  // per file (disc 1's and disc 2's)
    if (off || lower(r.path) != "shared/codec.dat") return;
    std::string where = lower(r.file.generic_string());
    if (where.find("lang-pt-br") == std::string::npos) return;
    const std::vector<u64>* at0;
    {
        std::lock_guard<std::mutex> lk(mu);
        auto it = places.find(r.file);
        if (it == places.end()) {
            std::vector<u64> found;
            std::ifstream in(r.file, std::ios::binary);
            std::vector<char> all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            for (auto p = all.begin(); (p = std::search(p, all.end(), kEs, kEs + kLen)) != all.end(); ++p)
                found.push_back(u64(p - all.begin()));
            logf("mods", "codec.dat (PT-BR): %zu save prompts in Spanish, read as Salvar / Agora nao", found.size());
            it = places.emplace(r.file, std::move(found)).first;
        }
        at0 = &it->second;
    }
    for (const u64 p : *at0) {
        const u64 lo = std::max<u64>(p, at), hi = std::min<u64>(p + kLen, at + n);
        if (lo < hi) memcpy(d + (lo - at), kPt + (lo - p), size_t(hi - lo));
    }
}
namespace {
// the audio files' places on the
// disc as the game sees it (the FST it reads: a mod's file past the disc's end), for lastReadAudioKind. Music and
// speech are both ADPCM streams in audio/stream and shared/audio/stream (NNNNL/R): 0001-0184 are the soundtrack (the
// ps1-soundtrack mod replaces only ids under 200), 0200-0514 the death and Codec calls, 3000-3687 and 5007-6014 the
// lines spoken in play; vox.dat, demo.dat (cutscenes) and movie.dat carry speech too. Everything else is an effect.
struct AudioSpan {
    u64 off = 0, end = 0;
    int kind = 0;
    int pcm = 0;  // a source of the CPU-decoded streams: movie.dat 1, demo.dat / vox.dat 2
    const char* name = "";
    int song = 0;  // the soundtrack's number (0001-0184), and the mod it is from
    int mod = -1;
};
std::atomic<int> s_song{0}, s_songMod{-1};  // the last of them read
std::atomic<int> s_classicSongs{0};  // (Music::classic)
std::vector<AudioSpan> s_audioSpans[2];

}  // namespace
const void* s_audioFor[2] = {nullptr, nullptr};  // the overlay build (its FST) the spans were made from
u64 s_audioImgSize[2] = {0, 0};
int s_lastAudioKind = 0;

// the game decodes some sound on the CPU and plays it as a 44.1 kHz PCM16 stream
// voice whose ARAM carries no file's mark: the briefing's lines (area99a), the cutscenes', the movies' (logos, the title's
// background). Such a voice follows the last of these files read (pcmStreamKind): movie.dat music, the others speech.
int s_pcmSourceKind = 2;
namespace {
std::string s_pcmSourceName;
int pcmSourceOfPath(const std::string& lowerPath) {
    if (lowerPath == "shared/movie.dat") return 1;
    if (lowerPath == "shared/vox.dat" || lowerPath == "demo.dat") return 2;
    return 0;
}

int audioKindOfPath(const std::string& lowerPath) {
    if (const int k = pcmSourceOfPath(lowerPath)) return k;
    const size_t at = lowerPath.find("audio/stream/");
    if (at == std::string::npos || (at != 0 && lowerPath.compare(0, at, "shared/") != 0)) return 0;
    const char* s = lowerPath.c_str() + at + 13;
    if (strchr(s, '/')) return 0;  // (.sbas/)
    unsigned id = 0;
    int digits = 0;
    while (digits < 4 && s[digits] >= '0' && s[digits] <= '9') id = id * 10 + unsigned(s[digits++] - '0');
    if (digits != 4) return 0;
    return id < 200 ? 1 : 2;
}

}  // namespace

void audioSpansBuild(const Overlay& o, disc::Image& img, int number) {
    std::vector<AudioSpan>& spans = s_audioSpans[number & 1];
    spans.clear();
    s_audioFor[number & 1] = &o;
    s_audioImgSize[number & 1] = img.size();
    std::vector<u8> fst = o.fst;
    if (fst.empty()) {  // (no mod on: the disc's own FST)
        u8 hdr[0x440];
        if (!img.read(0, hdr, sizeof hdr)) return;
        const u32 fstOff = be32(hdr + 0x424), fstSize = be32(hdr + 0x428);
        if (fstSize < 12 || fstSize > 0x200000) return;
        fst.resize(fstSize);
        if (!img.read(fstOff, fst.data(), fstSize)) return;
    }
    if (fst.size() < 12 || u64(be32(&fst[8])) * 12 > fst.size()) return;
    if (o.voices)  // (vox.dat's length there reaches past its own end, to the calls' places)
        for (const auto& v : o.voices->spans())
            spans.push_back({v.off, v.end, 2, v.codec ? 2 : 0, v.codec ? "vox.dat" : ""});
    const auto voices = [&](const std::string& lowerPath) { return o.voices && lowerPath == "shared/vox.dat"; };
    eachFile(fst, [&](u32, const std::string& path, u32 at, u32 size) {
        const std::string lp = lower(path);
        const int kind = audioKindOfPath(lp), pcm = pcmSourceOfPath(lp);
        const char* name = pcm == 1 ? "movie.dat" : lp == "demo.dat" ? "demo.dat" : "vox.dat";
        if (!kind || !size || voices(lp)) return;
        AudioSpan a{at, u64(at) + size, kind, pcm, name};
        if (kind == 1 && !pcm) {
            a.song = atoi(lp.c_str() + lp.find("audio/stream/") + 13);
            for (const Replaced& r : o.files)
                if (r.voff == at) a.mod = r.mod;
        }
        spans.push_back(a);
    });
    // a replaced file's own place too (the death call drawn: the game's recording, read from the disc)
    for (const Replaced& r : o.files)
        if (const int kind = r.origSize && !voices(lower(r.path)) ? audioKindOfPath(lower(r.path)) : 0)
            spans.push_back({r.origOff, u64(r.origOff) + r.origSize, kind});
    // (the demo.dat the CG60 overlay mounted past the disc: a source like the disc's)
    for (const Replaced& r : o.files)
        if (lower(r.path) == "demo.dat") spans.push_back({r.voff, r.voff + r.size, 2, 2, "demo.dat"});
    for (const Replaced& r : o.files)
        if (r.song) spans.push_back({r.voff, r.voff + r.size, 1});  // (the VR Missions')
    std::sort(spans.begin(), spans.end(), [](const AudioSpan& a, const AudioSpan& b) { return a.off < b.off; });
    size_t music = 0, speech = 0;
    int classic = 0;
    for (const AudioSpan& a : spans) {
        (a.kind == 1 ? music : speech)++;
        classic +=
            a.song && a.mod >= 0 && size_t(a.mod) < s_mods.size() && s_mods[size_t(a.mod)].name == "ps1-soundtrack";
    }
    s_classicSongs = classic / 2;  // (left and right)
    logf("mods", "disc %d: audio files for the volumes: %zu music, %zu speech (the rest: effects)", number + 1, music,
         speech);
}

int audioKindAt(int number, u64 off) {
    const std::vector<AudioSpan>& spans = s_audioSpans[number & 1];
    auto it = std::upper_bound(spans.begin(), spans.end(), off, [](u64 a, const AudioSpan& s) { return a < s.off; });
    if (it == spans.begin()) return 0;
    --it;
    if (off >= it->end) return 0;
    if (it->pcm && (it->pcm != s_pcmSourceKind || s_pcmSourceName != it->name)) {
        s_pcmSourceKind = it->pcm;
        s_pcmSourceName = it->name;
        logf("mods", "decoded sound now from %s: the %s volume", it->name, it->pcm == 1 ? "music" : "speech");
    }
    if (it->song && (it->song != s_song || it->mod != s_songMod)) {
        using Clock = std::chrono::steady_clock;
        static int before = 0;
        static Clock::time_point changed;
        const Clock::time_point now = Clock::now();
        const bool byTurns =
            it->song == before && now - changed < std::chrono::seconds(3);  // (the alert's two: told once)
        before = s_song, changed = now;
        s_song = it->song, s_songMod = it->mod;
        const Music m = musicNow();
        if (!byTurns) logf("mods", "music: %04d, %s", m.number, m.mod.empty() ? "the disc's own" : m.mod.c_str());
    }
    return it->kind;
}

Music musicNow() {
    Music m{s_song, {}, s_classicSongs};
    const int mod = s_songMod;
    std::lock_guard lk(s_mutex);
    if (m.number && mod >= 0 && size_t(mod) < s_mods.size()) m.mod = s_mods[size_t(mod)].name;
    return m;
}

std::string modsDir() {
    if (const char* d = rt::envGet("MGSTT_MODS_DIR"); d && *d) {  // (tests)
        std::string s = d;
        if (s.back() != '/' && s.back() != '\\') s += '/';
        return s;
    }
    const std::string u = mods::userDir();
    return u.empty() ? std::string() : u + "mods/";
}

}  // namespace rt::filemods
