#pragma once
// AMD FidelityFX Super Resolution 1.0, in WGSL: ffx_fsr1.h's two passes (github.com/GPUOpen-Effects/FidelityFX-FSR),
// the picture enlarged along its edges (EASU), then sharpened (RCAS). 32-bit versions, with plain divisions where the
// original uses approximations.
//
// Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
// documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
// rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
// persons to whom the Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
// Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
// WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
// COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
// OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#include <string_view>

namespace aurora::webgpu {

// Goes after resampleShaderSource (gpu.cpp): its uniforms, its texture `t` and its sample_by_pixel / finish functions.
inline constexpr std::string_view fsr1ShaderSource = R"(
fn fsr_luma(c: vec3<f32>) -> f32 { return c.b * 0.5 + (c.r * 0.5 + c.g); }

struct EasuShape {
    dir: vec2<f32>,
    len: f32,
};

// one of the four positions around the sample: the direction and the strength of the edge there
fn easu_set(shape: EasuShape, w: f32, a: f32, b: f32, c: f32, d: f32, e: f32) -> EasuShape {
    let dir_x = d - b;
    let len_x = clamp(abs(dir_x) / max(max(abs(d - c), abs(c - b)), 0.00001), 0.0, 1.0);
    let dir_y = e - a;
    let len_y = clamp(abs(dir_y) / max(max(abs(e - c), abs(c - a)), 0.00001), 0.0, 1.0);
    return EasuShape(shape.dir + vec2<f32>(dir_x, dir_y) * w, shape.len + (len_x * len_x + len_y * len_y) * w);
}

// a tap of the stretched, turned kernel: its color times its weight, and its weight
fn easu_tap(offset: vec2<f32>, dir: vec2<f32>, len: vec2<f32>, lob: f32, clp: f32, c: vec3<f32>) -> vec4<f32> {
    let v = vec2<f32>(dot(offset, dir), dot(offset, vec2<f32>(-dir.y, dir.x))) * len;
    let d2 = min(dot(v, v), clp);
    let wb = 0.4 * d2 - 1.0;
    let wa = lob * d2 - 1.0;
    let w = (25.0 / 16.0 * wb * wb - (25.0 / 16.0 - 1.0)) * wa * wa;
    return vec4<f32>(c * w, w);
}

@fragment
fn fs_easu(in: VertexOutput) -> @location(0) vec4<f32> {
    let scale = vec2<f32>(textureDimensions(t)) / vec2<f32>(uniforms.frame_width, uniforms.frame_height);
    let at = floor(in.position.xy) * scale + (0.5 * scale - 0.5);
    let fp = floor(at);
    let pp = at - fp;
    let p = vec2<i32>(fp);
    //      b c
    //    e f g h
    //    i j k l
    //      n o
    let b = sample_by_pixel(p + vec2<i32>(0, -1)).rgb;
    let c = sample_by_pixel(p + vec2<i32>(1, -1)).rgb;
    let e = sample_by_pixel(p + vec2<i32>(-1, 0)).rgb;
    let f = sample_by_pixel(p).rgb;
    let g = sample_by_pixel(p + vec2<i32>(1, 0)).rgb;
    let h = sample_by_pixel(p + vec2<i32>(2, 0)).rgb;
    let i = sample_by_pixel(p + vec2<i32>(-1, 1)).rgb;
    let j = sample_by_pixel(p + vec2<i32>(0, 1)).rgb;
    let k = sample_by_pixel(p + vec2<i32>(1, 1)).rgb;
    let l = sample_by_pixel(p + vec2<i32>(2, 1)).rgb;
    let n = sample_by_pixel(p + vec2<i32>(0, 2)).rgb;
    let o = sample_by_pixel(p + vec2<i32>(1, 2)).rgb;
    let bl = fsr_luma(b); let cl = fsr_luma(c); let el = fsr_luma(e); let fl = fsr_luma(f);
    let gl = fsr_luma(g); let hl = fsr_luma(h); let il = fsr_luma(i); let jl = fsr_luma(j);
    let kl = fsr_luma(k); let ll = fsr_luma(l); let nl = fsr_luma(n); let ol = fsr_luma(o);

    var shape = EasuShape(vec2<f32>(0.0), 0.0);
    shape = easu_set(shape, (1.0 - pp.x) * (1.0 - pp.y), bl, el, fl, gl, jl);
    shape = easu_set(shape, pp.x * (1.0 - pp.y), cl, fl, gl, hl, kl);
    shape = easu_set(shape, (1.0 - pp.x) * pp.y, fl, il, jl, kl, nl);
    shape = easu_set(shape, pp.x * pp.y, gl, jl, kl, ll, ol);

    var dir = vec2<f32>(1.0, 0.0);
    let dir2 = dot(shape.dir, shape.dir);
    if (dir2 >= 1.0 / 32768.0) {
        dir = shape.dir / sqrt(dir2);
    }
    let len = (shape.len * 0.5) * (shape.len * 0.5);
    let stretch = dot(dir, dir) / max(abs(dir.x), abs(dir.y));
    let len2 = vec2<f32>(1.0 + (stretch - 1.0) * len, 1.0 - 0.5 * len);
    let lob = 0.5 + ((1.0 / 4.0 - 0.04) - 0.5) * len;
    let clp = 1.0 / lob;

    var sum = easu_tap(vec2<f32>(0.0, -1.0) - pp, dir, len2, lob, clp, b);
    sum += easu_tap(vec2<f32>(1.0, -1.0) - pp, dir, len2, lob, clp, c);
    sum += easu_tap(vec2<f32>(-1.0, 1.0) - pp, dir, len2, lob, clp, i);
    sum += easu_tap(vec2<f32>(0.0, 1.0) - pp, dir, len2, lob, clp, j);
    sum += easu_tap(vec2<f32>(0.0, 0.0) - pp, dir, len2, lob, clp, f);
    sum += easu_tap(vec2<f32>(-1.0, 0.0) - pp, dir, len2, lob, clp, e);
    sum += easu_tap(vec2<f32>(1.0, 1.0) - pp, dir, len2, lob, clp, k);
    sum += easu_tap(vec2<f32>(2.0, 1.0) - pp, dir, len2, lob, clp, l);
    sum += easu_tap(vec2<f32>(2.0, 0.0) - pp, dir, len2, lob, clp, h);
    sum += easu_tap(vec2<f32>(1.0, 0.0) - pp, dir, len2, lob, clp, g);
    sum += easu_tap(vec2<f32>(1.0, 2.0) - pp, dir, len2, lob, clp, o);
    sum += easu_tap(vec2<f32>(0.0, 2.0) - pp, dir, len2, lob, clp, n);
    let low = min(min(f, g), min(j, k));
    let high = max(max(f, g), max(j, k));
    return vec4<f32>(clamp(sum.rgb / sum.w, low, high), 1.0);
}

@fragment
fn fs_rcas(in: VertexOutput) -> @location(0) vec4<f32> {
    let p = vec2<i32>(in.position.xy);
    let b = sample_by_pixel(p + vec2<i32>(0, -1)).rgb;
    let d = sample_by_pixel(p + vec2<i32>(-1, 0)).rgb;
    let e = sample_by_pixel(p).rgb;
    let f = sample_by_pixel(p + vec2<i32>(1, 0)).rgb;
    let h = sample_by_pixel(p + vec2<i32>(0, 1)).rgb;
    let low = min(min(b, d), min(f, h));
    let high = max(max(b, d), max(f, h));
    // (as far as it goes without a color leaving 0..1)
    let hit_min = min(low, e) / max(4.0 * high, vec3<f32>(0.00001));
    let hit_max = (1.0 - max(high, e)) / min(4.0 * low - 4.0, vec3<f32>(-0.00001));
    let lobes = max(-hit_min, hit_max);
    let lobe = max(-(0.25 - 1.0 / 16.0), min(max(lobes.r, max(lobes.g, lobes.b)), 0.0)) * uniforms.sharpness;
    return finish((lobe * (b + d + f + h) + e) / (4.0 * lobe + 1.0));
}
)";

} // namespace aurora::webgpu
