#include "dissolve.hpp"

#include <aurora/dissolve.h>

#include "gpu_prof.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <map>
#include <string_view>

namespace aurora::webgpu::dissolve {
namespace {

constexpr std::string_view shaderSource = R"(
@group(0) @binding(0) var smp: sampler;
@group(0) @binding(1) var fresh: texture_2d<f32>;
@group(0) @binding(2) var kept: texture_2d<f32>;
@group(0) @binding(3) var<uniform> part: vec4f;

struct VOut {
  @builtin(position) pos: vec4f,
  @location(0) uv: vec2f,
};

@vertex fn vs_main(@builtin(vertex_index) i: u32) -> VOut {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  var o: VOut;
  o.pos = vec4f(p * 2.0 - 1.0, 0.0, 1.0);
  o.uv = vec2f(p.x, 1.0 - p.y);
  return o;
}

@fragment fn fs_main(in: VOut) -> @location(0) vec4f {
  let a = textureSampleLevel(fresh, smp, in.uv, 0.0);
  let b = textureSampleLevel(kept, smp, in.uv, 0.0);
  return vec4f(mix(a.rgb, b.rgb, part.x), a.a);
}
)";

std::atomic_bool g_keep = false;
std::atomic<uint64_t> g_asked = 0;  // hold << 32 | fade, each at least 1 (0: nothing asked for)
std::atomic_bool g_released = false;

struct State {
  wgpu::ShaderModule shader;
  wgpu::BindGroupLayout layout;
  wgpu::PipelineLayout pipelineLayout;
  wgpu::Sampler sampler;
  wgpu::Buffer uniform;
  std::map<wgpu::TextureFormat, wgpu::RenderPipeline> pipelines;
  TextureWithSampler kept;   // the last picture shown
  TextureWithSampler mixed;  // what is shown meanwhile
  bool have = false;         // (kept holds one)
  bool active = false;
  float hold = 0.f, fade = 1.f, at = 0.f;  // milliseconds
  std::chrono::steady_clock::time_point last;
};
State g;

void init() {
  if (g.sampler) {
    return;
  }
  const wgpu::ShaderSourceWGSL wgsl{wgpu::ShaderSourceWGSL::Init{.code = shaderSource}};
  const wgpu::ShaderModuleDescriptor moduleDesc{.nextInChain = &wgsl, .label = "Dissolve shader"};
  g.shader = g_device.CreateShaderModule(&moduleDesc);
  const auto texture = [](uint32_t binding) {
    return wgpu::BindGroupLayoutEntry{
        .binding = binding,
        .visibility = wgpu::ShaderStage::Fragment,
        .texture = {.sampleType = wgpu::TextureSampleType::Float, .viewDimension = wgpu::TextureViewDimension::e2D},
    };
  };
  const std::array entries{
      wgpu::BindGroupLayoutEntry{
          .binding = 0,
          .visibility = wgpu::ShaderStage::Fragment,
          .sampler = {.type = wgpu::SamplerBindingType::Filtering},
      },
      texture(1),
      texture(2),
      wgpu::BindGroupLayoutEntry{
          .binding = 3,
          .visibility = wgpu::ShaderStage::Fragment,
          .buffer = {.type = wgpu::BufferBindingType::Uniform, .minBindingSize = 16},
      },
  };
  const wgpu::BindGroupLayoutDescriptor layoutDesc{
      .label = "Dissolve bind group layout",
      .entryCount = entries.size(),
      .entries = entries.data(),
  };
  g.layout = g_device.CreateBindGroupLayout(&layoutDesc);
  const wgpu::PipelineLayoutDescriptor pipelineLayoutDesc{
      .label = "Dissolve pipeline layout",
      .bindGroupLayoutCount = 1,
      .bindGroupLayouts = &g.layout,
  };
  g.pipelineLayout = g_device.CreatePipelineLayout(&pipelineLayoutDesc);
  const wgpu::BufferDescriptor uniformDesc{
      .label = "Dissolve uniform",
      .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
      .size = 16,
  };
  g.uniform = g_device.CreateBuffer(&uniformDesc);
  const wgpu::SamplerDescriptor samplerDesc{
      .label = "Dissolve sampler",
      .addressModeU = wgpu::AddressMode::ClampToEdge,
      .addressModeV = wgpu::AddressMode::ClampToEdge,
      .addressModeW = wgpu::AddressMode::ClampToEdge,
      .magFilter = wgpu::FilterMode::Linear,
      .minFilter = wgpu::FilterMode::Linear,
      .mipmapFilter = wgpu::MipmapFilterMode::Nearest,
      .maxAnisotropy = 1,
  };
  g.sampler = g_device.CreateSampler(&samplerDesc);
}

const wgpu::RenderPipeline& pipeline(wgpu::TextureFormat format) {
  auto& p = g.pipelines[format];
  if (!p) {
    const wgpu::ColorTargetState target{.format = format, .writeMask = wgpu::ColorWriteMask::All};
    const wgpu::FragmentState fragment{
        .module = g.shader, .entryPoint = "fs_main", .targetCount = 1, .targets = &target};
    const wgpu::RenderPipelineDescriptor desc{
        .label = "Dissolve pipeline",
        .layout = g.pipelineLayout,
        .vertex = {.module = g.shader, .entryPoint = "vs_main"},
        .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
        .multisample = {.count = 1, .mask = UINT32_MAX},
        .fragment = &fragment,
    };
    p = g_device.CreateRenderPipeline(&desc);
  }
  return p;
}

bool same(const TextureWithSampler& a, const TextureWithSampler& b) {
  return a.view && a.size.width == b.size.width && a.size.height == b.size.height && a.format == b.format;
}

TextureWithSampler texture_like(const TextureWithSampler& like, const char* label) {
  const wgpu::TextureDescriptor desc{
      .label = label,
      .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
               wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::CopySrc,
      .dimension = wgpu::TextureDimension::e2D,
      .size = {like.size.width, like.size.height, 1},
      .format = like.format,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  TextureWithSampler t = like;
  t.texture = g_device.CreateTexture(&desc);
  t.view = t.texture.CreateView();
  return t;
}

void copy(const TextureWithSampler& from) {
  if (!same(g.kept, from)) {
    g.kept = texture_like(from, "Dissolve kept picture");
  }
  const wgpu::CommandEncoderDescriptor encoderDesc{.label = "Dissolve copy"};
  const auto encoder = g_device.CreateCommandEncoder(&encoderDesc);
  const wgpu::TexelCopyTextureInfo src{.texture = from.texture}, dst{.texture = g.kept.texture};
  const wgpu::Extent3D size{from.size.width, from.size.height, 1};
  encoder.CopyTextureToTexture(&src, &dst, &size);
  const auto buffer = encoder.Finish();
  g_queue.Submit(1, &buffer);
  g.have = true;
}

} // namespace

TextureWithSampler apply(const TextureWithSampler& current) {
  const bool keep = g_keep.load(std::memory_order_acquire);
  const auto asked = g_asked.exchange(0, std::memory_order_acq_rel);
  const bool usable = current.texture && current.view && current.texture.GetSampleCount() == 1 &&
                      (current.texture.GetUsage() & wgpu::TextureUsage::CopySrc);
  if (!usable || (!keep && !asked && !g.active)) {
    g.active = false;
    g.have = false;
    g.kept = {};
    g.mixed = {};
    return {};
  }
  const auto now = std::chrono::steady_clock::now();
  if (asked && g.have) {
    if (g.active && g.mixed.view) {  // (one on another: from what is on the screen now)
      std::swap(g.kept, g.mixed);
    }
    g.hold = static_cast<float>(asked >> 32) - 1.f;
    g.fade = static_cast<float>(asked & 0xFFFFFFFFu);
    g.at = 0.f;
    g.active = true;
    g.last = now;
  }
  if (g.active) {
    g.at += std::min(34.f, std::chrono::duration<float, std::milli>(now - g.last).count());
    g.last = now;
    if (g_released.exchange(false, std::memory_order_acq_rel)) {
      g.hold = std::min(g.hold, g.at);
    }
    const float t = std::clamp((g.at - g.hold) / g.fade, 0.f, 1.f);
    if (t < 1.f) {
      init();
      if (!same(g.mixed, current)) {
        g.mixed = texture_like(current, "Dissolve picture");
      }
      const std::array<float, 4> part{1.f - t * t * (3.f - 2.f * t), 0.f, 0.f, 0.f};
      g_queue.WriteBuffer(g.uniform, 0, part.data(), sizeof part);
      const std::array bindEntries{
          wgpu::BindGroupEntry{.binding = 0, .sampler = g.sampler},
          wgpu::BindGroupEntry{.binding = 1, .textureView = current.view},
          wgpu::BindGroupEntry{.binding = 2, .textureView = g.kept.view},
          wgpu::BindGroupEntry{.binding = 3, .buffer = g.uniform, .size = 16},
      };
      const wgpu::BindGroupDescriptor bindDesc{
          .layout = g.layout, .entryCount = bindEntries.size(), .entries = bindEntries.data()};
      const auto bindGroup = g_device.CreateBindGroup(&bindDesc);
      const wgpu::RenderPassColorAttachment attachment{
          .view = g.mixed.view, .loadOp = wgpu::LoadOp::Clear, .storeOp = wgpu::StoreOp::Store};
      const wgpu::RenderPassDescriptor passDesc{
          .label = "Dissolve",
          .colorAttachmentCount = 1,
          .colorAttachments = &attachment,
          .timestampWrites = gpu_prof::pass_writes("Dissolve"),
      };
      const wgpu::CommandEncoderDescriptor encoderDesc{.label = "Dissolve encoder"};
      const auto encoder = g_device.CreateCommandEncoder(&encoderDesc);
      const auto pass = encoder.BeginRenderPass(&passDesc);
      pass.SetPipeline(pipeline(current.format));
      pass.SetBindGroup(0, bindGroup);
      pass.Draw(3);
      pass.End();
      const auto buffer = encoder.Finish();
      g_queue.Submit(1, &buffer);
      return g.mixed;
    }
    g.active = false;
  }
  if (keep) {
    copy(current);
  }
  return {};
}

void shutdown() noexcept { g = State{}; }

} // namespace aurora::webgpu::dissolve

void aurora_dissolve_keep(bool keep) { aurora::webgpu::dissolve::g_keep.store(keep, std::memory_order_release); }
void aurora_dissolve(uint32_t hold_ms, uint32_t fade_ms) {
  using namespace aurora::webgpu::dissolve;
  g_released.store(false, std::memory_order_release);
  g_asked.store(uint64_t(hold_ms + 1) << 32 | std::max(fade_ms, 1u), std::memory_order_release);
}
void aurora_dissolve_release(void) { aurora::webgpu::dissolve::g_released.store(true, std::memory_order_release); }
