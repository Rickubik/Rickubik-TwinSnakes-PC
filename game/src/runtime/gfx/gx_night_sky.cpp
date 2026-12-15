// The GX bridge: the heliport's night sky and snow.
// --- the heliport's night sky (settings dark_sky) ---------------------------------
// The heliport (area02a) clears its picture with one orthographic quad of the game's own: QUADS,
// 4 vertices at x 0 / 8192, y 0 / 7168, z -32767 (the far plane), z compare ALWAYS with update
// (BP 0x40 = 0x1F), TEV color register 1 = (15, 66, 66) - the green-grey sky behind the stage.
// Right after that quad is drawn, a custom Aurora draw paints the ColdNight sky
// (2048x1024 equirectangular, <textures>/ceu/ColdNight_2048x1024.argb32, BGRA) over the colour
// only (no depth: the quad's far depth stays, so the stage drawn later covers it), each pixel the
// direction it looks in: the camera record's view rotation (+0x40)
// and vertical field of view (+0xC0, the projection), the horizontal one following the picture's
// width (widescreen). Not in cutscenes or with the codec, nor when the camera record does not
// hold a rotation (another region's layout).
#include "gx_bridge_internal.h"

namespace rt::gfx {
namespace gx_impl {

struct SkyPayload {
    float rot[12];  // the view rotation's rows (3 x vec4)
    float p11, aspect4x3, pad[2];
    // the game's scissor for the background quad, as fractions of the frame (x0, y0, x1, y1): the
    // heliport builds each picture in two passes (top and bottom halves, each with its own background quad); the sky
    // painted the whole screen at the second one, over the half already drawn - the one-picture black holes
    float scis[4];
};
constexpr u32 kSkyW = 2048, kSkyH = 1024;
aurora::gfx::DrawTypeId s_skyType = aurora::gfx::InvalidDrawType;
u32 s_skyCamera = 0;  // the camera record (0: none for this region)
u64 s_skyDraws = 0;

const char* const kSkyShader = R"(
@group(0) @binding(0) var sky: texture_2d<f32>;
@group(0) @binding(1) var samp: sampler;
struct U { r0: vec4<f32>, r1: vec4<f32>, r2: vec4<f32>, p: vec4<f32> };
@group(0) @binding(2) var<uniform> u: U;

struct VOut { @builtin(position) pos: vec4<f32>, @location(0) ndc: vec2<f32> };

@vertex
fn vs_main(@builtin(vertex_index) vi: u32) -> VOut {
    let xy = vec2<f32>(select(-1.0, 3.0, vi == 1u), select(-1.0, 3.0, vi == 2u));
    var o: VOut;
    o.pos = vec4<f32>(xy, u.p.w, 1.0);
    o.ndc = xy;
    return o;
}

@fragment
fn fs_main(i: VOut) -> @location(0) vec4<f32> {
    // the direction in camera space (x right, y up, looking down -z), then the world's: the view
    // rotation transposed (sky_world_ray)
    let lx = i.ndc.x * u.p.y / u.p.x;
    let ly = i.ndc.y / u.p.x;
    let d = normalize(vec3<f32>(u.r0.x * lx + u.r0.y * ly - u.r0.z,
                                u.r1.x * lx + u.r1.y * ly - u.r1.z,
                                u.r2.x * lx + u.r2.y * ly - u.r2.z));
    let uv = vec2<f32>(0.5 + atan2(d.x, d.z) / 6.28318530718, acos(clamp(d.y, -1.0, 1.0)) / 3.14159265359);
    if (u.p.z > 0.5) { return vec4<f32>(1.0, 0.0, 0.0, 1.0); }
    return vec4<f32>(textureSampleLevel(sky, samp, uv, 0.0).rgb, 1.0);
}
)";

void skyDraw(const aurora::gfx::DrawContext& ctx, const wgpu::RenderPassEncoder& pass, const void* payload, size_t size,
             void*) {
    if (size != sizeof(SkyPayload)) return;
    SkyPayload sp;
    memcpy(&sp, payload, sizeof sp);
    const auto& layout = ctx.layout;
    if (!layout.colorAttachmentCount) return;
    // the picture, once (render worker thread only)
    static wgpu::TextureView view;
    static wgpu::Sampler sampler;
    static bool tried = false;
    if (!tried) {
        tried = true;
        const char* given = rt::envGet("MGSTT_TEXTURES_DIR");  // (test runs: the textures folder given)
        const std::string dir = given && *given ? std::string(given) : mods::texturesDir();
        const std::filesystem::path p =
            std::filesystem::path(std::u8string(dir.begin(), dir.end())) / "ceu" / "ColdNight_2048x1024.argb32";
        std::vector<u8> px(size_t(kSkyW) * kSkyH * 4);
        std::ifstream in(p, std::ios::binary);
        const bool ok = in && in.read(reinterpret_cast<char*>(px.data()), std::streamsize(px.size())) &&
                        size_t(in.gcount()) == px.size();
        if (!ok) {
            logf("gfx", "night sky: %s/ceu/ColdNight_2048x1024.argb32 not found (the setting has nothing to draw)",
                 dir.c_str());
            return;
        }
        const wgpu::TextureDescriptor td{.label = "night sky",
                                         .usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst,
                                         .size = {kSkyW, kSkyH, 1},
                                         .format = wgpu::TextureFormat::BGRA8Unorm};
        const wgpu::Texture tex = ctx.device.CreateTexture(&td);
        const wgpu::TexelCopyTextureInfo dst{.texture = tex};
        const wgpu::TexelCopyBufferLayout dl{.bytesPerRow = kSkyW * 4, .rowsPerImage = kSkyH};
        const wgpu::Extent3D ext{kSkyW, kSkyH, 1};
        ctx.queue.WriteTexture(&dst, px.data(), px.size(), &dl, &ext);
        view = tex.CreateView();
        const wgpu::SamplerDescriptor sd{.label = "night sky",
                                         .addressModeU = wgpu::AddressMode::Repeat,
                                         .addressModeV = wgpu::AddressMode::ClampToEdge,
                                         .magFilter = wgpu::FilterMode::Linear,
                                         .minFilter = wgpu::FilterMode::Linear};
        sampler = ctx.device.CreateSampler(&sd);
        logf("gfx", "night sky: ColdNight loaded (%ux%u)", kSkyW, kSkyH);
    }
    if (!view) return;
    struct Pipe {
        wgpu::RenderPipeline pipeline;
        wgpu::BindGroupLayout bgl;
        wgpu::Buffer uniform;
        wgpu::BindGroup bg;
    };
    static std::unordered_map<u64, Pipe> pipes;
    Pipe& pp = pipes[layout.key];
    if (!pp.pipeline) {
        wgpu::ShaderSourceWGSL wgsl{};
        wgsl.code = kSkyShader;
        const wgpu::ShaderModuleDescriptor md{.nextInChain = &wgsl, .label = "night sky"};
        const wgpu::ShaderModule module = ctx.device.CreateShaderModule(&md);
        const wgpu::BindGroupLayoutEntry entries[3] = {
            {.binding = 0,
             .visibility = wgpu::ShaderStage::Fragment,
             .texture = {.sampleType = wgpu::TextureSampleType::Float,
                         .viewDimension = wgpu::TextureViewDimension::e2D}},
            {.binding = 1,
             .visibility = wgpu::ShaderStage::Fragment,
             .sampler = {.type = wgpu::SamplerBindingType::Filtering}},
            {.binding = 2,
             .visibility = wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment,
             .buffer = {.type = wgpu::BufferBindingType::Uniform, .minBindingSize = 64}},
        };
        const wgpu::BindGroupLayoutDescriptor bd{.label = "night sky", .entryCount = 3, .entries = entries};
        pp.bgl = ctx.device.CreateBindGroupLayout(&bd);
        const wgpu::PipelineLayoutDescriptor pld{
            .label = "night sky", .bindGroupLayoutCount = 1, .bindGroupLayouts = &pp.bgl};
        const wgpu::PipelineLayout pl = ctx.device.CreatePipelineLayout(&pld);
        std::array<wgpu::ColorTargetState, aurora::gfx::MaxColorAttachments> targets{};
        for (u32 i = 0; i < layout.colorAttachmentCount; i++)
            targets[i] = {.format = layout.colorAttachments[i].format,
                          .writeMask = i == aurora::gfx::SceneColorAttachmentIndex ? wgpu::ColorWriteMask::All
                                                                                   : wgpu::ColorWriteMask::None};
        const wgpu::FragmentState fs{.module = module,
                                     .entryPoint = "fs_main",
                                     .targetCount = layout.colorAttachmentCount,
                                     .targets = targets.data()};
        // (MGSTT_SKY_DEBUG=2: the red sky also takes the near depth - a test of whether it lands at all)
        static const bool nearDepth = rt::envGet("MGSTT_SKY_DEBUG") && atoi(rt::envGet("MGSTT_SKY_DEBUG")) == 2;
        const wgpu::DepthStencilState ds{.format = layout.depthStencilFormat,
                                         .depthWriteEnabled = nearDepth,
                                         .depthCompare = wgpu::CompareFunction::Always};
        const wgpu::RenderPipelineDescriptor rd{
            .label = "night sky",
            .layout = pl,
            .vertex = {.module = module, .entryPoint = "vs_main"},
            .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
            .depthStencil = layout.depthStencilFormat != wgpu::TextureFormat::Undefined ? &ds : nullptr,
            .multisample = {.count = layout.sampleCount},
            .fragment = &fs,
        };
        pp.pipeline = ctx.device.CreateRenderPipeline(&rd);
        const wgpu::BufferDescriptor ubd{
            .label = "night sky", .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst, .size = 64};
        pp.uniform = ctx.device.CreateBuffer(&ubd);
        const wgpu::BindGroupEntry bge[3] = {{.binding = 0, .textureView = view},
                                             {.binding = 1, .sampler = sampler},
                                             {.binding = 2, .buffer = pp.uniform, .size = 64}};
        const wgpu::BindGroupDescriptor bgd{.label = "night sky", .layout = pp.bgl, .entryCount = 3, .entries = bge};
        pp.bg = ctx.device.CreateBindGroup(&bgd);
    }
    const u32 w = layout.colorAttachments[0].width, h = layout.colorAttachments[0].height;
    static int told = 0;
    if (sp.pad[0] > 0.5f && told < 8) {
        told++;
        logf("gfx", "night sky draw: target %ux%u, %u colour attachments, %u samples", w, h,
             layout.colorAttachmentCount, layout.sampleCount);
    }
    // u.p: x = p11 (the vertical field of view), y = the picture's aspect (the horizontal one)
    const float u[16] = {
        sp.rot[0], sp.rot[1], sp.rot[2], 0.f,        sp.rot[4], sp.rot[5], sp.rot[6],
        0.f,       sp.rot[8], sp.rot[9], sp.rot[10], 0.f,       sp.p11,    h ? float(w) / float(h) : sp.aspect4x3,
        sp.pad[0], sp.pad[1]};
    ctx.queue.WriteBuffer(pp.uniform, 0, u, sizeof u);
    pass.SetPipeline(pp.pipeline);
    pass.SetBindGroup(0, pp.bg);
    pass.SetViewport(0.f, 0.f, float(w), float(h), 0.f, 1.f);
    {  // only inside the game's scissor, as the background quad it follows (MGSTT_SKY_FULL=1: the whole screen, as before)
        static const bool full = envFlag("MGSTT_SKY_FULL");
        u32 x0 = 0, y0 = 0, x1 = w, y1 = h;
        if (!full) {
            auto px = [](float f, u32 n) { return u32(std::clamp(f, 0.f, 1.f) * float(n) + 0.5f); };
            x0 = px(sp.scis[0], w), y0 = px(sp.scis[1], h), x1 = px(sp.scis[2], w), y1 = px(sp.scis[3], h);
            if (x1 <= x0 || y1 <= y0) return;
        }
        pass.SetScissorRect(x0, y0, x1 - x0, y1 - y0);
    }
    pass.Draw(3);
    pass.SetScissorRect(0, 0, w, h);
}

float beFloat(const u8* p) { return asFloat(be32(p)); }

// the draw at p (already sent): the heliport's background quad?
bool skyFillQuad(const u8* p, u32 len) {
    if ((p[0] & 0xF8) != 0x80 || be16(p + 1) != 4 || !s_xfProj[6] || (s_bp[0x40] & 0x1F) != 0x1F) return false;
    const u32 fmt = p[0] & 7, A = s_vatA[fmt];
    const u32 posType = (s_vcdLo >> 9) & 3, compType = (A >> 1) & 7, comps = (A & 1) ? 3 : 2;
    const u32 cs = compSize(compType);
    if (posType != 1 || comps != 3 || !cs || (s_vcdLo & 1)) return false;  // (direct positions only)
    const u32 vs = (len - 3) / 4;
    const u32 off = u32(__builtin_popcount((s_vcdLo >> 1) & 0xFF));
    const float scale = 1.f / float(1u << ((A >> 4) & 0x1F));
    for (u32 i = 0; i < 4; i++) {
        const u8* d = p + 3 + i * vs + off;
        float v[3];
        for (u32 c = 0; c < 3; c++) {
            const u8* q = d + c * cs;
            v[c] = compType == 3 ? float(s16(be16(q))) * scale : compType == 4 ? beFloat(q) : -1.f;
        }
        if ((v[0] != 0.f && v[0] != 8192.f * scale) || (v[1] != 0.f && v[1] != 7168.f * scale) ||
            v[2] != -32767.f * scale)
            return false;
    }
    return true;
}

// the night sky applies now: the setting, the heliport in play, no codec
u64 s_skySeenFrame = ~0ull;  // the last picture with the heliport's sky background (skyAfterDraw)
bool skyNightActive() { return settings::get().darkSky && gameInPlay() && !codecOpen() && currentStage() == "area02a"; }

void skyAfterDraw(const u8* p, u32 len) {
    if (!settings::get().darkSky || aurora::gfx::is_offscreen()) return;
    if (!skyFillQuad(p, len)) return;
    if (!skyNightActive()) return;
    // (at the heliport) the game draws the
    // same kind of far-plane ALWAYS quad for other things in the middle of a picture - colour 0 with blending (PE CMODE0
    // 11D, TEV reg 1 black, draw ~600), a red one (4A5, draw ~10000), depth resets with the colour writes off; the sky
    // painted after those too covered the stage already drawn - black (the night) with sharp edges where the stage drawn
    // after it hides it, flickering as the camera turns (MGSTT_SKY_QUAD_LOG=1 lists them). The sky goes only after the
    // background itself: colour writes on and TEV colour register 1 = (15, 66, 66), the green-grey sky (a first-of-the-
    // picture rule took the black blended one and left the background out). MGSTT_SKY_EVERY_QUAD=1: as before.
    {
        static const bool every = envFlag("MGSTT_SKY_EVERY_QUAD");
        static u64 refusedColourOff = 0, refusedSecond = 0;
        const bool colourOff = !(s_bp[0x41] & 8);
        const bool second =
            (s_bp[0xE2] & 0x7FF) != 0x0F || (s_bp[0xE3] & 0x7FF) != 0x42 || ((s_bp[0xE3] >> 12) & 0x7FF) != 0x42;
        if (envFlag("MGSTT_SKY_QUAD_LOG")) {  // (diagnosis: each kind of far-plane quad once - its PE mode, TEV, place)
            static std::set<std::tuple<u32, u32, u32, u32, bool>> seen;
            const u32 bucket = s_frameDraws < 4 ? s_frameDraws : s_frameDraws < 64 ? 64 : 999;
            if (seen.size() < 64 &&
                seen.insert({s_bp[0x41] & 0xFFFFFF, s_bp[0xE2] & 0xFFFFFF, s_bp[0x42] & 0xFFFFFF, bucket, second})
                    .second)
                logf("gfx",
                     "night sky quad: cmode0 %06X cmode1 %06X tev reg1 %06X %06X, draw %u, second %d, genmode %06X",
                     s_bp[0x41] & 0xFFFFFF, s_bp[0x42] & 0xFFFFFF, s_bp[0xE2] & 0xFFFFFF, s_bp[0xE3] & 0xFFFFFF,
                     s_frameDraws, int(second), s_bp[0] & 0xFFFFFF);
        }
        if (!every && (colourOff || second)) {
            u64& n = colourOff ? refusedColourOff : refusedSecond;
            if (n++ < 6 || (n & (n - 1)) == 0)
                logf("gfx", "night sky: a far-plane quad left out (%s; draw %u of the picture; %llu so far)",
                     colourOff ? "no colour writes: a depth reset" : "not the background's colour", s_frameDraws,
                     (unsigned long long)n);
            return;
        }
    }
    s_skySeenFrame = s_frames;  // the heliport's own sky background is in this picture: outdoors (the snow's test)
    // the camera record (Europe 0x80596CFC; the American, Japanese and Korean discs 0x8059915C)
    // (the code that builds Europe's address, 12 places found byte for byte in each of them, builds that one)
    static const u32 camera = gameSym("CameraRecord");
    s_skyCamera = camera;
    if (!s_skyCamera) return;
    const u8* cam = physPtr(s_skyCamera & 0x03FFFFFF, 0x3B4);
    if (!cam || be32(cam + 0x398) != 512 || be32(cam + 0x39C) != 448) return;
    float v[16], proj[16];
    for (int i = 0; i < 16; i++) {
        v[i] = beFloat(cam + 0x40 + 4 * i);
        proj[i] = beFloat(cam + 0xC0 + 4 * i);
        if (!std::isfinite(v[i]) || !std::isfinite(proj[i])) return;
    }
    if (proj[0] <= 0.f || proj[5] <= 0.f) return;
    // a rotation: orthonormal rows, determinant 1
    for (int r = 0; r < 3; r++) {
        const float n = v[r * 4] * v[r * 4] + v[r * 4 + 1] * v[r * 4 + 1] + v[r * 4 + 2] * v[r * 4 + 2];
        if (std::fabs(n - 1.f) > 1e-3f) return;
    }
    SkyPayload sp{};
    // the record's rotation rows as they are: the sky_world_ray (the inverse of the
    // view, read as its rows) - x = v0 lx + v1 ly - v2, and so on
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) sp.rot[r * 4 + c] = v[r * 4 + c];
    sp.p11 = proj[5];
    sp.aspect4x3 = 4.f / 3.f;
    if (s_skyType == aurora::gfx::InvalidDrawType)
        s_skyType = aurora::gfx::register_draw_type({.label = "night sky", .draw = skyDraw});
    static const bool debugRed = envFlag("MGSTT_SKY_DEBUG");  // (test: the sky drawn red)
    sp.pad[0] = debugRed ? 1.f : 0.f;
    sp.pad[1] = aurora::gfx::uses_reversed_z() ? 1.f : 0.f;  // (the near plane: MGSTT_SKY_DEBUG=2's depth)
    {  // the game's scissor in frame pixels (sendScissor's box-offset adjustment, less GX's 342 bias)
        const auto [fbW, fbH] = aurora::vi::configured_fb_size();
        const u32 s0 = s_bp[0x20], s1 = s_bp[0x21];
        const float tp = float(s32(s0 & 0x7FF) - s_boxOffY - 342),
                    lf = float(s32((s0 >> 12) & 0x7FF) - s_boxOffX - 342);
        const float bm = float(s32(s1 & 0x7FF) - s_boxOffY - 342 + 1),
                    rt = float(s32((s1 >> 12) & 0x7FF) - s_boxOffX - 342 + 1);
        const float W = fbW ? float(fbW) : 640.f, H = fbH ? float(fbH) : 480.f;
        sp.scis[0] = lf / W, sp.scis[1] = tp / H, sp.scis[2] = rt / W, sp.scis[3] = bm / H;
        static int said = 0;
        static float last[4] = {-1, -1, -1, -1};
        if (said < 12 && memcmp(last, sp.scis, sizeof last)) {
            said++;
            memcpy(last, sp.scis, sizeof last);
            logf("gfx", "night sky: scissor %.0f %.0f - %.0f %.0f of %.0fx%.0f (box offset %d %d, draw %u)", lf, tp, rt,
                 bm, W, H, s_boxOffX, s_boxOffY, s_frameDraws);
        }
    }
    // MGSTT_SKY_NOPUSH=1: the sky worked out but never pushed (the hole without any custom draw of the sky)
    static const bool noPush = envFlag("MGSTT_SKY_NOPUSH");
    const bool pushed = !noPush && aurora::gfx::push_custom_draw(s_skyType, &sp, sizeof sp);
    if (static const bool on = envFlag("MGSTT_SKY_FRAMES"); on) {
        const bool main = sp.scis[2] - sp.scis[0] > 0.5f;
        char b[48];
        snprintf(b, sizeof b, "sky%s@%u ", main ? "M" : "s", s_frameDraws);
        s_skyFrameNote += b;
        if (main && (++s_skyFrameMains > 1 || s_frameDraws > 1000)) s_skyFrameOdd = true;
    }
    if (pushed && s_skyDraws++ == 0)
        logf("gfx", "night sky: drawn over the heliport's background (camera record %08X)", s_skyCamera);
    if (debugRed && (s_skyDraws % 120) < 8)
        logf("gfx",
             "night sky: %llu draws (pushed %d), forward %.2f %.2f %.2f, p11 %.3f, viewport %.0f %.0f at %.0f %.0f, "
             "tev reg1 %06X %06X, frame draw %u",
             (unsigned long long)s_skyDraws, int(pushed), -v[2], -v[6], -v[10], proj[5], asFloat(s_xfVp[0]),
             asFloat(s_xfVp[1]), asFloat(s_xfVp[3]), asFloat(s_xfVp[4]), s_bp[0xE2] & 0xFFFFFF, s_bp[0xE3] & 0xFFFFFF,
             s_frameDraws);
}

