// The presentation's shader with FSR 1 (gpu.cpp resampleShaderSource + fsr1.hpp), run on the software adapter: its
// enlarged picture against the same picture drawn large.
//   fsr1_test <gpu.cpp> [folder for the pictures]
#include <dawn/native/DawnNative.h>
#include <webgpu/webgpu_cpp.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "fsr1.hpp"
#include "hdr.hpp"

namespace {

int failures = 0, checks = 0;
void check(bool ok, const char* what) {
    checks++;
    if (!ok) failures++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

struct Picture {
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> rgba;
};
using Draw = void (*)(double x, double y, double* rgb);  // x, y in 0..1

void shapes(double x, double y, double* c) {  // thin slanted lines, a disc, a checkered corner, colors
    const bool line = std::fabs(std::fmod(x * 1.3 + y * 4.0, 0.5) - 0.25) < 0.012;
    const bool disc = std::hypot((x - 0.7) * 4 / 3, y - 0.35) < 0.2;
    const bool checks = x < 0.25 && y > 0.7 && ((int(x * 40) + int(y * 30)) & 1);
    c[0] = disc ? 0.9 : line ? 0.85 : checks ? 0.8 : 0.1 + 0.2 * x;
    c[1] = disc ? 0.3 : line ? 0.9 : checks ? 0.8 : 0.15;
    c[2] = disc ? 0.1 : line ? 0.7 : checks ? 0.7 : 0.2 + 0.2 * y;
}
void flat(double, double, double* c) { c[0] = 0.2, c[1] = 0.5, c[2] = 0.8; }
void black(double, double, double* c) { c[0] = c[1] = c[2] = 0; }
void white(double, double, double* c) { c[0] = c[1] = c[2] = 1; }

Picture draw(uint32_t w, uint32_t h, Draw f) {  // 4 x 4 samples a pixel
    Picture p{w, h, std::vector<uint8_t>(size_t(w) * h * 4)};
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            double sum[3]{};
            for (int s = 0; s < 16; s++) {
                double c[3];
                f((x + (s % 4 + 0.5) / 4) / w, (y + (s / 4 + 0.5) / 4) / h, c);
                for (int i = 0; i < 3; i++) sum[i] += c[i] / 16;
            }
            uint8_t* o = &p.rgba[(size_t(y) * w + x) * 4];
            for (int i = 0; i < 3; i++) o[i] = uint8_t(std::lround(sum[i] * 255));
            o[3] = 255;
        }
    return p;
}
double psnr(const Picture& a, const Picture& b) {
    double e = 0;
    for (size_t i = 0; i < a.rgba.size(); i++)
        if (i % 4 != 3) e += std::pow(double(a.rgba[i]) - b.rgba[i], 2);
    e /= double(a.w) * a.h * 3;
    return e == 0 ? 99 : 10 * std::log10(255.0 * 255.0 / e);
}
int worst(const Picture& a, const Picture& b) {
    int d = 0;
    for (size_t i = 0; i < a.rgba.size(); i++) d = std::max(d, std::abs(int(a.rgba[i]) - int(b.rgba[i])));
    return d;
}
void save(const std::string& path, const Picture& p) {
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << p.w << " " << p.h << "\n255\n";
    for (size_t i = 0; i < p.rgba.size(); i += 4) f.write(reinterpret_cast<const char*>(&p.rgba[i]), 3);
}

struct Uniforms {
    uint32_t mode;
    float w, h, correction, sharpness, padding[3];
};

struct Gpu {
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
        if (!adapter) return false;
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
        if (!device) return false;
        wgpu::ShaderSourceWGSL w{};
        w.code = std::string_view(source);
        wgpu::ShaderModuleDescriptor md{};
        md.nextInChain = &w;
        module = device.CreateShaderModule(&md);
        return true;
    }
    wgpu::Texture texture(uint32_t w, uint32_t h) {
        wgpu::TextureDescriptor d{};
        d.size = {w, h, 1};
        d.format = wgpu::TextureFormat::RGBA8Unorm;
        d.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopyDst |
                  wgpu::TextureUsage::CopySrc;
        return device.CreateTexture(&d);
    }
    Picture run(const Picture& in, uint32_t w, uint32_t h, const char* entry, float sharpness = 1.f, float correction = 0.f) {
        const auto source = texture(in.w, in.h), target = texture(w, h);
        const wgpu::TexelCopyTextureInfo at{.texture = source};
        const wgpu::TexelCopyBufferLayout layout{.bytesPerRow = in.w * 4, .rowsPerImage = in.h};
        const wgpu::Extent3D size{in.w, in.h, 1};
        device.GetQueue().WriteTexture(&at, in.rgba.data(), in.rgba.size(), &layout, &size);
        const Uniforms u{0, float(w), float(h), correction, sharpness, {}};
        const wgpu::BufferDescriptor ud{.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst, .size = sizeof u};
        const auto uniforms = device.CreateBuffer(&ud);
        device.GetQueue().WriteBuffer(uniforms, 0, &u, sizeof u);
        const wgpu::SamplerDescriptor sd{.magFilter = wgpu::FilterMode::Linear, .minFilter = wgpu::FilterMode::Linear};

        // (gpu.cpp's own layout: every pass binds the three)
        wgpu::BindGroupLayoutEntry le[3]{};
        for (uint32_t i = 0; i < 3; i++) le[i].binding = i, le[i].visibility = wgpu::ShaderStage::Fragment;
        le[0].buffer.type = wgpu::BufferBindingType::Uniform;
        le[1].sampler.type = wgpu::SamplerBindingType::Filtering;
        le[2].texture.sampleType = wgpu::TextureSampleType::Float;
        const wgpu::BindGroupLayoutDescriptor ld{.entryCount = 3, .entries = le};
        const auto groupLayout = device.CreateBindGroupLayout(&ld);
        const wgpu::PipelineLayoutDescriptor pl{.bindGroupLayoutCount = 1, .bindGroupLayouts = &groupLayout};
        wgpu::BindGroupEntry e[3]{};
        e[0].binding = 0, e[0].buffer = uniforms, e[0].size = sizeof u;
        e[1].binding = 1, e[1].sampler = device.CreateSampler(&sd);
        e[2].binding = 2, e[2].textureView = source.CreateView();
        const wgpu::BindGroupDescriptor gd{.layout = groupLayout, .entryCount = 3, .entries = e};
        const auto group = device.CreateBindGroup(&gd);

        const wgpu::ColorTargetState ct{.format = wgpu::TextureFormat::RGBA8Unorm};
        const wgpu::FragmentState fs{.module = module, .entryPoint = entry, .targetCount = 1, .targets = &ct};
        wgpu::RenderPipelineDescriptor pd{};
        pd.layout = device.CreatePipelineLayout(&pl);
        pd.vertex.module = module;
        pd.vertex.entryPoint = "vs_main";
        pd.fragment = &fs;
        const auto pipeline = device.CreateRenderPipeline(&pd);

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
        const uint32_t pitch = (w * 4 + 255) & ~255u;
        const wgpu::BufferDescriptor bd{.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst,
                                        .size = uint64_t(pitch) * h};
        const auto back = device.CreateBuffer(&bd);
        const wgpu::TexelCopyTextureInfo from{.texture = target};
        const wgpu::TexelCopyBufferInfo to{.layout = {.bytesPerRow = pitch, .rowsPerImage = h}, .buffer = back};
        const wgpu::Extent3D out{w, h, 1};
        encoder.CopyTextureToBuffer(&from, &to, &out);
        const auto commands = encoder.Finish();
        device.GetQueue().Submit(1, &commands);
        instance.WaitAny(back.MapAsync(wgpu::MapMode::Read, 0, bd.size, wgpu::CallbackMode::WaitAnyOnly,
                                       [](wgpu::MapAsyncStatus, wgpu::StringView) {}),
                         UINT64_MAX);
        Picture p{w, h, std::vector<uint8_t>(size_t(w) * h * 4)};
        const auto* data = static_cast<const uint8_t*>(back.GetConstMappedRange());
        if (!data) return p;
        for (uint32_t y = 0; y < h; y++) memcpy(&p.rgba[size_t(y) * w * 4], data + size_t(y) * pitch, size_t(w) * 4);
        return p;
    }
};

