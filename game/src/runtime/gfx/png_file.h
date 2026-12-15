#pragma once
// PNG pictures next to the program: the menus' and prompts' artwork in ui-reference (shipped with the
// game's resources, not with the source).
#include <filesystem>
#include <vector>

namespace rt::gfx {

// a PNG file as RGBA, 8 bits a channel (false: missing or unreadable)
bool readPng(const std::filesystem::path& file, std::vector<unsigned char>& rgba, int& w, int& h);

// the ui-reference folder next to the program
std::filesystem::path uiReferenceDir();

}  // namespace rt::gfx
