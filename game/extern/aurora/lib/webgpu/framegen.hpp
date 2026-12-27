#pragma once
// (project integration) Frame generation: a picture between two of the game's, shown between them. The game draws
// no motion vectors (a GameCube renderer), so the motion is measured on the finished pictures themselves: their
// brightness at a quarter of the size, matched block by block, and both pictures moved half way along it. Where the
// two disagree (something uncovered, a cut) the newer picture is shown as it is. It costs half a frame of delay.

#include "gpu.hpp"

namespace aurora::webgpu::framegen {

// on: the game asked for it (aurora_set_frame_generation)
void set_enabled(bool enabled) noexcept;
bool enabled() noexcept;
// The picture half way from the last one given here to this one, in a texture of its own (valid until the next
// call); empty for the first picture, after a size change or with the feature off. Records and submits its own work.
TextureWithSampler generate(const TextureWithSampler& current);
void shutdown() noexcept;

} // namespace aurora::webgpu::framegen
