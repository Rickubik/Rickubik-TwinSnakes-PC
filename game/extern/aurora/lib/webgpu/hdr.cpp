#include "hdr.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <mutex>

namespace aurora::webgpu::hdr {
namespace {

std::mutex g_levelsMutex;
Levels g_levels;
wgpu::BindGroupLayout g_layout;
wgpu::RenderPipeline g_pipeline;
wgpu::Buffer g_uniforms;
wgpu::Sampler g_sampler;

struct Uniforms {
  std::array<float, 4> viewport;
  std::array<float, 4> levels;
};

void create() {
  wgpu::ShaderSourceWGSL source{};
  source.code = ShaderSource;
  const wgpu::ShaderModuleDescriptor moduleDescriptor{.nextInChain = &source, .label = "HDR present module"};
  const auto module = g_device.CreateShaderModule(&moduleDescriptor);
  std::array<wgpu::BindGroupLayoutEntry, 4> entries{};
  for (uint32_t i = 0; i < entries.size(); ++i) {
    entries[i].binding = i;
    entries[i].visibility = wgpu::ShaderStage::Fragment;
  }
  entries[0].buffer.type = wgpu::BufferBindingType::Uniform;
  entries[1].sampler.type = wgpu::SamplerBindingType::Filtering;
  entries[2].texture.sampleType = wgpu::TextureSampleType::Float;
  entries[3].texture.sampleType = wgpu::TextureSampleType::Float;
  const wgpu::BindGroupLayoutDescriptor layoutDescriptor{.entryCount = entries.size(), .entries = entries.data()};
  g_layout = g_device.CreateBindGroupLayout(&layoutDescriptor);
  const wgpu::PipelineLayoutDescriptor pipelineLayout{.bindGroupLayoutCount = 1, .bindGroupLayouts = &g_layout};
  const wgpu::ColorTargetState target{.format = SurfaceFormat};
  const wgpu::FragmentState fragment{.module = module, .entryPoint = "fs_main", .targetCount = 1, .targets = &target};
  wgpu::RenderPipelineDescriptor pipeline{};
  pipeline.label = "HDR present pipeline";
  pipeline.layout = g_device.CreatePipelineLayout(&pipelineLayout);
  pipeline.vertex.module = module;
  pipeline.vertex.entryPoint = "vs_main";
  pipeline.fragment = &fragment;
  g_pipeline = g_device.CreateRenderPipeline(&pipeline);
  const wgpu::BufferDescriptor buffer{
      .label = "HDR levels",
      .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
      .size = sizeof(Uniforms),
  };
  g_uniforms = g_device.CreateBuffer(&buffer);
  const wgpu::SamplerDescriptor sampler{.magFilter = wgpu::FilterMode::Linear, .minFilter = wgpu::FilterMode::Linear};
  g_sampler = g_device.CreateSampler(&sampler);
}

} // namespace

void set(const Levels& levels) noexcept {
  const auto within = [](float v, float low, float high) { return std::isfinite(v) ? std::clamp(v, low, high) : low; };
  std::lock_guard lock{g_levelsMutex};
  g_levels = {
      .enabled = levels.enabled,
      .paperWhite = within(levels.paperWhite, 80.f, 1000.f),
      .peak = within(levels.peak, 80.f, 10000.f),
      .highlights = within(levels.highlights, 0.f, 1.f),
  };
}

bool supported() noexcept {
  // Vulkan: MGSTT_HDR_VULKAN=1 (tests), until its surfaces have been seen on a display
  static const bool vulkan = [] {
    const char* e = std::getenv("MGSTT_HDR_VULKAN");
    return e && *e == '1';
  }();
  return g_backendType == wgpu::BackendType::D3D12 || (vulkan && g_backendType == wgpu::BackendType::Vulkan);
}

bool enabled() noexcept {
  std::lock_guard lock{g_levelsMutex};
  return g_levels.enabled && supported();
}

void encode(const wgpu::CommandEncoder& encoder, const wgpu::TextureView& surface, const TextureWithSampler& game,
            const Viewport& viewport, const TextureWithSampler& ui) {
  if (!g_pipeline) {
    create();
  }
  Uniforms uniforms;
  {
    std::lock_guard lock{g_levelsMutex};
    uniforms = {
        .viewport = {viewport.left, viewport.top, viewport.width, viewport.height},
        .levels = {g_levels.paperWhite / 80.f, g_levels.peak / 80.f, g_levels.highlights, 0.f},
    };
  }
  g_queue.WriteBuffer(g_uniforms, 0, &uniforms, sizeof(uniforms));
  std::array<wgpu::BindGroupEntry, 4> entries{};
  for (uint32_t i = 0; i < entries.size(); ++i) {
    entries[i].binding = i;
  }
  entries[0].buffer = g_uniforms;
  entries[0].size = sizeof(Uniforms);
  entries[1].sampler = g_sampler;
  entries[2].textureView = game.view;
  entries[3].textureView = ui.view;
  const wgpu::BindGroupDescriptor group{.layout = g_layout, .entryCount = entries.size(), .entries = entries.data()};
  const wgpu::RenderPassColorAttachment attachment{
      .view = surface,
      .loadOp = wgpu::LoadOp::Clear,
      .storeOp = wgpu::StoreOp::Store,
  };
  const wgpu::RenderPassDescriptor descriptor{
      .label = "HDR present render pass",
      .colorAttachmentCount = 1,
      .colorAttachments = &attachment,
  };
  const auto pass = encoder.BeginRenderPass(&descriptor);
  pass.SetPipeline(g_pipeline);
  pass.SetBindGroup(0, g_device.CreateBindGroup(&group));
  pass.Draw(3);
  pass.End();
}

void shutdown() noexcept {
  g_pipeline = {};
  g_layout = {};
  g_uniforms = {};
  g_sampler = {};
}

} // namespace aurora::webgpu::hdr
