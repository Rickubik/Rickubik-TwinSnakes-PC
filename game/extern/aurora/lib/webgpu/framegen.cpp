#include "framegen.hpp"

#include "gpu_prof.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <string_view>
#include <unordered_map>

namespace aurora::webgpu::framegen {
namespace {

// Three passes, each a triangle over its target. t0, t1, t2: up to three pictures, all read through one linear sampler.
//  fs_luma:   the brightness at a quarter of the size (each pixel the mean of 4x4)
//  fs_down:   the brightness at a quarter again (a sixteenth of the picture)
//  fs_coarse, fs_flow: one pixel per 8x8 block of the brightness: where the block of the last picture went in this
//             one, in brightness pixels, and how well it matched (mean difference, 0 to 1)
//  fs_interp: the picture half way: the last moved forward, this one moved back, averaged; where they disagree or
//             the block matched badly, this picture as it is
constexpr std::string_view shaderSource = R"(
@group(0) @binding(0) var smp: sampler;
@group(0) @binding(1) var t0: texture_2d<f32>;
@group(0) @binding(2) var t1: texture_2d<f32>;
@group(0) @binding(3) var t2: texture_2d<f32>;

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

const kLuma = vec3f(0.299, 0.587, 0.114);

@fragment fn fs_luma(in: VOut) -> @location(0) vec4f {
  let px = 1.0 / vec2f(textureDimensions(t0));
  var c = textureSampleLevel(t0, smp, in.uv + vec2f(-px.x, -px.y), 0.0).rgb;
  c += textureSampleLevel(t0, smp, in.uv + vec2f(px.x, -px.y), 0.0).rgb;
  c += textureSampleLevel(t0, smp, in.uv + vec2f(-px.x, px.y), 0.0).rgb;
  c += textureSampleLevel(t0, smp, in.uv + vec2f(px.x, px.y), 0.0).rgb;
  return vec4f(dot(c * 0.25, kLuma), 0.0, 0.0, 1.0);
}

// the brightness at a quarter again (a sixteenth of the picture): the coarse search's
@fragment fn fs_down(in: VOut) -> @location(0) vec4f {
  let px = 1.0 / vec2f(textureDimensions(t0));
  var c = textureSampleLevel(t0, smp, in.uv + vec2f(-px.x, -px.y), 0.0).r;
  c += textureSampleLevel(t0, smp, in.uv + vec2f(px.x, -px.y), 0.0).r;
  c += textureSampleLevel(t0, smp, in.uv + vec2f(-px.x, px.y), 0.0).r;
  c += textureSampleLevel(t0, smp, in.uv + vec2f(px.x, px.y), 0.0).r;
  return vec4f(c * 0.25, 0.0, 0.0, 1.0);
}

// Each block of 8x8 brightness pixels (32x32 of the picture) is searched twice: first on the sixteenth with the
// 128x128 around it (+-8 there: +-128 of the picture; a wide view does not mistake repeated patterns, lines or checks,
// for the motion), then on the quarter around what that found (+-3). Motion costs a little, so a block with nothing
// to tell stays still.
const kBlock: i32 = 8;
const kCoarseRange: i32 = 8;
const kFineRange: i32 = 3;
const kPenalty: f32 = 0.002;  // per pixel of motion

fn at(t: texture_2d<f32>, c: vec2i) -> f32 {
  return textureLoad(t, clamp(c, vec2i(0), vec2i(textureDimensions(t)) - 1), 0).r;
}
fn match_cost(last: texture_2d<f32>, now: texture_2d<f32>, o: vec2i, v: vec2i, step: i32) -> f32 {
  var s = 0.0;
  var n = 0.0;
  for (var y = 0; y < kBlock; y += step) {
    for (var x = 0; x < kBlock; x += step) {
      let p = o + vec2i(x, y);
      s += abs(at(last, p) - at(now, p + v));
      n += 1.0;
    }
  }
  return s / n;
}

// t0, t1: the sixteenths; one pixel per block, the motion in pixels of the sixteenth
@fragment fn fs_coarse(in: VOut) -> @location(0) vec4f {
  let o = vec2i(in.pos.xy) * 2 - 3;  // (the block is 2x2 there: the 8x8 around it)
  var best = vec2i(0);
  var bestCost = match_cost(t0, t1, o, best, 1);
  for (var y = -kCoarseRange; y <= kCoarseRange; y++) {
    for (var x = -kCoarseRange; x <= kCoarseRange; x++) {
      let v = vec2i(x, y);
      let c = match_cost(t0, t1, o, v, 1) + kPenalty * length(vec2f(v));
      if (c < bestCost) {
        bestCost = c;
        best = v;
      }
    }
  }
  return vec4f(vec2f(best), bestCost, 1.0);
}

// t0, t1: the quarters; t2: the coarse motion. The motion in pixels of the quarter, and how well it matched (0 to 1).
// Motion costs by its distance to the nearer of standing still and the coarse guess: two equally good matches (a
// pattern that repeats) are settled by the wide view.
fn coarse_guess(block: vec2i) -> vec2i {
  let c = clamp(block, vec2i(0), vec2i(textureDimensions(t2)) - 1);
  return vec2i(round(textureLoad(t2, c, 0).xy * 4.0));
}
struct Search {
  o: vec2i,
  seed: vec2i,
  best: vec2i,
  cost: f32,
};
fn penalty(s: Search, v: vec2i) -> f32 {
  return kPenalty * min(length(vec2f(v)), length(vec2f(v - s.seed)));
}
fn consider(s: ptr<function, Search>, v: vec2i) {
  let c = match_cost(t0, t1, (*s).o, v, 1) + penalty(*s, v);
  if (c < (*s).cost) {
    (*s).cost = c;
    (*s).best = v;
  }
}
fn refine(s: ptr<function, Search>, center: vec2i, range: i32) {
  for (var y = -range; y <= range; y++) {
    for (var x = -range; x <= range; x++) {
      consider(s, center + vec2i(x, y));
    }
  }
}

// The coarse guess: the block's or a neighbour's, whichever matches best here (one block can be fooled where its
// neighbours are not). Then searched around standing still, around that guess, and every other position within
// +-12 (every other pixel of the block) with +-1 around the best of those.
const kWideRange: i32 = 12;
@fragment fn fs_flow(in: VOut) -> @location(0) vec4f {
  let block = vec2i(in.pos.xy);
  let o = block * kBlock;
  var seed = coarse_guess(block);
  var seedCost = match_cost(t0, t1, o, seed, 1);
  for (var i = 0; i < 4; i++) {
    let d = select(select(vec2i(0, 1), vec2i(0, -1), i == 2), select(vec2i(1, 0), vec2i(-1, 0), i == 0), i < 2);
    let g = coarse_guess(block + d);
    let c = match_cost(t0, t1, o, g, 1);
    if (c < seedCost) {
      seedCost = c;
      seed = g;
    }
  }
  var s = Search(o, seed, vec2i(0), 1e9);
  refine(&s, vec2i(0), kFineRange);
  refine(&s, seed, kFineRange);
  var wide = vec2i(0);
  var wideCost = 1e9;
  for (var y = -kWideRange; y <= kWideRange; y += 2) {
    for (var x = -kWideRange; x <= kWideRange; x += 2) {
      let v = vec2i(x, y);
      let c = match_cost(t0, t1, o, v, 2) + penalty(s, v);
      if (c < wideCost) {
        wideCost = c;
        wide = v;
      }
    }
  }
  refine(&s, wide, 1);
  return vec4f(vec2f(s.best), s.cost - penalty(s, s.best), 1.0);
}

@fragment fn fs_interp(in: VOut) -> @location(0) vec4f {
  let full = vec2f(textureDimensions(t0));
  let f = textureSampleLevel(t2, smp, in.uv, 0.0);
  let v = f.xy * 4.0 / full;
  let a = textureSampleLevel(t0, smp, in.uv - v * 0.5, 0.0).rgb;
  let b = textureSampleLevel(t1, smp, in.uv + v * 0.5, 0.0).rgb;
  let now = textureSampleLevel(t1, smp, in.uv, 0.0).rgb;
  let w = max(smoothstep(0.10, 0.30, length(a - b)), smoothstep(0.06, 0.16, f.z));
  return vec4f(mix((a + b) * 0.5, now, w), 1.0);
}
)";

constexpr auto LumaFormat = wgpu::TextureFormat::R16Float;
constexpr auto FlowFormat = wgpu::TextureFormat::RGBA16Float;

std::atomic_bool g_enabled{false};

struct State {
  wgpu::ShaderModule module;
  wgpu::BindGroupLayout layout;
  wgpu::PipelineLayout pipelineLayout;
  wgpu::Sampler sampler;
  wgpu::RenderPipeline luma, down, coarse, flow;
  std::unordered_map<uint32_t, wgpu::RenderPipeline> interp;  // by the picture's format