// --- the heliport's falling snow (with the night sky) -----------------------------------------
// The snow (its flakes; the footprint field it kept was
// never drawn): 2048 flakes in metres around Snake (the player slot's actor, +0x40), 1000 game units a metre,
// a light wind, falling at 0.6-1.1 m/s, recycled 8-10 m above him once they leave a 12 m box, simulated at
// 1/120 s steps. Drawn once the scene of a pass is complete (before its first 2D draw, as the shadows are: over
// the world, under the HUD), each flake a soft round billboard of 12-28 mm through the camera record's view and
// the projection and viewport the world was just drawn with, depth tested, not written. The heliport in Snake's
// story with the night sky on, in play, no codec. The flake model is an MIT adaptation of
// github.com/Noniv/snowflow_demo (Maksymilian Dendura) - licencas/snowflow_demo.txt.
struct SnowFlake {
    float x, y, z, vx, vy, vz, r;
};
constexpr u32 kSnowFlakes = 2048;
constexpr float kSnowScale = 1000.f;  // game units per metre (Snake ~1700 units tall)
SnowFlake s_flakes[kSnowFlakes];
u32 s_snowRng = 0x15851a7u;
bool s_snowLive = false, s_snowOn = false, s_snowDone = false;
u64 s_snowFrame = ~0ull, s_snowSimNs = 0;
double s_snowRemainder = 0.0;
float s_snowRoot[3] = {};
u32 s_snowPassWorld = 0, s_snowPrevWorld[4] = {}, s_snowPass = 0;
float s_snowProj[6] = {}, s_snowVp[6] = {};
aurora::gfx::DrawTypeId s_snowType = aurora::gfx::InvalidDrawType;
u64 s_snowDraws = 0;

