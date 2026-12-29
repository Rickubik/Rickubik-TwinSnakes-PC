// For the tests of the presentation's shaders (framegen, upscaler): pictures, and a WebGPU device on Windows' software
// adapter, so what a shader draws does not depend on the computer's card.
#pragma once
#include <dawn/native/DawnNative.h>
#include <webgpu/webgpu_cpp.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

inline int failures = 0, checks = 0;
inline void check(bool ok, const char* what) {
    checks++;
    if (!ok) failures++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

struct Picture {
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> rgba;
};

// a picture of w x h from a scene: scene(x, y, rgb), x and y in 0..1; 4 x 4 samples a pixel
template <class Scene>
Picture pictureOf(uint32_t w, uint32_t h, const Scene& scene) {
    Picture p{w, h, std::vector<uint8_t>(size_t(w) * h * 4)};
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            double sum[3]{};
            for (int s = 0; s < 16; s++) {
                double c[3];
                scene((x + (s % 4 + 0.5) / 4) / w, (y + (s / 4 + 0.5) / 4) / h, c);
                for (int i = 0; i < 3; i++) sum[i] += std::clamp(c[i], 0.0, 1.0) / 16;
            }
            uint8_t* o = &p.rgba[(size_t(y) * w + x) * 4];
            for (int i = 0; i < 3; i++) o[i] = uint8_t(std::lround(sum[i] * 255));
            o[3] = 255;
        }
    return p;
}
// how close two pictures are, in dB, leaving out `margin` pixels at each side
inline double psnr(const Picture& a, const Picture& b, uint32_t margin = 0) {
    double e = 0, n = 0;
    for (uint32_t y = margin; y < a.h - margin; y++)
        for (uint32_t x = margin; x < a.w - margin; x++)
            for (int i = 0; i < 3; i++) {
                const size_t k = (size_t(y) * a.w + x) * 4 + i;
                e += std::pow(double(a.rgba[k]) - b.rgba[k], 2), n++;
            }
    e /= n;
    return e == 0 ? 99 : 10 * std::log10(255.0 * 255.0 / e);
}
// the largest difference of any channel
inline int worst(const Picture& a, const Picture& b) {
    int d = 0;
    for (size_t i = 0; i < a.rgba.size(); i++) d = std::max(d, std::abs(int(a.rgba[i]) - int(b.rgba[i])));
    return d;
}
inline void save(const std::string& path, const Picture& p) {
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << p.w << " " << p.h << "\n255\n";
    for (size_t i = 0; i < p.rgba.size(); i += 4) f.write(reinterpret_cast<const char*>(&p.rgba[i]), 3);
}

// the shader kept in a source file as `name = R"(...)"`; empty: not there
inline std::string shaderIn(const char* file, const std::string& name) {
    std::ifstream f(file, std::ios::binary);
    const std::string cpp(std::istreambuf_iterator<char>(f), {});
    const size_t at = cpp.find(name + " = R\"("), from = cpp.find("R\"(", at), to = cpp.find(")\"", from);
    if (at == cpp.npos || to == cpp.npos) return printf("no shader in %s\n", file), std::string();
    return cpp.substr(from + 3, to - from - 3);
}

struct SoftwareGpu {
    std::unique_ptr<dawn::native::Instance> native;
    wgpu::Instance instance;
    wgpu::Device device;
    wgpu::ShaderModule module;

