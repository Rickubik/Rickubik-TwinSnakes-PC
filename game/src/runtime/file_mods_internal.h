// What the discs with the mods over them share: the folders and what is asked of them (file_mods.cpp), a disc's table made again
// (file_mods_build.cpp), and what is changed as it is read (file_mods_read.cpp).
#pragma once
#include "file_mods.h"
#include "bytes.h"
#include "cut60_route.h"
#include "dub_cuts.h"
#include <atomic>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <utility>
#include <xxhash.h>
#include "../common/disc_image.h"
#include "characters.h"
#include "game_id.h"
#include "mods.h"
#include "runtime.h"
#include "settings.h"
#include "scene_remake.h"
#include "scene_sound.h"
#include "voice_pack.h"
#include "vr/vr.h"
#include "vr/vr_stage.h"

namespace rt::filemods {
extern std::atomic<int> s_cut60Disc;
extern std::atomic<u64> s_cut60Base;
extern std::atomic<bool> s_cut60Mounted;
namespace fs = std::filesystem;
constexpr u64 kVirtualBase = 0x60000000ull;  // 1.5 GiB: past the end of any GameCube disc (1.36 GiB)
constexpr u32 kAlign = 0x8000;

struct ModFolder {
    std::string name;
    fs::path root;  // where the disc's layout starts (the folder, or its files/)
    bool on = true;
    // lower-case disc path -> the file
    std::map<std::string, fs::path> files;
    std::map<std::string, fs::path> discFiles[2];  // <mod>/disc1, <mod>/disc2: for that disc only (first)
    fs::path dol;  // <mod>/sys/main.dol: the game's main.dol, both discs
    bool scenes = false;  // (a dub's) it has the cutscenes' lines in a pack: scene_sound.h, sceneSoundDub
    unsigned long long bytes = 0;
    fs::path vr;  // (the mod "vr-missions") <mod>/vr: the missions, not files of the disc's (vr/vr.h)
    size_t count() const {
        return files.size() + discFiles[0].size() + discFiles[1].size() + (dol.empty() ? 0 : 1) + (vr.empty() ? 0 : 1);
    }
    bool programOnly() const {
        return !dol.empty() && count() == 1;
    }  // (its main.dol: in from the start of the game or not)
};

struct Replaced {
    u64 voff = 0;  // where it is on the virtual disc
    u64 size = 0;
    fs::path file;
    std::string path;  // as on the disc
    int mod = 0;
    u32 origOff = 0, origSize = 0;  // (the disc's own file: codecRemap)
    std::shared_ptr<const std::vector<u8>> made = {};  // not a file: what the port made (putCharacter)
    bool disc = false;  // not a file: the disc's own, at origOff (mountScenes)
    bool scenes = false;  // the scene pack's streams (scene_remake.h)
    int vr = 0;  // (VR Missions) 1 the title's pack, 2 and 3 the two stages': made when asked for (vr/vr_stage.cpp)
    bool song = false;  // (VR Missions) music
    Parts fromDisc = {};  // (a dub's demo.dat) the scenes that are read from the disc's own: dub_cuts.h
};
// bytes of the disc the game gets changed
struct Patch {
    u64 off = 0;
    u8 bytes[4] = {};
};

struct Overlay {
    const disc::Image* img = nullptr;  // the image it was built for
    u64 imgSize = 0;
    bool built = false;
    u32 fstOff = 0;
    std::vector<u8> fst;  // the FST as the game gets it
    std::vector<Replaced> files;  // by voff
    std::vector<Patch> patches;
    std::map<std::string, size_t> byPath;  // lower-case path -> files index
    std::shared_ptr<voicepack::Mount> voices;  // the PSX voices, a switch per character (voice_pack.h)
    bool voicesTold = false;  // their lines' places are the ones in the game's memory
    u64 signature = 0;  // (signatureNow, as it was built)
};

extern std::mutex s_mutex;
extern std::vector<ModFolder> s_mods;
extern std::vector<size_t> s_replacing;

// the death calls replaced on each disc: their FST entry, the disc's place and the mod's
struct DeathCall {
    u32 entry = 0;
    u32 discOff = 0, discSize = 0, modOff = 0, modSize = 0;
};
extern std::vector<DeathCall> s_death[2];
struct DeathDraw {
    int mod = -1;  // the recording the FST in memory names: 1 the mod's, 0 the game's, -1 not drawn yet
    int run = 0;
    bool heard = false;  // a death call was read since the last draw
    u64 lastMs = 0, seed = 0;
    unsigned draws = 0, modDraws = 0;
};
extern DeathDraw s_draw;

bool deathCallPath(const std::string& rel);

// open replacement files (the drive reads one file in many pieces)
struct Open {
    fs::path path;
    std::ifstream in;
    u64 used = 0;
};
extern std::vector<std::unique_ptr<Open>> s_open;
extern u64 s_useClock;
std::string lower(std::string s);
std::string u8str(const fs::path& p);
fs::path pathOf(const std::string& s);
void put32(u8* p, u32 v);
bool readReplaced(const Replaced& r, u64 at, u8* dst, u32 len);
extern std::atomic<bool> s_characterOn;
// a replaced file as the drive gives it: the mod's, and the disc's own where that is the one to read
bool readMounted(disc::Image& img, const Replaced& r, u64 at, u8* dst, u32 len);
// The heliport's sound bank is on the first disc alone. With the second in the drive its two files, kept from the first,
// go past the end of the disc; the game's table has no room for a line more, so while a mission's stage is the one asked
// for they have the lines of a bank only the story there loads (vrStageAsked)
struct Lent {
    u32 entry = 0, name = 0, off = 0, size = 0, vrOff = 0,
        vrSize = 0;  // the line, its name's place; the disc's, theirs
};
extern std::vector<Lent> s_lent;
void ptbrSavePrompt(const Replaced& r, u64 at, u8* d, u32 n);
void followVoices(Overlay& o, bool inMemory);
u64 signatureNow();
void build(Overlay& o, disc::Image& img, int number);
u64 codecRemap(disc::Image& img, const Replaced& r, u64 at, u32 len);
void codecStamp(disc::Image& img, const Replaced& r, u64 at, u8* d, u32 n);
extern const void* s_audioFor[2];
extern u64 s_audioImgSize[2];
extern int s_lastAudioKind;
extern int s_pcmSourceKind;
void audioSpansBuild(const Overlay& o, disc::Image& img, int number);
int audioKindAt(int number, u64 off);
unsigned long long signature(int number);

// Each file of a disc's table (its FST, as the game reads it): file(its number, its path, its place, its size). False: the
// table is cut short.
template <class File>
bool eachFile(const std::vector<u8>& fst, const File& file) {
    if (fst.size() < 12) return false;
    const u32 n = be32(&fst[8]);
    if (u64(n) * 12 > fst.size()) return false;
    const char* names = reinterpret_cast<const char*>(fst.data()) + size_t(n) * 12;
    const size_t namesLen = fst.size() - size_t(n) * 12;
    std::vector<std::pair<std::string, u32>> dirs{{"", n}};
    for (u32 i = 1; i < n; i++) {
        while (dirs.size() > 1 && i >= dirs.back().second) dirs.pop_back();
        const u8* e = &fst[size_t(i) * 12];
        const u32 no = be32(e) & 0xFFFFFF;
        if (no >= namesLen) continue;
        const std::string path = dirs.back().first + std::string(names + no, strnlen(names + no, namesLen - no));
        if (e[0]) dirs.push_back({path + "/", be32(e + 8)});
        else file(i, path, be32(e + 4), be32(e + 8));
    }
    return true;
}

}  // namespace rt::filemods
