#pragma once
// (project integration) The last picture shown let go little by little over the new ones: aurora/dissolve.h.

#include "gpu.hpp"

namespace aurora::webgpu::dissolve {

// The picture to show in place of `current`, in a texture of its own (valid until the next call); empty: `current` as
// it is. The render worker, once for each of the game's pictures. Records and submits its own work.
TextureWithSampler apply(const TextureWithSampler& current);
void shutdown() noexcept;

} // namespace aurora::webgpu::dissolve
