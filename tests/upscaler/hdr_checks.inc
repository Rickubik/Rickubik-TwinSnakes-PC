// hdr.hpp's shader (included by fsr1_test.cpp, which has the device)
float half(uint16_t h) {
    const int e = h >> 10 & 31, m = h & 1023;
    const float v = e ? std::ldexp(1.f + float(m) / 1024.f, e - 15) : std::ldexp(float(m), -24);
    return h >> 15 ? -v : v;
}

// 256 x 4, the game a ramp of gray; the interface clear, white, half white, clear; the last row is past the viewport.
// The light of each pixel's green, in 80 nits
std::vector<float> hdr(Gpu& gpu, float paper, float peak, float highlights) {
    constexpr uint32_t w = 256, h = 4;
    wgpu::ShaderSourceWGSL source{};
    source.code = aurora::webgpu::hdr::ShaderSource;
    const wgpu::ShaderModuleDescriptor md{.nextInChain = &source};
    const auto module = gpu.device.CreateShaderModule(&md);
    std::vector<uint8_t> game(w * h * 4), ui(w * h * 4);
    for (uint32_t i = 0; i < w * h; i++) {
        for (uint32_t c = 0; c < 3; c++) game[i * 4 + c] = uint8_t(i % w);
        const uint8_t over = i / w == 1 ? 255 : i / w == 2 ? 128 : 0;
        for (uint32_t c = 0; c < 4; c++) ui[i * 4 + c] = over;
    }
    const auto put = [&](const std::vector<uint8_t>& data) {
        const auto t = gpu.texture(w, h);
        const wgpu::TexelCopyTextureInfo at{.texture = t};
        const wgpu::TexelCopyBufferLayout layout{.bytesPerRow = w * 4, .rowsPerImage = h};
        const wgpu::Extent3D size{w, h, 1};
        gpu.device.GetQueue().WriteTexture(&at, data.data(), data.size(), &layout, &size);
        return t;
    };
    const auto gameTexture = put(game), uiTexture = put(ui);
    const float u[8] = {0, 0, float(w), 3, paper / 80, peak / 80, highlights, 0};
    const wgpu::BufferDescriptor ud{.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst, .size = sizeof u};
    const auto uniforms = gpu.device.CreateBuffer(&ud);
    gpu.device.GetQueue().WriteBuffer(uniforms, 0, u, sizeof u);
    const wgpu::ColorTargetState ct{.format = aurora::webgpu::hdr::SurfaceFormat};
    const wgpu::FragmentState fs{.module = module, .entryPoint = "fs_main", .targetCount = 1, .targets = &ct};
    wgpu::RenderPipelineDescriptor pd{};
    pd.vertex.module = module;
    pd.vertex.entryPoint = "vs_main";
    pd.fragment = &fs;
    const auto pipeline = gpu.device.CreateRenderPipeline(&pd);
    wgpu::BindGroupEntry e[4]{};
    for (uint32_t i = 0; i < 4; i++) e[i].binding = i;
    e[0].buffer = uniforms, e[0].size = sizeof u;
    e[1].sampler = gpu.device.CreateSampler();
    e[2].textureView = gameTexture.CreateView();
    e[3].textureView = uiTexture.CreateView();
    const wgpu::BindGroupDescriptor gd{.layout = pipeline.GetBindGroupLayout(0), .entryCount = 4, .entries = e};
    wgpu::TextureDescriptor td{};
    td.size = {w, h, 1};
    td.format = aurora::webgpu::hdr::SurfaceFormat;
    td.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopySrc;
    const auto target = gpu.device.CreateTexture(&td);
    const auto encoder = gpu.device.CreateCommandEncoder();
    wgpu::RenderPassColorAttachment ca{};
    ca.view = target.CreateView();
    ca.loadOp = wgpu::LoadOp::Clear;
    ca.storeOp = wgpu::StoreOp::Store;
    const wgpu::RenderPassDescriptor rp{.colorAttachmentCount = 1, .colorAttachments = &ca};
    const auto pass = encoder.BeginRenderPass(&rp);
    pass.SetPipeline(pipeline);
    pass.SetBindGroup(0, gpu.device.CreateBindGroup(&gd));
    pass.Draw(3);
    pass.End();
    const wgpu::BufferDescriptor bd{.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst, .size = w * 8 * h};
    const auto back = gpu.device.CreateBuffer(&bd);
    const wgpu::TexelCopyTextureInfo from{.texture = target};
    const wgpu::TexelCopyBufferInfo to{.layout = {.bytesPerRow = w * 8, .rowsPerImage = h}, .buffer = back};
    const wgpu::Extent3D size{w, h, 1};
    encoder.CopyTextureToBuffer(&from, &to, &size);
    const auto commands = encoder.Finish();
    gpu.device.GetQueue().Submit(1, &commands);
    gpu.instance.WaitAny(back.MapAsync(wgpu::MapMode::Read, 0, bd.size, wgpu::CallbackMode::WaitAnyOnly,
                                       [](wgpu::MapAsyncStatus, wgpu::StringView) {}),
                         UINT64_MAX);
    std::vector<float> out(w * h, -1.f);
    if (const auto* d = static_cast<const uint16_t*>(back.GetConstMappedRange()))
        for (size_t i = 0; i < out.size(); i++) out[i] = half(d[i * 4 + 1]);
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
