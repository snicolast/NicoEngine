#version 460
// The sun's traced shadows (sun_trace.frag: one ray a pixel) smoothed over
// each penumbra, for the opaque world's colour (r3d.frag reads the mask).
// A penumbra is wider the farther the surface is from what casts it (the
// sun's disc seen past its edge): the rays around say how far that is, and
// the pixels within a share of that width on the surface are averaged. The
// width is taken along the surface's plane, so that a slanted surface gets
// a slanted disc too, and the pixels of other surfaces are left out (off
// its plane, or facing another way). Where the rays around all agree, fully
// lit or fully in shadow, the pixel keeps its own. DLAA averages what grain
// is left from image to image. The idea is Unreal Engine's shadow denoiser
// (its penumbra from the hit distance); none of its code.
// Output: r the light, g 1 where the colour pass takes it (0: it traces its own)
#extension GL_GOOGLE_include_directive : require
#include "sun_mask.glsl"
layout(set = 0, binding = 2) uniform sampler2D raw;   // sun_trace.frag: the light, how far away what took it is

layout(location = 0) out vec2 out_mask;

const int TAPS = 16;
const float MOST_PIXELS = 24.0;   // the widest the filter gets on the screen (wider, its taps would be too sparse)

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec4 n = texelFetch(normals, p, 0);
    if (n.a < 0.5 || !mask_inside(p)) {
        out_mask = vec2(1.0, 0.0);
        return;
    }
    float own = texelFetch(raw, p, 0).r;
    // The rays around, two pixels apart: whether they agree, and how far
    // away what they met is on average
    float lo = own, hi = own, far = 0.0, hits = 0.0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) {
            ivec2 q = p + 2 * ivec2(x, y);
            if (!mask_inside(q) || texelFetch(normals, q, 0).a < 0.5) continue;
            vec2 s = texelFetch(raw, q, 0).rg;
            lo = min(lo, s.r);
            hi = max(hi, s.r);
            if (s.g > 0.0) {
                far += s.g;
                hits += 1.0;
            }
        }
    if (hi - lo < 0.02 || hits == 0.0) {
        out_mask = vec2(own, 1.0);
        return;
    }
    vec3 P = mask_view_pos(p);
    // The filter's radius on the surface, and as many pixels on the screen:
    // under one, the penumbra is too narrow to need it
    float radius = far / hits * mask.sun.w * mask.misc.w;
    float pixels = radius * mask.proj.y * 0.5 * mask.rect.w / -P.z;
    if (pixels < 0.75) {
        out_mask = vec2(own, 1.0);
        return;
    }
    radius *= min(1.0, MOST_PIXELS / pixels);
    vec3 N = n.xyz;
    vec3 T = normalize(cross(abs(N.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), N));
    vec3 B = cross(N, T);
    // Off its plane by more than about this: another surface
    float near = 0.02 + 0.005 * -P.z;
    // The taps turned from pixel to pixel and from image to image
    float turn = 6.2831853 * mask_noise(gl_FragCoord.yx + vec2(11.0, 47.0) + 5.588238 * mod(mask.misc.x * 7.0, 64.0));
    float sum = own, weight = 1.0;
    for (int i = 0; i < TAPS; i++) {
        float a = float(i) * 2.3999632 + turn;
        vec2 d = vec2(cos(a), sin(a)) * sqrt((float(i) + 0.5) / float(TAPS));
        vec3 Q = P + (T * d.x + B * d.y) * radius;
        if (Q.z > -MASK_NEAR) continue;
        ivec2 q = mask_pixel(Q);
        if (!mask_inside(q) || q == p) continue;
        vec4 qn = texelFetch(normals, q, 0);
        if (qn.a < 0.5) continue;
        float off = dot(N, mask_view_pos(q) - P) / near;
        float facing = max(dot(N, qn.xyz), 0.0);
        facing *= facing;
        float w = facing * facing * exp(-off * off);
        sum += texelFetch(raw, q, 0).r * w;
        weight += w;
    }
    out_mask = vec2(sum / weight, 1.0);
}
