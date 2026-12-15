#ifndef AURORA_IMGUI_H
#define AURORA_IMGUI_H

#include <imgui.h>

#ifdef __cplusplus
#include <cstdint>

extern "C" {
#else
#include "stdint.h"
#endif

ImTextureID aurora_imgui_add_texture(uint32_t width, uint32_t height, const void* rgba8);
// (our fork) new pixels for a texture from aurora_imgui_add_texture, the same size (an animation in one texture)
void aurora_imgui_update_texture(ImTextureID texture, uint32_t width, uint32_t height, const void* rgba8);
// (our fork) new pixels for a rectangle of such a texture (rgba8: its first row; stride: bytes between rows)
void aurora_imgui_update_texture_rect(ImTextureID texture, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                                      const void* rgba8, uint32_t stride);
// (our fork) Blend modes for what follows in a draw list: draw_list->AddCallback(aurora_imgui_blend_callback(),
// (void*)(intptr_t)mode); ImDrawCallback_ResetRenderState returns to ImGui's usual straight alpha.
enum { AURORA_IMGUI_BLEND_PREMULTIPLIED = 1, AURORA_IMGUI_BLEND_ADD = 2, AURORA_IMGUI_BLEND_SCREEN = 3 };
ImDrawCallback aurora_imgui_blend_callback(void);

#ifdef __cplusplus
}
#endif

#endif
