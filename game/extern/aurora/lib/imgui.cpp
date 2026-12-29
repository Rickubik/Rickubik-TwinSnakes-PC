#include "imgui.hpp"
#include <SDL3/SDL_timer.h>

#include <cstddef>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <webgpu/webgpu_cpp.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_render.h>

#include "internal.hpp"
#include "gfx/render_worker.hpp"
#include "input/router.hpp"
#include "webgpu/gpu.hpp"
#include "window.hpp"

#define IMGUI_IMPL_WEBGPU_BACKEND_DAWN
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"
#include "backends/imgui_impl_wgpu.h"
#include "tracy/Tracy.hpp"

namespace aurora::imgui {
namespace {
std::string g_imguiSettings{};
std::string g_imguiLog{};
bool g_useSdlRenderer = false;
bool g_useSdlPlatform = false;
uint64_t g_lastFrameTime = 0;
std::mutex g_rendererMutex;

std::vector<SDL_Texture*> g_sdlTextures;
std::vector<wgpu::Texture> g_wgpuTextures;
std::vector<std::pair<void*, wgpu::Texture>> g_textureViews;  // (our fork) an ImTextureID's texture (update_texture)

wgpu::Buffer create_texture_upload_buffer(uint32_t width, uint32_t height, const uint8_t* data,
                                          uint32_t copyBytesPerRow) {
  const uint32_t rowBytes = width * 4;
  const uint64_t uploadSize = static_cast<uint64_t>(copyBytesPerRow) * height;
  const wgpu::BufferDescriptor desc{
      .label = "imgui texture upload buffer",
      .usage = wgpu::BufferUsage::CopySrc,
      .size = uploadSize,
      .mappedAtCreation = true,
  };
  auto buffer = webgpu::g_device.CreateBuffer(&desc);
  auto* dst = static_cast<uint8_t*>(buffer.GetMappedRange(0, uploadSize));
  for (uint32_t row = 0; row < height; ++row) {
    std::memcpy(dst, data, rowBytes);
    dst += copyBytesPerRow;
    data += rowBytes;
  }
  return buffer;
}

void enqueue_texture_upload(wgpu::Buffer buffer, wgpu::TexelCopyTextureInfo dst, wgpu::TexelCopyBufferLayout layout,
                            wgpu::Extent3D size) {
  gfx::render_worker::enqueue_work([buffer = std::move(buffer), dst = std::move(dst), layout, size] {
    buffer.Unmap();
    const wgpu::CommandEncoderDescriptor encoderDesc{
        .label = "imgui texture upload encoder",
    };
    auto encoder = webgpu::g_device.CreateCommandEncoder(&encoderDesc);
    const wgpu::TexelCopyBufferInfo src{
        .layout = layout,
        .buffer = buffer,
    };
    encoder.CopyBufferToTexture(&src, &dst, &size);
    constexpr wgpu::CommandBufferDescriptor commandBufferDesc{
        .label = "imgui texture upload command buffer",
    };
    auto commandBuffer = encoder.Finish(&commandBufferDesc);
    webgpu::g_queue.Submit(1, &commandBuffer);
  });
}

bool g_cursorManaged = false;

// (our fork) Blend modes for draw callbacks (art made for other blending than ImGui's straight alpha): 1 premultiplied
// (ONE, 1-SRC_ALPHA), 2 additive (ONE, ONE; the target's alpha kept), 3 screen (1-DST_COLOR, ONE; alpha kept). The
// same shader, vertices and bind group layouts as the WGPU backend's own pipeline (WebGPU takes layouts with the same
// entries as the same), so its bind groups stay bound; ImDrawCallback_ResetRenderState returns to its pipeline.
constexpr char kBlendShader[] = R"(
struct VertexInput {
    @location(0) position: vec2<f32>,
    @location(1) uv: vec2<f32>,
    @location(2) color: vec4<f32>,
};
struct VertexOutput {
    @builtin(position) position: vec4<f32>,
    @location(0) color: vec4<f32>,
    @location(1) uv: vec2<f32>,
};
struct Uniforms {
    mvp: mat4x4<f32>,
    gamma: f32,
};
@group(0) @binding(0) var<uniform> uniforms: Uniforms;
@group(0) @binding(1) var s: sampler;
@group(1) @binding(0) var t: texture_2d<f32>;
@vertex
fn vs_main(in: VertexInput) -> VertexOutput {
    var out: VertexOutput;
    out.position = uniforms.mvp * vec4<f32>(in.position, 0.0, 1.0);
    out.color = in.color;
    out.uv = in.uv;
    return out;
}
@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
    let color = in.color * textureSample(t, s, in.uv);
    let corrected_color = pow(color.rgb, vec3<f32>(uniforms.gamma));
    return vec4<f32>(corrected_color, color.a);
}
)";
WGPURenderPipeline g_blendPipelines[4] = {};
bool g_blendTried = false;

