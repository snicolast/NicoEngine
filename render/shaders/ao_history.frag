#version 450
// The traced ambient occlusion gathered over time (with motion vectors:
// DLAA or DLSS). Each image traces only a few of the rays of the spread, a
// different few in each image and in each pixel of a block of 2x2 (ao.frag,
// ao.light.w); here each texel adds them to its history, found where its
// surface was in the previous image (the motion vectors), so the shading is
// that of many rays at the cost of a few. (The idea of the ray traced
// occlusion in Unreal Engine and its denoiser: few rays a pixel, gathered
// over time.) As there, each image's rays are first averaged with those of
// the texels around on the same surface (they traced the other parts of the
// spread), over a wider patch where the history is short: added raw, a few
// rays each, the noise showed and changed in every image wherever the
// history was left (the edges of the leaves, a jungle of them, moving with
// DLAA's jitter). The history is left where that surface was not there
// before (its distance from the camera differs: it was hidden, or off
// screen). Where none of the four texels around the place it was in has its
// distance, the nearest of the twelve beyond them that has it is taken: the
// jitter moves a leaf's edge from texel to texel, and left there, the
// history of the leaves was lost in nearly every image. It is kept near the
// new average (within a quarter, or four times how much the texels around
// differ), so that what moves away does not leave its shade behind. (Kept
// within their range alone, with a few rays each the history went every
// time those rays all missed what casts a faint shade, and came back over
// the next images: the shading flickered wherever there was some.) Out: as
// ao.frag writes it (this image's bounced light; the occlusion, gathered),
// for ao_apply.frag; and, for the next image, how many images the texel
// holds and its distance.
layout(set = 0, binding = 0) uniform sampler2D depth_tex;      // reverse Z: near / -z_view, 0 = nothing
layout(set = 0, binding = 1) uniform sampler2D ao_tex;         // this image's raw occlusion (ao.frag)
layout(set = 0, binding = 2) uniform sampler2D motion_tex;     // pixels to where each surface was in the previous image
layout(set = 0, binding = 3) uniform sampler2D history_tex;    // the last image's out_ao
layout(set = 0, binding = 4) uniform sampler2D history_meta;   // the last image's out_meta

layout(push_constant) uniform AoHistory {
    vec4 size;   // xy: the part of the targets drawn this image, in full-size pixels; zw: the same of the last image
    vec4 p;      // x: the most images a texel gathers; y: 1 = no history (start, resize, the occlusion was off);
                 // z: how much the distance may differ, a share of it; w: 1 = show how many images each
                 // texel holds instead of the occlusion (NICO_AO_SHOW_HISTORY: dark where it is short)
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
    // How far the distance may be off: a share of it, or more on a surface
    // seen at a slant (a road going away), whose distance changes fast from
    // texel to texel
    float slope = max(abs(distance_at(min(px + ivec2(2, 0), full - 1)) - z), abs(distance_at(min(px + ivec2(0, 2), full - 1)) - z));
    if (slope > 0.5 * z) slope = 0.0;   // (an edge, not a slant)
    float tolerance = max(pc.p.z * z, 1.5 * slope);
    // Where it was in the last image, in that image's texels (each the top
    // left pixel of its 2x2 block), from the four around by how near they
    // are, those of the same surface only; failing them, the one of the
    // twelve around those whose distance is nearest, if near enough
    float hist = 0.0, count = 0.0, weight = 0.0;   // (count: the most any of them holds)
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
            count = max(count, m.x);
            weight += w;
        }
        if (weight <= 0.0) {
            float best = tolerance;
            for (int y = -1; y <= 2; y++)
                for (int x = -1; x <= 2; x++) {
                    if (x >= 0 && x <= 1 && y >= 0 && y <= 1) continue;   // (the four above)
                    ivec2 q = base + ivec2(x, y);
                    if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, last))) continue;
                    vec2 m = texelFetch(history_meta, q, 0).rg;
                    if (m.y <= 0.0 || abs(m.y - z) > best) continue;
                    best = abs(m.y - z);
                    hist = texelFetch(history_tex, q, 0).a;
                    count = m.x;
                    weight = 1.0;
                }
        }
    }
    // This image's rays with those of the texels around on the same surface
    // (by distance, as ao_apply.frag weighs them): their average, and how
    // much they differ. Over the 3x3 around where the history is long; over
    // the 5x5 where it is short or there is none, for more rays
    int r = weight > 0.0 && count >= 3.0 ? 1 : 2;
    float sum = 0.0, sum2 = 0.0, total = 0.0;
    for (int y = -r; y <= r; y++)
        for (int x = -r; x <= r; x++) {
            ivec2 q = clamp(t + ivec2(x, y), ivec2(0), halves - 1);
            float zq = distance_at(min(q * 2, full - 1));
            if (zq <= 0.0) continue;
            float w = exp(-abs(zq - z) / (0.08 * z));
            float s = texelFetch(ao_tex, q, 0).a;
            sum += s * w;
            sum2 += s * s * w;
            total += w;
        }
    float mean = sum / total;   // (total >= 1: this texel's own)
    float spread = 4.0 * sqrt(max(sum2 / total - mean * mean, 0.0)) + 0.25;
    float n = 1.0, open = mean;
    if (weight > 0.0) {
        hist = clamp(hist / weight, mean - spread, mean + spread);
        n = min(count + 1.0, pc.p.x);
        open = mix(hist, mean, 1.0 / n);
    }
    out_ao = vec4(now.rgb, pc.p.w > 0.5 ? n / pc.p.x : open);
    out_meta = vec2(n, z);
}
