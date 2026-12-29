// A drawing of ours inside Aurora's render pass (see pass_draw.h).
#include "gfx/pass_draw.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace rt::gfx {
namespace {

constexpr wgpu::BlendState blendOf(wgpu::BlendFactor src, wgpu::BlendFactor dst) {
    return {.color = {.operation = wgpu::BlendOperation::Add, .srcFactor = src, .dstFactor = dst},
            .alpha = {.operation = wgpu::BlendOperation::Add,
                      .srcFactor = wgpu::BlendFactor::Zero,
                      .dstFactor = wgpu::BlendFactor::One}};
}

}  // namespace

const wgpu::BlendState kBlendOver = blendOf(wgpu::BlendFactor::SrcAlpha, wgpu::BlendFactor::OneMinusSrcAlpha);
const wgpu::BlendState kBlendPremultiplied = blendOf(wgpu::BlendFactor::One, wgpu::BlendFactor::OneMinusSrcAlpha);
const wgpu::BlendState kBlendMultiply = blendOf(wgpu::BlendFactor::Zero, wgpu::BlendFactor::Src);

wgpu::BindGroupLayoutEntry textureEntry(u32 binding, wgpu::ShaderStage seen, wgpu::TextureSampleType type) {
    return {.binding = binding,
            .visibility = seen,
            .texture = {.sampleType = type, .viewDimension = wgpu::TextureViewDimension::e2D}};
}
wgpu::BindGroupLayoutEntry samplerEntry(u32 binding) {
    return {.binding = binding,
            .visibility = wgpu::ShaderStage::Fragment,
            .sampler = {.type = wgpu::SamplerBindingType::Filtering}};
}
wgpu::BindGroupLayoutEntry uniformEntry(u32 binding, wgpu::ShaderStage seen, u64 size) {
    return {.binding = binding,
            .visibility = seen,
            .buffer = {.type = wgpu::BufferBindingType::Uniform, .minBindingSize = size}};
}

PassPipe makePassPipe(const aurora::gfx::DrawContext& ctx, const PassDesc& d) {
    PassPipe out;
    const auto& layout = ctx.layout;
    wgpu::ShaderSourceWGSL wgsl{};
    wgsl.code = d.shader;
    const wgpu::ShaderModuleDescriptor md{.nextInChain = &wgsl, .label = d.label};
    const wgpu::ShaderModule module = ctx.device.CreateShaderModule(&md);
    if (!d.entries.empty()) {
        const wgpu::BindGroupLayoutDescriptor bd{
            .label = d.label, .entryCount = d.entries.size(), .entries = d.entries.data()};
        out.bgl = ctx.device.CreateBindGroupLayout(&bd);
    }
    const wgpu::PipelineLayoutDescriptor pld{.label = d.label,
                                             .bindGroupLayoutCount = out.bgl ? size_t(1) : size_t(0),
                                             .bindGroupLayouts = out.bgl ? &out.bgl : nullptr};
    const wgpu::PipelineLayout pl = ctx.device.CreatePipelineLayout(&pld);
    std::array<wgpu::ColorTargetState, aurora::gfx::MaxColorAttachments> targets{};
    for (u32 i = 0; i < layout.colorAttachmentCount; i++) {
        const bool scene = i == aurora::gfx::SceneColorAttachmentIndex;
        targets[i] = {.format = layout.colorAttachments[i].format,
                      .blend = scene ? d.blend : nullptr,
                      .writeMask = scene ? d.write : wgpu::ColorWriteMask::None};
    }
    const wgpu::FragmentState fs{.module = module,
                                 .entryPoint = "fs_main",
                                 .targetCount = layout.colorAttachmentCount,
                                 .targets = targets.data()};
    const wgpu::DepthStencilState ds{
        .format = layout.depthStencilFormat, .depthWriteEnabled = d.depthWrite, .depthCompare = d.depth};
    const wgpu::RenderPipelineDescriptor rd{
        .label = d.label,
        .layout = pl,
        .vertex = {.module = module,
                   .entryPoint = "vs_main",
                   .bufferCount = d.vertices ? size_t(1) : size_t(0),
                   .buffers = d.vertices},
        .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
        .depthStencil = layout.depthStencilFormat != wgpu::TextureFormat::Undefined ? &ds : nullptr,
        .multisample = {.count = layout.sampleCount},
        .fragment = &fs,
    };
    out.pipeline = ctx.device.CreateRenderPipeline(&rd);
    return out;
}

wgpu::Buffer passUniform(const aurora::gfx::DrawContext& ctx, const char* label, u64 size) {
    const wgpu::BufferDescriptor d{
        .label = label, .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst, .size = size};
    return ctx.device.CreateBuffer(&d);
}

wgpu::BindGroup passGroup(const aurora::gfx::DrawContext& ctx, const char* label, const wgpu::BindGroupLayout& bgl,
                          std::span<const wgpu::BindGroupEntry> entries) {
    const wgpu::BindGroupDescriptor d{
        .label = label, .layout = bgl, .entryCount = entries.size(), .entries = entries.data()};
    return ctx.device.CreateBindGroup(&d);
}

void drawWhole(const aurora::gfx::DrawContext& ctx, const wgpu::RenderPassEncoder& pass, const PassPipe& pipe,
               const wgpu::BindGroup& group, u32 vertices) {
    const u32 w = ctx.layout.colorAttachments[0].width, h = ctx.layout.colorAttachments[0].height;
    pass.SetPipeline(pipe.pipeline);
    if (group) pass.SetBindGroup(0, group);
    pass.SetViewport(0.f, 0.f, float(w), float(h), 0.f, 1.f);
    pass.SetScissorRect(0, 0, w, h);
    pass.Draw(vertices);
}

bool passView(const aurora::gfx::DrawContext& ctx, const float* vp, PassView& out) {
    const float tw = float(ctx.layout.colorAttachments[0].width), th = float(ctx.layout.colorAttachments[0].height);
    if (tw <= 0.f || th <= 0.f) return false;
    out = {0.f, 0.f, tw, th};
    if (!vp) return tw >= 1.f && th >= 1.f;
    if (vp[4] <= 0.f || vp[5] <= 0.f) return false;
    const float kx = tw / vp[4], ky = th / vp[5], hx = std::fabs(vp[2]), hy = std::fabs(vp[3]);
    out.left = std::clamp((vp[0] - hx) * kx, 0.f, tw), out.top = std::clamp((vp[1] - hy) * ky, 0.f, th);
    out.width = std::min(2.f * hx * kx, tw - out.left), out.height = std::min(2.f * hy * ky, th - out.top);
    return out.width >= 1.f && out.height >= 1.f;
}

void drawThrough(const aurora::gfx::DrawContext& ctx, const wgpu::RenderPassEncoder& pass, const PassPipe& pipe,
                 const wgpu::BindGroup& group, const PassView& view, const aurora::gfx::Range& verts, u32 vertices,
                 u32 instances) {
    pass.SetPipeline(pipe.pipeline);
    pass.SetBindGroup(0, group);
    pass.SetVertexBuffer(0, ctx.vertexBuffer, verts.offset, verts.size);
    pass.SetViewport(view.left, view.top, view.width, view.height, 0.f, 1.f);
    pass.SetScissorRect(0, 0, ctx.layout.colorAttachments[0].width, ctx.layout.colorAttachments[0].height);
    pass.Draw(vertices, instances);
}

}  // namespace rt::gfx