void create_blend_pipelines() {
  g_blendTried = true;
  WGPUDevice device = webgpu::g_device.Get();
  WGPUBindGroupLayoutEntry common[2] = {};
  common[0].binding = 0;
  common[0].visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
  common[0].buffer.type = WGPUBufferBindingType_Uniform;
  common[1].binding = 1;
  common[1].visibility = WGPUShaderStage_Fragment;
  common[1].sampler.type = WGPUSamplerBindingType_Filtering;
  WGPUBindGroupLayoutEntry image[1] = {};
  image[0].binding = 0;
  image[0].visibility = WGPUShaderStage_Fragment;
  image[0].texture.sampleType = WGPUTextureSampleType_Float;
  image[0].texture.viewDimension = WGPUTextureViewDimension_2D;
  WGPUBindGroupLayoutDescriptor commonDesc = {};
  commonDesc.entryCount = 2;
  commonDesc.entries = common;
  WGPUBindGroupLayoutDescriptor imageDesc = {};
  imageDesc.entryCount = 1;
  imageDesc.entries = image;
  WGPUBindGroupLayout layouts[2] = {wgpuDeviceCreateBindGroupLayout(device, &commonDesc),
                                    wgpuDeviceCreateBindGroupLayout(device, &imageDesc)};
  WGPUPipelineLayoutDescriptor layoutDesc = {};
  layoutDesc.bindGroupLayoutCount = 2;
  layoutDesc.bindGroupLayouts = layouts;
  WGPUPipelineLayout layout = wgpuDeviceCreatePipelineLayout(device, &layoutDesc);

  WGPUShaderSourceWGSL wgsl = {};
  wgsl.chain.sType = WGPUSType_ShaderSourceWGSL;
  wgsl.code = {kBlendShader, WGPU_STRLEN};
  WGPUShaderModuleDescriptor shaderDesc = {};
  shaderDesc.nextInChain = &wgsl.chain;
  WGPUShaderModule shader = wgpuDeviceCreateShaderModule(device, &shaderDesc);

  WGPUVertexAttribute attributes[3] = {
      {nullptr, WGPUVertexFormat_Float32x2, (uint64_t)offsetof(ImDrawVert, pos), 0},
      {nullptr, WGPUVertexFormat_Float32x2, (uint64_t)offsetof(ImDrawVert, uv), 1},
      {nullptr, WGPUVertexFormat_Unorm8x4, (uint64_t)offsetof(ImDrawVert, col), 2},
  };
  WGPUVertexBufferLayout buffer = {};
  buffer.arrayStride = sizeof(ImDrawVert);
  buffer.stepMode = WGPUVertexStepMode_Vertex;
  buffer.attributeCount = 3;
  buffer.attributes = attributes;

  for (int mode = 1; mode <= 3; ++mode) {
    WGPUBlendState blend = {};
    blend.color.operation = WGPUBlendOperation_Add;
    blend.alpha.operation = WGPUBlendOperation_Add;
    if (mode == 1) {
      blend.color.srcFactor = WGPUBlendFactor_One;
      blend.color.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
      blend.alpha.srcFactor = WGPUBlendFactor_One;
      blend.alpha.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
    } else {
      blend.color.srcFactor = mode == 2 ? WGPUBlendFactor_One : WGPUBlendFactor_OneMinusDst;
      blend.color.dstFactor = WGPUBlendFactor_One;
      blend.alpha.srcFactor = WGPUBlendFactor_Zero;
      blend.alpha.dstFactor = WGPUBlendFactor_One;
    }
    WGPUColorTargetState target = {};
    target.format = static_cast<WGPUTextureFormat>(webgpu::g_efbFormat);
    target.blend = &blend;
    target.writeMask = WGPUColorWriteMask_All;
    WGPUFragmentState fragment = {};
    fragment.module = shader;
    fragment.entryPoint = {"fs_main", WGPU_STRLEN};
    fragment.targetCount = 1;
    fragment.targets = &target;
    WGPURenderPipelineDescriptor desc = {};
    desc.label = {"Aurora: Dear Imgui blend mode", WGPU_STRLEN};
    desc.layout = layout;
    desc.vertex.module = shader;
    desc.vertex.entryPoint = {"vs_main", WGPU_STRLEN};
    desc.vertex.bufferCount = 1;
    desc.vertex.buffers = &buffer;
    desc.primitive.topology = WGPUPrimitiveTopology_TriangleList;
    desc.primitive.stripIndexFormat = WGPUIndexFormat_Undefined;
    desc.primitive.frontFace = WGPUFrontFace_CW;
    desc.primitive.cullMode = WGPUCullMode_None;
    desc.multisample.count = 1;
    desc.multisample.mask = UINT32_MAX;
    desc.fragment = &fragment;
    g_blendPipelines[mode] = wgpuDeviceCreateRenderPipeline(device, &desc);
  }
  wgpuShaderModuleRelease(shader);
  wgpuPipelineLayoutRelease(layout);
  wgpuBindGroupLayoutRelease(layouts[0]);
  wgpuBindGroupLayoutRelease(layouts[1]);
}

