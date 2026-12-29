// Frame generation's shaders (aurora/lib/webgpu/framegen.cpp), run on the software adapter: a picture moved by a known
// amount, and the generated picture against the same picture moved half of it.
//   framegen_test <framegen.cpp> [folder for the pictures]
#include <dawn/native/DawnNative.h>
#include <webgpu/webgpu_cpp.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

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

double g_dx = 0, g_dy = 0;  // the scene's offset, in pixels of the picture
int g_scene = 0;            // 0 shapes, 1 another scene (a cut)
void scene(double x, double y, double* c) {
    x -= g_dx / 1280, y -= g_dy / 720;
    if (g_scene == 1) {
        const bool ring = std::fabs(std::hypot(x - 0.4, y - 0.6) - 0.25) < 0.03;
        c[0] = ring ? 0.95 : 0.6, c[1] = ring ? 0.95 : 0.1, c[2] = ring ? 0.2 : 0.4;
        return;
    }
    // a backdrop with texture, a disc, slanted lines, a checkered square
    const bool line = std::fabs(std::fmod(std::fabs(x * 1.3 + y * 4.0), 0.5) - 0.25) < 0.012;
    const bool disc = std::hypot((x - 0.6) * 4 / 3, y - 0.45) < 0.18;
    const bool checks = x > 0.15 && x < 0.4 && y > 0.55 && y < 0.85 && ((int(x * 40) + int(y * 30)) & 1);
    // a texture of no period: several waves at unrelated angles and lengths
    const double grain = 0.02 * (std::sin(x * 97 + y * 31) + std::sin(x * 41 - y * 73 + 1.3) + std::sin(x * 13 + y * 59 + 0.7) +
                                 std::sin(x * 151 - y * 19 + 2.1));
    c[0] = disc ? 0.9 : line ? 0.85 : checks ? 0.8 : 0.1 + 0.2 * x + grain;
    c[1] = disc ? 0.3 : line ? 0.9 : checks ? 0.8 : 0.15 + grain;
    c[2] = disc ? 0.1 : line ? 0.7 : checks ? 0.7 : 0.2 + 0.2 * y + grain;
}

