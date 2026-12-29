// See world_figure.h. The limbs go to the shader flat, as they are seen: thick lines with round ends in units of half the
// picture's height, each end with its depth. A place of the picture belongs to the body where one of them covers it, and its
// depth there is that of the nearest that does: so his own arm before his chest hides nothing of him.
#include "world_figure.h"

#include "gfx/pass_draw.h"
#include "gx_bridge_internal.h"
#include "world_paint.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace rt::gfx {
namespace {
struct Figure {
    std::array<Limb, kMostLimbs> limbs;
    size_t count = 0;
    PaintColour colour{};
    u64 at = ~0ull;
} s_figure;
}  // namespace

void paintFigure(std::span<const Limb> limbs, const PaintColour& c) {
    s_figure.count = std::min(limbs.size(), kMostLimbs);
    std::copy_n(limbs.begin(), s_figure.count, s_figure.limbs.begin());
    s_figure.colour = c;
    s_figure.at = gx_impl::s_frames;
}

namespace gx_impl {
namespace {
constexpr float kBefore = 190;  // how much nearer than his middle his own skin and gear may be
constexpr float kNearest = 350;  // no outline with the camera on him

struct Uniform {
    float box[4];  // of the picture, -1 to 1
    float k[4];  // the picture's shape, a pixel, how many limbs, the window's across
    float colour[4], more[4];  // more: the window's down
    float limbs[kMostLimbs * 2][4];
};
struct Payload {
    aurora::gfx::Range uniform;
    float vp[6];
    u32 reversedZ;
};
aurora::gfx::DrawTypeId s_type = aurora::gfx::InvalidDrawType;

const char* const kShader = R"(
struct U { box: vec4<f32>, k: vec4<f32>, colour: vec4<f32>, more: vec4<f32>, limbs: array<vec4<f32>, 48> };
@group(0) @binding(0) var<uniform> u: U;
struct VOut { @builtin(position) pos: vec4<f32>, @location(0) at: vec2<f32> };
struct FOut { @location(0) colour: vec4<f32>, @builtin(frag_depth) depth: f32 };

@vertex
fn vs_main(@builtin(vertex_index) i: u32) -> VOut {
    let c = vec2<f32>(f32(array<u32, 6>(0u, 1u, 1u, 0u, 1u, 0u)[i]), f32(array<u32, 6>(0u, 0u, 1u, 0u, 1u, 1u)[i]));
    let p = mix(u.box.xy, u.box.zw, c);
    var o: VOut;
    o.pos = vec4<f32>(p.x * u.k.w, p.y * u.more.x, 0.5, 1.0);
    o.at = vec2<f32>(p.x * u.k.x, p.y);
    return o;
}

@fragment
fn fs_main(i: VOut) -> FOut {
    let px = u.k.y;
    var d = 1e6;
    var near = u.more.y;  // the farthest there is
    var closest = 1e6;
    var depth = u.more.y;
    for (var n = 0u; n < u32(u.k.z); n = n + 1u) {
        let a = u.limbs[2u * n];
        let b = u.limbs[2u * n + 1u];
        let w = b.xy - a.xy;
        let h = clamp(dot(i.at - a.xy, w) / max(dot(w, w), 1e-8), 0.0, 1.0);
        let r = mix(abs(a.z), abs(b.z), h);
        let own = length(i.at - a.xy - w * h) - r;
        let z = mix(a.w, b.w, h);
        if (own < 0.55 * r + 2.0 * px) {  // (his clothes and gear reach a little past it)
            if (u.more.z * (z - near) > 0.0) { near = z; }
        }
        if (own < closest) {
            closest = own;
            depth = z;
        }
        if (a.z > 0.0) {
            let soft = 0.35 * r;
            let q = clamp(0.5 + 0.5 * (d - own) / max(soft, 1e-5), 0.0, 1.0);
            d = select(mix(d, own, q) - soft * q * (1.0 - q), own, d > 1e5);
        }
    }
    if (d > 2.0 * px) { discard; }
    if (u.more.z * (near - depth) > 0.0) { depth = near; }
    let line = 1.0 - smoothstep(0.9 * px, 2.2 * px, abs(d + 0.6 * px));
    let inside = 1.0 - smoothstep(-px, 0.0, d);
    var o: FOut;
    o.colour = u.colour * max(line, 0.16 * inside);
    o.depth = clamp(depth, 0.0, 1.0);
    return o;
}
)";

void draw(const aurora::gfx::DrawContext& ctx, const wgpu::RenderPassEncoder& pass, const void* payload, size_t size,
          void*) {
    if (size != sizeof(Payload)) return;
    Payload p;
    memcpy(&p, payload, sizeof p);
    if (!ctx.layout.colorAttachmentCount || !p.uniform.size ||
        ctx.layout.depthStencilFormat == wgpu::TextureFormat::Undefined)
        return;
    static std::unordered_map<u64, PassPipe> pipes;
    PassPipe& pp = pipes[ctx.layout.key];
    if (!pp.pipeline) {
        const wgpu::BindGroupLayoutEntry entries[] = {
            uniformEntry(0, wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment, sizeof(Uniform))};
        // (behind what is there: the other way round than everything else)
        pp = makePassPipe(ctx, {.label = "world figure",
                                .shader = kShader,
                                .entries = entries,
                                .blend = &kBlendPremultiplied,
                                .depth = p.reversedZ ? wgpu::CompareFunction::Less : wgpu::CompareFunction::Greater});
    }
    PassView view;
    if (!passView(ctx, p.vp, view)) return;
    const wgpu::BindGroupEntry bge[] = {
        {.binding = 0, .buffer = ctx.uniformBuffer, .offset = p.uniform.offset, .size = sizeof(Uniform)}};
    pass.SetPipeline(pp.pipeline);
    pass.SetBindGroup(0, passGroup(ctx, "world figure", pp.bgl, bge));
    pass.SetViewport(view.left, view.top, view.width, view.height, 0.f, 1.f);
    pass.SetScissorRect(0, 0, ctx.layout.colorAttachments[0].width, ctx.layout.colorAttachments[0].height);
    pass.Draw(6);
}
}  // namespace

