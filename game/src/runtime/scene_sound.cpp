// The PlayStation game's voices and effects in the cutscenes (scene_sound.h).
#include "../../config/addresses.h"
#include "scene_sound.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "audio_source.h"
#include "runtime.h"
#include "settings.h"

namespace rt {
bool discRead(u64 off, void* dst, u32 len);  // (main.cpp: the disc with the mods' files)
std::string discFileAt(u64 off);

namespace {
namespace fs = std::filesystem;
using audiosource::What;
using audiosource::Why;

constexpr double kRate = 44100.0;
constexpr int kCheck = 32;

// Where a caption's new words are given to the game: the last of the processor's exception vectors, which nothing reads
// once the console's system has started (no PowerPC code runs there here)
constexpr u32 kWordsAt = addr::kLastVector, kOwnAt = addr::kLastVector + 0x100, kOwnMax = 12, kPicture = 144;  // (a page: 255 letters at most)

u32 le32(const u8* p) { return u32(p[0]) | u32(p[1]) << 8 | u32(p[2]) << 16 | u32(p[3]) << 24; }
u16 be16(const u8* p) { return u16(p[0] << 8 | p[1]); }
u32 be32(const u8* p) { return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3]; }
u32 crc32(const u8* p, size_t n) {
    static const auto table = [] {
        std::vector<u32> t(256);
        for (u32 i = 0; i < 256; i++) {
            u32 v = i;
            for (int bit = 0; bit < 8; bit++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            t[i] = v;
        }
        return t;
    }();
    u32 c = ~0u;
    for (; n; p++, n--) c = table[(c ^ *p) & 0xFF] ^ (c >> 8);
    return ~c;
}

struct Cue {
    What what = What::Voice;
    u8 who = 0xFF;      // the pack's key
    u8 status = 0;      // 0 the PlayStation's sound is here, 1 it has none, 2 not made yet
    bool joined = false;  // the PlayStation's voice runs on into it from the character's cue before: both are one game's
    u8 channels = 0;    // 1: the same for left and right
    u32 start = 0, length = 0;  // samples of the recording
    u32 number = 0;     // the line's, in the scene (the log)
    u64 at = 0;         // in scenes.bin
    u32 bytes = 0;      // of each channel
    u32 checkAt = 0;    // what the left channel holds there, before the cue
    s16 check[kCheck] = {};
};
// A caption of the scene's, with the PlayStation's voice in it: when it comes and goes then, and the PlayStation's words
// in place of each text the game has for it (any language, the disc's or a translation's), known by the text's checksum;
// a text two languages have in common ("Meryl?") by the text's and the language's together, ahead of the text's alone
struct Caption {
    size_t cue = 0;
    u32 from = 0, to = 0;  // 1/300 s
    u32 turn = 0;          // when its second page comes; 0: it has one
    struct Words {
        std::string text[2];     // in the game's letters; the second page, if it has one
        std::vector<u8> own[2];  // the pictures of each page's letters 9001, 9002... (144 bytes each)
    };
    std::map<u32, Words> words;
};
struct Scene {
    std::string name;
    u32 crc = 0, samples = 0;
    std::vector<Cue> cues;          // by start
    std::multimap<u32, Caption> captions;  // by the caption's own start, 1/300 s (a language may join two lines in one)
};
struct Pack {
    fs::path folder;
    std::vector<std::string> keys;
    std::vector<Scene> scenes;
    std::unordered_map<u32, size_t> byCrc;

    // scenes.idx, little-endian
    bool load(const fs::path& from, std::string& error) {
        folder = from;
        std::ifstream in(from / "scenes.idx", std::ios::binary);
        std::vector<u8> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (d.empty()) return error.clear(), false;  // (a pack from before the cutscenes)
        if (d.size() < 24 || memcmp(d.data(), "MGSTTSCN", 8) != 0) return error = "scenes.idx is not one", false;
        if (le32(&d[8]) != 1) return error = "scenes.idx is for another version of the port", false;
        if (crc32(d.data(), d.size() - 12) != le32(&d[d.size() - 4])) return error = "scenes.idx is damaged", false;
        std::error_code ec;
        const u64 sound = fs::file_size(from / "scenes.bin", ec);
        if (ec || sound != (le32(&d[d.size() - 12]) | u64(le32(&d[d.size() - 8])) << 32))
            return error = "scenes.bin is missing or incomplete", false;
        size_t at = 12;
        const size_t end = d.size() - 12;
        bool bad = false;
        const auto take = [&](size_t n) -> const u8* {
            static const u8 zero[128] = {};
            if (bad || n > end - at) return bad = true, zero;
            at += n;
            return &d[at - n];
        };
        const u32 nKeys = le32(take(4));
        if (nKeys > 32) return error = "too many characters", false;
        for (u32 i = 0; i < nKeys; i++) {
            const char* p = reinterpret_cast<const char*>(take(16));
            keys.emplace_back(p, strnlen(p, 16));
        }
        const u32 nScenes = le32(take(4));
        for (u32 i = 0; i < nScenes && !bad; i++) {
            Scene s;
            const u8* p = take(24);
            s.crc = le32(p), s.samples = le32(p + 4);
            s.name.assign(reinterpret_cast<const char*>(p + 8), strnlen(reinterpret_cast<const char*>(p + 8), 12));
            const u32 cues = le32(p + 20);
            for (u32 k = 0; k < cues && !bad; k++) {
                const u8* q = take(32 + 2 * kCheck);
                Cue c;
                c.what = q[0] ? What::Effect : What::Voice;
                c.who = q[1], c.status = q[2] & 0x3F, c.joined = (q[2] & 0x40) != 0, c.channels = q[3];
                c.start = le32(q + 4), c.length = le32(q + 8), c.at = le32(q + 12) | u64(le32(q + 16)) << 32;
                c.bytes = le32(q + 20), c.checkAt = le32(q + 24), c.number = le32(q + 28);
                for (int j = 0; j < kCheck; j++) c.check[j] = s16(q[32 + 2 * j] | q[33 + 2 * j] << 8);
                if ((c.what == What::Voice && c.who >= nKeys) || c.status > 2 || (!c.status && (c.channels < 1 || c.channels > 2)) ||
                    (!c.status && c.at + u64(c.bytes) * c.channels > sound) || (!c.status && c.bytes < 96))
                    bad = true;
                if (!s.cues.empty() && c.start < s.cues.back().start) bad = true;
                s.cues.push_back(c);
            }
            byCrc[s.crc] = scenes.size();
            scenes.push_back(std::move(s));
        }
        if (bad) return error = "scenes.idx does not make sense", false;
        if (!loadCaptions(from)) logf("sound", "scenes.cap is damaged: the cutscenes keep their own captions");
        return true;
    }

    // scenes.cap, little-endian: per scene (the recording's checksum) the captions of the lines with a cue
    bool loadCaptions(const fs::path& from) {
        std::ifstream in(from / "scenes.cap", std::ios::binary);
        std::vector<u8> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (d.empty()) return true;  // (none in this pack)
        if (d.size() < 20 || memcmp(d.data(), "MGSTTCAP", 8) != 0 || le32(&d[8]) != 1 ||
            crc32(d.data(), d.size() - 4) != le32(&d[d.size() - 4]))
            return false;
        size_t at = 12;
        const size_t end = d.size() - 4;
        bool bad = false;
        const auto take = [&](size_t n) -> const u8* {
            static const u8 zero[32] = {};
            if (bad || n > end - at) return bad = true, zero;
            at += n;
            return &d[at - n];
        };
        std::vector<std::multimap<u32, Caption>> all(scenes.size());
        const u32 n = le32(take(4));
        for (u32 i = 0; i < n && !bad; i++) {
            const u8* p = take(8);
            const auto scene = byCrc.find(le32(p));
            const u32 lines = le32(p + 4);
            for (u32 k = 0; k < lines && !bad; k++) {
                const u8* q = take(24);
                const u32 number = le32(q), start = le32(q + 4), texts = le32(q + 20);
                Caption c;
                c.from = le32(q + 8), c.to = le32(q + 12), c.turn = le32(q + 16);
                bool known = false;
                if (scene != byCrc.end()) {
                    const std::vector<Cue>& cues = scenes[scene->second].cues;
                    for (c.cue = 0; c.cue < cues.size() && !known; c.cue++)
                        known = cues[c.cue].what == What::Voice && cues[c.cue].number == number;
                    c.cue -= known;
                }
                for (u32 t = 0; t < texts && !bad; t++) {
                    const u8* w = take(8);
                    const u32 of = le32(w), bytes[2] = {w[4], w[5]}, own[2] = {w[6], w[7]};
                    if (own[0] > kOwnMax || own[1] > kOwnMax) {
                        bad = true;
                        break;
                    }
                    Caption::Words words;
                    const u8* b = take((bytes[0] + bytes[1] + 3) & ~3u);
                    const u8* g = take(size_t(own[0] + own[1]) * kPicture);
                    if (bad) break;
                    for (int page = 0; page < 2; page++) {
                        words.text[page].assign(reinterpret_cast<const char*>(b), bytes[page]);
                        words.own[page].assign(g, g + size_t(own[page]) * kPicture);
                        b += bytes[page], g += size_t(own[page]) * kPicture;
                    }
                    c.words[of] = std::move(words);
                }
                if (known) all[scene->second].emplace(start, std::move(c));
            }
        }
        if (bad) return false;
        for (size_t i = 0; i < scenes.size(); i++) scenes[i].captions = std::move(all[i]);
        return true;
    }
};

// DSP-ADPCM, one channel: a 96-byte head (samples; the 16 coefficients at 28), then frames of 8 bytes for 14 samples
struct Decoder {
    const u8* frame = nullptr;
    const u8* end = nullptr;
    s16 coef[16] = {};
    s32 h1 = 0, h2 = 0;
    int k = 14;
    void open(const u8* p, u32 bytes) {
        for (int i = 0; i < 16; i++) coef[i] = s16(be16(p + 28 + 2 * i));
        frame = p + 96 - 8, end = p + bytes, h1 = h2 = 0, k = 14;
    }
    s32 next() {
        if (k == 14) {
            frame += 8, k = 0;
        }
        if (frame + 2 + k / 2 > end) return 0;
        const u8 head = frame[0], b = frame[1 + k / 2];
        int n = k & 1 ? b & 15 : b >> 4;
        k++;
        if (n >= 8) n -= 16;
        const int i = head >> 4 & 7;
        const s64 v = (s64(n * (1 << (head & 15))) << 11) + 1024 + s64(coef[2 * i]) * h1 + s64(coef[2 * i + 1]) * h2;
        const s32 s = s32(std::clamp<s64>(v >> 11, -32768, 32767));
        h2 = h1, h1 = s;
        return s;
    }
};

// A cutscene in play
struct Run {
    std::shared_ptr<const Pack> pack;
    bool dub = false;           // the pack is a dub's: all of its lines, no switches
    u32 stream = 0;
    u64 at = 0;                 // where its recording is on the disc (0: not read yet)
    std::atomic<int> state{0};  // 0 its recording is not known yet, 1 the pack's (and its sound is here), -1 not one of them
    const Scene* scene = nullptr;
    std::vector<std::vector<u8>> sound;  // of each cue
    std::vector<s8> how;                 // each cue, once it began: 1 the PlayStation's, -1 the game's own
    std::vector<s8> want;                // each cue whose caption came first: which one that was (as in how)
    std::vector<s8> same;                // each cue: what plays is the pack's recording (1), or not (-1)
    int voices = 0;                      // how many stream voices are its own (two)
};

std::mutex s_mutex;  // (the pack: the menu's thread reads its counts)
std::shared_ptr<const Pack> s_pack;
std::string s_folder;
std::shared_ptr<const Pack> s_dub;  // (the chosen dub's, ahead of it)
std::string s_dubFolder;
std::shared_ptr<Run> s_run;  // the demo chosen last
std::atomic<bool> s_wantsRead{false};

// The first piece of the scene's sound, from its first sector on: records of 16 bytes and their data, after a list of
// what is in them (its lines start with 00000010); the sound is type 1, its first record describes it
u32 fingerprint(u64 at) {
    std::vector<u8> d;
    const auto need = [&](size_t n) {
        while (d.size() < n) {
            if (d.size() > (4u << 20)) return false;
            const size_t had = d.size();
            d.resize(had + 0x40000);
            if (!discRead(at + had, &d[had], 0x40000)) return false;
        }
        return true;
    };
    size_t p = 0;
    while (need(p + 16) && be32(&d[p]) == 0x10) p += 16;
    for (int sounds = 0; need(p + 16);) {
        const u16 code = be16(&d[p]), type = be16(&d[p + 2]);
        const u32 size = be32(&d[p + 4]);
        if (type == 0xF0 || size < 16 || size > (1u << 20)) return 0;
        if (type == 1 && code == 0 && ++sounds == 2) return need(p + size) ? crc32(&d[p + 16], size - 16) : 0;
        p += size;
    }
    return 0;
}

void prepare(std::shared_ptr<Run> run, u64 at) {
    const u32 crc = fingerprint(at);
    const auto it = run->pack->byCrc.find(crc);
    if (it == run->pack->byCrc.end()) {
        logf("sound", "cutscene %08x: recording %08X, not in the pack", run->stream, crc);
        run->state = -1;
        return;
    }
    const Scene& s = run->pack->scenes[it->second];
    std::ifstream in(run->pack->folder / "scenes.bin", std::ios::binary);
    run->sound.resize(s.cues.size());
    run->how.assign(s.cues.size(), 0);
    run->want.assign(s.cues.size(), 0);
    run->same.assign(s.cues.size(), 0);
    size_t bytes = 0;
    for (size_t k = 0; k < s.cues.size(); k++) {
        const Cue& c = s.cues[k];
        if (c.status) continue;
        run->sound[k].resize(size_t(c.bytes) * c.channels);
        in.seekg(std::streamoff(c.at));
        if (!in.read(reinterpret_cast<char*>(run->sound[k].data()), std::streamsize(run->sound[k].size()))) {
            in.clear();
            run->sound[k].clear();
        }
        bytes += run->sound[k].size();
    }
    run->scene = &s;
    run->state = 1;
    logf("sound", "cutscene %08x is %s: %zu cues of the pack, %.1f MB", run->stream, s.name.c_str(), s.cues.size(),
         bytes / 1048576.0);
}

// (lab) MGSTT_SCENE_SOUND_DUMP=<prefix>: the left stream as the game decoded it and as it was mixed, 16-bit, a pair of
// files a scene
FILE* dumpFile(const Run& run, const char* which) {
    static const char* const prefix = envGet("MGSTT_SCENE_SOUND_DUMP");
    if (!prefix || !*prefix) return nullptr;
    char name[600];
    snprintf(name, sizeof name, "%s%08x_%s.raw", prefix, run.stream, which);
    return fopen(name, "wb");
}
}  // namespace

struct SceneTap {
    std::shared_ptr<Run> run;
    int side = 0;  // 0 left, 1 right
    u64 n = 0;     // samples of the recording taken so far
    size_t next = 0;
    struct On {
        size_t cue;
        u32 left;  // samples still to come
        Decoder d;
    };
    std::vector<On> on;
    s64 error = 0, energy = 0;  // the check being made
    size_t check = 0;
    u32 at = 0;  // where the voice stood at the end of a list
    u64 list = 0;
    FILE* raw[2] = {nullptr, nullptr};
    ~SceneTap() {
        for (FILE* f : raw)
            if (f) fclose(f);
    }
};

namespace {
std::map<u32, std::unique_ptr<SceneTap>> s_taps;  // by voice block (the guest thread's)

// what the switches say of a cue: as they are now, unless its caption came first, or it runs on from the one before
bool choice(const Run& run, size_t k) {
    if (run.dub) return true;
    const std::vector<Cue>& cues = run.scene->cues;
    const Cue& c = cues[k];
    if (run.want[k]) return run.want[k] > 0;
    if (c.joined)
        for (size_t i = k; i-- > 0;)
            if (cues[i].what == c.what && cues[i].who == c.who) {
                if (run.how[i]) return run.how[i] > 0;
                if (run.want[i]) return run.want[i] > 0;
                break;
            }
    return audiosource::ps1(c.what, c.what == What::Effect ? -1 : int(c.who));
}

// a cue's first sample, at whichever channel comes to it first: from here on it is one game's or the other's, to its end
s8 decide(Run& run, size_t k) {
    const Cue& c = run.scene->cues[k];
    const bool effect = c.what == What::Effect;
    const std::string who = effect ? std::string() : run.pack->keys[c.who];
    const bool asked = choice(run, k);
    Why why = Why::Switched;
    if (asked && c.status) why = c.status == 1 ? Why::Absent : Why::Pending;
    else if (asked && run.same[k] <= 0) why = Why::Unmatched;
    else if (asked && run.sound[k].empty()) why = Why::Late;
    const bool ps1 = asked && why == Why::Switched;
    char cue[64];
    snprintf(cue, sizeof cue, "%s #%u", run.scene->name.c_str(), c.number);
    audiosource::played("cutscene", cue, c.what, who, ps1, why, c.start / kRate);
    return ps1 ? 1 : -1;
}
}  // namespace

void sceneSoundFound(const std::string& folder, const std::vector<std::string>& characters) {
    std::lock_guard lock(s_mutex);
    if (folder == s_folder && (s_pack || folder.empty())) return;
    s_folder = folder;
    s_pack.reset();
    if (folder.empty()) return;
    auto p = std::make_shared<Pack>();
    std::string error;
    bool good = p->load(fs::path(std::u8string(folder.begin(), folder.end())), error);
    if (good && p->keys != characters) good = false, error = "scenes.idx is not of the same pack as voices.idx";
    if (!good) {
        if (!error.empty()) logf("sound", "%s: %s: the cutscenes keep their own sound", folder.c_str(), error.c_str());
        return;
    }
    size_t cues = 0;
    for (const Scene& s : p->scenes) cues += s.cues.size();
    logf("sound", "PSX cutscene sound: %zu cutscenes, %zu cues", p->scenes.size(), cues);
    s_pack = std::move(p);
}

void sceneSoundDub(const std::string& folder) {
    std::lock_guard lock(s_mutex);
    if (folder == s_dubFolder && (s_dub || folder.empty())) return;
    s_dubFolder = folder;
    s_dub.reset();
    if (folder.empty()) return;
    auto p = std::make_shared<Pack>();
    std::string error;
    if (!p->load(fs::path(std::u8string(folder.begin(), folder.end())), error)) {
        if (!error.empty()) logf("sound", "%s: %s: the cutscenes keep their own sound", folder.c_str(), error.c_str());
        return;
    }
    size_t lines = 0, absent = 0;
    for (const Scene& s : p->scenes)
        for (const Cue& c : s.cues) c.status ? absent++ : lines++;
    logf("sound", "the dub's cutscenes: %zu, %zu lines, %zu more it does not have", p->scenes.size(), lines, absent);
    s_dub = std::move(p);
}

int sceneSoundCues(const std::string& key) {
    std::lock_guard lock(s_mutex);
    int n = 0;
    if (!s_pack) return 0;
    for (const Scene& s : s_pack->scenes)
        for (const Cue& c : s.cues)
            n += !c.status && (key.empty() ? c.what == What::Effect : c.what == What::Voice && s_pack->keys[c.who] == key);
    return n;
}

void sceneSoundPicked(u32 stream) {
    s_run.reset();
    s_wantsRead = false;
    auto run = std::make_shared<Run>();
    {
        std::lock_guard lock(s_mutex);
        run->dub = s_dub != nullptr;
        run->pack = run->dub ? s_dub : s_pack;
    }
    if (!run->pack) return;
    run->stream = stream;
    s_run = std::move(run);
    s_wantsRead = true;  // (its place on the disc: the drive's first read of it says)
}

void sceneSoundDiscRead(u64 off, u8*, u32 len) {
    if (!s_wantsRead.load(std::memory_order_relaxed) || !s_run) return;
    const std::string f = discFileAt(off);
    if (f.rfind("demo.dat+0x", 0) != 0) return;
    const u64 in = strtoull(f.c_str() + 11, nullptr, 16), start = u64(s_run->stream & 0xFFFFFF) * 2048;
    if (start < in || start >= in + len) return;
    s_wantsRead = false;
    s_run->at = off + (start - in);
    std::thread(prepare, s_run, s_run->at).detach();
}

SceneTap* sceneSoundTap(u32 block, u32 at, u16 left, u16 right, u64 list) {
    const auto it = s_taps.find(block);
    if (it != s_taps.end()) {
        SceneTap& t = *it->second;
        // (the same place: it played on, or stood still for a while - a pause - and goes on from there)
        if (t.at == at && (t.list + 1 == list || t.run == s_run)) return &t;
        s_taps.erase(it);
    }
    if (!s_run || s_run->voices == 2 || s_run->state < 0) return nullptr;
    auto t = std::make_unique<SceneTap>();
    t->run = s_run;
    t->side = left != right ? left < right : int(at >> 15 & 1);  // (each channel has 32,768 samples of ARAM, the left's first)
    s_run->voices++;
    logf("sound", "cutscene %08x: the %s stream starts (voice %08X at %X)", s_run->stream, t->side ? "right" : "left", block,
         at);
    if (!t->side) t->raw[0] = dumpFile(*s_run, "game"), t->raw[1] = dumpFile(*s_run, "mixed");
    SceneTap* out = t.get();
    s_taps[block] = std::move(t);
    return out;
}

s16 sceneSoundMix(SceneTap& t, s16 sample) {
    Run& run = *t.run;
    const u64 n = t.n++;
    s32 out = sample;
    if (run.state.load(std::memory_order_acquire) == 1) {
        const std::vector<Cue>& cues = run.scene->cues;
        // the check before each cue, on the left: what plays is what the pack was made from
        if (!t.side) {
            while (t.check < cues.size() && n >= u64(cues[t.check].checkAt) + kCheck) {
                if (!run.same[t.check]) run.same[t.check] = -1;  // (passed before the pack was ready)
                t.check++, t.error = t.energy = 0;
            }
            if (t.check < cues.size() && n >= cues[t.check].checkAt) {
                const s32 want = cues[t.check].check[n - cues[t.check].checkAt];
                t.error += s64(want - sample) * (want - sample), t.energy += s64(want) * want;
                if (n == u64(cues[t.check].checkAt) + kCheck - 1) {
                    run.same[t.check] = t.error * 25 <= t.energy + 25 * 64 * kCheck ? 1 : -1;
                    if (run.same[t.check] < 0)
                        logf("sound", "cutscene %s #%u: at %.3f s plays another recording (error %.0f, sound %.0f)",
                             run.scene->name.c_str(), cues[t.check].number, n / kRate, std::sqrt(double(t.error) / kCheck),
                             std::sqrt(double(t.energy) / kCheck));
                    t.check++, t.error = t.energy = 0;
                }
            }
        }
        while (t.next < cues.size() && n >= cues[t.next].start) {
            const size_t k = t.next++;
            const Cue& c = cues[k];
            if (!run.how[k]) run.how[k] = decide(run, k);
            if (run.how[k] < 0 || n != c.start) continue;  // (n past it: the pack was ready only now)
            SceneTap::On on{k, c.length, {}};
            on.d.open(run.sound[k].data() + (c.channels == 2 && t.side ? c.bytes : 0), c.bytes);
            t.on.push_back(on);
        }
        for (size_t i = 0; i < t.on.size();) {
            out += t.on[i].d.next();
            if (--t.on[i].left) i++;
            else t.on.erase(t.on.begin() + ptrdiff_t(i));
        }
        out = std::clamp(out, -32768, 32767);
    }
    if (t.raw[0]) {
        const s16 v = s16(out);
        fwrite(&sample, 2, 1, t.raw[0]);
        if (t.raw[1]) fwrite(&v, 2, 1, t.raw[1]);
    }
    return s16(out);
}

// The captions. The game's captions' actor (the cutscenes' and the lines' in play) holds the list of a record: +3C the
// caption that is on or comes next, +40 where the list ends, +4C the scene's time; a caption: its start, its end, who
// speaks, its size, its text (the numbers are little-endian until it is its turn)
namespace {
u32 s_own = 0;          // how many letters of its own the caption being drawn has
bool s_second = false;  // the second page of the one that is on is what shows

std::string textAt(u32 at) {
    std::string t;
    for (; t.size() < 512 && isMem1(at) && rd8(at); at++) t.push_back(char(rd8(at)));
    return t;
}

struct At {
    const Caption* caption = nullptr;
    const Caption::Words* words = nullptr;
};
// the caption there, if it is one of the scene's in play whose line is the PlayStation's, or would be now
At captionAt(u32 at, u32 start) {
    Run* const run = s_run.get();
    if (!run || run->state.load(std::memory_order_acquire) != 1 || run->scene->captions.empty()) return {};
    const auto [first, last] = run->scene->captions.equal_range(start);
    if (first == last) return {};
    const std::string was = textAt(at + 16), here = was + '\0' + settings::languageNow();
    const u32 of = crc32(reinterpret_cast<const u8*>(was.data()), was.size());
    const u32 own = crc32(reinterpret_cast<const u8*>(here.data()), here.size());
    for (auto it = first; it != last; ++it) {
        const Caption& c = it->second;
        auto words = c.words.find(own);
        if (words == c.words.end()) words = c.words.find(of);
        if (words == c.words.end()) continue;
        const Cue& q = run->scene->cues[c.cue];
        if (run->how[c.cue] ? run->how[c.cue] < 0
                            : q.status || run->sound[c.cue].empty() || run->same[c.cue] < 0 || !choice(*run, c.cue))
            return {};
        return {&c, &words->second};
    }
    return {};
}
At captionOf(u32 actor) {
    const u32 at = rd32(actor + 0x3C);
    return isMem1(at) && isMem1(at + 16) ? captionAt(at, rd32(at)) : At{};
}
}  // namespace

u32 sceneCaptionWhen(u32 actor, u32 when, u32 end) {
    const At a = captionOf(actor);
    if (end) {  // (one does not keep the next waiting: either may be the other game's, with other times)
        const u32 at = rd32(actor + 0x3C), next = at + rd32(at + 12);
        if (next > at && next < rd32(actor + 0x40) && isMem1(next + 16)) {
            const u32 raw = rd32(next), start = raw >> 24 | (raw >> 8 & 0xFF00) | (raw << 8 & 0xFF0000) | raw << 24;
            const At b = captionAt(next, start);
            const u32 comes = b.caption ? b.caption->from : start;
            if (!a.caption) return b.caption ? std::min(when, comes) : when;
            if (s32(comes) <= s32(rd32(actor + 0x4C))) return comes;
        }
    }
    if (!a.caption) return when;
    const s32 now = s32(rd32(actor + 0x4C));
    if (end && a.caption->turn && !s_second && !a.words->text[1].empty() && now >= s32(a.caption->turn)) {
        wr32(actor + 0x38, 0);  // (waiting to come on: it does at once, with its second page)
        return 0x7FFFFFFFu;
    }
    const u32 at = end ? a.caption->to : a.caption->from;
    // (it comes on now: from here on the line is one game's, its voice too)
    if (!end && s32(at) <= now && !s_run->how[a.caption->cue]) s_run->want[a.caption->cue] = 1;
    return at;
}

u32 sceneCaptionText(u32 actor, u32 text) {
    s_own = 0, s_second = false;
    const At a = captionOf(actor);
    if (!a.caption) return text;
    const Caption::Words& w = *a.words;
    s_second = a.caption->turn && !w.text[1].empty() && s32(rd32(actor + 0x4C)) >= s32(a.caption->turn);
    logf("sound", "cutscene %s #%u: the caption of the PlayStation's voice, %.2f to %.2f s%s", s_run->scene->name.c_str(),
         s_run->scene->cues[a.caption->cue].number, a.caption->from / 300.0, a.caption->to / 300.0,
         s_second ? ", its second page" : w.text[0].empty() ? " (the same words)" : "");
    if (w.text[0].empty()) return text;
    const std::string& t = w.text[s_second];
    const std::vector<u8>& own = w.own[s_second];
    for (size_t i = 0; i < t.size(); i++) wr8(kWordsAt + u32(i), u8(t[i]));
    wr8(kWordsAt + u32(t.size()), 0);
    for (size_t i = 0; i < own.size(); i++) wr8(kOwnAt + u32(i), own[i]);
    s_own = u32(own.size() / kPicture);
    return kWordsAt;
}

void sceneCaptionShown() { s_own = 0; }

u32 sceneCaptionLetter(u32 code) {
    return s_own && code >= 0x9001u && code <= 0x9000u + s_own ? kOwnAt + (code - 0x9001u) * kPicture : 0;
}

void sceneSoundDone(SceneTap& t, u32 at, u64 list) {
    t.at = at;
    t.list = list;
}

void sceneSoundSaveState(state::Writer& w) {
    w.section("SCNS");
    Run* const run = s_run.get();
    const bool ready = run && run->state.load(std::memory_order_acquire) == 1;
    w.pod(run ? run->stream : 0u);
    w.pod(run ? run->at : u64(0));
    w.pod(run ? run->voices : 0);
    w.vec(ready ? run->how : std::vector<s8>{});
    w.vec(ready ? run->want : std::vector<s8>{});
    w.vec(ready ? run->same : std::vector<s8>{});
    u32 taps = 0;
    for (const auto& [block, t] : s_taps) taps += t->run.get() == run;
    w.pod(run ? taps : 0u);
    for (const auto& [block, t] : s_taps) {
        if (!run || t->run.get() != run) continue;
        w.pod(block), w.pod(t->side), w.pod(t->n), w.pod(u64(t->next));
        w.pod(t->error), w.pod(t->energy), w.pod(u64(t->check)), w.pod(t->at);
        w.pod(u32(t->on.size()));
        for (const SceneTap::On& on : t->on) {
            const u8* const sound = run->sound[on.cue].data();
            w.pod(u32(on.cue)), w.pod(on.left), w.pod(u32(on.d.frame - sound));
            w.pod(on.d.h1), w.pod(on.d.h2), w.pod(on.d.k);
        }
    }
}

void sceneSoundLoadState(state::Reader& r) {
    r.section("SCNS");
    s_run.reset();
    s_taps.clear();
    s_wantsRead = false;
    s_own = 0, s_second = false;
    const u32 stream = r.get<u32>();
    const u64 at = r.get<u64>();
    const int voices = r.get<int>();
    std::vector<s8> how, want, same;
    r.vec(how), r.vec(want), r.vec(same);
    if (stream) {
        sceneSoundPicked(stream);
        if (s_run && at) {  // (here, not on a thread of its own: its next samples are due)
            s_wantsRead = false;
            s_run->at = at;
            prepare(s_run, at);
        }
    }
    Run* const run = s_run.get();
    const bool good = run && run->state == 1 && how.size() == run->how.size() && want.size() == how.size() && same.size() == how.size();
    if (good) run->how = how, run->want = want, run->same = same;
    if (run) run->voices = voices;
    for (u32 left = r.get<u32>(); r.ok && left; left--) {
        const u32 block = r.get<u32>();
        auto t = std::make_unique<SceneTap>();
        t->run = s_run;
        r.pod(t->side), r.pod(t->n);
        t->next = size_t(r.get<u64>());
        r.pod(t->error), r.pod(t->energy);
        t->check = size_t(r.get<u64>());
        r.pod(t->at);
        for (u32 playing = r.get<u32>(); r.ok && playing; playing--) {
            const u32 cue = r.get<u32>(), rest = r.get<u32>(), frame = r.get<u32>();
            const s32 h1 = r.get<s32>(), h2 = r.get<s32>();
            const int k = r.get<int>();
            if (!good || cue >= run->sound.size() || run->sound[cue].empty()) continue;
            const Cue& c = run->scene->cues[cue];
            SceneTap::On on{cue, rest, {}};
            on.d.open(run->sound[cue].data() + (c.channels == 2 && t->side ? c.bytes : 0), c.bytes);
            on.d.frame = run->sound[cue].data() + frame, on.d.h1 = h1, on.d.h2 = h2, on.d.k = k;
            t->on.push_back(on);
        }
        if (good) s_taps[block] = std::move(t);
    }
}

}  // namespace rt