void blend_callback(const ImDrawList*, const ImDrawCmd* cmd) {
  const auto mode = static_cast<int>(reinterpret_cast<intptr_t>(cmd->UserCallbackData));
  if (g_useSdlRenderer || mode < 1 || mode > 3) {
    return;  // (the SDL renderer: the usual blending)
  }
  auto* state = static_cast<ImGui_ImplWGPU_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState);
  if (!state || !state->RenderPassEncoder) {
    return;
  }
  if (!g_blendTried) {
    create_blend_pipelines();
  }
  if (g_blendPipelines[mode]) {
    wgpuRenderPassEncoderSetPipeline(state->RenderPassEncoder, g_blendPipelines[mode]);
  }
}
} // namespace

// (CloneOutput's copies come from ImGui's own allocator, and go back to it)
struct DrawListDelete {
  void operator()(ImDrawList* list) const { IM_DELETE(list); }
};

struct DrawData::Impl {
  ImDrawData drawData;
  std::vector<std::unique_ptr<ImDrawList, DrawListDelete>> drawLists;
  std::vector<wgpu::TextureView> textures;
};

void create_context() noexcept {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  g_imguiSettings = std::string{g_config.userPath} + "/imgui.ini";
  g_imguiLog = std::string{g_config.cachePath} + "/imgui.log";
  io.IniFilename = g_imguiSettings.c_str();
  io.LogFilename = g_imguiLog.c_str();
}

bool is_initialized() noexcept { return ImGui::GetCurrentContext() != nullptr; }

void initialize() noexcept {
  ZoneScoped;
  SDL_Renderer* renderer = window::get_sdl_renderer();
  g_useSdlPlatform = window::get_sdl_window() != nullptr;
  if (g_useSdlPlatform) {
    ImGui_ImplSDL3_InitForSDLRenderer(window::get_sdl_window(), renderer);
  }
  g_useSdlRenderer = renderer != nullptr;
  if (g_useSdlRenderer) {
    ImGui_ImplSDLRenderer3_Init(renderer);
  } else {
    ImGui_ImplWGPU_InitInfo info;
    info.Device = webgpu::g_device.Get();
    info.RenderTargetFormat = static_cast<WGPUTextureFormat>(webgpu::g_efbFormat);
    ImGui_ImplWGPU_Init(&info);
  }
  initialize_input();
}