struct SnowPayload {
    aurora::gfx::Range verts;
    u32 count;
    u32 reversedZ;
    float vp[6];  // the world's viewport as sent: center x/y, scale x/y, the frame buffer's size (EFB pixels)
};

float snowRand() {
    u32 x = s_snowRng;
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    s_snowRng = x;
    return float(x >> 8) * (1.f / 16777216.f);
}
void snowRespawn(SnowFlake& f, bool first) {
    f.x = s_snowRoot[0] + (snowRand() * 2.f - 1.f) * 8.f;
    f.z = s_snowRoot[2] + (snowRand() * 2.f - 1.f) * 8.f;
    f.y = s_snowRoot[1] + (first ? -0.25f : 8.f) + snowRand() * (first ? 9.25f : 2.f);
    f.vx = 0.35f, f.vz = 0.12f;
    f.vy = -0.6f - snowRand() * 0.5f;
    f.r = 0.012f + snowRand() * 0.016f;
}
void snowStep(float h) {
    for (SnowFlake& f : s_flakes) {
        f.vx += (0.35f - f.vx) * (0.6f * h);
        f.vz += (0.12f - f.vz) * (0.6f * h);
        f.vy = std::max(-1.8f, f.vy - 2.f * h);
        f.x += f.vx * h, f.y += f.vy * h, f.z += f.vz * h;
        if (!std::isfinite(f.x + f.y + f.z) || std::fabs(f.x - s_snowRoot[0]) > 12.f ||
            std::fabs(f.z - s_snowRoot[2]) > 12.f || f.y < s_snowRoot[1] - 6.f || f.y > s_snowRoot[1] + 14.f)
            snowRespawn(f, false);
    }
}
// Snake's position (metres): the player slot's actor, +0x40
bool snowPlayerRoot(float out[3]) {
    static const u32 kSlot = gameSym("PlayerSlot");  // (the code that reads Europe's slot reads the others': 12 places)
    const u8* slot = physPtr(kSlot & 0x03FFFFFF, 4);
    if (!slot) return false;
    const u32 actor = be32(slot);
    if (!isMem1(actor) || !isMem1(actor + 0x4C)) return false;
    const u8* p = physPtr((actor + 0x40) & 0x03FFFFFF, 12);
    if (!p) return false;
    for (int i = 0; i < 3; i++) {
        const float v = beFloat(p + 4 * i);
        if (!std::isfinite(v) || std::fabs(v) > 2e7f) return false;
        out[i] = v / kSnowScale;
    }
    return true;
}

