// The PlayStation game's sound effects in play (effect_sound.h).
#include "effect_sound.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>

#include "audio_source.h"
#include "pack_table.h"
#include "runtime.h"

namespace rt {
namespace {
namespace fs = std::filesystem;
using audiosource::What;
using audiosource::Why;

using Coefs = std::array<u16, 16>;
struct Effect {
    u16 number = 0;   // the game's own, the log's
    u16 theirs = 0;   // the PlayStation's
    int who = -1;     // a character's cry: the key of the pack, decided by that character's switch
    u8 status = 0;    // 0 the PlayStation's sound is here, 1 it has none, 2 not made yet
    EffectSound sound;
    u32 heard[2] = {};  // times played: the game's own, the PlayStation's
};
// The PlayStation keeps a cry's number per stage, and the packs up to 2.1.14 took three of the guards' from stages without
// guards: Sniper Wolf's shout for "take this", Ocelot's voice for "huh?", Meryl hurt for "hmm" (issue 17). Known by the
// recording's length: such a one is not taken, and the guard keeps the game's own cry until the pack is a newer one
struct Misplaced {
    u16 first, last, theirs;
    u32 samples;
};
constexpr Misplaced kMisplaced[] = {{296, 299, 0x83, 6922}, {320, 331, 0x88, 28933}, {324, 327, 0x86, 13655}};

struct Pack {
    std::vector<std::string> keys;
    std::map<Coefs, Effect> effects;
    int misplaced = 0;

