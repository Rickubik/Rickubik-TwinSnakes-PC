// The PlayStation game's English voices, with a switch per character (AUDIO > PSX AUDIO MOD): mods/ps1-voices.
//
// The game plays whole recordings: a Codec call is one bank of vox.dat with everybody in it, a line spoken in play one
// file of shared/audio/stream. The pack (voices.idx, the tables; voices.bin, the sound) has each call for every
// combination of who speaks in it, with the PlayStation's voice for those and The Twin Snakes' for the others, and the
// captions that go with each, in every language. Nothing of the disc is written to: the pack's sound gets places past
// the end of the disc (as a mod's files do, file_mods.h) and what the game reads names them:
//
//   codec.dat  the calls' scripts. A script is read whole when a contact is dialled: the calls in it that have a
//              PlayStation voice switched on name the call's own place, and their captions are the PlayStation's words
//              (in the language the text is in, packed again in the room the script's texts have).
//   vox.dat    a call's place holds the version its script was read with: a call that is playing never changes, the
//              next one follows the switches. The captions of the lines in play stand in their own place of the file.
//   the lines  the entry of the line's file in the disc's file table names the version the switches ask for.
//
// So a switch is heard from the next call or line on, without a restart. The disc's codec.dat and vox.dat, or the
// Brazilian translation's, are known by their size and checksum: with any other (another translation, a dub) the pack
// is left out, and status() says so.
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "ctx.h"

namespace rt::voicepack {

constexpr const char* kFolder = "ps1-voices";  // in the mods folder

struct Speaker {
    std::string key;  // in the settings (ps1_voices) and in the pack
    int calls = 0;    // Codec calls with his voice
    int lines = 0;    // lines spoken in play
    int scenes = 0;   // lines in the cutscenes (scene_sound.h)
};

// --- the pack and the player's choice ---
void found(const std::string& folder);    // the pack's folder ("" none): its tables are read and checked, once a folder
bool installed();                         // there, and good
std::vector<Speaker> speakers();          // in the pack's order, only those with a voice in it
enum class Mode { List, All, None };      // the settings' list, everybody (ENGLISH (PSX)), nobody (the Spanish dub)
void want(Mode mode, const std::string& list);  // (any thread, every frame: cheap)
unsigned wanted();                        // a bit per key of the pack

// the settings' list ("naomi|ninja"): one key in it, and the list with it switched
bool listed(const std::string& list, const std::string& key);
std::string switched(const std::string& list, const std::string& key, bool on);

enum class Status { NotReadYet, InUse, NotInstalled, Damaged, OtherFiles, NoRoom, Dub };
Status status();  // on the disc in the drive
void setStatus(Status s);

// --- the drive's side (file_mods.cpp) ---
// The disc as the game would have it without the pack
struct Disc {
    std::vector<u8>* fst = nullptr;                       // its file table (changed by the mount)
    std::function<u32(const char* path)> entry;           // a file's entry there, 0 if the disc does not have it
    std::function<bool(u32 entry, u64 at, u8* to, u32 n)> read;  // from the disc's file, or from the mod's in its place
    std::function<void(std::vector<u8>& codec)> prepare;  // (file_mods.cpp's own corrections of a mod's codec.dat)
    std::function<int()> language;                        // the text's: 1 en, 2 fr, 3 de, 4 it, 5 es / pt-br, 7 ja / ko
    u32 voxAt = 0, voxRoom = 0;                           // the disc's own place of vox.dat, and its length there
    u64 tail = 0;                                         // the first place free after the mods' files
    std::vector<std::pair<u64, u64>> free;                // other places nothing uses (start, end)
};

struct Pack;
class Mount {
public:
    // nullptr with the reason in `why`
    static std::shared_ptr<Mount> make(Disc disc, Status& why);

    // `len` bytes at `off`, as far as they are the pack's: how many were given (0: not a place of the pack's)
    u32 read(u64 off, u8* to, u32 len, bool& ok);
    // where the pack's first place after `off` starts (a read of the disc stops there), ~0 if none
    u64 next(u64 off) const;

    // The lines in play follow the switches: true if their files' entries changed. each() then gives, for every file,
    // its entry in the table, all its places (offset, length; [0] the disc's) and the one it has now
    bool follow();
    struct LineFile {
        u32 entry = 0;
        u16 line = 0;
        std::vector<std::pair<u32, u32>> places;
        size_t now = 0;
        std::string path;
    };
    const std::vector<LineFile>& lineFiles() const { return m_files; }
    void writeTable(std::vector<u8>& fst) const;  // (the lines' entries, vox.dat's)

    // the file a place of the pack's belongs to ("shared/vox.dat+0x..."), "" if it is not one
    std::string fileAt(u64 off) const;
    struct Span {
        u64 off, end;
        bool codec;  // (vox.dat's sound, else a line's file)
    };
    std::vector<Span> spans() const;  // every place with speech in it (the volumes)
    u32 voxAt() const { return m_voxAt; }
    u32 voxSize() const { return m_voxSize; }

private:
    struct Extent {
        u64 at = 0;
        u32 size = 0;
        u32 what = 0;  // the call, or the line's file
        u8 version = 0;
        bool line = false;
    };
    struct Inside {  // in vox.dat's own room: a call whose versions all fit in its place, or a line's captions
        u32 at = 0, size = 0;
        u32 what = 0;
        bool line = false;
    };
    void compose(u32 mask, int language);
    void scriptRead(u32 at, u32 len);
    bool callBytes(u32 call, u8 version, u32 at, u8* to, u32 len);
    bool insideVox(u32 at, u8* to, u32 len);
    const Extent* extentAt(u64 off) const;

    mutable std::mutex m_mutex;
    std::shared_ptr<Pack> m_pack;
    Disc m_disc;
    int m_base = -1;
    u32 m_codecEntry = 0, m_voxEntry = 0;
    u64 m_codecAt = 0;
    u32 m_voxAt = 0, m_voxSize = 0, m_voxEnd = 0;
    std::vector<u8> m_original, m_codec;  // codec.dat, and as the game gets it
    u32 m_mask = 0;                       // what m_codec was made for
    int m_language = -1;
    u32 m_codecNext = 0;                  // where the last read of codec.dat ended, and when
    u64 m_codecMs = 0;
    std::vector<u8> m_version, m_playing;  // per call: in m_codec, and in the script last read
    std::vector<u32> m_place;              // per call: its place's sector in vox.dat (0: the one it has)
    std::vector<Extent> m_extents;         // by place
    std::vector<Inside> m_inside;          // by place
    std::vector<LineFile> m_files;
    u32 m_lineMask = 0;
};

}  // namespace rt::voicepack