#include "hdr_checks.inc"

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::ifstream f(argv[1], std::ios::binary);
    const std::string cpp(std::istreambuf_iterator<char>(f), {});
    const size_t name = cpp.find("resampleShaderSource = R\"("), from = cpp.find("R\"(", name), to = cpp.find(")\"", from);
    if (name == cpp.npos || to == cpp.npos) return printf("no shader in %s\n", argv[1]), 2;
    Gpu gpu;
    if (!gpu.open(cpp.substr(from + 3, to - from - 3) + std::string(aurora::webgpu::fsr1ShaderSource)))
        return printf("no software adapter\n"), 2;

    for (const double ratio : {1.3, 1.5, 1.7, 2.0}) {
        const uint32_t w = 960, h = 720, sw = uint32_t(w / ratio), sh = uint32_t(h / ratio);
        const Picture large = draw(w, h, shapes), small = draw(sw, sh, shapes);
        const Picture linear = gpu.run(small, w, h, "fs_main");
        const Picture easu = gpu.run(small, w, h, "fs_easu"), fsr = gpu.run(easu, w, h, "fs_rcas", 0.758f);
        const double a = psnr(linear, large), b = psnr(easu, large), c = psnr(fsr, large);
        printf("%.1fx: bilinear %.2f dB, EASU %.2f dB, with RCAS %.2f dB\n", ratio, a, b, c);
        check(b > a && c > a, "closer to the large picture than bilinear");
        if (argc > 2 && ratio == 2.0) {
            const std::string d = std::string(argv[2]) + "/";
            save(d + "large.ppm", large), save(d + "bilinear.ppm", linear), save(d + "fsr.ppm", fsr);
        }
    }
    for (const Draw d : {flat, black, white}) {
        const Picture out = gpu.run(gpu.run(draw(160, 120, d), 320, 240, "fs_easu"), 320, 240, "fs_rcas");
        check(worst(out, draw(320, 240, d)) <= 1, "a flat color stays as it is");
    }
    const Picture p = draw(320, 240, shapes);
    check(worst(gpu.run(p, 320, 240, "fs_rcas", 0.f), p) == 0, "no sharpness: the picture untouched");
    check(worst(gpu.run(p, 320, 240, "fs_rcas", 0.f, 1.f), gpu.run(p, 320, 240, "fs_main", 0.f, 1.f)) <= 1,
          "the CRT gamma is applied as without FSR");
    hdrChecks(gpu);
    printf("%d checks, %d fail\n", checks, failures);
    return failures ? 1 : 0;
}
