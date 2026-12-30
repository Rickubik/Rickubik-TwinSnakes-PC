// What the game keeps of a claymore on the floor, as far as the claymore guide asks (field_aids.cpp).
#pragma once

#include <cstdint>

namespace rt {

// `kind`: 1 one Snake has laid, 2 one of the map's own, which nobody is told of; and 0x100 it has gone off, 0x200 it has
// been taken back. `ends`: the frames left to it since then (0 it lies there, below 0 it was shot at and is about to go).
// `told`: 1 the game wants it gone, 2 it is not there just now.
constexpr bool mineOfHis(uint32_t kind, int32_t ends, uint32_t told) {
    return (kind & 3) == 1 && !(kind & 0x300) && ends <= 0 && !(told & 3);
}

}  // namespace rt