const char* const kSnowShader = R"(
struct VIn { @builtin(vertex_index) vi: u32, @location(0) c: vec4<f32>, @location(1) r: vec2<f32> };
struct VOut { @builtin(position) pos: vec4<f32>, @location(0) uv: vec2<f32> };
struct U { k: vec4<f32> };
@group(0) @binding(0) var<uniform> u: U;

@vertex
fn vs_main(i: VIn) -> VOut {
    var corners = array<vec2<f32>, 6>(vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(-1.0, 1.0),
                                      vec2(1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0));
    let q = corners[i.vi];
    var o: VOut;
    o.pos = vec4<f32>((i.c.x + q.x * i.r.x) * u.k.x, i.c.y + q.y * i.r.y, i.c.z, i.c.w);
    o.uv = q;
    return o;
}

@fragment
fn fs_main(i: VOut) -> @location(0) vec4<f32> {
    let s = max(0.0, 1.0 - dot(i.uv, i.uv));
    return vec4<f32>(0.78, 0.84, 0.93, 0.70 * s * s);
}
)";

void snowDraw(const aurora::gfx::DrawContext& ctx, const wgpu::RenderPassEncoder& pass, const void* payload,
              size_t size, void*) {
    if (size != sizeof(SnowPayload)) return;
    SnowPayload sp;
    memcpy(&sp, payload, sizeof sp);
    const auto& layout = ctx.layout;
    if (!layout.colorAttachmentCount || !sp.count || !sp.verts.size) return;
    struct Pipe {
        wgpu::RenderPipeline pipeline;
        wgpu::Buffer uniform;
        wgpu::BindGroup bg;
    };
    static std::unordered_map<u64, Pipe> pipes;
    Pipe& pp = pipes[layout.key];
    if (!pp.pipeline) {
        wgpu::ShaderSourceWGSL wgsl{};
        wgsl.code = kSnowShader;
        const wgpu::ShaderModuleDescriptor md{.nextInChain = &wgsl, .label = "snow"};
        const wgpu::ShaderModule module = ctx.device.CreateShaderModule(&md);
        const wgpu::BindGroupLayoutEntry entry{
            .binding = 0,
            .visibility = wgpu::ShaderStage::Vertex,
            .buffer = {.type = wgpu::BufferBindingType::Uniform, .minBindingSize = 16}};
        const wgpu::BindGroupLayoutDescriptor bd{.label = "snow", .entryCount = 1, .entries = &entry};
        const wgpu::BindGroupLayout bgl = ctx.device.CreateBindGroupLayout(&bd);
        const wgpu::PipelineLayoutDescriptor pld{.label = "snow", .bindGroupLayoutCount = 1, .bindGroupLayouts = &bgl};
        const wgpu::PipelineLayout pl = ctx.device.CreatePipelineLayout(&pld);
        const wgpu::BlendState blend{.color = {.operation = wgpu::BlendOperation::Add,
                                               .srcFactor = wgpu::BlendFactor::SrcAlpha,
                                               .dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha},
                                     .alpha = {.operation = wgpu::BlendOperation::Add,
                                               .srcFactor = wgpu::BlendFactor::Zero,
                                               .dstFactor = wgpu::BlendFactor::One}};
        std::array<wgpu::ColorTargetState, aurora::gfx::MaxColorAttachments> targets{};
        for (u32 i = 0; i < layout.colorAttachmentCount; i++) {
            const bool scene = i == aurora::gfx::SceneColorAttachmentIndex;
            targets[i] = {.format = layout.colorAttachments[i].format,
                          .blend = scene ? &blend : nullptr,
                          .writeMask = scene ? wgpu::ColorWriteMask::All : wgpu::ColorWriteMask::None};
        }
        const wgpu::FragmentState fs{.module = module,
                                     .entryPoint = "fs_main",
                                     .targetCount = layout.colorAttachmentCount,
                                     .targets = targets.data()};
        const wgpu::DepthStencilState ds{
            .format = layout.depthStencilFormat,
            .depthWriteEnabled = false,
            .depthCompare = sp.reversedZ ? wgpu::CompareFunction::GreaterEqual : wgpu::CompareFunction::LessEqual};
        const wgpu::VertexAttribute attrs[2] = {
            {.format = wgpu::VertexFormat::Float32x4, .offset = 0, .shaderLocation = 0},
            {.format = wgpu::VertexFormat::Float32x2, .offset = 16, .shaderLocation = 1}};
        const wgpu::VertexBufferLayout vbl{
            .stepMode = wgpu::VertexStepMode::Instance, .arrayStride = 24, .attributeCount = 2, .attributes = attrs};
        const wgpu::RenderPipelineDescriptor rd{
            .label = "snow",
            .layout = pl,
            .vertex = {.module = module, .entryPoint = "vs_main", .bufferCount = 1, .buffers = &vbl},
            .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
            .depthStencil = layout.depthStencilFormat != wgpu::TextureFormat::Undefined ? &ds : nullptr,
            .multisample = {.count = layout.sampleCount},
            .fragment = &fs,
        };
        pp.pipeline = ctx.device.CreateRenderPipeline(&rd);
        const wgpu::BufferDescriptor ubd{
            .label = "snow", .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst, .size = 16};
        pp.uniform = ctx.device.CreateBuffer(&ubd);
        const wgpu::BindGroupEntry bge{.binding = 0, .buffer = pp.uniform, .size = 16};
        const wgpu::BindGroupDescriptor bgd{.label = "snow", .layout = bgl, .entryCount = 1, .entries = &bge};
        pp.bg = ctx.device.CreateBindGroup(&bgd);
    }
    const float tw = float(layout.colorAttachments[0].width), th = float(layout.colorAttachments[0].height);
    if (tw <= 0.f || th <= 0.f || sp.vp[4] <= 0.f || sp.vp[5] <= 0.f) return;
    // Aurora's widescreen for 3D: the logical frame stretched over the target, x of the projection times the logical
    // aspect over the target's (command_processor.cpp widescreen_factor)
    const float kx = tw / sp.vp[4], ky = th / sp.vp[5];
    const float wide = (tw / th) / (sp.vp[4] / sp.vp[5]);
    const float u[4] = {std::fabs(wide - 1.f) < 0.002f ? 1.f : 1.f / wide, 0.f, 0.f, 0.f};
    ctx.queue.WriteBuffer(pp.uniform, 0, u, sizeof u);
    const float hx = std::fabs(sp.vp[2]), hy = std::fabs(sp.vp[3]);
    const float left = std::clamp((sp.vp[0] - hx) * kx, 0.f, tw), top = std::clamp((sp.vp[1] - hy) * ky, 0.f, th);
    const float vw = std::min(2.f * hx * kx, tw - left), vh = std::min(2.f * hy * ky, th - top);
    if (vw < 1.f || vh < 1.f) return;
    pass.SetPipeline(pp.pipeline);
    pass.SetBindGroup(0, pp.bg);
    pass.SetVertexBuffer(0, ctx.vertexBuffer, sp.verts.offset, sp.verts.size);
    pass.SetViewport(left, top, vw, vh, 0.f, 1.f);
    pass.SetScissorRect(0, 0, u32(tw), u32(th));
    pass.Draw(6, sp.count);
}

