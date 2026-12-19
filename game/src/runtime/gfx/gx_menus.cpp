// The GX bridge: menu sprites, title labels and full-frame cards.
// --- mirrored menu sprites ------------------------------------------------------------------
// A menu picture drawn as three orthographic CMPR sprites: an upper and a lower wing (560x160,
// rotated by their position matrices) and then a fuselage (224x256), right of the menu with
// both wings reaching left. In widescreen the picture goes
// on right of the fuselage, where the other two wings belong: each wing is drawn again,
// mirrored about the fuselage's center line (projection x scale negated, culling swapped for
// the flipped winding), so it moves and turns with the original. The fuselage comes after
// the wings, so the axis is the wing's center plus the offset to the fuselage measured before
// (the sprites move together).
#include "gx_bridge_internal.h"

namespace rt::gfx {
namespace gx_impl {

bool s_wingSeen = false;  // this frame
float s_wingCenter = 0.f;
bool s_wingOffsetKnown = false;
float s_wingOffset = 0.f;  // fuselage center - wing center (NDC)

// The draw's extent in (4:3) NDC: its positions through the current position matrix and projection.
// Plain formats only: no per-vertex matrix index.
bool drawExtent(const u8* p, u32 len, float& minX, float& maxX, float* minY, float* maxY, bool ownMatrix) {
    const u32 fmt = p[0] & 7, count = be16(p + 1);
    // (ownMatrix, the Options screen's rows) vertices with their own position matrix (PNMTXIDX):
    // each one's first byte picks it
    const bool pnmtx = (s_vcdLo & 1) != 0;
    if (!count || !projectionKnown() || (pnmtx && !ownMatrix) || (len - 3) % count) return false;
    const u32 vs = (len - 3) / count;
    const u32 A = s_vatA[fmt];
    const u32 posType = (s_vcdLo >> 9) & 3, compType = (A >> 1) & 7, comps = (A & 1) ? 3 : 2;
    const u32 cs = compSize(compType);
    if (!posType || !cs) return false;
    const float scale = 1.f / float(1u << ((A >> 4) & 0x1F));
    const u32 off = u32(__builtin_popcount((s_vcdLo >> 1) & 0xFF)) + (pnmtx ? 1u : 0u);  // matrix indices
    if (off + (posType == 1 ? comps * cs : posType - 1) > vs) return false;
    const float* m = &s_xfMtx[(s_cpMtxA & 0x3F) * 4];
    const float p0 = asFloat(s_xfProj[0]), p1 = asFloat(s_xfProj[1]);
    minX = 1e30f;
    maxX = -1e30f;
    const bool vertical = minY && maxY;
    if (vertical) *minY = 1e30f, *maxY = -1e30f;
    for (u32 i = 0; i < count; i++) {
        const u8* d = p + 3 + i * vs + off;
        if (pnmtx) {
            const u32 mi = p[3 + i * vs] & 0x3Fu;
            if (mi > 61) return false;  // (s_xfMtx holds 64 rows: a matrix is 3)
            m = &s_xfMtx[mi * 4];
        }
        if (posType >= 2) {
            const u32 idx = posType == 2 ? d[0] : be16(d);
            d = physPtr(s_arrays[0].base + idx * s_arrays[0].stride, comps * cs);
            if (!d) return false;
        }
        float v[3] = {0.f, 0.f, 0.f};
        for (u32 c = 0; c < comps; c++) {
            const u8* q = d + c * cs;
            switch (compType) {
            case 0: v[c] = float(q[0]) * scale; break;
            case 1: v[c] = float(s8(q[0])) * scale; break;
            case 2: v[c] = float(be16(q)) * scale; break;
            case 3: v[c] = float(s16(be16(q))) * scale; break;
            default: v[c] = asFloat(be32(q)); break;
            }
        }
        const float ex = m[0] * v[0] + m[1] * v[1] + m[2] * v[2] + m[3];
        float x;
        float w = 1.f;
        if (s_xfProj[6]) {
            x = p0 * ex + p1;
        } else {
            const float ez = m[8] * v[0] + m[9] * v[1] + m[10] * v[2] + m[11];
            if (ez >= 0.f) return false;
            w = -ez;
            x = (p0 * ex + p1 * ez) / w;
        }
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
        if (vertical) {
            const float ey = m[4] * v[0] + m[5] * v[1] + m[6] * v[2] + m[7];
            const float y = (asFloat(s_xfProj[2]) * ey + (s_xfProj[6] ? 1.f : -w) * asFloat(s_xfProj[3])) / w;
            *minY = std::min(*minY, y);
            *maxY = std::max(*maxY, y);
        }
    }
    return true;
}

// Match the same lower-screen caption quad as the PAL layout, including scripted dialogue during play.
bool nativeCaption(const u8* p, u32 len) {
    const u32 order = s_bp[0x28];
    if (!(order & 0x40) || !projectionKnown() || !s_xfProj[6] || (s_bp[0x40] & 0x10)) return false;
    const u32 base = texRegBase(order & 7);
    if ((s_bp[base + 0x08] & 0xffffff) != (503u | (79u << 10))) return false;
    float left, right, bottom, top;
    if (!drawExtent(p, len, left, right, &bottom, &top)) return false;
    const float ox = asFloat(s_xfVp[3]) - 342.f, oy = asFloat(s_xfVp[4]) - 342.f;
    const float sx = asFloat(s_xfVp[0]), sy = asFloat(s_xfVp[1]);
    const float x = ox + sx * left, y = oy + sy * top;
    const float w = sx * (right - left), h = -sy * (top - bottom);
    if (!(y >= 320.f && y + h <= 449.f && h > 0.f && h <= 82.f && w > 0.f && w <= 513.f)) return false;
    // This game's five caption passes use TEXC * C0 and TEXA * A0. The four
    // black offsets are replaced by the single PAL shadow; the foreground carries the fade.
    if (s_bp[0xc0] != 0x08f82f || s_bp[0xc1] != 0x08f0f0 || (s_bp[0] & 0x3c00)) return false;
    const auto channel = [](u32 value) { return (value & 0x400) ? 0u : std::min(value & 0x7ff, 255u); };
    const u32 light = channel(s_captionColourRA) + channel(s_captionColourBG) + channel(s_captionColourBG >> 12);
    if (light < 96u) return true;
    const u8* data = physPtr((s_bp[base + 0x14] & 0x1fffff) << 5, textureBytes(0, 504, 80, 1));
    return data && subtitlesSubmit(data, x, y, w, h, u8(channel(s_captionColourRA >> 12)));
}

void openingCardTrace(const u8* p, u32 len) {
    static const bool trace = envFlag("MGSTT_CAPTION_LAYOUT_TRACE");
    if (!trace || !projectionKnown() || !s_xfProj[6] || !(s_bp[0x28] & 0x40)) return;
    const u32 base = texRegBase(s_bp[0x28] & 7);
    const u32 im = s_bp[base + 8], w = (im & 0x3ff) + 1, h = ((im >> 10) & 0x3ff) + 1, fmt = (im >> 20) & 0xf;
    if (!(fmt == 3 && ((h == 46 && (w == 392 || w == 350)) || (h == 45 && w == 650) ||
                       (h >= 78 && h <= 130 && w >= 224 && w <= 556))))
        return;
    static std::unordered_set<u32> seen;
    if (seen.contains(im)) return;
    float left, right, bottom, top;
    if (!drawExtent(p, len, left, right, &bottom, &top)) return;
    seen.insert(im);
    const float sx = asFloat(s_xfVp[0]), sy = asFloat(s_xfVp[1]);
    const float ox = asFloat(s_xfVp[3]) - 342.f, oy = asFloat(s_xfVp[4]) - 342.f;
    logf("gfx", "opening card %ux%u: xywh=%.3f %.3f %.3f %.3f vp=%.3f %.3f %.3f %.3f tev=%06x/%06x", w, h,
         ox + sx * left, oy + sy * top, sx * (right - left), -sy * (top - bottom), ox, oy, sx, sy, s_bp[0xc0],
         s_bp[0xc1]);
}

// Experimental: restore the original guest quad dimensions for exact PAL HD credit textures.
// The original left/top anchor is retained. Visual parity must be checked against PAL reference.
bool openingCardProjection(const u8* p, u32 len, OrthoAdjustment& a) {
    const auto& st = settings::get();
    if (st.language != "pt-br" || !projectionKnown() || !s_xfProj[6] || !(s_bp[0x28] & 0x40)) return false;
    const u32 count = be16(p + 1);
    if (count != 3 && count != 4 && count != 6) return false;
    const u32 base = texRegBase(s_bp[0x28] & 7);
    const u32 im = s_bp[base + 8], w = (im & 0x3ff) + 1, h = ((im >> 10) & 0x3ff) + 1;
    if (((im >> 20) & 15) != 3) return false;
    struct Card {
        u32 w, h;
        u64 hash;
        u32 nativeW, nativeH;
    };
    static constexpr Card cards[] = {
        {392, 46, 0x8c7010c6b108ba69ull, 177, 17},  {350, 46, 0x5ed6983bdab45144ull, 159, 17},
        {650, 45, 0xaef5c920dd3cc91eull, 335, 17},  {464, 84, 0xf0207b47255a9c85ull, 195, 38},
        {528, 78, 0x85f220362117fbf0ull, 187, 35},  {556, 84, 0x958266350a21e938ull, 187, 38},
        {469, 84, 0x17c85b21d3fd392full, 203, 38},  {528, 124, 0xa5d5181cc5d7f1e3ull, 210, 58},
        {332, 130, 0x68e035322598d716ull, 162, 61}, {375, 78, 0x1fa7b56d6762bd7cull, 143, 35},
        {266, 78, 0x09ebcb96115a3cfeull, 119, 35},  {312, 84, 0x77f1a54021e32a5full, 152, 38},
        {224, 84, 0x727969767686ee76ull, 108, 38},  {422, 78, 0x895b576ab438b3a8ull, 207, 35},
        {232, 78, 0x557c84daaf51c708ull, 112, 35},  {248, 78, 0x0877bc6fd04d30f0ull, 120, 35},
        {268, 78, 0x6691113b54986150ull, 129, 35},  {260, 118, 0xbe1e08347b75365full, 126, 55},
        {258, 124, 0x363eded9dbe5c027ull, 125, 58}, {362, 118, 0x4461cbe83c397293ull, 177, 55},
        {244, 78, 0x98bfd8dcca8d1f83ull, 118, 35},  {466, 78, 0x96e5fd19cdbde788ull, 229, 35},
        {456, 124, 0x9956f9d50c7d2736ull, 213, 58}, {419, 78, 0x8d94ccb7ed23ba82ull, 165, 35},
    };
    const auto sizeMatch =
        std::find_if(std::begin(cards), std::end(cards), [=](const Card& c) { return c.w == w && c.h == h; });
    if (sizeMatch == std::end(cards)) return false;
    const auto bytes = textureBytes(3, w, h, 1);
    const u8* data = physPtr((s_bp[base + 0x14] & 0x1fffff) << 5, bytes);
    if (!data) return false;
    const auto hash = XXH64(data, bytes, 0);
    const auto card = std::find_if(std::begin(cards), std::end(cards),
                                   [=](const Card& c) { return c.w == w && c.h == h && c.hash == hash; });
    if (card == std::end(cards)) return false;
    float left, right, bottom, top;
    if (!drawExtent(p, len, left, right, &bottom, &top) || !(right > left && top > bottom)) return false;
    // The card's texture remains bound after rendering the card: the
    // pre-intro's fade quad (C0 black, alpha 254) and its backdrop quads, full-screen 0..0x2000 x 0..0x1C00, were shrunk
    // like the card (x0.45 x0.37) - a black rectangle at the top left for ~2 s at take 1's start, the rest uncovered.
    // A full-screen quad is never the card. MGSTT_CARD_FULL_KEEP=1: as before.
    static const bool fullKeep = envFlag("MGSTT_CARD_FULL_KEEP");
    if (!fullKeep && left <= -0.99f && right >= 0.99f && bottom <= -0.99f && top >= 0.99f) {
        static bool said = false;
        if (!said) {
            said = true;
            logf("gfx", "pre-intro card: a full-screen quad with the card bound left at full size");
        }
        return false;
    }
    a.scaleX = float(card->nativeW) / float(w);
    a.scaleY = float(card->nativeH) / float(h);
    a.shiftX = left * (1.f - a.scaleX);
    a.shiftY = top * (1.f - a.scaleY);
    static std::unordered_set<u64> logged;
    if (envFlag("MGSTT_CAPTION_LAYOUT_TRACE") && logged.insert(hash).second)
        logf("gfx", "PAL card %ux%u -> %ux%u", w, h, card->nativeW, card->nativeH);
    return true;
}

// The host page replaces the Options labels and lines. The title's large background textures
// and the animation continue rendering while the native Options actor remains active underneath.
bool nativeOptionsLayer() {
    if (!menuCoversNativeOptions() || !gameInTitle() || !projectionKnown() || s_xfProj[6] == 0) return false;
    const u32 order = s_bp[0x28];
    static const bool trace = envFlag("MGSTT_NATIVE_OPT_TRACE");
    if (trace) {  // each new kind of draw under the panel
        static std::unordered_set<u64> seen;
        const u32 im = (order & 0x40) ? s_bp[texRegBase(order & 7) + 0x08] : 0;
        const u64 key = (u64(im & 0xFFFFFF) << 32) | (u64(s_bp[0] & 0x3C00) << 8) | (order & 0x40) | (s_bp[0x40] & 1);
        if (seen.size() < 200 && seen.insert(key).second)
            logf("options", "under the panel: tex %ux%u fmt %u stages %u zmode %06X blend %06X", (im & 0x3FF) + 1,
                 ((im >> 10) & 0x3FF) + 1, (im >> 20) & 0xF, ((s_bp[0] >> 10) & 0xF) + 1, s_bp[0x40] & 0xFFFFFF,
                 s_bp[0x41] & 0xFFFFFF);
    }
    if (!(order & 0x40)) return (s_bp[0x40] & 1) == 0;
    {
        // a label, the highlighted one too (a second TEV
        // stage for its glow, which the check below took for the background's pass): C4/C8, at most 32 texels high
        const u32 im = s_bp[texRegBase(order & 7) + 0x08], f = (im >> 20) & 0xF;
        if ((f == 8 || f == 9) && ((im >> 10) & 0x3FF) + 1 <= 32 && (im & 0x3FF) + 1 <= 576) return true;
    }
    if (s_bp[0] & 0x3C00) return false;  // the animated background's multistage colour pass
    const u32 image = s_bp[texRegBase(order & 7) + 0x08];
    const u32 width = (image & 0x3FF) + 1, height = ((image >> 10) & 0x3FF) + 1;
    if (width <= 576 && height <= 96) return true;
    // The Options help draws from a 768-square I4 atlas. Distinguish it from the
    // full-frame compositing pass, which uses another depth and blend mode.
    return width == 768 && height == 768 && ((image >> 20) & 0xF) == 0 && s_bp[0x40] == 0x0F && s_bp[0x41] == 0x4AD;
}

// the
// main menu's last native row (SPECIAL / EXTRAS, any language): a 14-texel-high C8 label in the title whose quad is
// that row (x from about -0.93, top about 0.443 in 4:3 NDC). SAIR (menu.cpp drawTitleExit) shows only while this
// row is drawn, and with its alpha (the game fades the labels through their vertex colours).
// MGSTT_TITLE_FADE_TRACE=1: every change of that row's draw state in the log.
std::atomic<u32> s_extrasVi{0}, s_extrasAlpha{255};
std::atomic<u64> s_extrasFrame{0};  // the host frame + 1 the row was last drawn in
std::atomic<float> s_extrasOffsetX{0.f}, s_extrasOffsetY{0.f};
std::atomic<u32> s_extrasFrameAlpha{0};  // its brightest alpha in that frame
u32 drawVertexAlpha(const u8* p, u32 len) {  // the brightest colour-0 alpha of a draw's vertices; 255: none
    const u32 fmt = p[0] & 7, count = be16(p + 1);
    if (!count || (len - 3) % count) return 255;
    const u32 vs = (len - 3) / count, lo = s_vcdLo, A = s_vatA[fmt];
    u32 off = 0;
    for (int i = 0; i < 9; i++)
        if (lo & (1u << i)) off += 1;
    const u32 posType = (lo >> 9) & 3, comps = (A & 1) ? 3 : 2, cs = compSize((A >> 1) & 7);
    off += posType == 1 ? comps * cs : posType == 2 ? 1 : posType == 3 ? 2 : 0;
    if ((lo >> 11) & 3) return 255;  // (normals: not a label)
    const u32 colType = (lo >> 13) & 3, colFmt = (A >> 14) & 7;
    if (!colType) return 255;
    u32 maxA = 0;
    for (u32 i = 0; i < count; i++) {
        const u8* d = p + 3 + i * vs + off;
        if (colType >= 2) {
            const u32 idx = colType == 2 ? d[0] : be16(d);
            d = physPtr(s_arrays[2].base + idx * s_arrays[2].stride, 4);
            if (!d) return 255;
        }
        u32 a = 255;
        if (colFmt == 3) a = (d[1] & 0xF) * 17;
        else if (colFmt == 4) a = ((((u32(d[0]) << 16) | (u32(d[1]) << 8) | d[2]) & 0x3F) * 255) / 63;
        else if (colFmt == 5) a = d[3];
        maxA = std::max(maxA, a);
    }
    return maxA;
}
// SAIR in the game's own picture: a custom Aurora draw pushed in the stream where the EXTRAS label is drawn, so
// it is in exactly the pictures EXTRAS is in, with its alpha - no overlay latency (the PT-BR take: the ImGui SAIR led
// the rows by 2 pictures). The quad comes in fractions of the picture (menu.cpp titleExitQuad), the art as RGBA.
struct ExitPayload {
    const std::vector<unsigned char>* pixels;  // (menu.cpp keeps it for good, one per language)
    int w, h;
    float quad[4], uv[4], alpha;
};
aurora::gfx::DrawTypeId s_exitType = aurora::gfx::InvalidDrawType;
const char* const kExitShader = R"(
@group(0) @binding(0) var art: texture_2d<f32>;
@group(0) @binding(1) var samp: sampler;
struct U { quad: vec4<f32>, uv: vec4<f32>, a: vec4<f32> };
@group(0) @binding(2) var<uniform> u: U;
struct VOut { @builtin(position) pos: vec4<f32>, @location(0) t: vec2<f32> };
@vertex
fn vs_main(@builtin(vertex_index) vi: u32) -> VOut {
    let c = vi % 6u;
    let fu = select(0.0, 1.0, c == 1u || c == 4u || c == 5u);
    let fv = select(0.0, 1.0, c == 2u || c == 3u || c == 5u);
    let x = mix(u.quad.x, u.quad.z, fu);
    let y = mix(u.quad.y, u.quad.w, fv);
    var o: VOut;
    o.pos = vec4<f32>(x * 2.0 - 1.0, 1.0 - y * 2.0, 0.0, 1.0);
    o.t = vec2<f32>(mix(u.uv.x, u.uv.z, fu), mix(u.uv.y, u.uv.w, fv));
    return o;
}
@fragment
fn fs_main(i: VOut) -> @location(0) vec4<f32> {
    let c = textureSampleLevel(art, samp, i.t, 0.0);
    return vec4<f32>(c.rgb, c.a * u.a.x);
}
)";
void exitDraw(const aurora::gfx::DrawContext& ctx, const wgpu::RenderPassEncoder& pass, const void* payload,
              size_t size, void*) {
    if (size != sizeof(ExitPayload)) return;
    ExitPayload ep;
    memcpy(&ep, payload, sizeof ep);
    const auto& layout = ctx.layout;
    if (!layout.colorAttachmentCount || !ep.pixels || ep.w <= 0 || ep.h <= 0) return;
    struct Art {
        wgpu::TextureView view;
    };
    static std::unordered_map<const void*, Art> arts;  // (render worker thread only)
    static wgpu::Sampler sampler;
    Art& art = arts[ep.pixels];
    if (!art.view) {
        const wgpu::TextureDescriptor td{.label = "title exit",
                                         .usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst,
                                         .size = {u32(ep.w), u32(ep.h), 1},
                                         .format = wgpu::TextureFormat::RGBA8Unorm};
        const wgpu::Texture tex = ctx.device.CreateTexture(&td);
        const wgpu::TexelCopyTextureInfo dst{.texture = tex};
        const wgpu::TexelCopyBufferLayout dl{.bytesPerRow = u32(ep.w) * 4, .rowsPerImage = u32(ep.h)};
        const wgpu::Extent3D ext{u32(ep.w), u32(ep.h), 1};
        ctx.queue.WriteTexture(&dst, ep.pixels->data(), ep.pixels->size(), &dl, &ext);
        art.view = tex.CreateView();
        if (!sampler) {
            const wgpu::SamplerDescriptor sd{.label = "title exit",
                                             .addressModeU = wgpu::AddressMode::ClampToEdge,
                                             .addressModeV = wgpu::AddressMode::ClampToEdge,
                                             .magFilter = wgpu::FilterMode::Linear,
                                             .minFilter = wgpu::FilterMode::Linear};
            sampler = ctx.device.CreateSampler(&sd);
        }
    }
    struct Pipe {
        wgpu::RenderPipeline pipeline;
        wgpu::BindGroupLayout bgl;
    };
    static std::unordered_map<u64, Pipe> pipes;
    Pipe& pp = pipes[layout.key];
    if (!pp.pipeline) {
        wgpu::ShaderSourceWGSL wgsl{};
        wgsl.code = kExitShader;
        const wgpu::ShaderModuleDescriptor md{.nextInChain = &wgsl, .label = "title exit"};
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
             .buffer = {.type = wgpu::BufferBindingType::Uniform, .minBindingSize = 48}},
        };
        const wgpu::BindGroupLayoutDescriptor bd{.label = "title exit", .entryCount = 3, .entries = entries};
        pp.bgl = ctx.device.CreateBindGroupLayout(&bd);
        const wgpu::PipelineLayoutDescriptor pld{
            .label = "title exit", .bindGroupLayoutCount = 1, .bindGroupLayouts = &pp.bgl};
        const wgpu::PipelineLayout pl = ctx.device.CreatePipelineLayout(&pld);
        const wgpu::BlendState blend{.color = {.operation = wgpu::BlendOperation::Add,
                                               .srcFactor = wgpu::BlendFactor::SrcAlpha,
                                               .dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha},
                                     .alpha = {.operation = wgpu::BlendOperation::Add,
                                               .srcFactor = wgpu::BlendFactor::Zero,
                                               .dstFactor = wgpu::BlendFactor::One}};
        std::array<wgpu::ColorTargetState, aurora::gfx::MaxColorAttachments> targets{};
        for (u32 i = 0; i < layout.colorAttachmentCount; i++)
            targets[i] = {.format = layout.colorAttachments[i].format,
                          .blend = i == aurora::gfx::SceneColorAttachmentIndex ? &blend : nullptr,
                          .writeMask = i == aurora::gfx::SceneColorAttachmentIndex ? wgpu::ColorWriteMask::All
                                                                                   : wgpu::ColorWriteMask::None};
        const wgpu::FragmentState fs{.module = module,
                                     .entryPoint = "fs_main",
                                     .targetCount = layout.colorAttachmentCount,
                                     .targets = targets.data()};
        const wgpu::DepthStencilState ds{.format = layout.depthStencilFormat,
                                         .depthWriteEnabled = false,
                                         .depthCompare = wgpu::CompareFunction::Always};
        const wgpu::RenderPipelineDescriptor rd{
            .label = "title exit",
            .layout = pl,
            .vertex = {.module = module, .entryPoint = "vs_main"},
            .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
            .depthStencil = layout.depthStencilFormat != wgpu::TextureFormat::Undefined ? &ds : nullptr,
            .multisample = {.count = layout.sampleCount},
            .fragment = &fs,
        };
        pp.pipeline = ctx.device.CreateRenderPipeline(&rd);
    }
    // a uniform buffer of its own per draw: two pictures in one Aurora frame keep their own alpha
    const float u[12] = {ep.quad[0], ep.quad[1], ep.quad[2], ep.quad[3], ep.uv[0], ep.uv[1],
                         ep.uv[2],   ep.uv[3],   ep.alpha,   0.f,        0.f,      0.f};
    const wgpu::BufferDescriptor ubd{
        .label = "title exit", .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst, .size = 48};
    const wgpu::Buffer ub = ctx.device.CreateBuffer(&ubd);
    ctx.queue.WriteBuffer(ub, 0, u, sizeof u);
    const wgpu::BindGroupEntry bge[3] = {{.binding = 0, .textureView = art.view},
                                         {.binding = 1, .sampler = sampler},
                                         {.binding = 2, .buffer = ub, .size = 48}};
    const wgpu::BindGroupDescriptor bgd{.label = "title exit", .layout = pp.bgl, .entryCount = 3, .entries = bge};
    const wgpu::BindGroup bg = ctx.device.CreateBindGroup(&bgd);
    const u32 w = layout.colorAttachments[0].width, h = layout.colorAttachments[0].height;
    pass.SetPipeline(pp.pipeline);
    pass.SetBindGroup(0, bg);
    pass.SetViewport(0.f, 0.f, float(w), float(h), 0.f, 1.f);
    pass.SetScissorRect(0, 0, w, h);
    pass.Draw(6);
}
void titleExitInPicture(int labelAlpha) {
    if (aurora::gfx::is_offscreen()) return;
    ExitPayload ep{};
    if (!titleExitQuad(labelAlpha, ep.pixels, ep.w, ep.h, ep.quad, ep.uv, ep.alpha) || ep.alpha <= 0.004f) return;
    // the quad comes in fractions of the PICTURE (the game's NDC frame: x -1..1 left to right, y 1..-1 top to bottom);
    // the target is the frame buffer, where the game's viewport places that NDC (placed by the picture
    // fractions alone SAIR sat right of and below EXTRAS) - so through the viewport as sent, its projection shift too
    if (s_vpSent[4] > 0.f && s_vpSent[5] > 0.f && s_vpSent[2] != 0.f && s_vpSent[3] != 0.f) {
        for (int k = 0; k < 4; k += 2) {
            const float nx = 2.f * ep.quad[k] - 1.f + s_projShiftX, ny = 1.f - 2.f * ep.quad[k + 1] + s_projShiftY;
            ep.quad[k] = (s_vpSent[0] + nx * s_vpSent[2]) / s_vpSent[4];
            ep.quad[k + 1] = (s_vpSent[1] + ny * s_vpSent[3]) / s_vpSent[5];
        }
        static int told = 0;
        if (told < 4 && envFlag("MGSTT_TITLE_EXIT_TRACE"))
            told++,
                logf(
                    "gfx",
                    "title EXIT in the picture: viewport %.1f %.1f scale %.1f %.1f in %.0fx%.0f shift %.3f %.3f -> quad %.4f %.4f %.4f %.4f",
                    s_vpSent[0], s_vpSent[1], s_vpSent[2], s_vpSent[3], s_vpSent[4], s_vpSent[5], s_projShiftX,
                    s_projShiftY, ep.quad[0], ep.quad[1], ep.quad[2], ep.quad[3]);
    }
    if (s_exitType == aurora::gfx::InvalidDrawType)
        s_exitType = aurora::gfx::register_draw_type({.label = "title exit", .draw = exitDraw});
    aurora::gfx::push_custom_draw(s_exitType, &ep, sizeof ep);
}