void shutdown() noexcept {
  ZoneScoped;
  if (!is_initialized()) {
    return;
  }
  shutdown_input();
  if (g_useSdlRenderer) {
    ImGui_ImplSDLRenderer3_Shutdown();
  } else {
    ImGui_ImplWGPU_Shutdown();
  }
  if (g_useSdlPlatform) {
    ImGui_ImplSDL3_Shutdown();
  }
  g_useSdlPlatform = false;
  g_lastFrameTime = 0;
  ImGui::DestroyContext();
  for (const auto& texture : g_sdlTextures) {
    SDL_DestroyTexture(texture);
  }
  g_sdlTextures.clear();
  g_wgpuTextures.clear();
  g_textureViews.clear();
  for (auto& pipeline : g_blendPipelines) {
    if (pipeline) {
      wgpuRenderPipelineRelease(pipeline);
      pipeline = nullptr;
    }
  }
  g_blendTried = false;
}

void set_cursor_managed(bool managed) noexcept {
  if (ImGui::GetCurrentContext() == nullptr) {
    return;
  }
  auto& flags = ImGui::GetIO().ConfigFlags;
  if (managed && (flags & ImGuiConfigFlags_NoMouseCursorChange) == 0) {
    flags |= ImGuiConfigFlags_NoMouseCursorChange;
    g_cursorManaged = true;
  } else if (!managed && g_cursorManaged) {
    flags &= ~ImGuiConfigFlags_NoMouseCursorChange;
    g_cursorManaged = false;
  }
}

void process_event(const SDL_Event& event) noexcept {
  if (!g_useSdlPlatform || !window::get_sdl_window()) {
    return;
  }
  auto renderEvent = event;
  if (g_useSdlRenderer) {
    if (SDL_Renderer* renderer = window::get_sdl_renderer()) {
      SDL_ConvertEventToRenderCoordinates(renderer, &renderEvent);
    }
  }
  ImGui_ImplSDL3_ProcessEvent(&renderEvent);
}

void new_frame(const AuroraWindowSize& size) noexcept {
  ZoneScoped;
  ImVec2 framebufferScale{
      size.width > 0 ? static_cast<float>(size.native_fb_width) / static_cast<float>(size.width) : 1.0f,
      size.height > 0 ? static_cast<float>(size.native_fb_height) / static_cast<float>(size.height) : 1.0f,
  };
  ImVec2 displaySize{static_cast<float>(size.width), static_cast<float>(size.height)};

  if (g_useSdlRenderer) {
    if (SDL_Renderer* renderer = window::get_sdl_renderer()) {
      float renderScaleX = 1.0f;
      float renderScaleY = 1.0f;
      SDL_GetRenderScale(renderer, &renderScaleX, &renderScaleY);
      if (renderScaleX > 0.0f && renderScaleY > 0.0f &&
          (std::fabs(renderScaleX - 1.0f) > 0.0001f || std::fabs(renderScaleY - 1.0f) > 0.0001f)) {
        int outputWidth = static_cast<int>(size.native_fb_width);
        int outputHeight = static_cast<int>(size.native_fb_height);
        SDL_GetRenderOutputSize(renderer, &outputWidth, &outputHeight);
        displaySize = {
            static_cast<float>(outputWidth) / renderScaleX,
            static_cast<float>(outputHeight) / renderScaleY,
        };
        framebufferScale = {renderScaleX, renderScaleY};
      }
    }
    ImGui_ImplSDLRenderer3_NewFrame();
  } else {
    std::lock_guard lock{g_rendererMutex};
    if (!ImGui::GetIO().Fonts->IsBuilt()) {
      ImGui_ImplWGPU_CreateDeviceObjects();
    }
    ImGui_ImplWGPU_NewFrame();
  }
  if (g_useSdlPlatform && window::get_sdl_window()) {
    ImGui_ImplSDL3_NewFrame();
  } else {
    const auto now = SDL_GetTicksNS();
    ImGui::GetIO().DeltaTime = g_lastFrameTime && now > g_lastFrameTime
                                   ? static_cast<float>(now - g_lastFrameTime) / 1'000'000'000.f
                                   : 1.f / 60.f;
    g_lastFrameTime = now;
  }

  ImGuiIO& io = ImGui::GetIO();
  io.DisplayFramebufferScale = framebufferScale;
  ImGui::GetIO().DisplaySize = displaySize;
  ImGui::NewFrame();
  input::reconcile();
}

