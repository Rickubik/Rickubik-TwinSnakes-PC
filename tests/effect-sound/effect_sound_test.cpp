// cl /std:c++20 /EHsc /I game/src/runtime tests/effect-sound/effect_sound_test.cpp game/src/runtime/effect_sound.cpp game/src/runtime/pack_table.cpp
// The pack of the PlayStation's effects, made here (no sound of either game): whose sound an effect gets, by the switches;
// the guards' cries that an old pack has from other characters; a pack cut short or of another kind.
#include "effect_sound.h"

#include <cstdarg>
#include <cstring>

#include "../damaged/damaged.h"
#include "audio_source.h"
#include "runtime.h"

static bool s_effects = true, s_guards = true;  // the switches
static std::string s_log, s_played;

namespace rt {
void logf(const char*, const char* fmt, ...) {
    char line[600];
    va_list a;
    va_start(a, fmt);
    vsnprintf(line, sizeof line, fmt, a);
    va_end(a);
    s_log += std::string(line) + "\n";
}
bool envFlag(const char*) { return true; }
std::string currentStage() { return "area01a"; }
u32 crcOf(const u8*, size_t, u32) { return 0; }  // (pack_table.cpp's, for tables this pack has not)
namespace audiosource {
bool ps1(What what, int who) { return what == What::Effect ? s_effects : who == 1 && s_guards; }
void played(const char*, const std::string& cue, What, const std::string& who, bool fromPs1, Why, double) {
    s_played = cue + "|" + who + "|" + (fromPs1 ? "ps1" : "own");
}
}  // namespace audiosource
}  // namespace rt

namespace {
struct Entry {
    int number, theirs, who, status;
    uint32_t samples;
};
// a pack of these, each sound's samples all its entry's place + 1
Bytes pack(const std::vector<Entry>& list, int version = 1) {
    Bytes b;
    for (const char c : std::string("MGSTTEFX")) b.push_back(uint8_t(c));
    add(b, uint64_t(version), 4, false), add(b, list.size(), 4, false), add(b, list.size(), 4, false);
    size_t at = 20 + list.size() * 48;
    for (const Entry& e : list) add(b, at, 4, false), add(b, e.samples, 4, false), at += e.samples * 2;
    for (size_t i = 0; i < list.size(); i++) {
        for (int k = 0; k < 16; k++) add(b, i * 16 + size_t(k), 2, false);
        add(b, uint64_t(list[i].number), 2, false), add(b, uint64_t(list[i].theirs), 2, false);
        b.push_back(uint8_t(list[i].who)), b.push_back(uint8_t(list[i].status)), add(b, i, 2, false);
    }
    for (size_t i = 0; i < list.size(); i++)
        for (uint32_t k = 0; k < list[i].samples; k++) add(b, i + 1, 2, false);
    return b;
}
const rt::EffectSound* start(size_t i) {
    rt::u16 c[16];
    for (int k = 0; k < 16; k++) c[k] = rt::u16(i * 16 + size_t(k));
    return rt::effectSoundStart(c, 1.0);
}
fs::path s_folder;
void load(const Bytes& b) {
    static int n = 0;
    const fs::path at = s_folder / std::to_string(n++);
    fs::create_directories(at);
    write(at / "effects.bin", b);
    s_log.clear();
    rt::effectSoundFound(at.string(), {"snake", "guardas"});
}
}  // namespace

int main() {
    s_folder = fs::temp_directory_path() / ("mgstt-effect-sound-" + std::to_string(std::random_device{}()));
    // a door, a guard's cry, one the PlayStation has not, one not made yet
    load(pack({{68, 0x5B, 0xFF, 0, 500}, {272, 0x8E, 1, 0, 700}, {92, 0, 0xFF, 1, 1}, {2094, 0, 0xFF, 2, 1}}));
    check(rt::effectSoundMisplaced() == 0, "a good pack has nobody else's cry");
    for (const bool effects : {false, true})
        for (const bool guards : {false, true}) {
            s_effects = effects, s_guards = guards;
            const std::string how = " (effects " + std::to_string(effects) + ", guards " + std::to_string(guards) + ")";
            const rt::EffectSound *door = start(0), *cry = start(1);
            check(!!door == effects && (!door || door->samples == std::vector<rt::s16>(500, 1)), "the door" + how);
            check(!!cry == guards && (!cry || cry->samples == std::vector<rt::s16>(700, 2)), "the cry" + how);
            check(!start(2) && !start(3) && !start(9), "what the pack has not is the game's own" + how);
        }
    // the guards' cries as the packs up to 2.1.14 had them (other characters': 16 of them) and as they are now
    const auto cries = [](uint32_t takeThis, uint32_t huh, uint32_t hmm) {
        std::vector<Entry> l;
        for (int n = 296; n <= 299; n++) l.push_back({n, 0x83, 1, 0, takeThis});
        for (int n = 320; n <= 331; n++) l.push_back({n, n / 4 == 81 ? 0x86 : 0x88, 1, 0, n / 4 == 81 ? hmm : huh});
        l.push_back({268, 0x91, 1, 0, 6922});  // (another cry, as long as a wrong one)
        l.push_back({1695, 0x83, 0, 0, 6922});  // (Sniper Wolf's own, where it belongs)
        return l;
    };
    s_effects = s_guards = true;
    load(pack(cries(6922, 28933, 13655)));
    check(rt::effectSoundMisplaced() == 16, "an old pack: sixteen cries refused");
    check(s_log.find("16 of the guards' cries") != std::string::npos, "and the log says so");
    for (size_t i = 0; i < 16; i++) {
        check(!start(i), "an old pack's cry " + std::to_string(i) + " is the game's own");
        check(s_played.ends_with("|guardas|own"), "and is written so");
    }
    check(start(16) != nullptr, "the other cries of an old pack stay");
    load(pack(cries(20060, 6154, 5803)));
    check(rt::effectSoundMisplaced() == 0 && s_log.find("other characters'") == std::string::npos, "a new pack: none");
    for (size_t i = 0; i < 17; i++) check(start(i) != nullptr, "a new pack's cry " + std::to_string(i));
    // damaged: never a sound, never more memory than the file's
    const Bytes whole = pack(cries(200, 61, 58));
    load(whole);
    check(rt::effectSoundMisplaced() == 0 && start(3), "the small one is whole");
    for (const size_t n : cuts(whole.size(), 900, 60)) {
        load(Bytes(whole.begin(), whole.begin() + std::ptrdiff_t(n)));
        check(!start(3) && rt::effectSoundCount() == 0, "cut to " + std::to_string(n));
    }
    load(pack(cries(200, 61, 58), 2));
    check(!start(3), "of another version");
    rt::effectSoundFound("", {});
    check(!start(3) && !rt::effectSoundMisplaced(), "no pack");
    fs::remove_all(s_folder);
    return result();
}