// The save list in play (Mei Ling's save, card modes 1/2) in the mod's look: it stood on plain black, the window only an
// outline (an 8-vertex 8x8 solid, grey at 50%). The outline is tinted the codec's green, a green glass with scan lines
// fills it and the FOXHOUND mark is under the glass, faint - in the game's own picture, under the rows. All follow the
// outline: they grow and go with its opening and closing. MGSTT_CARD_GAMESAVE_GLASS=0: as before (counter-proof);
// MGSTT_CARD_GAMESAVE_FOX=<percent>: the mark's opacity (20).
bool gameSaveGlassOn() {
    static const bool on =
        !rt::envGet("MGSTT_CARD_GAMESAVE_GLASS") || atoi(rt::envGet("MGSTT_CARD_GAMESAVE_GLASS")) != 0;
    return on && nextGenSaveMenu() && cardGameSaveActive();
}
// an RGBA picture (cut by uv) at a rectangle given in fractions of the game's picture (x 0..1 left to right, y 0..1 top
// to bottom), through the viewport as sent (as titleExitInPicture), at an alpha
void pictureArtCut(ExitPayload ep, const float q[4], std::array<float, 4> uv, float alpha) {
    if (aurora::gfx::is_offscreen() || alpha <= 0.004f || !ep.pixels || ep.pixels->empty() || ep.w <= 0 || ep.h <= 0)
        return;
    memcpy(ep.quad, q, sizeof ep.quad);
    memcpy(ep.uv, uv.data(), sizeof ep.uv);
    ep.alpha = alpha;
    if (s_vpSent[4] > 0.f && s_vpSent[5] > 0.f && s_vpSent[2] != 0.f && s_vpSent[3] != 0.f)
        for (int k = 0; k < 4; k += 2) {
            const float nx = 2.f * ep.quad[k] - 1.f + s_projShiftX, ny = 1.f - 2.f * ep.quad[k + 1] + s_projShiftY;
            ep.quad[k] = (s_vpSent[0] + nx * s_vpSent[2]) / s_vpSent[4];
            ep.quad[k + 1] = (s_vpSent[1] + ny * s_vpSent[3]) / s_vpSent[5];
        }
    if (s_exitType == aurora::gfx::InvalidDrawType)
        s_exitType = aurora::gfx::register_draw_type({.label = "title exit", .draw = exitDraw});
    aurora::gfx::push_custom_draw(s_exitType, &ep, sizeof ep);
}
void pictureArtInPicture(const std::vector<unsigned char>* pixels, int w, int h, const float q[4], float alpha) {
    ExitPayload ep{};
    ep.pixels = pixels;
    ep.w = w;
    ep.h = h;
    pictureArtCut(ep, q, {0.f, 0.f, 1.f, 1.f}, alpha);
}
// the window's glass and the mark under it; x0..y1: the native window's extent in the picture's NDC (y up)
void gameSaveBackdrop(float x0, float x1, float y0, float y1, float alpha) {
    static std::vector<unsigned char> fox, glass;
    static int fw = 0, fh = 0;
    static bool made = false;
    constexpr int gw = 8, gh = 512;
    if (!made) {
        made = true;
        if (foxhoundMask(fox, fw, fh))
            for (size_t i = 0; i + 3 < fox.size(); i += 4) fox[i] = 92, fox[i + 1] = 230, fox[i + 2] = 160;
        else fox.clear(), fw = fh = 0;
        // the codec's green glass: a translucent fill, a little lighter at the top, with fine dark scan lines
        glass.resize(size_t(gw) * gh * 4);
        for (int y = 0; y < gh; y++) {
            const float t = float(y) / float(gh - 1);
            const bool line = (y % 4) == 3;
            const float a = (line ? .50f : .40f) + (1.f - t) * .10f;
            const u8 r = u8(line ? 8 : 14), g = u8(line ? 60 : 92 + int((1.f - t) * 24.f)), bl = u8(line ? 40 : 62);
            for (int x = 0; x < gw; x++) {
                unsigned char* d = &glass[(size_t(y) * gw + x) * 4];
                d[0] = r, d[1] = g, d[2] = bl, d[3] = u8(a * 255.f);
            }
        }
    }
    // the window now, in picture fractions (it grows with the window's opening)
    const float g[4] = {(1.f + x0) * .5f, (1.f - y1) * .5f, (1.f + x1) * .5f, (1.f - y0) * .5f};
    // the mark: centred in the window, 85% of its height, cut to it (the uv follow the cut); only in the list's wide
    // window (the answer boxes stand inside it: one mark, not two)
    if (!fox.empty() && x1 - x0 > 1.3f) {
        const float pictureAspect =
            (s_vpSent[2] != 0.f && s_vpSent[3] != 0.f) ? std::abs(s_vpSent[2] / s_vpSent[3]) : 4.f / 3.f;
        const float height = (g[3] - g[1]) * .85f, width = height * float(fw) / float(fh) / pictureAspect;
        const float cx = (g[0] + g[2]) * .5f, cy = (g[1] + g[3]) * .5f;
        const float f[4] = {cx - width * .5f, cy - height * .5f, cx + width * .5f, cy + height * .5f};
        const float q[4] = {std::max(f[0], g[0]), std::max(f[1], g[1]), std::min(f[2], g[2]), std::min(f[3], g[3])};
        static const float foxAlpha =
            rt::envGet("MGSTT_CARD_GAMESAVE_FOX") ? float(atoi(rt::envGet("MGSTT_CARD_GAMESAVE_FOX"))) / 100.f : .20f;
        if (q[2] > q[0] && q[3] > q[1] && width > 0.f && height > 0.f) {
            ExitPayload ep{};
            ep.pixels = &fox;
            ep.w = fw;
            ep.h = fh;
            pictureArtCut(
                ep, q, {(q[0] - f[0]) / width, (q[1] - f[1]) / height, (q[2] - f[0]) / width, (q[3] - f[1]) / height},
                foxAlpha * alpha);
        }
    }
    pictureArtInPicture(&glass, gw, gh, g, alpha);
}