    // effects.bin, little-endian: "MGSTTEFX", version, effects, sounds; each sound {at, samples}, each effect
    // {coefficients, number, the PlayStation's, who (FF nobody), status, sound, 0}; the samples
    bool load(const fs::path& from, std::string& error) {
        const std::vector<u8> d = readWhole(from / "effects.bin");
        if (d.empty()) return error.clear(), false;  // (a pack from before the effects)
        if (d.size() < 20 || memcmp(d.data(), "MGSTTEFX", 8) != 0) return error = "effects.bin is not one", false;
        if (le32(&d[8]) != 1) return error = "effects.bin is for another version of the port", false;
        const size_t n = le32(&d[12]), sounds = le32(&d[16]), head = 20 + sounds * 8 + n * 40;
        if (n > 8192 || sounds > 4096 || head > d.size()) return error = "effects.bin is damaged", false;
        for (size_t i = 0; i < n; i++) {
            const u8* p = &d[20 + sounds * 8 + i * 40];
            Coefs c;
            for (int k = 0; k < 16; k++) c[k] = u16(le16(p + 2 * k));
            Effect e;
            e.number = u16(le16(p + 32)), e.theirs = u16(le16(p + 34));
            e.who = p[36] == 0xFF ? -1 : p[36], e.status = p[37];
            if (e.status > 2 || (e.who >= 0 && size_t(e.who) >= keys.size()))
                return error = "effects.bin is damaged", false;
            if (!e.status) {
                const size_t s = le16(p + 38);
                if (s >= sounds) return error = "effects.bin is damaged", false;
                const u64 at = le32(&d[20 + s * 8]), len = le32(&d[24 + s * 8]);
                if (!len || at < head || at + len * 2 > d.size()) return error = "effects.bin is incomplete", false;
                for (const Misplaced& m : kMisplaced)
                    if (e.number >= m.first && e.number <= m.last && e.theirs == m.theirs && len == m.samples)
                        e.status = 2;
                if (e.status) misplaced++;
                e.sound.samples.resize(e.status ? 0 : size_t(len));
                for (size_t k = 0; k < e.sound.samples.size(); k++)
                    e.sound.samples[k] = s16(le16(&d[size_t(at) + 2 * k]));
            }
            effects.emplace(c, std::move(e));
        }
        return true;
    }
};

std::mutex s_mutex;  // (the pack is set before the game starts; the mixer reads it on one thread)
std::shared_ptr<Pack> s_pack;
std::string s_folder;

// what was heard in a stage, by the switches: one line as the next one begins
struct Tally {
    std::string stage;
    int theirs = 0, own = 0, absent = 0, pending = 0;
    void line() const {
        if (theirs + own + absent + pending)
            logf(
                "sound",
                "effects in %s: %d PlayStation, %d Twin Snakes as switched, %d the PlayStation game has not, %d not in the pack yet",
                stage.empty() ? "(none)" : stage.c_str(), theirs, own, absent, pending);
    }
} s_tally;
}  // namespace

void effectSoundFound(const std::string& folder, const std::vector<std::string>& characters) {
    std::lock_guard lock(s_mutex);
    if (folder == s_folder && (s_pack || folder.empty())) return;
    s_folder = folder;
    s_pack.reset();
    if (folder.empty()) return;
    auto p = std::make_shared<Pack>();
    p->keys = characters;
    std::string error;
    if (!p->load(fs::path(std::u8string(folder.begin(), folder.end())), error)) {
        if (!error.empty())
            logf("sound", "%s: %s: the effects in play stay the game's own", folder.c_str(), error.c_str());
        return;
    }
    int count[3] = {};
    for (const auto& [c, e] : p->effects) count[e.status]++;
    logf(
        "sound",
        "PSX effects: %d samples of the game's banks have the PlayStation's sound, %d have none there, %d not made yet",
        count[0], count[1], count[2]);
    if (p->misplaced)
        logf("sound",
             "PSX effects: %d of the guards' cries in this pack are other characters' (a pack from before 2.1.15): the "
             "guards keep the game's own there",
             p->misplaced);
    s_pack = std::move(p);
}

int effectSoundCount() {
    std::lock_guard lock(s_mutex);
    int n = 0;
    if (s_pack)
        for (const auto& [c, e] : s_pack->effects) n += !e.status && e.who < 0;
    return n;
}

int effectSoundMisplaced() {
    std::lock_guard lock(s_mutex);
    return s_pack ? s_pack->misplaced : 0;
}

const EffectSound* effectSoundStart(const u16* coefs, double second) {
    std::lock_guard lock(s_mutex);
    if (!s_pack) return nullptr;
    Coefs c;
    std::copy(coefs, coefs + 16, c.begin());
    const auto it = s_pack->effects.find(c);
    if (it == s_pack->effects.end()) {  // (not an effect of the banks: music, speech)
        static std::map<Coefs, int> strange;
        if (envFlag("MGSTT_EFFECTS_LOG") && strange.size() < 200 && !strange[c]++)
            logf("sound", "a sample of no bank at %.2f s: %04X %04X %04X %04X %04X %04X", second, c[0], c[1], c[2],
                 c[3], c[4], c[5]);
        return nullptr;
    }
    Effect& e = it->second;
    const What what = e.who < 0 ? What::Effect : What::Voice;
    const bool wanted = audiosource::ps1(what, e.who), theirs = wanted && !e.status;
    if (const std::string stage = currentStage(); stage != s_tally.stage) {
        s_tally.line();
        s_tally = {};
        s_tally.stage = stage;
    }
    (theirs ? s_tally.theirs : !wanted ? s_tally.own : e.status == 1 ? s_tally.absent : s_tally.pending)++;
    static const bool all = envFlag("MGSTT_EFFECTS_LOG");  // every one of them, not each one's first
    if (++e.heard[theirs] <= 2 || all) {
        char cue[64];
        if (e.status) snprintf(cue, sizeof cue, "%d", e.number);
        else snprintf(cue, sizeof cue, "%d (PlayStation %02X)", e.number, e.theirs);
        audiosource::played("effect", cue, what, e.who < 0 ? "" : s_pack->keys[size_t(e.who)], theirs,
                            e.status == 1   ? Why::Absent
                            : e.status == 2 ? Why::Pending
                                            : Why::Switched,
                            second);
    }
    return theirs ? &e.sound : nullptr;
}

const EffectSound* effectSoundOf(const u16* coefs) {
    std::lock_guard lock(s_mutex);
    if (!s_pack) return nullptr;
    Coefs c;
    std::copy(coefs, coefs + 16, c.begin());
    const auto it = s_pack->effects.find(c);
    return it == s_pack->effects.end() || it->second.status ? nullptr : &it->second.sound;
}

const EffectSound* effectSoundNumber(int number) {
    std::lock_guard lock(s_mutex);
    if (s_pack)
        for (const auto& [c, e] : s_pack->effects)
            if (!e.status && e.theirs == number) return &e.sound;
    return nullptr;
}

}  // namespace rt