// the scene of this pass is complete: advance the flakes once a frame, project them, push the draw
void snowPush(const char* why) {
    s_snowDone = true;
    if (aurora::gfx::is_offscreen()) return;
    const u64 now = SDL_GetTicksNS();
    if (s_snowFrame != s_frames) {
        s_snowFrame = s_frames;
        float root[3];
        if (!snowPlayerRoot(root)) return;
        memcpy(s_snowRoot, root, sizeof root);
        if (!s_snowLive) {
            s_snowLive = true;
            for (SnowFlake& f : s_flakes) snowRespawn(f, true);
            s_snowSimNs = now;
            s_snowRemainder = 0.0;
            logf("gfx", "snow: %u flakes around Snake at %.1f %.1f %.1f m", kSnowFlakes, root[0], root[1], root[2]);
        }
        s_snowRemainder += std::min(double(now - s_snowSimNs) * 1e-9, 0.1);
        s_snowSimNs = now;
        while (s_snowRemainder >= 1.0 / 120.0) {
            snowStep(1.f / 120.f);
            s_snowRemainder -= 1.0 / 120.0;
        }
    }
    if (!s_snowLive) return;
    // the world's own pass only: its 512-wide viewport, full or letterboxed height (not the smaller passes drawn to
    // textures before it: 252x220)
    if (std::fabs(s_snowVp[2]) != 256.f || std::fabs(s_snowVp[3]) < 112.f || std::fabs(s_snowVp[3]) > 224.f) return;
    static const u32 camAt = gameSym("CameraRecord");
    const u8* cam = physPtr(camAt & 0x03FFFFFF, 0x3B4);
    if (!cam || be32(cam + 0x398) != 512 || be32(cam + 0x39C) != 448) return;
    float v[16];
    for (int i = 0; i < 16; i++) {
        v[i] = beFloat(cam + 0x40 + 4 * i);
        if (!std::isfinite(v[i])) return;
    }
    const float P0 = s_snowProj[0], P1 = s_snowProj[1], P2 = s_snowProj[2], P3 = s_snowProj[3], P4 = s_snowProj[4],
                P5 = s_snowProj[5];
    const bool reversed = aurora::gfx::uses_reversed_z();
    static float inst[kSnowFlakes * 6];
    u32 n = 0;
    for (const SnowFlake& f : s_flakes) {
        const float x = f.x * kSnowScale, y = f.y * kSnowScale, z = f.z * kSnowScale;
        const float xv = v[0] * x + v[4] * y + v[8] * z + v[12];
        const float yv = v[1] * x + v[5] * y + v[9] * z + v[13];
        const float zv = v[2] * x + v[6] * y + v[10] * z + v[14];
        const float w = -zv;
        if (!(w > 1000.f)) continue;  // (behind the camera, or within a metre: a blot over the picture)
        const float xc = P0 * xv + P1 * zv, yc = P2 * yv + P3 * zv, zg = P4 * zv + P5;
        const float R = f.r * kSnowScale, rx = std::fabs(P0) * R, ry = std::fabs(P2) * R;
        if (rx > 0.02f * w) continue;  // (wider than 1% of the picture)
        if (xc - rx > w || xc + rx < -w || yc - ry > w || yc + ry < -w || zg > 0.f || zg < -w) continue;
        float* o = inst + 6 * n++;
        o[0] = xc, o[1] = yc, o[2] = reversed ? -zg : zg + w, o[3] = w, o[4] = rx, o[5] = ry;
    }
    if (!n) return;
    SnowPayload sp{};
    // (the heliport's one-picture holes) Aurora's FIFO worker records the game's draws on its own
    // thread and merges a draw into the one before it when their vertices lie end to end in the frame's vertex
    // buffer. push_custom_draw and resolve_pass drain the FIFO first; push_verts does not, so the flakes pushed from
    // this thread could land between two such draws while the worker was behind (heavy pictures: the camera turning)
    // and the merged draw read the flakes instead of the stage - stage parts gone for a picture, the sky behind them
    // (3 holes in 2 runs with snow, 0 in 2 with MGSTT_SNOW_OFF=1). Drained first, as the other two do.
    // MGSTT_SNOW_NODRAIN=1: as before.
    static const bool noDrain = envFlag("MGSTT_SNOW_NODRAIN");
    if (!noDrain) fifo::drain();
    sp.verts = aurora::gfx::push_verts(reinterpret_cast<const uint8_t*>(inst), size_t(n) * 24, 4);
    if (!sp.verts.size) return;
    sp.count = n;
    sp.reversedZ = reversed ? 1u : 0u;
    memcpy(sp.vp, s_snowVp, sizeof sp.vp);
    if (s_snowType == aurora::gfx::InvalidDrawType)
        s_snowType = aurora::gfx::register_draw_type({.label = "snow", .draw = snowDraw});
    if (aurora::gfx::push_custom_draw(s_snowType, &sp, sizeof sp) && s_snowDraws++ < 3)
        logf("gfx", "snow (%s): %u flakes drawn, pass %u, viewport %.0f %.0f scale %.0f %.0f in %.0fx%.0f", why, n,
             s_snowPass, s_snowVp[0], s_snowVp[1], s_snowVp[2], s_snowVp[3], s_snowVp[4], s_snowVp[5]);
}