// (two draws a picture - a glow at alpha 0 first, the label at 128 unselected, 220 highlighted; the list
// fades 128 -> 0 in ~8 pictures) returns the draw to send: with EXIT highlighted (or SPECIAL muted after it) the
// row is shown unselected - only one button lit. MGSTT_TITLE_EXTRAS_MUTE=0: not muted.
const u8* titleExtrasWatch(const u8* p, u32 len, std::vector<u8>& patched) {
    const unsigned flags = titleExitFlags();
    {  // MGSTT_TITLE_ROW_SCAN=1: every textured draw near the main menu's last row, any format
        static const bool scan = envFlag("MGSTT_TITLE_ROW_SCAN");
        static int lines = 0;
        if (scan && lines < 4000 && titleScreenUp() && titleMenuUp() && projectionKnown() && s_xfProj[6] != 0 &&
            (s_bp[0x28] & 0x40)) {
            float l, r, b, tp;
            if (drawExtent(p, len, l, r, &b, &tp) && tp > 0.30f && tp < 0.56f && l < -0.7f) {
                const u32 bs = texRegBase(s_bp[0x28] & 7), im = s_bp[bs + 0x08];
                const u32 a = drawVertexAlpha(p, len);
                static u32 last[6] = {};
                const u32 now[6] = {(im >> 20) & 0xF,      (im & 0x3FF) + 1,     ((im >> 10) & 0x3FF) + 1, a,
                                    s_bp[0xC0] & 0xFFFFFF, s_bp[0xC1] & 0xFFFFFF};
                // one record a format (the rows' two draws alternate), with the TEV colour and konst registers and
                // the selection: the non-PT-BR highlight is in no vertex alpha
                static u32 lastBy[16][20] = {};
                u32 full[20];
                memcpy(full, now, sizeof now);
                for (int k = 0; k < 8; k++) full[6 + k] = s_bp[0xE0 + k] & 0xFFFFFF;
                for (int k = 0; k < 4; k++) full[14 + k] = s_bp[0xF6 + k] & 0xFFFFFF;
                full[18] = (flags >> 4) & 15, full[19] = flags & 0xF;
                (void)last;
                u32* prev = lastBy[now[0] & 15];
                if (memcmp(full, prev, sizeof full)) {
                    memcpy(prev, full, sizeof full), lines++;
                    logf(
                        "gfx",
                        "title row scan: fmt %u %ux%u alpha %u tev %06X %06X reg %06X %06X %06X %06X %06X %06X %06X %06X "
                        "ksel %06X %06X %06X %06X sel %u flags %X x=[%g,%g] y=[%g,%g] vi %u",
                        now[0], now[1], now[2], a, now[4], now[5], full[6], full[7], full[8], full[9], full[10],
                        full[11], full[12], full[13], full[14], full[15], full[16], full[17], full[18], full[19], l, r,
                        b, tp, viRetraceCount());
                }
            }
        }
    }
    // the row is watched while the main menu actor is
    // up AND for as long as the game keeps drawing it afterwards (the group stays on screen a few pictures after the
    // actor drops: a recorded take had EXIT outliving the rows by 5 pictures, and an early cut made it leave first)
    static u64 armedUntil = 0;
    if (titleScreenUp() && titleMenuUp() && (flags & MGS_MENU_EXIT_ACTIVE)) armedUntil = s_frames + 3;
    if (!titleScreenUp() || s_frames > armedUntil || !projectionKnown() || s_xfProj[6] == 0 || !(s_bp[0x28] & 0x40))
        return p;
    const u32 base = texRegBase(s_bp[0x28] & 7);
    const u32 image = s_bp[base + 0x08];
    // Non-PT-BR discs draw the title label
    // itself from a CMPR texture (fmt 14, 128 unselected / 220 lit) after the C8 glow: it was never muted, so SPECIAL
    // stayed lit beside EXIT. MGSTT_TITLE_EXTRAS_CMPR=0: the C8 draw only, as before.
    static const bool cmprOn =
        !rt::envGet("MGSTT_TITLE_EXTRAS_CMPR") || atoi(rt::envGet("MGSTT_TITLE_EXTRAS_CMPR")) != 0;
    const u32 texFmt = (image >> 20) & 0xF;
    if ((texFmt != 8 && !(cmprOn && texFmt == 14)) || ((image >> 10) & 0x3FF) + 1 != 14) return p;
    float left, right, bottom, top;
    if (!drawExtent(p, len, left, right, &bottom, &top) || top - bottom > 0.16f) return p;
    const bool pt = settings::get().language == "pt-br" && settings::get().customTextures;
    if (pt) {
        const u32 width = (image & 0x3FF) + 1;
        if (width != 112 || texFmt != 8) return p;
        const auto load = s_tlutLoads.find(s_bp[base + 0x18] & 0x3FF);
        if (load == s_tlutLoads.end()) return p;
        const u8* texels = physPtr((s_bp[base + 0x14] & 0x1FFFFF) << 5, textureBytes(8, width, 14, 1));
        const u8* palette = physPtr(load->second.addr, load->second.entries * 2);
        if (!texels || !palette ||
            texdump::name(8, width, 14, false, texels, palette, load->second.entries) !=
                "tex1_112x14_42eaed8c402e4e4f_476ff29d7492a9d5_8")
            return p;
    } else if (std::fabs(top - 0.4427f) > 0.03f || left > -0.85f || left < -1.0f) return p;
    static const bool muteOn =
        !rt::envGet("MGSTT_TITLE_EXTRAS_MUTE") || atoi(rt::envGet("MGSTT_TITLE_EXTRAS_MUTE")) != 0;
    // the CMPR label is only muted: its 128/220 stays out of the row's sample (the other languages' EXIT ramp
    // reads that sample as events - 0 while the menu stands)
    const bool cmprLabel = texFmt == 14;
    const u32 alpha = drawVertexAlpha(p, len), vi = std::max(viRetraceCount(), 1u);
    static u32 drawVi = 0, drawN = 0, viMax = 0;
    if (!cmprLabel && vi != drawVi) drawVi = vi, drawN = 0, viMax = 0;
    const u32 n = cmprLabel ? 1 : drawN++;
    armedUntil = s_frames + 3;  // (still drawn: still followed)
    {  // the host frame this row is drawn in and the LABEL's own alpha in it (as the game sends it, before any
        // mute below): the CMPR label on the discs that have one, else the C8 label (the second C8 draw; the first is
        // its glow, which only spikes). SAIR (menu.cpp drawTitleExit) is drawn in that same host frame with exactly
        // this: no ramp, no timer - shown while the label shows, gone the picture it goes.
        static u64 frame = ~0ull;
        static int cmprMax = -1, c8Label = -1, c8Any = -1;
        if (frame != s_frames) frame = s_frames, cmprMax = c8Label = c8Any = -1;
        const int a = int(alpha == 255 ? 128 : alpha);
        if (cmprLabel) cmprMax = std::max(cmprMax, a);
        else {
            c8Any = std::max(c8Any, a);
            if (n >= 1) c8Label = std::max(c8Label, a);
        }
        s_extrasOffsetX.store((left + 0.93359375f) * 0.5f);
        s_extrasOffsetY.store((0.442708333f - top) * 0.5f);
        s_extrasFrameAlpha.store(u32(cmprMax >= 0 ? cmprMax : c8Label >= 0 ? c8Label : c8Any));
        s_extrasFrame.store(s_frames + 1);  // (+1: 0 = never)
    }
    if (cmprLabel || n >= 1) titleExitInPicture(int(alpha == 255 ? 128 : alpha));  // (SAIR in this very picture)
    if (!cmprLabel) {
        viMax = std::max(viMax, alpha);
        s_extrasAlpha.store(viMax);  // (the picture's brightest: the label, not its glow)
        s_extrasVi.store(vi);
        static const bool trace = envFlag("MGSTT_TITLE_FADE_TRACE");
        if (trace) {
            static u32 last[9] = {};
            const u8* c0 = nullptr;
            const u32 fmt = p[0] & 7, count = be16(p + 1);
            const u32 now[9] = {alpha,
                                n,
                                s_vcdLo & 0x1FFFF,
                                s_vatA[fmt],
                                s_bp[0xC0] & 0xFFFFFF,
                                s_bp[0xC1] & 0xFFFFFF,
                                s_bp[0xE2] & 0xFFFFFF,
                                s_bp[0x41] & 0xFFFFFF,
                                titleExitFlags() & 0xF};
            (void)c0;
            if (memcmp(now, last, sizeof now)) {
                memcpy(last, now, sizeof now);
                const u32 vs = count ? (len - 3) / count : 0;
                logf(
                    "gfx",
                    "title EXTRAS row: draw %u alpha %u flags %X vcd %05X vatA %08X tev %06X %06X reg1 %06X blend %06X "
                    "v0 %02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X vs %u x=[%g,%g] y=[%g,%g] vi %u",
                    n, alpha, now[8], now[2], now[3], now[4], now[5], now[6], now[7], p[3], p[4], p[5], p[6], p[7],
                    p[8], p[9], p[10], p[11], p[12], p[13], p[14], p[15], p[16], p[17], p[18], vs, left, right, bottom,
                    top, vi);
            }
        }
    }
    if (!muteOn || !(flags & (MGS_MENU_EXIT_FOCUS | MGS_MENU_EXIT_MUTE))) return p;
    // the vertex colours (direct RGBA8 only): the label back to its unselected 128, the glow off
    const u32 fmt = p[0] & 7, count = be16(p + 1), lo = s_vcdLo, A = s_vatA[fmt];
    if (((lo >> 13) & 3) != 1 || ((A >> 14) & 7) != 5 || ((lo >> 11) & 3) || !count || (len - 3) % count) return p;
    u32 off = 0;
    for (int i = 0; i < 9; i++)
        if (lo & (1u << i)) off += 1;
    const u32 posType = (lo >> 9) & 3, comps = (A & 1) ? 3 : 2, cs = compSize((A >> 1) & 7);
    off += posType == 1 ? comps * cs : posType == 2 ? 1 : posType == 3 ? 2 : 0;
    const u32 vs = (len - 3) / count;
    patched.assign(p, p + len);
    for (u32 i = 0; i < count; i++)
        patched[3 + i * vs + off + 3] = u8(n == 0 ? 0 : unsigned(patched[3 + i * vs + off + 3]) * 128u / 220u);
    return patched.data();
}

