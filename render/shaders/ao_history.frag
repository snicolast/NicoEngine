#version 450
// The traced ambient occlusion gathered over time (with motion vectors:
// DLAA or DLSS). Each image traces only a few of the rays of the spread, a
// different few in each image and in each pixel of a block of 2x2 (ao.frag,
// ao.light.w); here each texel adds them to its history, found where its
// surface was in the previous image (the motion vectors), so the shading is
// that of many rays at the cost of a few. (The idea of the ray traced
// occlusion in Unreal Engine and its denoiser: few rays a pixel, gathered
// over time.) The history is left where that surface was not there before
// (its distance from the camera differs: it was hidden, or off screen), and
// kept within the range of the new 3x3 texels, so that what moves away does
// not leave its shade behind. Out: as ao.frag writes it (this image's
// bounced light; the occlusion, gathered), for ao_apply.frag; and, for the
// next image, how many images the texel holds and its distance.
layout(set = 0, binding = 0) uniform sampler2D depth_tex;      // reverse Z: near / -z_view, 0 = nothing
layout(set = 0, binding = 1) uniform sampler2D ao_tex;         // this image's raw occlusion (ao.frag)
layout(set = 0, binding = 2) uniform sampler2D motion_tex;     // pixels to where each surface was in the previous image
layout(set = 0, binding = 3) uniform sampler2D history_tex;    // the last image's out_ao
layout(set = 0, binding = 4) uniform sampler2D history_meta;   // the last image's out_meta

layout(push_constant) uniform AoHistory {
    vec4 size;   // xy: the part of the targets drawn this image, in full-size pixels; zw: the same of the last image
    vec4 p;      // x: the most images a texel gathers; y: 1 = no history (start, resize, the occlusion was off);
                 // z: how much the distance may differ, a share of it
} pc;

layout(location = 0) out vec4 out_ao;
layout(location = 1) out vec2 out_meta;   // images gathered, distance from the camera (0: nothing there)

const float AO_NEAR = 1e-3;   // r3d_scene.cpp projection

float distance_at(ivec2 px) {
    float d = texelFetch(depth_tex, px, 0).r;
    return d > 0.0 ? AO_NEAR / d : 0.0;
}

void main() {
    ivec2 t = ivec2(gl_FragCoord.xy);
    vec4 now = texelFetch(ao_tex, t, 0);
    ivec2 full = ivec2(pc.size.xy), halves = (full + 1) / 2;
    ivec2 px = min(t * 2, full - 1);   // the full-size pixel this texel was taken at (ao.frag)
    float z = distance_at(px);
    if (z <= 0.0) {   // no 3D here
        out_ao = now;
        out_meta = vec2(0.0);
        return;
    }
    // The range of the new texels around
    float lo = now.a, hi = now.a;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) {
            if (x == 0 && y == 0) continue;
            float s = texelFetch(ao_tex, clamp(t + ivec2(x, y), ivec2(0), halves - 1), 0).a;
            lo = min(lo, s);
            hi = max(hi, s);
        }
    // How far the distance may be off: a share of it, or more on a surface
    // seen at a slant (a road going away), whose distance changes fast from
    // texel to texel
    float slope = max(abs(distance_at(min(px + ivec2(2, 0), full - 1)) - z), abs(distance_at(min(px + ivec2(0, 2), full - 1)) - z));
    if (slope > 0.5 * z) slope = 0.0;   // (an edge, not a slant)
    float tolerance = max(pc.p.z * z, 1.5 * slope);
    // Where it was in the last image, in that image's texels (each the top
    // left pixel of its 2x2 block), from the four around by how near they
    // are, those of the same surface only
    float hist = 0.0, count = 0.0, weight = 0.0;
    if (pc.p.y < 0.5) {
        vec2 back = (vec2(px) + 0.5 + texelFetch(motion_tex, px, 0).rg) * (pc.size.zw / pc.size.xy);
        vec2 h = (back - 0.5) * 0.5;
        ivec2 base = ivec2(floor(h)), last = (ivec2(pc.size.zw) + 1) / 2;
        vec2 f = h - vec2(base);
        for (int i = 0; i < 4; i++) {
            ivec2 o = ivec2(i & 1, i >> 1), q = base + o;
            if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, last))) continue;
            vec2 m = texelFetch(history_meta, q, 0).rg;
            if (m.y <= 0.0 || abs(m.y - z) > tolerance) continue;
            float w = (o.x == 0 ? 1.0 - f.x : f.x) * (o.y == 0 ? 1.0 - f.y : f.y) + 1e-4;
            hist += texelFetch(history_tex, q, 0).a * w;
            count += m.x * w;
            weight += w;
        }
    }
    if (weight <= 0.0) {   // new here: this image's rays alone (ao_apply.frag smooths them)
        out_ao = now;
        out_meta = vec2(1.0, z);
        return;
    }
    hist = clamp(hist / weight, lo, hi);
    // (found only partly, on an edge: worth fewer images)
    float n = min(count / weight * min(weight * 2.0, 1.0) + 1.0, pc.p.x);
    out_ao = vec4(now.rgb, mix(hist, now.a, 1.0 / n));
    out_meta = vec2(n, z);
}
