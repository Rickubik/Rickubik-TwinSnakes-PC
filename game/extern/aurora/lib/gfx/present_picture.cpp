#include "present_picture.hpp"

#include "../internal.hpp"
#include "../webgpu/gpu.hpp"

#include <aurora/gfx.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace aurora::gfx::present {
namespace {
Module Log("aurora::gfx::picture");

const std::string& path() {
  static const std::string value = [] {
    const char* e = std::getenv("MGSTT_PICTURE");
    return std::string(e ? e : "");
  }();
  return value;
}

wgpu::Buffer s_buffer;
uint32_t s_width = 0, s_height = 0, s_pitch = 0;
bool s_bgra = false;

// the film: every picture while <folder>/on exists, made smaller by whole pixels (about 320 wide), one after the other
const std::string& film_folder() {
  static const std::string value = [] {
    const char* e = std::getenv("MGSTT_FILM");
    return std::string(e ? e : "");
  }();
  return value;
}
wgpu::Buffer s_filmBuffer;
uint32_t s_filmWidth = 0, s_filmHeight = 0, s_filmPitch = 0;
bool s_filmBgra = false;

// the small copy: drawn at twice its size (the copy's own filter halves a big picture badly), averaged when it is read
constexpr uint32_t ThumbScale = 2;
std::atomic_bool s_thumbAsked = false;
std::mutex s_thumbMutex;
uint32_t s_thumbWidth = 0, s_thumbHeight = 0; // asked for (under the mutex), then of s_thumbPixels
std::vector<uint8_t> s_thumbPixels;           // RGBA, ready to be taken
wgpu::Buffer s_thumbBuffer;                   // the render worker's
uint32_t s_thumbDrawnWidth = 0, s_thumbDrawnHeight = 0, s_thumbPitch = 0;
} // namespace

static void film_copy(const wgpu::CommandEncoder& encoder, const wgpu::Texture& texture) {
  std::error_code ec;
  if (film_folder().empty() || s_filmBuffer || !std::filesystem::exists(film_folder() + "/on", ec)) {
    return;
  }
  const auto format = texture.GetFormat();
  s_filmBgra = format == wgpu::TextureFormat::BGRA8Unorm || format == wgpu::TextureFormat::BGRA8UnormSrgb;
  if (!s_filmBgra && format != wgpu::TextureFormat::RGBA8Unorm && format != wgpu::TextureFormat::RGBA8UnormSrgb) {
    return;
  }
  s_filmWidth = texture.GetWidth();
  s_filmHeight = texture.GetHeight();
  s_filmPitch = (s_filmWidth * 4 + 255) & ~255u;
  const wgpu::BufferDescriptor desc{
      .label = "Film for tests",
      .usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead,
      .size = uint64_t(s_filmPitch) * s_filmHeight,
  };
  s_filmBuffer = webgpu::g_device.CreateBuffer(&desc);
  const wgpu::TexelCopyTextureInfo src{.texture = texture};
  const wgpu::TexelCopyBufferInfo dst{.layout = {.bytesPerRow = s_filmPitch}, .buffer = s_filmBuffer};
  const wgpu::Extent3D size{s_filmWidth, s_filmHeight, 1};
  encoder.CopyTextureToBuffer(&src, &dst, &size);
}

static void film_write() {
  if (!s_filmBuffer) {
    return;
  }
  const uint64_t now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                           .count();
  const auto buffer = std::exchange(s_filmBuffer, {});
  const size_t bytes = size_t(s_filmPitch) * s_filmHeight;
  const auto future = buffer.MapAsync(wgpu::MapMode::Read, 0, bytes, wgpu::CallbackMode::WaitAnyOnly,
                                      [](wgpu::MapAsyncStatus, wgpu::StringView) {});
  while (webgpu::g_instance.WaitAny(future, 100'000'000) == wgpu::WaitStatus::TimedOut) {
  }
  if (buffer.GetMapState() != wgpu::BufferMapState::Mapped) {
    return;
  }
  const auto* pixels = static_cast<const uint8_t*>(buffer.GetConstMappedRange());
  const uint32_t k = std::max(1u, s_filmWidth / 320), w = s_filmWidth / k, h = s_filmHeight / k;
  std::vector<uint8_t> out(size_t(w) * h * 3);
  for (uint32_t y = 0; y < h; ++y) {
    for (uint32_t x = 0; x < w; ++x) {
      uint32_t sum[3]{};
      for (uint32_t j = 0; j < k; ++j) {
        const auto* in = pixels + size_t(y * k + j) * s_filmPitch + size_t(x) * k * 4;
        for (uint32_t i = 0; i < k; ++i, in += 4) {
          sum[0] += in[s_filmBgra ? 2 : 0];
          sum[1] += in[1];
          sum[2] += in[s_filmBgra ? 0 : 2];
        }
      }
      for (int c = 0; c < 3; ++c) {
        out[(size_t(y) * w + x) * 3 + c] = uint8_t(sum[c] / (k * k));
      }
    }
  }
  buffer.Unmap();
  static FILE* f = std::fopen((film_folder() + "/film.raw").c_str(), "wb");
  if (f) {
    const uint32_t size[2]{w, h};
    std::fwrite(&now, sizeof now, 1, f);
    std::fwrite(size, sizeof size, 1, f);
    std::fwrite(out.data(), 1, out.size(), f);
    std::fflush(f);
  }
}

