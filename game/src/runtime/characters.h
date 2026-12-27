// Playable characters: another of the game's own people in Snake's place, made from the player's own disc when the
// game starts. Nothing is added to the port and nothing on the disc changes: file_mods.cpp hands the game these packs
// where it would read the disc's.
//
// The game draws Snake with a model in a pack of stage.dat, one for each of his outfits. Most people in the game share
// his skeleton (21 bones, the same order and parents), so their models move with his animations as they are. A pack
// here is the disc's with the model, its shadow and its textures changed for the other person's, under the names the
// game asks for Snake's by: his equipment, collision and saves stay his.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "stage_pack.h"

namespace rt::characters {

// The setting's values (kept in settings files: only ever add at the end)
enum Who { kSnake, kTuxedo, kMeryl, kGrayFox, kSniperWolf, kOcelot, kLiquid, kMantis, kRaven, kSoldier, kCount };
const char* name(int who);  // English, upper case, as the menus show it

// A pack of stage.dat that starts somewhere else, with its new bytes; empty bytes: it starts where `sameAs` does
struct Pack {
    std::string stage;
    uint32_t tableAt = 0;  // where stage.dat's table has the pack's first sector (4 bytes, big endian)
    std::vector<uint8_t> bytes;
    std::string sameAs;
    uint32_t sector = 0;  // (sameAs is one of the disc's own packs) its first sector
};

// stage.dat as the game would read it: `read(offset, to, length)`. The packs to change for that person, an empty list
// for Snake. False if this stage.dat is not the game's or has not got the person: the game stays as it is.
using Reader = std::function<bool(uint64_t, void*, size_t)>;
bool build(const Reader& read, uint64_t size, int who, std::vector<Pack>& out, std::string& error);

// The name the person's textures go by in Snake's pack: no file of any edition has it, so the same textures in the
// pack of a stage the person is in too do not meet these
constexpr uint32_t kOwnTextures = 0xC4A7A1, kSnakeTextures = 0x413AA8;
// (vr/vr_stage.cpp) The same in one pack's files, r_sna's: someone of another pack of the disc's in Snake's place, by
// the names of the model and of the one that casts the shadow (0: the model itself). His textures take the place of
// Snake's own too: the pack stays about as big as it was
bool dress(stagepack::Contents& snake, stagepack::Contents& theirs, uint32_t body, uint32_t shadow, bool texturesToo);
// One more person in a stage's pack, under their own names: to move with the animations of one who is in it
bool join(stagepack::Contents& stage, uint32_t beside, stagepack::Contents& theirs, uint32_t body);

}  // namespace rt::characters