// (our fork) ImGui copies a vector that was emptied, but still has its memory, with a memcpy to nowhere: it goes without.
template <typename T>
static void drop_empty(ImVector<T>& vector) {
  if (vector.empty()) {
    vector.clear();
  }
}

DrawData freeze() noexcept {
  ZoneScoped;
  ImGui::Render();

  auto* data = ImGui::GetDrawData();
  data->FramebufferScale = ImGui::GetIO().DisplayFramebufferScale;
  auto frozen = std::make_shared<DrawData::Impl>();
  drop_empty(data->CmdLists);
  frozen->drawData = *data;
  frozen->drawLists.reserve(data->CmdListsCount);
  frozen->drawData.CmdLists.resize(data->CmdListsCount);
  for (int i = 0; i < data->CmdListsCount; ++i) {
    drop_empty(data->CmdLists[i]->CmdBuffer);
    drop_empty(data->CmdLists[i]->IdxBuffer);
    drop_empty(data->CmdLists[i]->VtxBuffer);
    frozen->drawLists.emplace_back(data->CmdLists[i]->CloneOutput());
    frozen->drawData.CmdLists[i] = frozen->drawLists.back().get();
    if (!g_useSdlRenderer) {
      for (const auto& cmd : frozen->drawLists.back()->CmdBuffer) {
        if (!cmd.UserCallback && cmd.GetTexID()) {
          frozen->textures.emplace_back(reinterpret_cast<WGPUTextureView>(cmd.GetTexID()));
        }
      }
    }
  }
  return DrawData{std::move(frozen)};
}

