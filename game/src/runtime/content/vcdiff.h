// A file made from one of the player's own disc files and a patch (VCDIFF, RFC 3284, as xdelta3 writes it).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>

namespace rt::content {

using ReadBase = std::function<bool(uint64_t offset, void* to, size_t size)>;
using WriteOut = std::function<bool(const uint8_t* data, size_t size)>;

// false: `why` says what is wrong with the patch, the base or the output
bool applyPatch(const ReadBase& base, uint64_t baseSize, FILE* patch, uint64_t patchSize, const WriteOut& out,
                std::string& why);

}  // namespace rt::content
