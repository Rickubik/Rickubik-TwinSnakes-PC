#ifndef AURORA_GFX_H
#define AURORA_GFX_H

#ifdef __cplusplus
#include <cstddef>
#include <cstdint>

extern "C" {
#else
#include "stdint.h"
#endif

#if !defined(NDEBUG) && !defined(AURORA_GFX_DEBUG_GROUPS)
#define AURORA_GFX_DEBUG_GROUPS
#endif

void push_debug_group(const char* label);
void pop_debug_group();

typedef struct {
  uint32_t queuedPipelines;
  uint32_t createdPipelines;
  uint32_t drawCallCount;
  uint32_t mergedDrawCallCount;
  uint32_t lastVertSize;
  uint32_t lastUniformSize;
  uint32_t lastIndexSize;
  uint32_t lastStorageSize;
  uint32_t lastTextureUploadSize;
  uint32_t skippedDraws; // since startup: draws skipped because their pipeline was not built yet
  uint32_t uberDraws;    // since startup: draws recorded with the ubershader
} AuroraStats;

const AuroraStats* aurora_get_stats();
float aurora_get_fps();

void aurora_enable_vsync(bool enabled);

// (our fork) A small copy of the game's own picture, before ImGui goes over it: asked for, drawn from the next picture
// sent to the display, taken once (RGBA, width * height * 4 bytes; false: not there yet).
void aurora_picture_ask(uint32_t width, uint32_t height);
bool aurora_picture_take(uint8_t* rgba, size_t size);

// (our fork) Where a frame's time goes on the graphics card, by the card's own clock: the whole of it, how much of that no
// pass was at work, and each pass. Told on the render worker, some frames after its own. Set before aurora_initialize: the
// device is asked for its timestamps only then.
typedef struct {
  const char* name;
  double ms;
} AuroraGpuPass;
typedef void (*AuroraGpuTimesSink)(double frameMs, double idleMs, const AuroraGpuPass* passes, uint32_t count);
void aurora_gpu_times(AuroraGpuTimesSink sink);

#ifdef __cplusplus
}
#endif

#endif