bool picture_enabled() noexcept { return !path().empty() || !film_folder().empty(); }

void picture_copy(const wgpu::CommandEncoder& encoder, const wgpu::Texture& texture) {
  std::error_code ec;
  film_copy(encoder, texture);
  if (path().empty() || s_buffer || !std::filesystem::exists(path() + ".ask", ec)) {
    return;
  }
  const auto format = texture.GetFormat();
  s_bgra = format == wgpu::TextureFormat::BGRA8Unorm || format == wgpu::TextureFormat::BGRA8UnormSrgb;
  if (!s_bgra && format != wgpu::TextureFormat::RGBA8Unorm && format != wgpu::TextureFormat::RGBA8UnormSrgb) {
    std::filesystem::remove(path() + ".ask", ec);
    Log.warn("the display's format has no picture to keep");
    return;
  }
  s_width = texture.GetWidth();
  s_height = texture.GetHeight();
  s_pitch = (s_width * 4 + 255) & ~255u;
  const wgpu::BufferDescriptor desc{
      .label = "Picture for tests",
      .usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead,
      .size = uint64_t(s_pitch) * s_height,
  };
  s_buffer = webgpu::g_device.CreateBuffer(&desc);
  const wgpu::TexelCopyTextureInfo src{.texture = texture};
  const wgpu::TexelCopyBufferInfo dst{.layout = {.bytesPerRow = s_pitch}, .buffer = s_buffer};
  const wgpu::Extent3D size{s_width, s_height, 1};
  encoder.CopyTextureToBuffer(&src, &dst, &size);
}

void picture_write() {
  film_write();
  if (!s_buffer) {
    return;
  }
  const auto buffer = std::exchange(s_buffer, {});
  const size_t bytes = size_t(s_pitch) * s_height;
  const auto future = buffer.MapAsync(wgpu::MapMode::Read, 0, bytes, wgpu::CallbackMode::WaitAnyOnly,
                                      [](wgpu::MapAsyncStatus, wgpu::StringView) {});
  while (webgpu::g_instance.WaitAny(future, 100'000'000) == wgpu::WaitStatus::TimedOut) {
  }
  std::error_code ec;
  if (buffer.GetMapState() == wgpu::BufferMapState::Mapped) {
    const auto* pixels = static_cast<const uint8_t*>(buffer.GetConstMappedRange());
    std::vector<uint8_t> row(size_t(s_width) * 3);
    if (FILE* f = std::fopen(path().c_str(), "wb")) {
      std::fprintf(f, "P6\n%u %u\n255\n", s_width, s_height);
      for (uint32_t y = 0; y < s_height; ++y) {
        const auto* in = pixels + size_t(y) * s_pitch;
        for (uint32_t x = 0; x < s_width; ++x) {
          row[x * 3] = in[x * 4 + (s_bgra ? 2 : 0)];
          row[x * 3 + 1] = in[x * 4 + 1];
          row[x * 3 + 2] = in[x * 4 + (s_bgra ? 0 : 2)];
        }
        std::fwrite(row.data(), 1, row.size(), f);
      }
      std::fclose(f);
    }
    buffer.Unmap();
  }
  std::filesystem::remove(path() + ".ask", ec);
}