void render(const wgpu::RenderPassEncoder& pass, const DrawData& drawData) noexcept {
  ZoneScoped;

  if (!drawData.m_impl) {
    return;
  }
  auto* data = &drawData.m_impl->drawData;
  if (data->CmdListsCount == 0) {
    return;
  }
  if (g_useSdlRenderer) {
    SDL_Renderer* renderer = window::get_sdl_renderer();
    SDL_RenderClear(renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(data, renderer);
    SDL_RenderPresent(renderer);
  } else {
    std::lock_guard lock{g_rendererMutex};
    pass.PushDebugGroup("Aurora: Dear Imgui");
    ImGui_ImplWGPU_RenderDrawData(data, pass.Get());
    pass.PopDebugGroup();
  }
}

ImTextureID add_texture(uint32_t width, uint32_t height, const uint8_t* data) noexcept {
  if (SDL_Renderer* renderer = window::get_sdl_renderer()) {
    SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, width, height);
    SDL_UpdateTexture(texture, nullptr, data, width * 4);
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
    g_sdlTextures.push_back(texture);
    return reinterpret_cast<ImTextureID>(texture);
  }
  const wgpu::Extent3D size{
      .width = width,
      .height = height,
      .depthOrArrayLayers = 1,
  };
  const wgpu::TextureDescriptor textureDescriptor{
      .label = "imgui texture",
      .usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst,
      .dimension = wgpu::TextureDimension::e2D,
      .size = size,
      .format = wgpu::TextureFormat::RGBA8Unorm,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  constexpr wgpu::TextureViewDescriptor textureViewDescriptor{
      .label = "imgui texture view",
      .format = wgpu::TextureFormat::RGBA8Unorm,
      .dimension = wgpu::TextureViewDimension::e2D,
      .mipLevelCount = WGPU_MIP_LEVEL_COUNT_UNDEFINED,
      .arrayLayerCount = WGPU_ARRAY_LAYER_COUNT_UNDEFINED,
  };
  auto texture = webgpu::g_device.CreateTexture(&textureDescriptor);
  auto textureView = texture.CreateView(&textureViewDescriptor);
  {
    const wgpu::TexelCopyTextureInfo dstView{
        .texture = texture,
    };
    const uint32_t copyBytesPerRow = AURORA_ALIGN(width * 4, 256);
    const wgpu::TexelCopyBufferLayout dataLayout{
        .bytesPerRow = copyBytesPerRow,
        .rowsPerImage = height,
    };
    enqueue_texture_upload(create_texture_upload_buffer(width, height, data, copyBytesPerRow), dstView, dataLayout,
                           size);
  }
  g_wgpuTextures.push_back(texture);
  auto* handle = textureView.MoveToCHandle();
  g_textureViews.emplace_back(static_cast<void*>(handle), texture);
  return reinterpret_cast<ImTextureID>(handle);
}

// (our fork) new pixels for a texture add_texture made (the same size): an animation's frames in one texture
void update_texture(ImTextureID id, uint32_t width, uint32_t height, const uint8_t* data) noexcept {
  if (!id || !data || !width || !height) {
    return;
  }
  if (window::get_sdl_renderer()) {
    SDL_UpdateTexture(reinterpret_cast<SDL_Texture*>(id), nullptr, data, static_cast<int>(width * 4));
    return;
  }
  for (const auto& [view, texture] : g_textureViews) {
    if (view != reinterpret_cast<void*>(id)) {
      continue;
    }
    if (texture.GetWidth() != width || texture.GetHeight() != height) {
      return;
    }
    const wgpu::Extent3D size{
        .width = width,
        .height = height,
        .depthOrArrayLayers = 1,
    };
    const wgpu::TexelCopyTextureInfo dstView{
        .texture = texture,
    };
    const uint32_t copyBytesPerRow = AURORA_ALIGN(width * 4, 256);
    const wgpu::TexelCopyBufferLayout dataLayout{
        .bytesPerRow = copyBytesPerRow,
        .rowsPerImage = height,
    };
    enqueue_texture_upload(create_texture_upload_buffer(width, height, data, copyBytesPerRow), dstView, dataLayout,
                           size);
    return;
  }
}

// (our fork) new pixels for a rectangle of such a texture (rgba8: its first row; stride: bytes between rows)
void update_texture_rect(ImTextureID id, uint32_t x, uint32_t y, uint32_t width, uint32_t height, const uint8_t* data,
                         uint32_t stride) noexcept {
  if (!id || !data || !width || !height) {
    return;
  }
  if (window::get_sdl_renderer()) {
    const SDL_Rect rect{static_cast<int>(x), static_cast<int>(y), static_cast<int>(width), static_cast<int>(height)};
    SDL_UpdateTexture(reinterpret_cast<SDL_Texture*>(id), &rect, data, static_cast<int>(stride));
    return;
  }
  for (const auto& [view, texture] : g_textureViews) {
    if (view != reinterpret_cast<void*>(id)) {
      continue;
    }
    if (x + width > texture.GetWidth() || y + height > texture.GetHeight()) {
      return;
    }
    std::vector<uint8_t> rows(static_cast<size_t>(width) * 4 * height);
    for (uint32_t row = 0; row < height; ++row) {
      std::memcpy(rows.data() + static_cast<size_t>(row) * width * 4, data + static_cast<size_t>(row) * stride, width * 4);
    }
    const wgpu::Extent3D size{
        .width = width,
        .height = height,
        .depthOrArrayLayers = 1,
    };
    const wgpu::TexelCopyTextureInfo dstView{
        .texture = texture,
        .origin = {x, y, 0},
    };
    const uint32_t copyBytesPerRow = AURORA_ALIGN(width * 4, 256);
    const wgpu::TexelCopyBufferLayout dataLayout{
        .bytesPerRow = copyBytesPerRow,
        .rowsPerImage = height,
    };
    enqueue_texture_upload(create_texture_upload_buffer(width, height, rows.data(), copyBytesPerRow), dstView,
                           dataLayout, size);
    return;
  }
}
} // namespace aurora::imgui

// C bindings
extern "C" {
ImTextureID aurora_imgui_add_texture(uint32_t width, uint32_t height, const void* rgba8) {
  return aurora::imgui::add_texture(width, height, static_cast<const uint8_t*>(rgba8));
}
void aurora_imgui_update_texture(ImTextureID texture, uint32_t width, uint32_t height, const void* rgba8) {
  aurora::imgui::update_texture(texture, width, height, static_cast<const uint8_t*>(rgba8));
}
void aurora_imgui_update_texture_rect(ImTextureID texture, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                                      const void* rgba8, uint32_t stride) {
  aurora::imgui::update_texture_rect(texture, x, y, width, height, static_cast<const uint8_t*>(rgba8), stride);
}
ImDrawCallback aurora_imgui_blend_callback(void) { return &aurora::imgui::blend_callback; }
}
