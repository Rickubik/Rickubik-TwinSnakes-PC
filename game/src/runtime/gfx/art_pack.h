#pragma once
// The optional art (art_pack.cpp): the box covers (caixa/), the side art (bezels/) and the 3D box (caixa3d) are not
// in the installer; they come from the cloud as optional packs, at install or from the game (Select + Start).
#include <cstdint>
#include <filesystem>
#include <string>

namespace rt::gfx {

// where an art folder is: next to the program (older installs) or <install>/Data/arte/<name>; empty: not there
std::filesystem::path artDir(const char* name);
std::filesystem::path artInstallRoot();  // the folder above the program's: an installation's own
bool artCoversHere();  // the box covers and the side art
bool artBoxHere();     // the 3D box (caixa3d)
bool artFacesHere();   // the Codec's faces upscaled (texmods/codec-4k)

enum class ArtState { Idle, Index, Download, Unpack, Done, Failed };
struct ArtProgress {
    ArtState state = ArtState::Idle;
    uint64_t got = 0, total = 0;  // bytes downloaded so far / to download
    std::string message;          // what failed (English, for the log and the menu)
};
ArtProgress artProgress();
// the missing packs, on a worker thread (nothing when one is running); only: that pack alone ("codec-hd")
void artDownloadStart(const std::string& only = {});
void artPoll();  // once a frame: what just landed is taken up at once (the Codec's faces)
// a generation that moves when new art lands: the bezels and the case reload theirs
uint32_t artGeneration();

}  // namespace rt::gfx
