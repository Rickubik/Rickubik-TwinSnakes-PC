// A save state's file: a header (the build, the mods and the host layout it needs, when and where it was saved, and its own
// checksum) and the snapshot, compressed with zstd. savestate.cpp says what the snapshot is and whether this game can
// load it.
#pragma once
#include <cstdio>
#include <string>
#include <vector>

#include "ctx.h"

namespace rt::state {

constexpr u32 kVersion = 6;  // 2: the port arena (memory.cpp); 3: RetroAchievements progress;
// 4: MEM1's heap extension (memory.cpp, hle_game.cpp); 5: the VR Missions;
// 6: the cutscene and the PlayStation's sounds that play, the mods, where it was saved
struct Header {
    char magic[4];  // "MGST"
    u32 version;
    char game[8];  // the edition
    u64 exeBase, exeHash, guestBase, stacksBase;
    u64 savedTb;  // host time base when saved (timers move by the difference)
    s64 savedUnix;  // wall clock (the menu shows it)
    u64 payloadSize, payloadHash, compressedSize;
    // (from version 6 on)
    u64 mods;  // the disc's files as the mods of then made them (filemods::signature)
    u32 disc;  // the one in the drive, 0 or 1
    u32 reserved;
    char place[40];  // the area, as stagearea names it
    u64 own;  // the checksum of all the above
};
static_assert(sizeof(Header) == 152);

enum class Written { Yes, NoRoom, Failed };
// Fills in what the header says of the snapshot. It is written beside `path` and takes its place only when it is whole:
// what was there stays otherwise. `bytes`: how much was written; `why`: for the log.
Written writeFile(const std::string& path, Header h, const std::vector<u8>& payload, u64& bytes, std::string& why);
// false when the file is not a state, or is cut short; one of another version is only known by its version
bool readHeader(FILE* file, Header& h, const std::string& path);
bool sealed(const Header& h);  // the header's own checksum is right
// the snapshot, after the header; false (and nothing in `out`) when it is not the one that was written
bool readPayload(FILE* file, const Header& h, std::vector<u8>& out);

}  // namespace rt::state