Picture draw(uint32_t w, uint32_t h) {  // 4 x 4 samples a pixel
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
// away from the edges (what moved in from outside the picture cannot be known)
double psnr(const Picture& a, const Picture& b, uint32_t margin = 48) {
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
int worst(const Picture& a, const Picture& b) {
    int d = 0;
    for (size_t i = 0; i < a.rgba.size(); i++) d = std::max(d, std::abs(int(a.rgba[i]) - int(b.rgba[i])));
    return d;
}
Picture blend(const Picture& a, const Picture& b) {
    Picture p = a;
    for (size_t i = 0; i < p.rgba.size(); i++) p.rgba[i] = uint8_t((int(a.rgba[i]) + b.rgba[i] + 1) / 2);
    return p;
}
void save(const std::string& path, const Picture& p) {
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << p.w << " " << p.h << "\n255\n";
    for (size_t i = 0; i < p.rgba.size(); i += 4) f.write(reinterpret_cast<const char*>(&p.rgba[i]), 3);
}

struct Gpu {
    std::unique_ptr<dawn::native::Instance> native;
    wgpu::Instance instance;
    wgpu::Device device;
    wgpu::ShaderModule module;
    wgpu::BindGroupLayout layout;
    wgpu::PipelineLayout pipelineLayout;
    wgpu::Sampler sampler;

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
        // (framegen.cpp's layout: a sampler and three pictures)
        wgpu::BindGroupLayoutEntry le[4]{};
        for (uint32_t i = 0; i < 4; i++) le[i].binding = i, le[i].visibility = wgpu::ShaderStage::Fragment;
        le[0].sampler.type = wgpu::SamplerBindingType::Filtering;
        for (int i = 1; i < 4; i++)
            le[i].texture.sampleType = wgpu::TextureSampleType::Float,
            le[i].texture.viewDimension = wgpu::TextureViewDimension::e2D;
        const wgpu::BindGroupLayoutDescriptor ld{.entryCount = 4, .entries = le};
        layout = device.CreateBindGroupLayout(&ld);
        const wgpu::PipelineLayoutDescriptor pl{.bindGroupLayoutCount = 1, .bindGroupLayouts = &layout};
        pipelineLayout = device.CreatePipelineLayout(&pl);
        const wgpu::SamplerDescriptor sd{.addressModeU = wgpu::AddressMode::ClampToEdge,
                                         .addressModeV = wgpu::AddressMode::ClampToEdge,
                                         .magFilter = wgpu::FilterMode::Linear,
                                         .minFilter = wgpu::FilterMode::Linear};
        sampler = device.CreateSampler(&sd);
        return true;
    }
    wgpu::Texture texture(uint32_t w, uint32_t h, wgpu::TextureFormat format) {
        wgpu::TextureDescriptor d{};
        d.size = {w, h, 1};
        d.format = format;
        d.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopyDst |
                  wgpu::TextureUsage::CopySrc;
        return device.CreateTexture(&d);
    }
    wgpu::Texture upload(const Picture& in) {
        const auto t = texture(in.w, in.h, wgpu::TextureFormat::RGBA8Unorm);
        const wgpu::TexelCopyTextureInfo at{.texture = t};
        const wgpu::TexelCopyBufferLayout l{.bytesPerRow = in.w * 4, .rowsPerImage = in.h};
        const wgpu::Extent3D size{in.w, in.h, 1};
        device.GetQueue().WriteTexture(&at, in.rgba.data(), in.rgba.size(), &l, &size);
        return t;
    }
    void pass(const char* entry, const wgpu::Texture& target, wgpu::TextureFormat format, const wgpu::Texture& a,
              const wgpu::Texture& b, const wgpu::Texture& c) {
        wgpu::BindGroupEntry e[4]{};
        e[0].binding = 0, e[0].sampler = sampler;
        e[1].binding = 1, e[1].textureView = a.CreateView();
        e[2].binding = 2, e[2].textureView = b.CreateView();
        e[3].binding = 3, e[3].textureView = c.CreateView();
        const wgpu::BindGroupDescriptor gd{.layout = layout, .entryCount = 4, .entries = e};
        const auto group = device.CreateBindGroup(&gd);
        const wgpu::ColorTargetState ct{.format = format};
        const wgpu::FragmentState fs{.module = module, .entryPoint = entry, .targetCount = 1, .targets = &ct};
        wgpu::RenderPipelineDescriptor pd{};
        pd.layout = pipelineLayout;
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
        const auto p = encoder.BeginRenderPass(&rp);
        p.SetPipeline(pipeline);
        p.SetBindGroup(0, group);
        p.Draw(3);
        p.End();
        const auto commands = encoder.Finish();
        device.GetQueue().Submit(1, &commands);
    }
    Picture read(const wgpu::Texture& t) {
        const uint32_t w = t.GetWidth(), h = t.GetHeight(), pitch = (w * 4 + 255) & ~255u;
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
        Picture p{w, h, std::vector<uint8_t>(size_t(w) * h * 4)};
        const auto* data = static_cast<const uint8_t*>(back.GetConstMappedRange());
        if (!data) return p;
        for (uint32_t y = 0; y < h; y++) memcpy(&p.rgba[size_t(y) * w * 4], data + size_t(y) * pitch, size_t(w) * 4);
        return p;
    }
    // the motion field: how many blocks found (dx, dy) in pixels of the picture (within 1), the most common answers
    double g_expectX = 0, g_expectY = 0;
    void report(const wgpu::Texture& t, double scale) {
        const uint32_t w = t.GetWidth(), h = t.GetHeight(), pitch = (w * 8 + 255) & ~255u;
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
        const auto* data = static_cast<const uint8_t*>(back.GetConstMappedRange());
        auto half = [](uint16_t v) {
            const int e = (v >> 10) & 31, m = v & 1023;
            const double f = e ? std::ldexp(1 + m / 1024.0, e - 15) : std::ldexp(m / 1024.0, -14);
            return (v & 0x8000) ? -f : f;
        };
        std::map<std::pair<int, int>, int> count;
        int good = 0, n = 0;
        for (uint32_t y = 1; y + 1 < h; y++)
            for (uint32_t x = 1; x + 1 < w; x++) {
                const auto* px = reinterpret_cast<const uint16_t*>(data + size_t(y) * pitch + x * 8);
                const double dx = half(px[0]) * scale, dy = half(px[1]) * scale;
                count[{int(std::lround(dx)), int(std::lround(dy))}]++, n++;
                if (std::fabs(dx - g_expectX) <= scale && std::fabs(dy - g_expectY) <= scale) good++;
            }
        std::vector<std::pair<int, std::pair<int, int>>> top;
        for (auto& [k, v] : count) top.push_back({v, k});
        std::sort(top.rbegin(), top.rend());
        printf("   motion: %d of %d inner blocks right;", good, n);
        for (size_t i = 0; i < std::min<size_t>(4, top.size()); i++)
            printf(" (%d,%d)x%d", top[i].second.first, top[i].second.second, top[i].first);
        printf("\n");
    }
    // framegen.cpp's generate: brightness of both, motion, the picture between
    Picture between(const Picture& last, const Picture& now) {
        const uint32_t w = last.w, h = last.h, lw = w / 4, lh = h / 4;
        const auto a = upload(last), b = upload(now);
        const auto la = texture(lw, lh, wgpu::TextureFormat::R16Float), lb = texture(lw, lh, wgpu::TextureFormat::R16Float);
        const auto da = texture(lw / 4, lh / 4, wgpu::TextureFormat::R16Float),
                   db = texture(lw / 4, lh / 4, wgpu::TextureFormat::R16Float);
        const auto coarse = texture((lw + 7) / 8, (lh + 7) / 8, wgpu::TextureFormat::RGBA16Float);
        const auto motion = texture((lw + 7) / 8, (lh + 7) / 8, wgpu::TextureFormat::RGBA16Float);
        const auto out = texture(w, h, wgpu::TextureFormat::RGBA8Unorm);
        pass("fs_luma", la, wgpu::TextureFormat::R16Float, a, a, a);
        pass("fs_luma", lb, wgpu::TextureFormat::R16Float, b, b, b);
        pass("fs_down", da, wgpu::TextureFormat::R16Float, la, la, la);
        pass("fs_down", db, wgpu::TextureFormat::R16Float, lb, lb, lb);
        pass("fs_coarse", coarse, wgpu::TextureFormat::RGBA16Float, da, db, db);
        pass("fs_flow", motion, wgpu::TextureFormat::RGBA16Float, la, lb, coarse);
        printf("   coarse:"), report(coarse, 16);
        printf("   fine:  "), report(motion, 4);
        pass("fs_interp", out, wgpu::TextureFormat::RGBA8Unorm, a, b, motion);
        return read(out);
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::ifstream f(argv[1], std::ios::binary);
    const std::string cpp(std::istreambuf_iterator<char>(f), {});
    const size_t name = cpp.find("shaderSource = R\"("), from = cpp.find("R\"(", name), to = cpp.find(")\"", from);
    if (name == cpp.npos || to == cpp.npos) return printf("no shader in %s\n", argv[1]), 2;
    Gpu gpu;
    if (!gpu.open(cpp.substr(from + 3, to - from - 3))) return printf("no software adapter\n"), 2;
    const uint32_t w = 1280, h = 720;

    struct Move { double dx, dy; const char* what; };
    for (const Move m : {Move{8, 0, "8 px to the right"}, Move{24, 0, "24 px to the right"}, Move{0, -20, "20 px up"},
                         Move{30, 18, "30 px right and 18 down"}, Move{44, 0, "44 px"},
                         Move{-70, 30, "70 px left and 30 down"}, Move{120, 0, "120 px (a fast turn)"}}) {
        g_scene = 0;
        g_dx = 0, g_dy = 0;
        const Picture last = draw(w, h);
        g_dx = m.dx, g_dy = m.dy;
        const Picture now = draw(w, h);
        g_dx = m.dx / 2, g_dy = m.dy / 2;
        const Picture truth = draw(w, h);
        gpu.g_expectX = m.dx, gpu.g_expectY = m.dy;
        const Picture made = gpu.between(last, now);
        const double pm = psnr(made, truth), pb = psnr(blend(last, now), truth), pn = psnr(now, truth);
        printf("%s: generated %.2f dB, plain blend %.2f dB, repeated picture %.2f dB\n", m.what, pm, pb, pn);
        check(pm > pb + 3 && pm > pn + 3, "closer to the true middle than a blend or a repeat");
        if (argc > 2 && m.dx == 24) {
            const std::string d = std::string(argv[2]) + "/";
            save(d + "last.ppm", last), save(d + "now.ppm", now), save(d + "truth.ppm", truth), save(d + "made.ppm", made);
            save(d + "blend.ppm", blend(last, now));
        }
    }
    {
        g_scene = 0, g_dx = 0, g_dy = 0;
        const Picture still = draw(w, h);
        check(worst(gpu.between(still, still), still) <= 2, "a still picture stays as it is");
    }
    {
        g_scene = 0, g_dx = 0, g_dy = 0;
        const Picture last = draw(w, h);
        g_scene = 1;
        const Picture now = draw(w, h);
        const double pn = psnr(gpu.between(last, now), now, 0);
        printf("cut: generated against the new picture %.2f dB\n", pn);
        check(pn > 30, "a cut shows the new picture, not a mix");
    }
    printf("%d checks, %d fail\n", checks, failures);
    return failures ? 1 : 0;
}