bool figureFresh() { return s_figure.count && s_figure.at != ~0ull && s_frames - s_figure.at <= 6; }

void figurePush(const FigureView& w) {
    const float *v = w.view, *p = w.proj;
    if (!figureFresh() || !p[0] || !p[2]) return;
    Uniform u{};
    const float shape = std::fabs(p[2] / p[0]);
    float lo[2] = {1, 1}, hi[2] = {-1, -1};
    size_t n = 0;
    for (size_t l = 0; l < s_figure.count; l++) {
        const Limb& limb = s_figure.limbs[l];
        for (int e = 0; e < 2; e++) {
            const float* at = e ? limb.b : limb.a;
            const float x = v[0] * at[0] + v[4] * at[1] + v[8] * at[2] + v[12],
                        y = v[1] * at[0] + v[5] * at[1] + v[9] * at[2] + v[13],
                        z = v[2] * at[0] + v[6] * at[1] + v[10] * at[2] + v[14];
            if (!(z < -kNearest - kBefore)) return;
            const float nx = (p[0] * x + p[1] * z) / -z, ny = (p[2] * y + p[3] * z) / -z,
                        r = (e ? limb.rb : limb.ra) * std::fabs(p[2]) / -z, zn = z + kBefore,
                        deep = (p[4] * zn + p[5]) / -zn;
            float* to = u.limbs[2 * n + size_t(e)];
            to[0] = nx * shape, to[1] = ny, to[2] = limb.carried ? -r : r, to[3] = w.reversedZ ? -deep : deep + 1;
            if (limb.carried) continue;
            lo[0] = std::min(lo[0], nx - 1.3f * r / shape), hi[0] = std::max(hi[0], nx + 1.3f * r / shape);
            lo[1] = std::min(lo[1], ny - 1.3f * r), hi[1] = std::max(hi[1], ny + 1.3f * r);
        }
        n++;
    }
    for (int i = 0; i < 2; i++) lo[i] = std::max(lo[i], -1.f), hi[i] = std::min(hi[i], 1.f);
    if (!n || lo[0] >= hi[0] || lo[1] >= hi[1]) return;
    const auto target = aurora::gfx::get_render_target_size();
    const PaintColour& c = s_figure.colour;
    u.box[0] = lo[0], u.box[1] = lo[1], u.box[2] = hi[0], u.box[3] = hi[1];
    u.k[0] = shape, u.k[1] = 2.f / float(std::max(240u, target.y)), u.k[2] = float(n), u.k[3] = w.scale[0];
    u.colour[0] = c.r * c.a, u.colour[1] = c.g * c.a, u.colour[2] = c.b * c.a, u.colour[3] = c.a * (1 - c.light);
    // the farthest there is, and which way is nearer
    u.more[0] = w.scale[1], u.more[1] = w.reversedZ ? 0.f : 1.f, u.more[2] = w.reversedZ ? 1.f : -1.f;
    Payload pay{};
    pay.uniform = aurora::gfx::push_uniform(reinterpret_cast<const uint8_t*>(&u), sizeof u);
    if (!pay.uniform.size) return;
    memcpy(pay.vp, w.viewport, sizeof pay.vp);
    pay.reversedZ = w.reversedZ;
    if (s_type == aurora::gfx::InvalidDrawType)
        s_type = aurora::gfx::register_draw_type({.label = "world figure", .draw = draw});
    aurora::gfx::push_custom_draw(s_type, &pay, sizeof pay);
}
}  // namespace gx_impl
}  // namespace rt::gfx
