// A drawing of ours inside Aurora's render pass: its pipeline, one per layout of the render target, and the pieces
// every one of them is made of. All of it runs on the render worker's thread.
#pragma once
#include "gfx/gx_bridge.h"
#include <aurora/gfx.hpp>
#include <span>

namespace rt::gfx {

struct PassDesc {
    const char* label;
    const char* shader;  // WGSL, with vs_main and fs_main
    std::span<const wgpu::BindGroupLayoutEntry> entries = {};
    const wgpu::BlendState* blend = nullptr;  // (none: the drawing replaces the scene's colour)
    wgpu::ColorWriteMask write = wgpu::ColorWriteMask::All;  // of the scene's colour; no other attachment is written
    wgpu::CompareFunction depth = wgpu::CompareFunction::Always;
    bool depthWrite = false;
    const wgpu::VertexBufferLayout* vertices = nullptr;
};
struct PassPipe {
    wgpu::RenderPipeline pipeline;
    wgpu::BindGroupLayout bgl;  // (none without entries)
};
PassPipe makePassPipe(const aurora::gfx::DrawContext& ctx, const PassDesc& d);

extern const wgpu::BlendState kBlendOver;  // by the drawing's alpha; the target's alpha kept, as in the next ones
extern const wgpu::BlendState kBlendPremultiplied;
extern const wgpu::BlendState kBlendMultiply;

wgpu::BindGroupLayoutEntry textureEntry(u32 binding, wgpu::ShaderStage seen, wgpu::TextureSampleType type);
wgpu::BindGroupLayoutEntry samplerEntry(u32 binding);
wgpu::BindGroupLayoutEntry uniformEntry(u32 binding, wgpu::ShaderStage seen, u64 size);

wgpu::Buffer passUniform(const aurora::gfx::DrawContext& ctx, const char* label, u64 size);
wgpu::BindGroup passGroup(const aurora::gfx::DrawContext& ctx, const char* label, const wgpu::BindGroupLayout& bgl,
                          std::span<const wgpu::BindGroupEntry> entries);

// `vertices` of the pipeline over the whole target
void drawWhole(const aurora::gfx::DrawContext& ctx, const wgpu::RenderPassEncoder& pass, const PassPipe& pipe,
               const wgpu::BindGroup& group, u32 vertices);

// The game's viewport (middle x and y, half its width and height, the frame it is in: width and height) on the target,
// cut to it; without `vp`, the whole target. False: nothing of it is there.
struct PassView {
    float left, top, width, height;
};
bool passView(const aurora::gfx::DrawContext& ctx, const float* vp, PassView& out);
// the vertices (or instances) of `verts` through that view
void drawThrough(const aurora::gfx::DrawContext& ctx, const wgpu::RenderPassEncoder& pass, const PassPipe& pipe,
                 const wgpu::BindGroup& group, const PassView& view, const aurora::gfx::Range& verts, u32 vertices,
                 u32 instances = 1);

}  // namespace rt::gfx
