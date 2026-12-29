// The presentation's shader with FSR 1 (gpu.cpp resampleShaderSource + fsr1.hpp), run on the software adapter: its
// enlarged picture against the same picture drawn large.
//   fsr1_test <gpu.cpp> [folder for the pictures]
#include "../common/software_gpu.h"

#include "fsr1.hpp"
#include "hdr.hpp"

namespace {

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

Picture draw(uint32_t w, uint32_t h, Draw f) { return pictureOf(w, h, f); }

struct Uniforms {
    uint32_t mode;
    float w, h, correction, sharpness, padding[3];
};

struct Gpu : SoftwareGpu {
    Picture run(const Picture& in, uint32_t w, uint32_t h, const char* entry, float sharpness = 1.f,
                float correction = 0.f) {
        const auto source = upload(in), target = texture(w, h);
        const Uniforms u{0, float(w), float(h), correction, sharpness, {}};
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
        e[0].binding = 0, e[0].buffer = uniforms(&u, sizeof u), e[0].size = sizeof u;
        e[1].binding = 1, e[1].sampler = device.CreateSampler(&sd);
        e[2].binding = 2, e[2].textureView = source.CreateView();
        const wgpu::BindGroupDescriptor gd{.layout = groupLayout, .entryCount = 3, .entries = e};
        SoftwareGpu::draw(pipeline(module, entry, wgpu::TextureFormat::RGBA8Unorm, device.CreatePipelineLayout(&pl)),
                          device.CreateBindGroup(&gd), target);
        return read(target);
    }
};

#include "hdr_checks.inc"

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string shader = shaderIn(argv[1], "resampleShaderSource");
    Gpu gpu;
    if (shader.empty() || !gpu.open(shader + std::string(aurora::webgpu::fsr1ShaderSource))) return 2;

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
