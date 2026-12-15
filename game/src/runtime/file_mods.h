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
void refresh();  // the folder looked at again (at most every 2 s; only before the game starts)
// on / off (settings mods_off): takes effect at the next start of the game (now, in the launcher)
void setOn(const std::string& name, bool on);
bool locked(const std::string& name);  // in development: always off, not switchable (the PSX Codec voices)
bool changedSinceStart();  // a mod switched since the game started (the menu: restart to apply)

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
// (VR Missions) the file mod "vr-missions" (vr_missions.inc): on (and not left out by MGSTT_VR_MISSIONS=0);
// the game told 32 MiB while it is on (MGSTT_VR_MEM32=0: 24 MiB); its journal saved every second (hw.cpp onVi)
bool vrMissionsOff();
bool vrMissionsOn();
bool vrMissionsMem32();
void vrMissionsRetrace();
// the main.dol chosen (a path): the VR Missions' one without the camera while the camera mod is off
std::string vrMissionsDol(const std::string& chosen);
// the mod whose main.dol the game booted ("" if the disc's): bootDisc sets it; the camera mod's
// R3 toggle is on while it is set (input.cpp)
void setBootDol(const std::string& modName);
const std::string& bootDol();
void gameStarted();  // bootDisc: switching mods from now on applies at the next start

// (separate volumes for effects, music and speech) what the last read carried, from the
// FST as the game sees it (mods' files included): 1 music (audio/stream/NNNN with NNNN < 200), 2 speech (the other
// streams, vox.dat, demo.dat, movie.dat), 0 anything else. hw.cpp's drive DMA marks the memory it wrote with it
int lastReadAudioKind();
// the kind of the sound the game decodes on the CPU (44.1 kHz PCM16 stream voices: the briefing's lines, the
// cutscenes', the movies'): the last source read - movie.dat 1 (music), demo.dat / vox.dat 2 (speech)
int pcmStreamKind();

}  // namespace rt::filemods
