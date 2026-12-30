// The scenes of the PSX Spanish dub's European demo.dat (voice-es, disc 1) whose sound ends before they do.
//
// A scene's packets have the room its own recording took. The dub's was made with more bytes a second in some, and what
// did not fit is not there. The worst is the DARPA chief's third part: 175 s of sound in the room of 370, so half of what
// each second needs comes from the drive in that second - the scene stops, without a sound, and never gets to its end, on
// every system. (The disc's own demo.dat and the translation's have none.) They are read from the disc instead, where
// each has the same place and length, and the dub's lines are heard over them from its pack (scene_sound.h).
#pragma once
#include <functional>
#include <utility>
#include <vector>

#include "ctx.h"

namespace rt {

using Parts = std::vector<std::pair<u64, u64>>;  // places in a file: from, to; in order, apart

// which of them the demo.dat of `size` bytes has: each is known by the checksum of its first 64 KiB, so that one put
// right one day is read whole
Parts dubCutScenes(u64 size, const std::function<bool(u64 at, u8* to, u32 n)>& read);

// [at, at + n) in pieces, each whole in one of the parts or whole out of them all; false when one of the pieces was
bool eachPiece(const Parts& parts, u64 at, u32 n, const std::function<bool(bool in, u64 at, u32 n)>& piece);

}  // namespace rt