// The pre-rendered text images were drawn at the English glyph scale. Their destination quads
// use the matching artwork widths and extend two native pixels above and one below for accents.
std::atomic<u32> s_titleLabelsVi{0};
// the game's Options screen is up (its update ran within the last two retraces)
bool optionsScreenUp() {
    const u32 v = g_optUiVi.load();
    return (v & 0x80000000u) && ((viRetraceCount() | 0x80000000u) - v) < 3;
}
// MGSTT_OPT_DRAW_LOG=1: every orthographic draw of one frame per cursor row of the Options screen, its extent
// (NDC) and texture: where each row is drawn
void optionsDrawLog(const u8* p, u32 len) {
    static const bool on = envFlag("MGSTT_OPT_DRAW_LOG");
    if (!on || !optionsScreenUp()) return;
    static u32 loggedRows = 0, frameVi = 0;
    static int lines = 0;
    const u32 row = g_optUiRow.load() & 31, vi = viRetraceCount();
    if (!(loggedRows & (1u << row))) {
        loggedRows |= 1u << row;
        frameVi = vi;
        logf("options", "draw log: cursor row %u", row);
    }
    if (vi != frameVi || lines > 4000) return;
    float x0, x1, y0, y1;
    if (!drawExtent(p, len, x0, x1, &y0, &y1, true) || y1 - y0 > 0.5f) return;
    const u32 base = texRegBase(s_bp[0x28] & 7);
    const u32 image = s_bp[base + 0x08];
    lines++;
    logf("options", "draw row %u: x [%.4f, %.4f] y [%.4f, %.4f] tex %ux%u fmt %u n %u", row, x0, x1, y0, y1,
         (image & 0x3FF) + 1, ((image >> 10) & 0x3FF) + 1, (image >> 20) & 0xF, be16(p + 1));
}