// before each draw (not sent yet): the world's projection and viewport as they stand; the first 2D draw after the
// scene (as many perspective draws as the same pass of the last frame, give or take 2%) puts the snow in
void snowBeforeDraw() {
    static u64 checked = ~0ull;
    if (checked != s_frames) {
        checked = s_frames;
        // (the locker room) the heliport's area
        // has rooms under a roof: there the game draws no sky background. The snow only while the sky background was in
        // one of the last 8 pictures (outdoors), so it stops inside and comes back out. MGSTT_SNOW_INDOOR=1: as before.
        static const bool indoorToo = envFlag("MGSTT_SNOW_INDOOR");
        const bool outdoors = indoorToo || (s_skySeenFrame != ~0ull && s_frames - s_skySeenFrame <= 8);
        const bool on = settings::get().darkSky && gameInPlay() && !codecOpen() && nightArea() && outdoors;
        if (on != s_snowOn) {
            s_snowOn = on;
            if (!on) s_snowLive = false;
            logf("gfx", "snow: %s",
                 on                         ? "falling (the heliport's night)"
                 : !outdoors && nightArea() ? "stopped (indoors: no sky background)"
                                            : "stopped");
        }
    }
    // (the one-picture hole - sky and snow apart) MGSTT_SNOW_OFF=1: no snow
    static const bool snowOff = envFlag("MGSTT_SNOW_OFF");
    if (!s_snowOn || snowOff || !projectionKnown()) return;
    if (s_xfProj[6] == 0) {
        s_snowPassWorld++;
        for (int i = 0; i < 6; i++) s_snowProj[i] = asFloat(s_xfProj[i]);
        s_snowProj[1] -= s_projShiftX;  // (as sendProjection sent it)
        s_snowProj[3] -= s_projShiftY;
        memcpy(s_snowVp, s_vpSent, sizeof s_snowVp);
        return;
    }
    if (s_snowDone) return;
    const u32 prev = s_snowPrevWorld[s_snowPass & 3];
    if (s_snowPassWorld >= 20 && s_snowPassWorld + std::max(4u, prev / 50) >= prev) snowPush("2D");
}

// a display copy (the end of a pass): snow not in yet goes in before it
void snowAtCopy() {
    if (s_snowOn && !s_snowDone && s_snowPassWorld >= 20) snowPush("copy");
    s_snowPrevWorld[s_snowPass & 3] = s_snowPassWorld;
    s_snowPass++;
    s_snowPassWorld = 0;
    s_snowDone = false;
}

}  // namespace gx_impl
}  // namespace rt::gfx