  wgpu::Extent3D size{};
  wgpu::TextureFormat format = wgpu::TextureFormat::Undefined;
  TextureWithSampler last;         // the last picture given
  std::array<TextureWithSampler, 2> lumas;  // [lastLuma]: the last picture's brightness
  std::array<TextureWithSampler, 2> downs;  // [lastLuma]: and at a sixteenth
  TextureWithSampler coarseMotion;
  size_t lastLuma = 0;
  TextureWithSampler motion;
  TextureWithSampler between;      // what generate returns
  bool primed = false;
} g;

TextureWithSampler make_texture(const char* label, uint32_t width, uint32_t height, wgpu::TextureFormat format,
                                wgpu::TextureUsage extra = wgpu::TextureUsage::None) {
  const wgpu::TextureDescriptor desc{
      .label = label,
      .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding | extra,
      .dimension = wgpu::TextureDimension::e2D,
      .size = {width, height, 1},
      .format = format,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  auto texture = g_device.CreateTexture(&desc);
  auto view = texture.CreateView();
  return {
      .texture = std::move(texture),
      .view = std::move(view),
      .size = {width, height, 1},
      .format = format,
      .sampler = g.sampler,
  };
}

wgpu::RenderPipeline make_pipeline(const char* label, const char* entry, wgpu::TextureFormat format) {
  const wgpu::ColorTargetState target{
      .format = format,
      .writeMask = wgpu::ColorWriteMask::All,
  };
  const wgpu::FragmentState fragment{
      .module = g.module,
      .entryPoint = entry,
      .targetCount = 1,
      .targets = &target,
  };
  const wgpu::RenderPipelineDescriptor desc{
      .label = label,
      .layout = g.pipelineLayout,
      .vertex =
          {
              .module = g.module,
              .entryPoint = "vs_main",
          },
      .primitive =
          {
              .topology = wgpu::PrimitiveTopology::TriangleList,
          },
      .multisample =
          {
              .count = 1,
              .mask = UINT32_MAX,
          },
      .fragment = &fragment,
  };
  return g_device.CreateRenderPipeline(&desc);
}

void init() {
  if (g.module) {
    return;
  }
  const wgpu::ShaderSourceWGSL wgsl{wgpu::ShaderSourceWGSL::Init{
      .code = wgpu::StringView{shaderSource.data(), shaderSource.size()},
  }};
  const wgpu::ShaderModuleDescriptor moduleDesc{
      .nextInChain = &wgsl,
      .label = "Frame generation shaders",
  };
  g.module = g_device.CreateShaderModule(&moduleDesc);

  const auto textureEntry = [](uint32_t binding) {
    return wgpu::BindGroupLayoutEntry{
        .binding = binding,
        .visibility = wgpu::ShaderStage::Fragment,
        .texture =
            {
                .sampleType = wgpu::TextureSampleType::Float,
                .viewDimension = wgpu::TextureViewDimension::e2D,
            },
    };
  };
  const std::array entries{
      wgpu::BindGroupLayoutEntry{
          .binding = 0,
          .visibility = wgpu::ShaderStage::Fragment,
          .sampler = {.type = wgpu::SamplerBindingType::Filtering},
      },
      textureEntry(1),
      textureEntry(2),
      textureEntry(3),
  };
  const wgpu::BindGroupLayoutDescriptor layoutDesc{
      .label = "Frame generation bind group layout",
      .entryCount = entries.size(),
      .entries = entries.data(),
  };
  g.layout = g_device.CreateBindGroupLayout(&layoutDesc);
  const wgpu::PipelineLayoutDescriptor pipelineLayoutDesc{
      .label = "Frame generation pipeline layout",
      .bindGroupLayoutCount = 1,
      .bindGroupLayouts = &g.layout,
  };
  g.pipelineLayout = g_device.CreatePipelineLayout(&pipelineLayoutDesc);

  const wgpu::SamplerDescriptor samplerDesc{
      .label = "Frame generation sampler",
      .addressModeU = wgpu::AddressMode::ClampToEdge,
      .addressModeV = wgpu::AddressMode::ClampToEdge,
      .addressModeW = wgpu::AddressMode::ClampToEdge,
      .magFilter = wgpu::FilterMode::Linear,
      .minFilter = wgpu::FilterMode::Linear,
      .mipmapFilter = wgpu::MipmapFilterMode::Nearest,
      .maxAnisotropy = 1,
  };
  g.sampler = g_device.CreateSampler(&samplerDesc);
  g.luma = make_pipeline("Frame generation brightness", "fs_luma", LumaFormat);
  g.down = make_pipeline("Frame generation brightness (small)", "fs_down", LumaFormat);
  g.coarse = make_pipeline("Frame generation motion (coarse)", "fs_coarse", FlowFormat);
  g.flow = make_pipeline("Frame generation motion", "fs_flow", FlowFormat);
}

const wgpu::RenderPipeline& interp_pipeline(wgpu::TextureFormat format) {
  auto& pipeline = g.interp[static_cast<uint32_t>(format)];
  if (!pipeline) {
    pipeline = make_pipeline("Frame generation picture", "fs_interp", format);
  }
  return pipeline;
}

void pass(const wgpu::CommandEncoder& encoder, const char* label, const wgpu::RenderPipeline& pipeline,
          const TextureWithSampler& destination, const wgpu::TextureView& a, const wgpu::TextureView& b,
          const wgpu::TextureView& c) {
  const std::array bindEntries{
      wgpu::BindGroupEntry{.binding = 0, .sampler = g.sampler},
      wgpu::BindGroupEntry{.binding = 1, .textureView = a},
      wgpu::BindGroupEntry{.binding = 2, .textureView = b},
      wgpu::BindGroupEntry{.binding = 3, .textureView = c},
  };
  const wgpu::BindGroupDescriptor bindDesc{
      .layout = g.layout,
      .entryCount = bindEntries.size(),
      .entries = bindEntries.data(),
  };
  const auto bindGroup = g_device.CreateBindGroup(&bindDesc);
  const wgpu::RenderPassColorAttachment attachment{
      .view = destination.view,
      .loadOp = wgpu::LoadOp::Clear,
      .storeOp = wgpu::StoreOp::Store,
  };
  const wgpu::RenderPassDescriptor passDesc{
      .label = label,
      .colorAttachmentCount = 1,
      .colorAttachments = &attachment,
      .timestampWrites = gpu_prof::pass_writes(label),
  };
  const auto p = encoder.BeginRenderPass(&passDesc);
  p.SetPipeline(pipeline);
  p.SetBindGroup(0, bindGroup);
  p.SetViewport(0.f, 0.f, static_cast<float>(destination.size.width), static_cast<float>(destination.size.height),
                0.f, 1.f);
  p.Draw(3);
  p.End();
}

void resize(const TextureWithSampler& current) {
  const auto w = current.size.width, h = current.size.height;
  const auto lw = std::max(1u, w / 4), lh = std::max(1u, h / 4);
  g.size = current.size;
  g.format = current.format;
  g.last = make_texture("Frame generation last picture", w, h, current.format, wgpu::TextureUsage::CopyDst);
  g.between = make_texture("Frame generation picture", w, h, current.format);
  g.lumas[0] = make_texture("Frame generation brightness", lw, lh, LumaFormat);
  g.lumas[1] = make_texture("Frame generation brightness", lw, lh, LumaFormat);
  const auto dw = std::max(1u, lw / 4), dh = std::max(1u, lh / 4);
  g.downs[0] = make_texture("Frame generation brightness (small)", dw, dh, LumaFormat);
  g.downs[1] = make_texture("Frame generation brightness (small)", dw, dh, LumaFormat);
  g.motion = make_texture("Frame generation motion", (lw + 7) / 8, (lh + 7) / 8, FlowFormat);
  g.coarseMotion = make_texture("Frame generation motion (coarse)", (lw + 7) / 8, (lh + 7) / 8, FlowFormat);
  g.primed = false;
}

} // namespace

void set_enabled(bool enabled) noexcept { g_enabled.store(enabled, std::memory_order_release); }
bool enabled() noexcept { return g_enabled.load(std::memory_order_acquire); }

TextureWithSampler generate(const TextureWithSampler& current) {
  if (!enabled() || !current.texture || !current.view || current.size.width < 8 || current.size.height < 8 ||
      !(current.texture.GetUsage() & wgpu::TextureUsage::CopySrc) ||
      current.texture.GetSampleCount() != 1) {
    g.primed = false;
    return {};
  }
  init();
  if (current.size.width != g.size.width || current.size.height != g.size.height || current.format != g.format) {
    resize(current);
  }

  const wgpu::CommandEncoderDescriptor encoderDesc{.label = "Frame generation encoder"};
  auto encoder = g_device.CreateCommandEncoder(&encoderDesc);
  const auto& lastLuma = g.lumas[g.lastLuma];
  const auto& thisLuma = g.lumas[g.lastLuma ^ 1];
  const auto& lastDown = g.downs[g.lastLuma];
  const auto& thisDown = g.downs[g.lastLuma ^ 1];
  pass(encoder, "Frame generation brightness", g.luma, thisLuma, current.view, current.view, current.view);
  pass(encoder, "Frame generation brightness (small)", g.down, thisDown, thisLuma.view, thisLuma.view, thisLuma.view);
  const bool primed = g.primed;
  if (primed) {
    pass(encoder, "Frame generation motion (coarse)", g.coarse, g.coarseMotion, lastDown.view, thisDown.view,
         thisDown.view);
    pass(encoder, "Frame generation motion", g.flow, g.motion, lastLuma.view, thisLuma.view, g.coarseMotion.view);
    pass(encoder, "Frame generation picture", interp_pipeline(g.format), g.between, g.last.view, current.view,
         g.motion.view);
  }
  const wgpu::TexelCopyTextureInfo from{.texture = current.texture};
  const wgpu::TexelCopyTextureInfo to{.texture = g.last.texture};
  const wgpu::Extent3D copySize{g.size.width, g.size.height, 1};
  encoder.CopyTextureToTexture(&from, &to, &copySize);
  const wgpu::CommandBufferDescriptor bufferDesc{.label = "Frame generation commands"};
  const auto buffer = encoder.Finish(&bufferDesc);
  g_queue.Submit(1, &buffer);
  g.lastLuma ^= 1;
  g.primed = true;
  return primed ? g.between : TextureWithSampler{};
}

void shutdown() noexcept { g = State{}; }

} // namespace aurora::webgpu::framegen