// the Options screen without its SUBTITLES row (hle_game.cpp hle_OptionsUpdate): a draw one row
// high in that row's band (its label, its value, the cursor's bar) collapsed to nothing, one in the band of the rows
// below it (the two FIRST PERSON rows, ITEM WINDOW, QUICK CHANGE, PC SETTINGS, SCREEN BRIGHTNESS; not EXIT, the
// help line or the frame) moved up one row. Bands in the 4:3 frame's NDC: rows 37.5 of the picture's 720 lines apart
// (0.104), row 4 centred at y 0.375 (the bands came from window pixels, 960 high with
// the bars, and took row 5 for row 4). MGSTT_OPT_ROW_SHIFT=0: the rows stay, a hole where SUBTITLES was.
// the game draws the Options screen fading in and out without calling its update (optionsScreenUp false): then the
// screen is known by its SUBTITLES label being drawn (optionsHiddenDraw, this retrace or the last two), and only the
// textures seen in the rows while the update ran are moved (another menu fading in at the same time is left alone).
// MGSTT_OPT_FADE_FOLLOW=0: off (only while the update runs).
u32 s_optLabelSeenVi = 0;
std::unordered_set<u64> s_optRowTex;  // (texel address << 32 | image register: the textures drawn in the rows)
bool optionsFadeFollow() {
    static const bool on = !rt::envGet("MGSTT_OPT_FADE_FOLLOW") || atoi(rt::envGet("MGSTT_OPT_FADE_FOLLOW")) != 0;
    return on;
}
// Regression: alternate frames exposed the original aperture when leaving Options.
// the label's retrace was kept as "vi | 1": on an even retrace that is one AHEAD, the unsigned difference wrapped and
// the rows drawn in that same retrace were not moved. Now kept as vi + 1 and compared the same way.
// MGSTT_OPT_LABEL_VI_FIX=0: off.
bool optionsLabelViFix() {
    static const bool on = !rt::envGet("MGSTT_OPT_LABEL_VI_FIX") || atoi(rt::envGet("MGSTT_OPT_LABEL_VI_FIX")) != 0;
    return on;
}
bool optionsLabelRecent() {
    if (!s_optLabelSeenVi) return false;
    return optionsLabelViFix() ? (viRetraceCount() + 1u - s_optLabelSeenVi) < 3
                               : (viRetraceCount() - s_optLabelSeenVi) < 3;
}
u64 optionsDrawTexKey() {
    if (!(s_bp[0x28] & 0x40)) return 0;
    const u32 base = texRegBase(s_bp[0x28] & 7);
    return (u64((s_bp[base + 0x14] & 0x1FFFFF) << 5) << 32) | (s_bp[base + 0x08] & 0xFFFFFF);
}
bool optionsRowProjection(const u8* p, u32 len, OrthoAdjustment& adjustment) {
    static const bool on = !rt::envGet("MGSTT_OPT_ROW_SHIFT") || atoi(rt::envGet("MGSTT_OPT_ROW_SHIFT")) != 0;
    if (!on || !optionsSubRowHidden() || !projectionKnown() || s_xfProj[6] == 0) return false;
    const bool live = optionsScreenUp();
    if (!live && !(optionsFadeFollow() && optionsLabelRecent())) return false;
    float x0, x1, y0, y1;
    if (!drawExtent(p, len, x0, x1, &y0, &y1, true) || !(y1 > y0) || y1 - y0 > 0.12f || x0 < -0.9f || x1 > 0.9f)
        return false;
    const float cy = (y0 + y1) * 0.5f;
    constexpr float kPitch = 75.f / 720.f;  // one row, in NDC
    constexpr float kRow4 = 0.375f;
    const bool row4 = cy > kRow4 - 0.5f * kPitch && cy < kRow4 + 0.5f * kPitch;
    const bool below =
        cy > kRow4 - 6.6f * kPitch && cy <= kRow4 - 0.5f * kPitch;  // (rows 5..10; EXIT is at about -0.46)
    if (!row4 && !below) return false;
    const u64 key = optionsDrawTexKey();
    if (live) {
        if (key && s_optRowTex.size() < 4096) s_optRowTex.insert(key);
    } else if (!key || !s_optRowTex.count(key)) {
        return false;  // (fading: not one of the Options screen's own pictures)
    }
    if (row4) {
        adjustment.scaleX = adjustment.scaleY = 0.f;
        adjustment.shiftX = (x0 + x1) * 0.5f;
        adjustment.shiftY = cy;
        return true;
    }
    adjustment.shiftY = kPitch;
    return true;
}

