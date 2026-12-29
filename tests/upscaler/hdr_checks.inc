// hdr.hpp's shader (included by fsr1_test.cpp, which has the device)

// 256 x 4, the game a ramp of gray; the interface clear, white, half white, clear; the last row is past the viewport.
// The light of each pixel's green, in 80 nits
std::vector<float> hdr(Gpu& gpu, float paper, float peak, float highlights) {
    constexpr uint32_t w = 256, h = 4;
    Picture game{w, h, std::vector<uint8_t>(w * h * 4)}, ui = game;
    for (uint32_t i = 0; i < w * h; i++) {
        for (uint32_t c = 0; c < 3; c++) game.rgba[i * 4 + c] = uint8_t(i % w);
        const uint8_t over = i / w == 1 ? 255 : i / w == 2 ? 128 : 0;
        for (uint32_t c = 0; c < 4; c++) ui.rgba[i * 4 + c] = over;
    }
    const auto pipeline = gpu.pipeline(gpu.shader(aurora::webgpu::hdr::ShaderSource), "fs_main", aurora::webgpu::hdr::SurfaceFormat);
    const float u[8] = {0, 0, float(w), 3, paper / 80, peak / 80, highlights, 0};
    wgpu::BindGroupEntry e[4]{};
    for (uint32_t i = 0; i < 4; i++) e[i].binding = i;
    e[0].buffer = gpu.uniforms(u, sizeof u), e[0].size = sizeof u;
    e[1].sampler = gpu.device.CreateSampler();
    e[2].textureView = gpu.upload(game).CreateView();
    e[3].textureView = gpu.upload(ui).CreateView();
    const wgpu::BindGroupDescriptor gd{.layout = pipeline.GetBindGroupLayout(0), .entryCount = 4, .entries = e};
    const auto target = gpu.texture(w, h, aurora::webgpu::hdr::SurfaceFormat);
    gpu.draw(pipeline, gpu.device.CreateBindGroup(&gd), target);
    const std::vector<uint8_t> texels = gpu.texels(target, 8);
    std::vector<float> out(w * h);
    for (size_t i = 0; i < out.size(); i++) {
        uint16_t green;
        memcpy(&green, &texels[i * 8 + 2], sizeof green);
        out[i] = halfFloat(green);
    }
    return out;
}

void hdrChecks(Gpu& gpu) {
    const auto near = [](float a, float b) { return std::fabs(a - b) <= 0.01f * std::max(1.f, b); };
    const auto plain = hdr(gpu, 200, 1000, 0);
    check(plain[0] == 0 && near(plain[255], 2.5f) && near(plain[128], 2.5f * std::pow(128 / 255.f, 2.2f)),
          "HDR: black, gray and white at 200 nits");
    const auto full = hdr(gpu, 200, 1000, 1);
    check(near(full[255], 12.5f), "HDR: the game's white at the peak with all the highlights");
    check(near(full[100], plain[100]), "HDR: the middle tones are not touched by them");
    bool rising = true;
    for (size_t i = 1; i < 256; i++) rising &= full[i] >= full[i - 1];
    check(rising, "HDR: no step back on the way up");
    check(near(full[256 + 10], 2.5f) && near(full[256 + 250], 2.5f), "HDR: the interface's white stays at 200 nits");
    check(full[768] == 0 && full[768 + 255] == 0, "HDR: black beside the picture");
    const auto low = hdr(gpu, 300, 200, 1);
    check(near(low[255], 3.75f), "HDR: a peak under white changes nothing");
}