void thumb_copy(const wgpu::CommandEncoder& encoder, const wgpu::BindGroup& source) {
  if (!s_thumbAsked.load(std::memory_order_acquire) || s_thumbBuffer || !source) {
    return;
  }
  {
    std::lock_guard lock{s_thumbMutex};
    s_thumbDrawnWidth = s_thumbWidth * ThumbScale;
    s_thumbDrawnHeight = s_thumbHeight * ThumbScale;
  }
  s_thumbAsked.store(false, std::memory_order_release);
  constexpr auto Format = wgpu::TextureFormat::RGBA8Unorm;
  const wgpu::Extent3D size{s_thumbDrawnWidth, s_thumbDrawnHeight, 1};
  const wgpu::TextureDescriptor textureDesc{
      .label = "Small picture",
      .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopySrc,
      .size = size,
      .format = Format,
  };
  const auto texture = webgpu::g_device.CreateTexture(&textureDesc);
  const auto view = texture.CreateView();
  const wgpu::RenderPassColorAttachment attachment{
      .view = view,
      .loadOp = wgpu::LoadOp::Clear,
      .storeOp = wgpu::StoreOp::Store,
  };
  const wgpu::RenderPassDescriptor passDesc{
      .label = "Small picture pass",
      .colorAttachmentCount = 1,
      .colorAttachments = &attachment,
  };
  const auto pass = encoder.BeginRenderPass(&passDesc);
  pass.SetPipeline(webgpu::copy_pipeline(Format));
  pass.SetBindGroup(0, source);
  pass.Draw(3);
  pass.End();
  s_thumbPitch = (s_thumbDrawnWidth * 4 + 255) & ~255u;
  const wgpu::BufferDescriptor bufferDesc{
      .label = "Small picture",
      .usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead,
      .size = uint64_t(s_thumbPitch) * s_thumbDrawnHeight,
  };
  s_thumbBuffer = webgpu::g_device.CreateBuffer(&bufferDesc);
  const wgpu::TexelCopyTextureInfo src{.texture = texture};
  const wgpu::TexelCopyBufferInfo dst{.layout = {.bytesPerRow = s_thumbPitch}, .buffer = s_thumbBuffer};
  encoder.CopyTextureToBuffer(&src, &dst, &size);
}

void thumb_write() {
  if (!s_thumbBuffer) {
    return;
  }
  const auto buffer = std::exchange(s_thumbBuffer, {});
  const size_t bytes = size_t(s_thumbPitch) * s_thumbDrawnHeight;
  const auto future = buffer.MapAsync(wgpu::MapMode::Read, 0, bytes, wgpu::CallbackMode::WaitAnyOnly,
                                      [](wgpu::MapAsyncStatus, wgpu::StringView) {});
  while (webgpu::g_instance.WaitAny(future, 100'000'000) == wgpu::WaitStatus::TimedOut) {
  }
  if (buffer.GetMapState() != wgpu::BufferMapState::Mapped) {
    return;
  }
  const auto* pixels = static_cast<const uint8_t*>(buffer.GetConstMappedRange());
  const uint32_t w = s_thumbDrawnWidth / ThumbScale, h = s_thumbDrawnHeight / ThumbScale;
  std::vector<uint8_t> out(size_t(w) * h * 4);
  for (uint32_t y = 0; y < h; ++y) {
    for (uint32_t x = 0; x < w; ++x) {
      uint32_t sum[3]{};
      for (uint32_t j = 0; j < ThumbScale; ++j) {
        const auto* in = pixels + size_t(y * ThumbScale + j) * s_thumbPitch + size_t(x) * ThumbScale * 4;
        for (uint32_t i = 0; i < ThumbScale; ++i, in += 4) {
          for (int c = 0; c < 3; ++c) {
            sum[c] += in[c];
          }
        }
      }
      auto* to = &out[(size_t(y) * w + x) * 4];
      for (int c = 0; c < 3; ++c) {
        to[c] = uint8_t(sum[c] / (ThumbScale * ThumbScale));
      }
      to[3] = 255;
    }
  }
  buffer.Unmap();
  std::lock_guard lock{s_thumbMutex};
  s_thumbPixels = std::move(out);
  s_thumbWidth = w;
  s_thumbHeight = h;
}

} // namespace aurora::gfx::present

void aurora_picture_ask(uint32_t width, uint32_t height) {
  using namespace aurora::gfx::present;
  if (!width || !height || width > 2048 || height > 2048) {
    return;
  }
  std::lock_guard lock{s_thumbMutex};
  s_thumbPixels.clear();
  s_thumbWidth = width;
  s_thumbHeight = height;
  s_thumbAsked.store(true, std::memory_order_release);
}

bool aurora_picture_take(uint8_t* rgba, size_t size) {
  using namespace aurora::gfx::present;
  std::lock_guard lock{s_thumbMutex};
  if (s_thumbPixels.empty() || size != s_thumbPixels.size()) {
    return false;
  }
  std::copy(s_thumbPixels.begin(), s_thumbPixels.end(), rgba);
  s_thumbPixels.clear();
  return true;
}