// (the PT-BR HD pack replaces the emptied textures) the Options screen's SUBTITLES row: a
// draw of one of its textures (menu_labels.cpp names them as it reads them) collapsed to nothing while the screen is up
}  // namespace gx_impl
bool optionsLabelHidden(const std::string& name);  // (menu_labels.cpp)
namespace gx_impl {
bool optionsHiddenDraw(OrthoAdjustment& adjustment) {
    // (whenever the label is drawn, not only while the update runs - the fades; see optionsRowProjection)
    if (!optionsSubRowHidden() || !projectionKnown() || s_xfProj[6] == 0) return false;
    if (!optionsScreenUp() && !optionsFadeFollow()) return false;
    const u32 base = texRegBase(s_bp[0x28] & 7);
    const u32 image = s_bp[base + 0x08], width = (image & 0x3FF) + 1, height = ((image >> 10) & 0x3FF) + 1;
    const u32 fmt = (image >> 20) & 0xF;
    if (height != 14 || (fmt != 8 && fmt != 9)) return false;
    const auto load = s_tlutLoads.find(s_bp[base + 0x18] & 0x3FF);
    if (load == s_tlutLoads.end()) return false;
    const u8* texels = physPtr((s_bp[base + 0x14] & 0x1FFFFF) << 5, textureBytes(fmt, width, 14, 1));
    const u8* palette = physPtr(load->second.addr, load->second.entries * 2);
    if (!texels || !palette ||
        !optionsLabelHidden(texdump::name(fmt, width, 14, false, texels, palette, load->second.entries)))
        return false;
    s_optLabelSeenVi =
        optionsLabelViFix() ? (viRetraceCount() + 1u ? viRetraceCount() + 1u : 1u) : (viRetraceCount() | 1u);
    adjustment.scaleX = adjustment.scaleY = 0.f;
    adjustment.shiftX = adjustment.shiftY = 2.f;  // (off the screen)
    return true;
}

bool titleLabelProjection(const u8* p, u32 len, OrthoAdjustment& adjustment) {
    const auto& st = settings::get();
    if (!((titleExitFlags() & MGS_MENU_EXIT_ACTIVE) || titleMenuUp() || titleScreenUp()) || !st.customTextures ||
        st.language != "pt-br" || !projectionKnown() || s_xfProj[6] == 0 || !(s_bp[0x28] & 0x40) || !(s_bp[0] & 0xF) ||
        !(s_bp[0x41] & 1))
        return false;
    const u32 count = be16(p + 1);
    if (count != 3 && count != 4 && count != 6) return false;

    struct Label {
        u32 width;
        const char* texture;
        float nativeWidth;
        float artworkWidth;
    };
    static constexpr Label labels[] = {
        {149, "tex1_149x14_e9b74a377a91b757_476ff29d7492a9d5_8", 128.f, 144.f},
        {216, "tex1_216x14_fb22cd2f54a9258b_476ff29d7492a9d5_8", 142.f, 211.f},
        {110, "tex1_110x14_2ea140f8f036fea6_476ff29d7492a9d5_8", 110.f, 104.f},
        {160, "tex1_160x14_10754f0f7067f376_476ff29d7492a9d5_8", 114.f, 159.f},
        {112, "tex1_112x14_42eaed8c402e4e4f_476ff29d7492a9d5_8", 112.f, 105.f},
    };
    const u32 base = texRegBase(s_bp[0x28] & 7);
    const u32 image = s_bp[base + 0x08], width = (image & 0x3FF) + 1;
    if (((image >> 20) & 0xF) != 8 || ((image >> 10) & 0x3FF) + 1 != 14) return false;
    const auto label =
        std::find_if(std::begin(labels), std::end(labels), [width](const Label& l) { return l.width == width; });
    if (label == std::end(labels)) return false;
    const u8* texels = physPtr((s_bp[base + 0x14] & 0x1FFFFF) << 5, textureBytes(8, width, 14, 1));
    const auto load = s_tlutLoads.find(s_bp[base + 0x18] & 0x3FF);
    if (!texels || load == s_tlutLoads.end()) return false;
    const u8* palette = physPtr(load->second.addr, load->second.entries * 2);
    if (!palette || texdump::name(8, width, 14, false, texels, palette, load->second.entries) != label->texture)
        return false;

    float left, right, bottom, top;
    if (!drawExtent(p, len, left, right, &bottom, &top) || !(right > left) || !(top > bottom) || top - bottom > 0.16f)
        return false;  // masked by the same blend and one-row-height checks as the pre-rendered rows
    adjustment.scaleX = label->artworkWidth / label->nativeWidth;
    adjustment.scaleY = 17.f / 14.f;
    adjustment.shiftX = left * (1.f - adjustment.scaleX);
    adjustment.shiftY = bottom * (1.f - adjustment.scaleY) - (top - bottom) / 14.f;
    static const bool trace = envFlag("MGSTT_TITLE_LAYOUT_LOG");
    const size_t index = size_t(label - labels);
    static bool logged[std::size(labels)]{};
    if (trace && !logged[index]) {
        logf("gfx", "title HD label %zu: width %g -> %g; x=[%g,%g], y=[%g,%g]", index + 1, label->nativeWidth,
             label->artworkWidth, left, right, bottom, top);
        logged[index] = true;
    }
    s_titleLabelsVi.store(viRetraceCount());
    return true;
}

// the draw at p (already sent once): a wing gets its mirror image
void xwingDraw(const u8* p, u32 len) {
    if (!s_menuTiling || !projectionKnown() || s_xfProj[6] == 0) return;
    const u32 img = s_bp[0x88];
    if (((img >> 20) & 0xF) != 0xE) return;  // CMPR
    const u32 w = (img & 0x3FF) + 1, h = ((img >> 10) & 0x3FF) + 1;
    const bool wing = w == 560 && h == 160, body = w == 224 && h == 256;
    if (!wing && !body) return;
    float x0, x1;
    if (!drawExtent(p, len, x0, x1)) return;
    const float c = (x0 + x1) * 0.5f;
    if (body) {
        if (s_wingSeen) {
            s_wingOffset = c - s_wingCenter;
            s_wingOffsetKnown = true;
        }
        return;
    }
    s_wingSeen = true;
    s_wingCenter = c;
    if (!s_wingOffsetKnown || !tileCopies()) return;
    const u32 gen = s_bp[0x00] & 0xFFFFFF, cull = (gen >> 14) & 3;
    const bool swap = cull == 1 || cull == 2;
    if (swap) bpFull((gen & ~(3u << 14)) | ((3 - cull) << 14));
    sendProjection(0.f, true, c + s_wingOffset);
    fifo::write_data(p, len);
    fifo::finish_draw();
    sendProjection();
    if (swap) bpFull(gen);
}

// --- full-frame cards in widened views ------------------------------------------------------
// The crawl's "A long time ago..." card is one perspective quad (640x384 CMPR: blue text on
// black, clamped) placed to fill the cinematic's own 2.105:1 view edge to edge. Widescreen opens
// that view, and on displays wider than 2.105 (21:9, 32:9) the starfield drawn before it showed
// past its sides; on displays below about 3:2 (windows) the view opens taller and it showed above
// and below. Such a quad (four vertices covering the game's view, direct f32 positions, no indexed
// attributes) gets four extensions drawn after it: from each edge outward, every vertex carrying
// that edge's attributes (texture coordinates: the clamped edge column or row, the card's
// border). They do not overlap the card, so a fading card blends the same everywhere; where the
// view does not reach past the card they lie off-screen.
void cardFill(const u8* p, u32 len) {
    if (p[0] != 0x80 || be16(p + 1) != 4 || !projectionKnown() || s_xfProj[6] != 0) return;  // one perspective quad
    const u32 lo = s_vcdLo, hi = s_vcdHi, fmt = p[0] & 7, A = s_vatA[fmt];
    if (lo & 0x1FF) return;  // per-vertex matrix indices
    if (((lo >> 9) & 3) != 1 || ((A >> 1) & 7) != 4 || !(A & 1)) return;  // direct f32 xyz positions
    for (u32 sh = 11; sh <= 15; sh += 2)
        if (((lo >> sh) & 3) > 1) return;  // indexed normals / colors
    for (u32 t = 0; t < 8; t++)
        if (((hi >> (2 * t)) & 3) > 1) return;  // indexed texture coordinates
    const u32 vs = (len - 3) / 4;
    if (vs < 12) return;
    const float* m = &s_xfMtx[(s_cpMtxA & 0x3F) * 4];
    const float p0 = asFloat(s_xfProj[0]), p1 = asFloat(s_xfProj[1]), p2 = asFloat(s_xfProj[2]),
                p3 = asFloat(s_xfProj[3]);
    float pos[4][3], nx[4], ny[4];
    for (u32 i = 0; i < 4; i++) {
        const u8* d = p + 3 + i * vs;  // positions come first (no matrix indices)
        for (u32 c = 0; c < 3; c++) pos[i][c] = asFloat(be32(d + 4 * c));
        const float* v = pos[i];
        const float ex = m[0] * v[0] + m[1] * v[1] + m[2] * v[2] + m[3];
        const float ey = m[4] * v[0] + m[5] * v[1] + m[6] * v[2] + m[7];
        const float ez = m[8] * v[0] + m[9] * v[1] + m[10] * v[2] + m[11];
        if (ez >= 0.f) return;
        nx[i] = (p0 * ex + p1 * ez) / -ez;
        ny[i] = (p2 * ey + p3 * ez) / -ez;
    }
    const float minX = std::min({nx[0], nx[1], nx[2], nx[3]}), maxX = std::max({nx[0], nx[1], nx[2], nx[3]});
    const float minY = std::min({ny[0], ny[1], ny[2], ny[3]}), maxY = std::max({ny[0], ny[1], ny[2], ny[3]});
    if (minX > -0.98f || maxX < 0.98f || minY > -0.98f || maxY < 0.98f) return;  // not the whole view
    // a screen-aligned rectangle: two vertices on each side edge, two on the top and bottom
    const float tolX = 0.02f * (maxX - minX), tolY = 0.02f * (maxY - minY);
    bool left[4], top[4];
    for (u32 i = 0; i < 4; i++) {
        left[i] = nx[i] - minX < tolX;
        if (!left[i] && maxX - nx[i] >= tolX) return;
        top[i] = maxY - ny[i] < tolY;
        if (!top[i] && ny[i] - minY >= tolY) return;
    }
    u32 corners = 0;  // one vertex at each
    for (u32 i = 0; i < 4; i++) corners |= 1u << (left[i] * 2 + top[i]);
    if (corners != 15) return;
    // the vertex on the other side edge in the same row (h), on the other of top and bottom in
    // the same column (v)
    u32 partner[2][4] = {};
    for (u32 i = 0; i < 4; i++)
        for (u32 j = 0; j < 4; j++) {
            if (left[j] != left[i] && top[j] == top[i]) partner[0][i] = j;
            if (top[j] != top[i] && left[j] == left[i]) partner[1][i] = j;
        }
    constexpr float kOut = 4.f;  // how far out (card sizes): past a 32:9 screen's sides
    static std::vector<u8> buf;
    buf.assign(p, p + len);
    for (int side = 0; side < 4; side++) {  // left, right, top, bottom extensions
        const bool* edge = side < 2 ? left : top;
        const u32* other = partner[side / 2];
        for (u32 i = 0; i < 4; i++) {
            const bool onSide = edge[i] == (side % 2 == 0);
            const u32 src = onSide ? i : other[i];  // that edge's vertex in this row / column
            u8* d = buf.data() + 3 + i * vs;
            memcpy(d, p + 3 + src * vs, vs);
            if (onSide) {  // moved outward, away from the opposite edge
                const u32 o = other[i];
                for (u32 c = 0; c < 3; c++) {
                    const u32 w = asBits(pos[i][c] + (pos[i][c] - pos[o][c]) * kOut);
                    d[4 * c] = u8(w >> 24);
                    d[4 * c + 1] = u8(w >> 16);
                    d[4 * c + 2] = u8(w >> 8);
                    d[4 * c + 3] = u8(w);
                }
            }
        }
        fifo::write_data(buf.data(), len);
        fifo::finish_draw();
    }
}

void tileFrameEnd() {
    s_tileRun.clear();
    s_tileRunLast = 0;
    s_tileRunOk = false;
    s_seamPending = false;
    s_wingSeen = false;
    // a screen's tiles stop being drawn: forget them (the memory may hold other textures later)
    if (s_frames % 64 == 0)
        for (auto it = s_tileTex.begin(); it != s_tileTex.end();)
            it = s_frames - it->second.lastFrame > 120 ? s_tileTex.erase(it) : std::next(it);
}

}  // namespace gx_impl
}  // namespace rt::gfx
