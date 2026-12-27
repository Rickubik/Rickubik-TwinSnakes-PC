// VR Missions: the packs, for file_mods.cpp (vr_stage.cpp).
#pragma once
#include <string>

#include "../ctx.h"
#include "../stage_pack.h"

namespace rt::vr {

// the player's stage.dat (the disc's or a mod's): its table, and the title's and the heliport's packs read for good.
// translated: a translation's, made from the European disc
bool stagesFrom(const stagepack::Reader& read, u64 size, bool translated, stagepack::Table& table, std::string& error);

}  // namespace rt::vr
