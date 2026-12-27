// The GX bridge: what the PlayStation game does to the whole picture of a cutscene made again (scene_remake.h).
//
// The Twin Snakes has no such effects of its own (its tint mixes a colour in, its monochrome is not one), so the port
// does them, with the PlayStation program's arithmetic: the picture without colour (each colour the mean of its three),
// a colour added to it or mixed half and half, and the last picture over this one, its middle wandering, for a trail.
// They go in when the 3D scene is complete, as the ambient occlusion does (gx_ambient_occlusion.cpp): before the
// captions, the fades and the bars, and before the game grabs the picture for its own blur. A cutscene's picture is
// drawn whole (not in two halves, as some screens are): the trail is for those. Nothing here runs unless a cutscene
// made again is playing.
#include "../cut_trim.h"
#include "../scene_remake.h"
#include "gx_bridge_internal.h"

namespace rt::gfx {
namespace gx_impl {
namespace {

constexpr u32 kSlots = 32;
struct Slot {  // what a draw reads later, on the render worker
    wgpu::TextureView now, last;
    wgpu::Texture from, to;  // (the picture as it left here, and where it is kept)
};
std::mutex s_mutex;
Slot s_slots[kSlots];
u32 s_nextSlot = 0;
struct Payload {
    aurora::gfx::Range uni;
    u32 slot = 0;
};
struct Kept {  // the last picture
    wgpu::Texture texture;
    wgpu::TextureView view;
    u32 w = 0, h = 0;
    wgpu::TextureFormat format = wgpu::TextureFormat::Undefined;
};
Kept s_kept;
u32 s_keptClock = 0;  // the scene's clock at it
bool s_keptGood = false;
float s_area[4] = {};  // where the picture is in the EFB (its pixels: left, top, width, height), as it was last copied

bool s_on = false;      // a cutscene made again with effects of this kind plays
bool s_done = false;    // this pass
u32 s_pass = 0;         // which of the picture's passes is being drawn
u32 s_world = 0;        // its perspective draws so far
u32 s_prevWorld[4] = {};
bool s_read = false;    // this picture's effects are known
bool s_any = false;
u32 s_clock = 0;
ScenePicture s_pic;
aurora::gfx::DrawTypeId s_type = aurora::gfx::InvalidDrawType;
aurora::gfx::EncoderTaskId s_keep = aurora::gfx::InvalidEncoderTask;

const char* const kShader = R"(
@group(0) @binding(0) var now: texture_2d<f32>;
@group(0) @binding(1) var last: texture_2d<f32>;
@group(0) @binding(2) var smp: sampler;
// what: without colour, how the tint mixes (-1: none), how much of the last picture, of this one
// size: the last picture's, over this one's (x, y), and how far its middle is (z, w; half pictures)
// area: the picture in the target's pixels (left, top, width, height)
struct U { what: vec4<f32>, colour: vec4<f32>, size: vec4<f32>, area: vec4<f32> };
@group(0) @binding(3) var<uniform> u: U;

@vertex
fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4<f32> {
    return vec4<f32>(select(-1.0, 3.0, vi == 1u), select(-1.0, 3.0, vi == 2u), 0.0, 1.0);
}
@fragment
fn fs_main(@builtin(position) fc: vec4<f32>) -> @location(0) vec4<f32> {
    var c = textureLoad(now, vec2<i32>(fc.xy), 0).rgb;
    if (u.what.x > 0.5) { c = vec3<f32>((c.r + c.g + c.b) / 3.0); }
    if (u.what.y > 2.5) { c = c + u.colour.rgb * 0.25; }
    else if (u.what.y > 1.5) { c = c - u.colour.rgb; }
    else if (u.what.y > 0.5) { c = c + u.colour.rgb; }
    else if (u.what.y > -0.5) { c = (c + u.colour.rgb) * 0.5; }
    c = clamp(c, vec3<f32>(0.0), vec3<f32>(1.0));
    if (u.what.w < 0.999 || u.what.z > 0.0) {
        let p = (fc.xy - u.area.xy) / u.area.zw * 2.0 - 1.0;
        let hat = max(1.0 - abs(p.x), 0.0) * max(1.0 - abs(p.y), 0.0);
        let q = (p / u.size.xy - u.size.zw * hat) * 0.5 + 0.5;
        if (all(abs(q - 0.5) <= vec2<f32>(0.5))) {
            let size = vec2<f32>(textureDimensions(last));
            let at = clamp(u.area.xy + q * u.area.zw, u.area.xy + 0.5, u.area.xy + u.area.zw - 0.5) / size;
            c = c * u.what.w + textureSampleLevel(last, smp, at, 0.0).rgb * u.what.z;
        }
    }
    return vec4<f32>(c, 1.0);
}
)";

void draw(const aurora::gfx::DrawContext& ctx, const wgpu::RenderPassEncoder& pass, const void* payload, size_t size, void*) {
    if (size != sizeof(Payload)) return;
    Payload p;
    memcpy(&p, payload, sizeof p);
    const auto& layout = ctx.layout;
    if (!layout.colorAttachmentCount || !p.uni.size) return;
    Slot s;
    {
        std::lock_guard lk(s_mutex);
        s = s_slots[p.slot % kSlots];
    }
    if (!s.now) return;
    struct Pipe {
        wgpu::RenderPipeline pipeline;
        wgpu::BindGroupLayout bgl;
    };
    static std::unordered_map<u64, Pipe> pipes;
    static wgpu::Sampler sampler;
    if (!sampler) {
        const wgpu::SamplerDescriptor sd{.label = "scene picture",
                                         .magFilter = wgpu::FilterMode::Linear,
                                         .minFilter = wgpu::FilterMode::Linear};
        sampler = ctx.device.CreateSampler(&sd);
    }
    Pipe& pp = pipes[layout.key];
    if (!pp.pipeline) {
        wgpu::ShaderSourceWGSL wgsl{};
        wgsl.code = kShader;
        const wgpu::ShaderModuleDescriptor md{.nextInChain = &wgsl, .label = "scene picture"};
        const wgpu::ShaderModule module = ctx.device.CreateShaderModule(&md);
        wgpu::BindGroupLayoutEntry entries[4]{};
        for (u32 i = 0; i < 4; i++) {
            entries[i].binding = i;
            entries[i].visibility = wgpu::ShaderStage::Fragment;
            if (i < 2)
                entries[i].texture = {.sampleType = wgpu::TextureSampleType::Float,
                                      .viewDimension = wgpu::TextureViewDimension::e2D};
            else if (i == 2) entries[i].sampler = {.type = wgpu::SamplerBindingType::Filtering};
            else entries[i].buffer = {.type = wgpu::BufferBindingType::Uniform, .minBindingSize = 64};
        }
        const wgpu::BindGroupLayoutDescriptor bd{.label = "scene picture", .entryCount = 4, .entries = entries};
        pp.bgl = ctx.device.CreateBindGroupLayout(&bd);
        const wgpu::PipelineLayoutDescriptor pld{
            .label = "scene picture", .bindGroupLayoutCount = 1, .bindGroupLayouts = &pp.bgl};
        const wgpu::PipelineLayout pl = ctx.device.CreatePipelineLayout(&pld);
        std::array<wgpu::ColorTargetState, aurora::gfx::MaxColorAttachments> targets{};
        for (u32 i = 0; i < layout.colorAttachmentCount; i++) {
            const bool scene = i == aurora::gfx::SceneColorAttachmentIndex;  // (its alpha kept: the game's)
            targets[i] = {.format = layout.colorAttachments[i].format,
                          .writeMask = scene ? wgpu::ColorWriteMask::Red | wgpu::ColorWriteMask::Green |
                                                   wgpu::ColorWriteMask::Blue
                                             : wgpu::ColorWriteMask::None};
        }
        const wgpu::FragmentState fs{.module = module,
                                     .entryPoint = "fs_main",
                                     .targetCount = layout.colorAttachmentCount,
                                     .targets = targets.data()};
        const wgpu::DepthStencilState ds{.format = layout.depthStencilFormat,
                                         .depthWriteEnabled = false,
                                         .depthCompare = wgpu::CompareFunction::Always};
        const wgpu::RenderPipelineDescriptor rd{
            .label = "scene picture",
            .layout = pl,
            .vertex = {.module = module, .entryPoint = "vs_main"},
            .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
            .depthStencil = layout.depthStencilFormat != wgpu::TextureFormat::Undefined ? &ds : nullptr,
            .multisample = {.count = layout.sampleCount},
            .fragment = &fs,
        };
        pp.pipeline = ctx.device.CreateRenderPipeline(&rd);
    }
    const wgpu::BindGroupEntry bge[4] = {
        {.binding = 0, .textureView = s.now},
        {.binding = 1, .textureView = s.last ? s.last : s.now},
        {.binding = 2, .sampler = sampler},
        {.binding = 3, .buffer = ctx.uniformBuffer, .offset = p.uni.offset, .size = 64}};
    const wgpu::BindGroupDescriptor bgd{.label = "scene picture", .layout = pp.bgl, .entryCount = 4, .entries = bge};
    const wgpu::BindGroup bg = ctx.device.CreateBindGroup(&bgd);
    const u32 w = layout.colorAttachments[0].width, h = layout.colorAttachments[0].height;
    pass.SetPipeline(pp.pipeline);
    pass.SetBindGroup(0, bg);
    pass.SetViewport(0.f, 0.f, float(w), float(h), 0.f, 1.f);
    pass.SetScissorRect(0, 0, w, h);
    pass.Draw(3);
}

// the picture as it left here, kept for the next one
void keep(const aurora::gfx::EncoderTaskContext&, const wgpu::CommandEncoder& cmd, const void* payload, size_t size, void*) {
    if (size != sizeof(Payload)) return;
    Payload p;
    memcpy(&p, payload, sizeof p);
    Slot s;
    {
        std::lock_guard lk(s_mutex);
        s = s_slots[p.slot % kSlots];
    }
    if (!s.from || !s.to) return;
    const wgpu::TexelCopyTextureInfo a{.texture = s.from}, b{.texture = s.to};
    const wgpu::Extent3D e{s.to.GetWidth(), s.to.GetHeight(), 1};
    cmd.CopyTextureToTexture(&a, &b, &e);
}

float pictureAspect() {
    const float a = settings::aspectValue(settings::get().aspect);
    if (a > 0.f) return std::min(a, settings::kMaxAspect);
    int w = 0, h = 0;
    if (SDL_Window* win = aurora_get_window()) SDL_GetWindowSizeInPixels(win, &w, &h);
    return w > 0 && h > 0 ? std::min(float(w) / float(h), settings::kMaxAspect) : 4.f / 3.f;
}

void apply() {
    s_done = true;
    if (aurora::gfx::is_offscreen()) return;
    if (!s_read) {  // (every pass of a picture at one moment: the clock follows the sound)
        s_read = true;
        u32 stream = 0;
        s_any = cutTrimNow(stream, s_clock) && sceneRemakePicture(stream, s_clock, s_pic);
    }
    if (!s_any || !(s_vpSent[4] > 0.f) || !(s_vpSent[5] > 0.f)) return;
    aurora::gfx::ResolvedTargets rt{};
    if (!aurora::gfx::resolve_pass({.color = true}, rt) || !rt.color || !rt.width || !rt.height) return;
    const float kx = float(rt.width) / s_vpSent[4], ky = float(rt.height) / s_vpSent[5];  // target pixels per EFB pixel
    const bool trail = s_pic.trail >= 0 && s_pass == 0 && s_area[2] > 0.f;
    float of = 0.f, now = 1.f, sx = 1.f, sy = 1.f, dx = 0.f, dy = 0.f;
    if (trail && s_keptGood && !s_pic.waits && s_kept.w == rt.width && s_kept.h == rt.height &&
        s_kept.format == rt.colorFormat) {
        // half of the last picture each thirtieth of a second (kind 3: a quarter of it, on top of the whole of this one),
        // for the time that went by since: the same trail at 60 pictures a second
        const float gone = s_clock > s_keptClock ? float(s_clock - s_keptClock) / 10.f : 0.f;
        of = std::pow(s_pic.trail == 3 ? .25f : .5f, gone);
        now = (1.f - of) * (s_pic.trail == 3 ? 4.f / 3.f : 1.f);
        const float px = s_pic.trail == 1 ? -8.f : s_pic.trail == 2 ? 8.f : 0.f;  // (of the PlayStation's 320 x 224)
        sx = 1.f + px / 160.f, sy = 1.f + px / 112.f;
        if (s_pic.sways) {
            const auto wave = [&](float n) { return std::sin(float(s_clock % 40960u) * n * (6.2831853f / 40960.f)); };
            dx = 2.f * (wave(41.f) + wave(30.f)) / 160.f * (4.f / 3.f) / pictureAspect();
            dy = 2.f * (wave(53.f) + wave(81.f)) / 112.f;
        }
    }
    const float u[16] = {s_pic.grey ? 1.f : 0.f, float(s_pic.tint), of, now,
                         s_pic.colour[0], s_pic.colour[1], s_pic.colour[2], 0.f,
                         sx, sy, dx, dy,
                         s_area[0] * kx, s_area[1] * ky, std::max(s_area[2], 1.f) * kx, std::max(s_area[3], 1.f) * ky};
    Payload p{};
    p.uni = aurora::gfx::push_uniform(reinterpret_cast<const uint8_t*>(u), sizeof u);
    {
        std::lock_guard lk(s_mutex);
        p.slot = s_nextSlot++ % kSlots;
        s_slots[p.slot] = {rt.color, of > 0.f ? s_kept.view : nullptr, {}, {}};
    }
    if (s_type == aurora::gfx::InvalidDrawType) {
        s_type = aurora::gfx::register_draw_type({.label = "scene picture", .draw = draw});
        s_keep = aurora::gfx::register_encoder_task_type({.label = "scene picture", .callback = keep});
    }
    const bool drawn = aurora::gfx::push_custom_draw(s_type, &p, sizeof p);
    if (static bool told = false; drawn && !told) {
        told = true;
        logf("scenes", "the PlayStation game's own picture over a cutscene (%ux%u)", rt.width, rt.height);
    }
    if (static const bool on = envFlag("MGSTT_SCENE_PICTURE_LOG"); on)
        logf("scenes",
             "picture at clock %u, pass %u: grey %d, tint %d (%.0f %.0f %.0f), trail %d%s: %.3f of the last, %.3f of this; %u "
             "perspective draws (the last picture %u)",
             s_clock, s_pass, int(s_pic.grey), s_pic.tint, s_pic.colour[0] * 255.f, s_pic.colour[1] * 255.f,
             s_pic.colour[2] * 255.f, s_pic.trail, s_pic.sways ? " swaying" : "", of, now, s_world, s_prevWorld[s_pass & 3]);
    if (!trail || !drawn) return;
    // the picture as it is now, for the next one
    aurora::gfx::ResolvedTargets left{};
    if (!aurora::gfx::resolve_pass({.color = true}, left) || !left.colorTexture) return;
    if (!s_kept.texture || s_kept.w != left.width || s_kept.h != left.height || s_kept.format != left.colorFormat) {
        const wgpu::TextureDescriptor td{.label = "scene picture",
                                         .usage = wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::TextureBinding,
                                         .dimension = wgpu::TextureDimension::e2D,
                                         .size = {left.width, left.height, 1},
                                         .format = left.colorFormat,
                                         .mipLevelCount = 1,
                                         .sampleCount = 1};
        s_kept.texture = aurora::gfx::device().CreateTexture(&td);
        s_kept.view = s_kept.texture.CreateView();
        s_kept.w = left.width, s_kept.h = left.height, s_kept.format = left.colorFormat;
    }
    Payload q{};
    {
        std::lock_guard lk(s_mutex);
        q.slot = s_nextSlot++ % kSlots;
        s_slots[q.slot] = {nullptr, nullptr, left.colorTexture, s_kept.texture};
    }
    s_keptGood = aurora::gfx::push_encoder_task(s_keep, &q, sizeof q);
    s_keptClock = s_clock;
}

// (as many perspective draws as the same pass of the last picture, give or take 2%)
bool complete() {
    const u32 prev = s_prevWorld[s_pass & 3];
    return s_world >= 20 && s_world + std::max(4u, prev / 50) >= prev;
}
}  // namespace

void pictureBeforeDraw() {
    if (!s_on || !projectionKnown()) return;
    if (s_xfProj[6] == 0) s_world++;
    else if (!s_done && complete()) apply();
}

void pictureBeforeGrab(u32 w, u32 h) {  // a texture copy: of the whole picture (the game's own blur), or a face's shadow
    if (s_on && !s_done && w >= 320 && h >= 224 && complete()) apply();
}

void pictureAtCopy(u32 left, u32 top, u32 w, u32 h, u32 line, u32 lines) {  // a copy to be shown: the end of a pass
    if (!s_on) return;
    if (!s_done && s_world >= 20) apply();
    const bool whole = line == 0 && h >= lines;
    const float area[4] = {float(left), float(top), float(w), float(h)};
    if (whole && s_pass == 0) memcpy(s_area, area, sizeof s_area);
    else s_area[2] = 0.f;
    s_prevWorld[s_pass & 3] = s_world;
    s_pass++;
    s_world = 0;
    s_done = false;
}

void pictureFrameEnd() {
    s_pass = 0, s_world = 0;
    s_done = s_read = false;
    u32 stream = 0, clock = 0;
    const bool on = cutTrimNow(stream, clock) && sceneRemakeHasPicture(stream);
    if (on != s_on) memset(s_prevWorld, 0, sizeof s_prevWorld), s_area[2] = 0.f;
    s_on = on;
    if (!on) s_any = false, s_kept = {};  // (the picture kept goes when the cutscene does)
    if (!s_any || s_pic.trail < 0) s_keptGood = false;  // (no trail in this one: the next starts anew)
}

}  // namespace gx_impl
}  // namespace rt::gfx
