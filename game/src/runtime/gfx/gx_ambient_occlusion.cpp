// The GX bridge: screen-space ambient occlusion.
// --- light and shadows: screen-space ambient occlusion (setting shadows) ----------
// Dawn has no ray tracing (DX12/Vulkan RT), so this works
// from the picture's depth instead. When the 3D scene is complete (the first orthographic draw
// after at least 20 perspective ones: the HUD, subtitles, letterbox bars), the depth is
// snapshotted (Aurora resolve_pass, R32Float) and one full-screen draw multiplies the colour by
// how open each pixel is: 12 samples in a disc around it, in view space (positions from the scene's
// own projection: depth d = (A z + B) / z reversed, distance B / (A - d)), each counting how far it
// rises above the surface's plane (normal from the nearest neighbours), fading with distance from
// the pixel and, far off, with the scene's depth. Not drawn into offscreen passes.
#include "gx_bridge_internal.h"

namespace rt::gfx {
namespace gx_impl {

struct AoPayload {
    aurora::gfx::Range uni;
    u32 slot;
};
aurora::gfx::DrawTypeId s_aoType = aurora::gfx::InvalidDrawType;
bool s_aoDone = false;  // this frame
float s_worldProj[6] = {};  // the last perspective projection (p0..p5) of this frame
std::mutex s_aoMutex;
wgpu::TextureView s_aoViews[8];  // depth snapshots, by slot (the render worker reads them later)
u32 s_aoNext = 0;
u64 s_aoDraws = 0;

const char* const kAoShader = R"(
@group(0) @binding(0) var depthTex: texture_2d<f32>;
// a: A, B, p2, p3   b: width, height, radius, strength   c: fade start, fade end, bias, reversed z
// d: debug (1: distance bands, 2: the occlusion alone), viewport center y, scale y, center x (target pixels)
struct U { a: vec4<f32>, b: vec4<f32>, c: vec4<f32>, d: vec4<f32> };
@group(0) @binding(1) var<uniform> u: U;

@vertex
fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4<f32> {
    let xy = vec2<f32>(select(-1.0, 3.0, vi == 1u), select(-1.0, 3.0, vi == 2u));
    return vec4<f32>(xy, 0.0, 1.0);
}

fn depthAt(p: vec2<i32>) -> f32 {
    let q = clamp(p, vec2<i32>(0, 0), vec2<i32>(i32(u.b.x) - 1, i32(u.b.y) - 1));
    return textureLoad(depthTex, q, 0).r;
}
fn viewZ(d: f32) -> f32 {
    let dr = select(1.0 - d, d, u.c.w > 0.5);
    return u.a.y / (u.a.x - dr);
}
// a target pixel at distance z: in view space (y from the pass's viewport and projection, x with square pixels)
fn viewPos(px: vec2<f32>, z: f32) -> vec3<f32> {
    let ndcy = (px.y - u.d.y) / u.d.z;
    let k = z / (abs(u.d.z) * u.a.z);
    return vec3<f32>((px.x - u.d.w) * k, (ndcy + u.a.w) * z / u.a.z, z);
}

@fragment
fn fs_main(@builtin(position) fc: vec4<f32>) -> @location(0) vec4<f32> {
    let ip = vec2<i32>(fc.xy);
    let z = viewZ(depthAt(ip));
    if (u.d.x > 0.5 && u.d.x < 1.5) { return vec4<f32>(fract(z / 1000.0), fract(z / 10000.0), select(0.0, 1.0, z > 0.0), 1.0); }
    if (!(z > 0.0) || z >= u.c.y) { return vec4<f32>(1.0, 1.0, 1.0, 1.0); }
    let P = viewPos(fc.xy, z);
    let pr = viewPos(fc.xy + vec2<f32>(1.0, 0.0), viewZ(depthAt(ip + vec2<i32>(1, 0))));
    let pl = viewPos(fc.xy - vec2<f32>(1.0, 0.0), viewZ(depthAt(ip - vec2<i32>(1, 0))));
    let pd = viewPos(fc.xy + vec2<f32>(0.0, 1.0), viewZ(depthAt(ip + vec2<i32>(0, 1))));
    let pu = viewPos(fc.xy - vec2<f32>(0.0, 1.0), viewZ(depthAt(ip - vec2<i32>(0, 1))));
    let dx = select(P - pl, pr - P, abs(pr.z - P.z) < abs(P.z - pl.z));
    let dy = select(P - pu, pd - P, abs(pd.z - P.z) < abs(P.z - pu.z));
    var n = normalize(cross(dx, dy));
    if (dot(n, P) > 0.0) { n = -n; }
    let R = u.b.z;
    let rpx = min(R * u.a.z * abs(u.d.z) / z, 0.12 * u.b.y);
    if (rpx < 2.0) { return vec4<f32>(1.0, 1.0, 1.0, 1.0); }
    let noise = fract(52.9829189 * fract(dot(fc.xy, vec2<f32>(0.06711056, 0.00583715))));
    let ang0 = noise * 6.2831853;
    var occ = 0.0;
    for (var i = 0u; i < 12u; i = i + 1u) {
        let t = max((f32(i) + noise) / 12.0, 0.06);
        let a = ang0 + f32(i) * 2.39996323;
        let sp = fc.xy + vec2<f32>(cos(a), sin(a)) * (rpx * t);
        let S = viewPos(sp, viewZ(depthAt(vec2<i32>(sp))));
        let v = S - P;
        let vv = dot(v, v);
        let cosv = dot(v, n) * inverseSqrt(vv + 1e-4);
        let fall = clamp(1.0 - vv / (R * R), 0.0, 1.0);
        occ = occ + max(cosv - u.c.z, 0.0) * fall;
    }
    let ao = clamp(1.0 - u.b.w * occ / 12.0, 0.0, 1.0);
    let k = mix(1.0, ao, 1.0 - smoothstep(u.c.x, u.c.y, z));
    if (u.d.x > 1.5) { return vec4<f32>(k * 0.0 + k, k, k, 1.0); }
    return vec4<f32>(k, k, k, 1.0);
}
)";

void aoDraw(const aurora::gfx::DrawContext& ctx, const wgpu::RenderPassEncoder& pass, const void* payload, size_t size,
            void*) {
    if (size != sizeof(AoPayload)) return;
    AoPayload ap;
    memcpy(&ap, payload, sizeof ap);
    const auto& layout = ctx.layout;
    if (!layout.colorAttachmentCount || !ap.uni.size) return;
    wgpu::TextureView depth;
    {
        std::lock_guard lk(s_aoMutex);
        depth = s_aoViews[ap.slot % 8];
    }
    if (!depth) return;
    struct Pipe {
        wgpu::RenderPipeline pipeline;
        wgpu::BindGroupLayout bgl;
    };
    static std::unordered_map<u64, Pipe> pipes;
    Pipe& pp = pipes[layout.key];
    if (!pp.pipeline) {
        wgpu::ShaderSourceWGSL wgsl{};
        wgsl.code = kAoShader;
        const wgpu::ShaderModuleDescriptor md{.nextInChain = &wgsl, .label = "ambient occlusion"};
        const wgpu::ShaderModule module = ctx.device.CreateShaderModule(&md);
        const wgpu::BindGroupLayoutEntry entries[2] = {
            {.binding = 0,
             .visibility = wgpu::ShaderStage::Fragment,
             .texture = {.sampleType = wgpu::TextureSampleType::UnfilterableFloat,
                         .viewDimension = wgpu::TextureViewDimension::e2D}},
            {.binding = 1,
             .visibility = wgpu::ShaderStage::Fragment,
             .buffer = {.type = wgpu::BufferBindingType::Uniform, .minBindingSize = 64}},
        };
        const wgpu::BindGroupLayoutDescriptor bd{.label = "ambient occlusion", .entryCount = 2, .entries = entries};
        pp.bgl = ctx.device.CreateBindGroupLayout(&bd);
        const wgpu::PipelineLayoutDescriptor pld{
            .label = "ambient occlusion", .bindGroupLayoutCount = 1, .bindGroupLayouts = &pp.bgl};
        const wgpu::PipelineLayout pl = ctx.device.CreatePipelineLayout(&pld);
        // the colour times the shader's output; alpha kept
        const wgpu::BlendState blend{.color = {.operation = wgpu::BlendOperation::Add,
                                               .srcFactor = wgpu::BlendFactor::Zero,
                                               .dstFactor = wgpu::BlendFactor::Src},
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
        const wgpu::DepthStencilState ds{.format = layout.depthStencilFormat,
                                         .depthWriteEnabled = false,
                                         .depthCompare = wgpu::CompareFunction::Always};
        const wgpu::RenderPipelineDescriptor rd{
            .label = "ambient occlusion",
            .layout = pl,
            .vertex = {.module = module, .entryPoint = "vs_main"},
            .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
            .depthStencil = layout.depthStencilFormat != wgpu::TextureFormat::Undefined ? &ds : nullptr,
            .multisample = {.count = layout.sampleCount},
            .fragment = &fs,
        };
        pp.pipeline = ctx.device.CreateRenderPipeline(&rd);
    }
    const wgpu::BindGroupEntry bge[2] = {
        {.binding = 0, .textureView = depth},
        {.binding = 1, .buffer = ctx.uniformBuffer, .offset = ap.uni.offset, .size = 64}};
    const wgpu::BindGroupDescriptor bgd{
        .label = "ambient occlusion", .layout = pp.bgl, .entryCount = 2, .entries = bge};
    const wgpu::BindGroup bg = ctx.device.CreateBindGroup(&bgd);
    const u32 w = layout.colorAttachments[0].width, h = layout.colorAttachments[0].height;
    pass.SetPipeline(pp.pipeline);
    pass.SetBindGroup(0, bg);
    pass.SetViewport(0.f, 0.f, float(w), float(h), 0.f, 1.f);
    pass.SetScissorRect(0, 0, w, h);
    pass.Draw(3);
}

float envFloat(const char* name, float def) {
    const char* e = rt::envGet(name);
    return e && *e ? float(atof(e)) : def;
}

// The passes of a frame (the game draws its picture in two halves, each copied to the XFB): per
// pass, the perspective draws counted, the last frame's count as the mark the scene is complete at.
u32 s_aoPass = 0, s_aoPassWorld = 0;
u32 s_aoPrevWorld[4] = {};
float s_aoVp[6] = {};  // the viewport sent with the scene's draws (s_vpSent)

void aoFrameEnd() {
    s_aoPass = 0;
    s_aoPassWorld = 0;
    s_aoDone = false;
}

void aoApply(const char* why) {
    s_aoDone = true;
    const int level = settings::get().shadows;
    if (level <= 0 || s_aoPassWorld < 20 || aurora::gfx::is_offscreen()) return;
    const float p2 = s_worldProj[2], p3 = s_worldProj[3], A = s_worldProj[4], B = s_worldProj[5];
    if (!(p2 > 0.f) || !std::isfinite(A) || !std::isfinite(B) || B == 0.f || s_aoVp[3] == 0.f || !(s_aoVp[5] > 0.f))
        return;
    aurora::gfx::ResolvedTargets rt{};
    if (!aurora::gfx::resolve_pass({.color = false, .depth = true}, rt) || !rt.depth || !rt.width || !rt.height) return;
    const float w = float(rt.width), h = float(rt.height);
    const float kx = w / s_aoVp[4], ky = h / s_aoVp[5];  // target pixels per EFB pixel
    // (MGSTT_AO_RADIUS / _STRENGTH / _FADE / _BIAS / _DEBUG: tuning in tests; the game's units are millimetres)
    static const float radius = envFloat("MGSTT_AO_RADIUS", 550.f), fade = envFloat("MGSTT_AO_FADE", 30000.f),
                       bias = envFloat("MGSTT_AO_BIAS", 0.12f), strengthEnv = envFloat("MGSTT_AO_STRENGTH", 0.f),
                       debug = envFloat("MGSTT_AO_DEBUG", 0.f);
    const float strength = strengthEnv > 0.f ? strengthEnv : level >= 2 ? 2.4f : 1.4f;
    const float u[16] = {A,
                         B,
                         p2,
                         p3,
                         w,
                         h,
                         radius,
                         strength,
                         fade * 0.5f,
                         fade,
                         bias,
                         aurora::gfx::uses_reversed_z() ? 1.f : 0.f,
                         debug,
                         s_aoVp[1] * ky,
                         s_aoVp[3] * ky,
                         s_aoVp[0] * kx};
    AoPayload ap{};
    ap.uni = aurora::gfx::push_uniform(reinterpret_cast<const uint8_t*>(u), sizeof u);
    {
        std::lock_guard lk(s_aoMutex);
        ap.slot = s_aoNext++ % 8;
        s_aoViews[ap.slot] = rt.depth;
    }
    if (s_aoType == aurora::gfx::InvalidDrawType)
        s_aoType = aurora::gfx::register_draw_type({.label = "ambient occlusion", .draw = aoDraw});
    if (debug > 0.f && s_aoDraws % 60 == 0)
        logf(
            "gfx",
            "light and shadows (%s): pass %u, frame draw %u, %u perspective in the pass (last frame %u), viewport y %.0f "
            "scale %.0f, p2 %.3f p3 %.3f",
            why, s_aoPass, s_frameDraws, s_aoPassWorld, s_aoPrevWorld[s_aoPass & 3], s_aoVp[1], s_aoVp[3], p2, p3);
    if (aurora::gfx::push_custom_draw(s_aoType, &ap, sizeof ap) && s_aoDraws++ == 0)
        logf("gfx",
             "light and shadows: ambient occlusion over the scene (%ux%u, strength %.2f, radius %.0f, A %.5f B %.1f)",
             rt.width, rt.height, strength, radius, A, B);
}

// before each draw (not sent yet): the scene of this pass complete (as many perspective draws as
// the same pass of the last frame, give or take 2%, then a 2D one)? Then its shadows go in now.
void aoBeforeDraw() {
    if (settings::get().shadows <= 0 || !projectionKnown()) return;
    if (s_xfProj[6] == 0) {  // (a perspective draw: the scene's projection and viewport, as they stand)
        s_aoPassWorld++;
        for (int i = 0; i < 6; i++) s_worldProj[i] = asFloat(s_xfProj[i]);
        s_worldProj[3] -= s_projShiftY;  // (sendProjection: the remaining translation of the box offset)
        memcpy(s_aoVp, s_vpSent, sizeof s_aoVp);
        return;
    }
    if (s_aoDone) return;
    const u32 prev = s_aoPrevWorld[s_aoPass & 3];
    if (s_aoPassWorld >= 20 && s_aoPassWorld + std::max(4u, prev / 50) >= prev) aoApply("2D");
}

// a display copy of a picture (the end of a pass): shadows not in yet go in before it
void aoAtCopy() {
    if (!s_aoDone && settings::get().shadows > 0) aoApply("copy");
    s_aoPrevWorld[s_aoPass & 3] = s_aoPassWorld;
    s_aoPass++;
    s_aoPassWorld = 0;
    s_aoDone = false;
}

}  // namespace gx_impl
}  // namespace rt::gfx