    bool open(const std::string& source) {
        const auto feature = wgpu::InstanceFeatureName::TimedWaitAny;
        wgpu::InstanceDescriptor id{};
        id.requiredFeatureCount = 1;
        id.requiredFeatures = &feature;
        native = std::make_unique<dawn::native::Instance>(reinterpret_cast<const WGPUInstanceDescriptor*>(&id));
        instance = wgpu::Instance(native->Get());
        wgpu::RequestAdapterOptions o{};
        o.featureLevel = wgpu::FeatureLevel::Compatibility;  // (as gpu.cpp asks)
        o.backendType = wgpu::BackendType::D3D12;
        wgpu::Adapter adapter;
        for (const auto& a : native->EnumerateAdapters(&o)) {
            const wgpu::Adapter candidate(a.Get());
            wgpu::AdapterInfo i;
            candidate.GetInfo(&i);
            if (i.adapterType == wgpu::AdapterType::CPU) adapter = candidate;
        }
        if (!adapter) return printf("no software adapter\n"), false;
        wgpu::AdapterInfo info;
        adapter.GetInfo(&info);
        printf("adapter: %.*s\n", int(info.device.length), info.device.data);
        wgpu::DeviceDescriptor dd{};
        dd.SetUncapturedErrorCallback([](const wgpu::Device&, wgpu::ErrorType, wgpu::StringView m) {
            printf("%.*s\n", int(m.length), m.data);
            failures++;
        });
        instance.WaitAny(adapter.RequestDevice(&dd, wgpu::CallbackMode::WaitAnyOnly,
                                               [&](wgpu::RequestDeviceStatus, wgpu::Device d, wgpu::StringView) {
                                                   device = std::move(d);
                                               }),
                         UINT64_MAX);
        if (!device) return printf("no device\n"), false;
        module = shader(source);
        return true;
    }
    wgpu::ShaderModule shader(std::string_view source) const {
        wgpu::ShaderSourceWGSL w{};
        w.code = source;
        wgpu::ShaderModuleDescriptor md{};
        md.nextInChain = &w;
        return device.CreateShaderModule(&md);
    }
    wgpu::Texture texture(uint32_t w, uint32_t h, wgpu::TextureFormat format = wgpu::TextureFormat::RGBA8Unorm) const {
        wgpu::TextureDescriptor d{};
        d.size = {w, h, 1};
        d.format = format;
        d.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopyDst |
                  wgpu::TextureUsage::CopySrc;
        return device.CreateTexture(&d);
    }
    wgpu::Texture upload(const Picture& in) const {
        const auto t = texture(in.w, in.h);
        const wgpu::TexelCopyTextureInfo at{.texture = t};
        const wgpu::TexelCopyBufferLayout l{.bytesPerRow = in.w * 4, .rowsPerImage = in.h};
        const wgpu::Extent3D size{in.w, in.h, 1};
        device.GetQueue().WriteTexture(&at, in.rgba.data(), in.rgba.size(), &l, &size);
        return t;
    }
    wgpu::Buffer uniforms(const void* data, size_t size) const {
        const wgpu::BufferDescriptor d{.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst, .size = size};
        const auto b = device.CreateBuffer(&d);
        device.GetQueue().WriteBuffer(b, 0, data, size);
        return b;
    }
    // the shader's `entry` over the whole target; without a layout, the shader's own
    wgpu::RenderPipeline pipeline(const wgpu::ShaderModule& from, const char* entry, wgpu::TextureFormat format,
                                  const wgpu::PipelineLayout& layout = nullptr) const {
        const wgpu::ColorTargetState ct{.format = format};
        const wgpu::FragmentState fs{.module = from, .entryPoint = entry, .targetCount = 1, .targets = &ct};
        wgpu::RenderPipelineDescriptor pd{};
        pd.layout = layout;
        pd.vertex.module = from;
        pd.vertex.entryPoint = "vs_main";
        pd.fragment = &fs;
        return device.CreateRenderPipeline(&pd);
    }
    void draw(const wgpu::RenderPipeline& pipeline, const wgpu::BindGroup& group, const wgpu::Texture& target) const {
        const auto encoder = device.CreateCommandEncoder();
        wgpu::RenderPassColorAttachment ca{};
        ca.view = target.CreateView();
        ca.loadOp = wgpu::LoadOp::Clear;
        ca.storeOp = wgpu::StoreOp::Store;
        const wgpu::RenderPassDescriptor rp{.colorAttachmentCount = 1, .colorAttachments = &ca};
        const auto pass = encoder.BeginRenderPass(&rp);
        pass.SetPipeline(pipeline);
        pass.SetBindGroup(0, group);
        pass.Draw(3);
        pass.End();
        const auto commands = encoder.Finish();
        device.GetQueue().Submit(1, &commands);
    }
    // a texture's texels, `each` bytes a texel, row after row; zeros if they could not be read
    std::vector<uint8_t> texels(const wgpu::Texture& t, uint32_t each) const {
        const uint32_t w = t.GetWidth(), h = t.GetHeight(), pitch = (w * each + 255) & ~255u;
        const wgpu::BufferDescriptor bd{.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst,
                                        .size = uint64_t(pitch) * h};
        const auto back = device.CreateBuffer(&bd);
        const auto encoder = device.CreateCommandEncoder();
        const wgpu::TexelCopyTextureInfo from{.texture = t};
        const wgpu::TexelCopyBufferInfo to{.layout = {.bytesPerRow = pitch, .rowsPerImage = h}, .buffer = back};
        const wgpu::Extent3D out{w, h, 1};
        encoder.CopyTextureToBuffer(&from, &to, &out);
        const auto commands = encoder.Finish();
        device.GetQueue().Submit(1, &commands);
        instance.WaitAny(back.MapAsync(wgpu::MapMode::Read, 0, bd.size, wgpu::CallbackMode::WaitAnyOnly,
                                       [](wgpu::MapAsyncStatus, wgpu::StringView) {}),
                         UINT64_MAX);
        std::vector<uint8_t> all(size_t(w) * h * each);
        const auto* data = static_cast<const uint8_t*>(back.GetConstMappedRange());
        if (!data) return printf("FAIL a texture could not be read\n"), failures++, all;
        for (uint32_t y = 0; y < h; y++) memcpy(&all[size_t(y) * w * each], data + size_t(y) * pitch, size_t(w) * each);
        return all;
    }
    Picture read(const wgpu::Texture& t) const { return {t.GetWidth(), t.GetHeight(), texels(t, 4)}; }
};

// a 16-bit float
inline float halfFloat(uint16_t h) {
    const int e = h >> 10 & 31, m = h & 1023;
    const float v = e ? std::ldexp(1.f + float(m) / 1024.f, e - 15) : std::ldexp(float(m), -24);
    return h >> 15 ? -v : v;
}
