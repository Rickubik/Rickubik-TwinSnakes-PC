#pragma once
// The picture on an HDR display: the game's and the interface's, which are SDR, composed as on any display, then put in
// linear light with white at the level chosen, in scRGB (1.0 is 80 nits). The brightest parts of the game's picture may
// go on up to the display's peak; the interface drawn over it never does.
#include "gpu.hpp"

#include <string_view>

namespace aurora::webgpu::hdr {

inline constexpr wgpu::TextureFormat SurfaceFormat = wgpu::TextureFormat::RGBA16Float;

struct Levels {
  bool enabled = false;
  float paperWhite = 200.f; // nits
  float peak = 1000.f;      // nits
  float highlights = 0.f;   // 0 to 1: how far the brightest parts go to the peak
};
void set(const Levels& levels) noexcept;
bool supported() noexcept; // the graphics API in use can take an scRGB surface
bool enabled() noexcept;

// game: the resampled picture, shown in viewport; ui: premultiplied, the size of the surface
void encode(const wgpu::CommandEncoder& encoder, const wgpu::TextureView& surface, const TextureWithSampler& game,
            const Viewport& viewport, const TextureWithSampler& ui);
void shutdown() noexcept;

inline constexpr std::string_view ShaderSource = R"(
struct Uniforms {
    viewport: vec4<f32>,  // left, top, width, height
    levels: vec4<f32>,    // paper white and peak, in 80 nits; highlights
};
@group(0) @binding(0) var<uniform> uniforms: Uniforms;
@group(0) @binding(1) var s: sampler;
@group(0) @binding(2) var game: texture_2d<f32>;
@group(0) @binding(3) var ui: texture_2d<f32>;

var<private> pos: array<vec2<f32>, 3> = array<vec2<f32>, 3>(
    vec2(-1.0, 1.0),
    vec2(-1.0, -3.0),
    vec2(3.0, 1.0),
);

@vertex
fn vs_main(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4<f32>(pos[i], 0.0, 1.0);
}

@fragment
fn fs_main(@builtin(position) position: vec4<f32>) -> @location(0) vec4<f32> {
    let uv = (position.xy - uniforms.viewport.xy) / uniforms.viewport.zw;
    var picture = textureSampleLevel(game, s, uv, 0.0).rgb;
    if (any(uv < vec2<f32>(0.0)) || any(uv >= vec2<f32>(1.0))) {
        picture = vec3<f32>(0.0);
    }
    let over = textureLoad(ui, vec2<i32>(position.xy), 0);
    let sdr = clamp(picture * (1.0 - over.a) + over.rgb, vec3<f32>(0.0), vec3<f32>(1.0));
    let light = pow(sdr, vec3<f32>(2.2));
    let paper = uniforms.levels.x;
    let peak = max(uniforms.levels.y, paper);
    // the game's highlights, by the light of their strongest channel (the hue stays), fading in from half of white
    let bright = smoothstep(0.5, 1.0, max(light.r, max(light.g, light.b))) * (1.0 - over.a);
    let gain = 1.0 + (peak / paper - 1.0) * uniforms.levels.z * bright * bright;
    return vec4<f32>(min(light * paper * gain, vec3<f32>(peak)), 1.0);
}
)";

} // namespace aurora::webgpu::hdr
