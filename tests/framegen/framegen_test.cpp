// Frame generation's shaders (aurora/lib/webgpu/framegen.cpp), run on the software adapter: a picture moved by a known
// amount, and the generated picture against the same picture moved half of it.
//   framegen_test <framegen.cpp> [folder for the pictures]
#include "../common/software_gpu.h"

#include <map>

namespace {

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
    const double grain = 0.02 * (std::sin(x * 97 + y * 31) + std::sin(x * 41 - y * 73 + 1.3) +
                                 std::sin(x * 13 + y * 59 + 0.7) + std::sin(x * 151 - y * 19 + 2.1));
    c[0] = disc ? 0.9 : line ? 0.85 : checks ? 0.8 : 0.1 + 0.2 * x + grain;
    c[1] = disc ? 0.3 : line ? 0.9 : checks ? 0.8 : 0.15 + grain;
    c[2] = disc ? 0.1 : line ? 0.7 : checks ? 0.7 : 0.2 + 0.2 * y + grain;
}

Picture draw(uint32_t w, uint32_t h) { return pictureOf(w, h, scene); }
constexpr uint32_t kEdge = 48;  // (what moved in from outside the picture cannot be known)
Picture blend(const Picture& a, const Picture& b) {
    Picture p = a;
    for (size_t i = 0; i < p.rgba.size(); i++) p.rgba[i] = uint8_t((int(a.rgba[i]) + b.rgba[i] + 1) / 2);
    return p;
}
struct Gpu : SoftwareGpu {
    wgpu::BindGroupLayout layout;
    wgpu::PipelineLayout pipelineLayout;
    wgpu::Sampler sampler;

    bool open(const std::string& source) {
        if (!SoftwareGpu::open(source)) return false;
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
    void pass(const char* entry, const wgpu::Texture& target, wgpu::TextureFormat format, const wgpu::Texture& a,
              const wgpu::Texture& b, const wgpu::Texture& c) {
        wgpu::BindGroupEntry e[4]{};
        e[0].binding = 0, e[0].sampler = sampler;
        e[1].binding = 1, e[1].textureView = a.CreateView();
        e[2].binding = 2, e[2].textureView = b.CreateView();
        e[3].binding = 3, e[3].textureView = c.CreateView();
        const wgpu::BindGroupDescriptor gd{.layout = layout, .entryCount = 4, .entries = e};
        draw(pipeline(module, entry, format, pipelineLayout), device.CreateBindGroup(&gd), target);
    }
    // the motion field: how many blocks found (dx, dy) in pixels of the picture (within 1), the most common answers
    double g_expectX = 0, g_expectY = 0;
    void report(const wgpu::Texture& t, double scale) {
        const uint32_t w = t.GetWidth(), h = t.GetHeight();
        const std::vector<uint8_t> data = texels(t, 8);
        std::map<std::pair<int, int>, int> count;
        int good = 0, n = 0;
        for (uint32_t y = 1; y + 1 < h; y++)
            for (uint32_t x = 1; x + 1 < w; x++) {
                uint16_t px[2];
                memcpy(px, &data[(size_t(y) * w + x) * 8], sizeof px);
                const double dx = halfFloat(px[0]) * scale, dy = halfFloat(px[1]) * scale;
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
        const auto la = texture(lw, lh, wgpu::TextureFormat::R16Float),
                   lb = texture(lw, lh, wgpu::TextureFormat::R16Float);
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
    const std::string shader = shaderIn(argv[1], "shaderSource");
    Gpu gpu;
    if (shader.empty() || !gpu.open(shader)) return 2;
    const uint32_t w = 1280, h = 720;

    struct Move {
        double dx, dy;
        const char* what;
    };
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
        const double pm = psnr(made, truth, kEdge), pb = psnr(blend(last, now), truth, kEdge),
                     pn = psnr(now, truth, kEdge);
        printf("%s: generated %.2f dB, plain blend %.2f dB, repeated picture %.2f dB\n", m.what, pm, pb, pn);
        check(pm > pb + 3 && pm > pn + 3, "closer to the true middle than a blend or a repeat");
        if (argc > 2 && m.dx == 24) {
            const std::string d = std::string(argv[2]) + "/";
            save(d + "last.ppm", last), save(d + "now.ppm", now), save(d + "truth.ppm", truth),
                save(d + "made.ppm", made);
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
        const double pn = psnr(gpu.between(last, now), now);
        printf("cut: generated against the new picture %.2f dB\n", pn);
        check(pn > 30, "a cut shows the new picture, not a mix");
    }
    printf("%d checks, %d fail\n", checks, failures);
    return failures ? 1 : 0;
}
