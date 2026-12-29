// VR Missions: the PlayStation game's sounds that only these missions have (the Ninja's, the title's). The Twin Snakes'
// banks have none of them, so the port plays them itself, into the game's own output: vr/shared/sounds.bin, made by the
// converter from the player's PlayStation disc.
#include "vr_core.h"
#include "../bytes.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>

#include "../runtime.h"
#include "../settings.h"

namespace rt::vr {
namespace {

struct Sound {
    std::vector<s16> samples;
    u32 rate = 32000;
};
struct Voice {
    const Sound* of;
    double at;
    float left, right;
    bool again;
    u32 key;
};
constexpr size_t kVoices = 16;
constexpr float kNear = 3000, kFar = 24000;

std::map<u32, Sound> s_sounds;
std::vector<Voice> s_voices;
std::mutex s_mutex;


}  // namespace

// "MGSTTVRS", version, how many; each {set << 16 | number, rate, first sample, how many}; the samples (all little-endian)
void soundsFrom(const std::string& folder) {
    std::lock_guard lock(s_mutex);
    s_sounds.clear(), s_voices.clear();
    std::ifstream in(std::filesystem::path(std::u8string(folder.begin(), folder.end())) / "shared" / "sounds.bin",
                     std::ios::binary);
    std::vector<u8> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    contentChanged(folder + "/shared/sounds.bin", d);
    if (d.size() < 16 || memcmp(d.data(), "MGSTTVRS", 8) != 0 || le32(&d[8]) != 1) return;
    const size_t n = le32(&d[12]), head = 16 + 16 * n;
    if (n > 4096 || head > d.size()) return;
    for (size_t i = 0; i < n; i++) {
        const u8* p = &d[16 + 16 * i];
        const u64 at = head + 2 * u64(le32(p + 8)), count = le32(p + 12);
        if (!count || !le32(p + 4) || at + 2 * count > d.size()) continue;
        Sound s;
        s.rate = le32(p + 4), s.samples.resize(size_t(count));
        for (size_t k = 0; k < size_t(count); k++)
            s.samples[k] = s16(d[size_t(at) + 2 * k] | d[size_t(at) + 2 * k + 1] << 8);
        s_sounds.emplace(le32(p), std::move(s));
    }
    logf("vr", "%zu sounds of the PlayStation's own", s_sounds.size());
}

bool sound(u32 set, u32 number, const float* at, float volume, bool again) {
    std::lock_guard lock(s_mutex);
    const auto it = s_sounds.find(set << 16 | number);
    if (it == s_sounds.end()) return false;
    float left = volume, right = volume;
    if (float p[3]; at && snakePos(p)) {
        const float far = std::hypot(at[0] - p[0], at[2] - p[2]);
        const float v = volume * std::clamp(1 - (far - kNear) / (kFar - kNear), 0.f, 1.f);
        // to the side it comes from, as the picture is seen
        const float look[2] = {now.camAt[0] - now.camEye[0], now.camAt[2] - now.camEye[2]},
                    l = std::hypot(look[0], look[1]);
        const float side =
            l > 1 ? std::clamp(((at[0] - p[0]) * -look[1] + (at[2] - p[2]) * look[0]) / l / 12000, -0.7f, 0.7f) : 0;
        left = v * std::min(1.f, 1 - side), right = v * std::min(1.f, 1 + side);
        if (v <= 0) return true;
    }
    if (s_voices.size() >= kVoices) s_voices.erase(s_voices.begin());
    s_voices.push_back({&it->second, 0, left, right, again, it->first});
    static std::map<u32, int> told;
    if (told[it->first]++ < 2) logf("vr", "sound %u of set %u", number, set);
    return true;
}

// The giant's stages, the last of the mysteries and the Ninja's have banks of their own on the disc, where from 197 on (and
// some before) the numbers are other sounds: what is in theirs is theirs, and what is not there is not heard
bool stageSound(u32 number, const float* at, float volume) {
    const int n = now.stage;
    const u32 own = n == 128 || n == 129   ? kGiantSounds
                    : n == 145             ? kLastSounds
                    : n >= 155 && n <= 157 ? kNinjaRooms
                                           : 0;
    if (own && sound(own, number, at, volume)) return true;
    return (!own || number < 197) && sound(kRoomSounds, number, at, volume);
}

void soundStop(u32 set, u32 number) {
    std::lock_guard lock(s_mutex);
    std::erase_if(s_voices, [&](const Voice& v) { return v.key == (set << 16 | number); });
}

bool soundBlock(u32 frames, u32 rate, std::vector<float>& out) {
    std::lock_guard lock(s_mutex);
    if (s_voices.empty() || !rate) return false;
    out.assign(size_t(frames) * 2, 0);
    const float e = float(std::clamp(settings::get().volumeEffects, 0, 100)) / 100.f;
    for (Voice& v : s_voices) {
        const std::vector<s16>& s = v.of->samples;
        const double step = double(v.of->rate) / rate;
        for (u32 i = 0; i < frames; i++, v.at += step) {
            if (v.at >= double(s.size() - 1)) {
                if (!v.again) break;
                v.at = 0;
            }
            const size_t k = size_t(v.at);
            const float f = float(v.at - double(k)),
                        x = (float(s[k]) + (float(s[std::min(k + 1, s.size() - 1)]) - float(s[k])) * f) * e * e;
            out[2 * i] += x * v.left, out[2 * i + 1] += x * v.right;
        }
    }
    std::erase_if(s_voices, [](const Voice& v) { return !v.again && v.at >= double(v.of->samples.size() - 1); });
    return true;
}

}  // namespace rt::vr
