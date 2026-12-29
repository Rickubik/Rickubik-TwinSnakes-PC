// VR Missions: the records, in the profile (vr-missions.dat), never in the game's saves nor in save states: the three best
// times of each mission, in sixtieths of a second. A text file, a line a mission: its number and the times; another player's
// are 1000 further on for each. Who was last chosen to play is there too. The file of
// before (one time each, a copy of the first VR code's memory) is read too, and kept as vr-missions.v1.dat.
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

#include "../file_mods.h"
#include "../mods.h"
#include "vr_core.h"
#include "vr_player.h"

namespace rt::vr {
namespace {

namespace fs = std::filesystem;
constexpr const char* kHead = "VR Missions records 2";

std::map<int, std::array<u32, 3>> s_best;
bool s_read = false, s_changed = false;
u32 s_times = 0;
int s_player = 0;  // who plays, as last chosen

fs::path file(const char* name = "vr-missions.dat") {
    const std::string d = mods::userDir();
    return fs::path(std::u8string(d.begin(), d.end())) / name;
}

void readOld(const std::string& d) {  // 'VRPC', 0x40: a time for each of 300 missions, big endian, ~0 none
    const auto word = [&](size_t at) {
        return u32(u8(d[at])) << 24 | u32(u8(d[at + 1])) << 16 | u32(u8(d[at + 2])) << 8 | u8(d[at + 3]);
    };
    for (int i = 0; i < 300; i++) {
        const u32 t = word(0x40 + 4 * size_t(i));
        if (t && t < 360000u) s_best[i] = {t, kNoTime, kNoTime};  // (up to 100 minutes; the last ones held test data)
    }
    std::error_code ec;
    fs::copy_file(file(), file("vr-missions.v1.dat"), fs::copy_options::skip_existing, ec);
}

void readAll() {
    if (s_read) return;
    s_read = true;
    std::ifstream in(file(), std::ios::binary);
    const std::string d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (d.size() == 0x40 + 4 * 300 && d.compare(0, 4, "VRPC") == 0) readOld(d);
    else if (d.compare(0, strlen(kHead), kHead) == 0) {
        size_t at = d.find('\n');
        while (at != std::string::npos && ++at < d.size()) {
            int slot = 0;
            u32 t[3];
            if (sscanf(d.c_str() + at, "%d %u %u %u", &slot, &t[0], &t[1], &t[2]) == 4)
                s_best[slot] = {t[0], t[1], t[2]};
            else if (sscanf(d.c_str() + at, "player %d", &slot) == 1 && slot >= 0 && slot <= kOutfits) s_player = slot;
            at = d.find('\n', at);
        }
    }
    logf("vr", "VR Missions: %zu missions with a record", s_best.size());
}

}  // namespace

// Each has his own: Snake's (and the Ninja's, in the missions made for him) are the disc's own list
int recordSlot(const Mission* q, int slot, int who) {
    return who == kSnakeHimself || ninjaMission(q) ? slot : slot + 1000 * who;
}

int playerKept() {
    readAll();
    return s_player;
}
void playerKeep(int who) {
    readAll();
    s_changed |= who != s_player;
    s_player = who;
}

u32 best(int slot, int place) {
    readAll();
    const auto it = s_best.find(slot);
    return it == s_best.end() || place < 0 || place > 2 ? kNoTime : it->second[size_t(place)];
}

void recordClear(int slot, u32 time) {
    readAll();
    if (slot < 0) return;
    auto& b = s_best.try_emplace(slot, std::array<u32, 3>{kNoTime, kNoTime, kNoTime}).first->second;
    u32 t[4] = {b[0], b[1], b[2], time};
    std::sort(t, t + 4);
    std::copy(t, t + 3, b.begin());
    s_changed = true;
    s_times++;
}
u32 recordsChanged() {
    readAll();
    return s_times;
}
void recordsWrite() {
    readAll();
    s_changed = true;
    recordsTick();
}

// (every retrace) the file written once something changed
void recordsTick() {
    if (!s_changed) return;
    s_changed = false;
    const fs::path to = file();
    fs::path tmp = to;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << kHead << '\n';
        if (s_player) out << "player " << s_player << '\n';
        for (const auto& [slot, t] : s_best) out << slot << ' ' << t[0] << ' ' << t[1] << ' ' << t[2] << '\n';
        out.flush();
        if (!out) {
            logf("vr", "VR Missions: the records cannot be written");
            return;
        }
    }
    std::error_code ec;
    fs::rename(tmp, to, ec);
    if (ec) logf("vr", "VR Missions: the records cannot be written (%s)", ec.message().c_str());
}

}  // namespace rt::vr
