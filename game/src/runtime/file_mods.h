// File mods: folders in the mods folder (user/mods/<name>/, next to the saves) holding files laid
// out like the disc's (audio/stream/..., shared/...; a mod made from an extracted disc may keep
// them under files/), which the game loads instead of the disc's: a sound track, translated text,
// models. Any size; disc 1 and disc 2 both take a file whose path they have. Files the disc does
// not have are left out (and listed in the log). A replaced main.dol is not supported; a replaced
// module (shared/mgso.rel) is: its changed functions run in the interpreter (code_patch.cpp).
#pragma once
#include <string>
#include <vector>

#include "ctx.h"

namespace disc {
class Image;
}

namespace rt::filemods {

struct Mod {
    std::string name;      // the folder's name
    bool on = true;        // settings mods_off: the ones switched off
    size_t files = 0;      // files in it
    size_t replacing = 0;  // files it replaces on the disc in the drive (once the game read that disc)
    unsigned long long bytes = 0;
};

std::string modsDir();  // user/mods/
void init();            // at start: the mods there (logged)
std::vector<Mod> list();
bool has(const std::string& name, const std::string& path);  // the mod has that file, for both discs (a disc's path)
void refresh();  // the folder looked at again (at most every 2 s; only before the game starts)
// on / off (settings mods_off): takes effect at the next start of the game (now, in the launcher)
void setOn(const std::string& name, bool on);
bool locked(const std::string& name);  // in development: always off, not switchable (the PSX Codec voices)
// the PSX voices (voice_pack.h): the settings' choice passed on (every frame of the menu's thread), and the lines in
// play following it (each retrace, on the game's thread)
void voicesWanted();
void voicesTick();
// main.cpp's index of the disc's files: the file a place of theirs belongs to ("path+0xoffset", "" if none), and a
// file's own length (vox.dat's in the table reaches to the calls' places past the disc)
std::string voiceFileAt(int discNumber, u64 off);
u32 fileLength(int discNumber, const std::string& path, u32 length);
bool changedSinceStart();  // a mod switched since the game started (the menu: restart to apply)
// the character setting changed: at the next start of the game (now, in the launcher)
void characterChanged();
bool characterOn();  // somebody's body is in Snake's packs in this run (cpu.cpp residentRoom)

// main.cpp discRead, under the drive's lock: the disc's FST with the replaced files pointing past
// the end of the disc, where their data comes from the mods' files; everything else from img
bool read(disc::Image& img, int discNumber, u64 off, void* dst, u32 len);
// a file as the game would load it, if a mod replaces it (the disc in the drive): false if not
bool replacement(int discNumber, const std::string& path, std::string& out);
// the name of the mod that replaces that file on the disc in the drive (empty: the disc's own)
std::string replacedBy(int discNumber, const std::string& path);
// main.dol from the first mod (by name) that is on and has <mod>/sys/main.dol: false if none.
// bootDisc loads it instead of the disc's; its changed functions run in the interpreter unless the
// build was made from it (code_patch.cpp)
bool mainDol(std::string& out, std::string* modName = nullptr);
// (VR Missions) the file mod "vr-missions" (vr/vr.h): on (and not left out by MGSTT_VR_MISSIONS=0);
// the game told 32 MiB while it is on (MGSTT_VR_MEM32=0: 24 MiB)
bool vrMissionsOff();
bool vrMissionsOn();
void vrStageAsked(const std::string& stage);  // cut_trim.cpp: every stage as it is asked for
bool vrMissionsMem32();
// the mod whose main.dol the game booted ("" if the disc's): bootDisc sets it; the camera mod's
// R3 toggle is on while it is set (input.cpp)
void setBootDol(const std::string& modName, const std::string& program);
const std::string& bootDol();
bool cameraModThere();  // there is such a mod in the mods folder, on or off
void gameStarted();  // bootDisc: switching mods from now on applies at the next start
// What the mods make of that disc's files, as one number: a save state holds the disc's table as the game read it, so it
// goes on only with the same, and with the program the game started with (the camera mod's or the disc's: its code is in the
// state too). And one loaded: the table in memory is its own (the switches of now are told to it again)
unsigned long long signature(int discNumber);
void stateLoaded();

// (separate volumes for effects, music and speech) what the last read carried, from the
// FST as the game sees it (mods' files included): 1 music (audio/stream/NNNN with NNNN < 200), 2 speech (the other
// streams, vox.dat, demo.dat, movie.dat), 0 anything else. hw.cpp's drive DMA marks the memory it wrote with it
int lastReadAudioKind();
// the piece of the soundtrack last read: its number on the disc (0: none yet) and the mod it is from ("": the disc's own)
struct Music {
    int number = 0;
    std::string mod;
    int classic = 0;  // how many of this disc's the Classic OST mod has, as the game started (0: it was off)
};
Music musicNow();
// the kind of the sound the game decodes on the CPU (44.1 kHz PCM16 stream voices: the briefing's lines, the
// cutscenes', the movies'): the last source read - movie.dat 1 (music), demo.dat / vox.dat 2 (speech)
int pcmStreamKind();

}  // namespace rt::filemods
