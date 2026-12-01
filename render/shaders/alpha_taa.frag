#version 450
// The alpha of the 3D image (where the 2D background shows through) with
// DLAA: smoothed over time by a plain temporal filter. A second DLAA over the
// alpha did the same for 1.6 ms at 4K (RTX 5070 Ti), this about 0.25 ms
// (GitHub issue #14). The alpha is drawn with DLAA's sub-pixel
// jitter; each pixel blends the new value into its own history, found where
// the surface was in the previous image (the DLAA motion vectors) and kept
// within the range of the new 3x3 neighbourhood so it cannot ghost.
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
layout(set = 0, binding = 0) uniform sampler2D current;   // jittered alpha (grey view of the 3D image)
layout(set = 0, binding = 1) uniform sampler2D motion;    // pixels to where each surface was in the previous image
layout(set = 0, binding = 2) uniform sampler2D history;   // last image's result

layout(push_constant) uniform Taa {
    vec4 p;       // xy: texel size of the 3D image's targets; z: 1 = no history (start, resize); w: weight of the new value
    vec4 drawn;   // xy: the share of the targets drawn this image, from their top left corner (dynamic
                  // resolution: less than 1 where the 3D was drawn smaller; what lies beyond is an older image's)
} pc;

void main() {
    vec2 t = pc.p.xy, share = pc.drawn.xy, last = share - 0.5 * t;
    vec2 at = uv * share;   // (this pixel in the part drawn)
    float c = texture(current, at).r;
    float lo = c, hi = c;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) {
            if (x == 0 && y == 0) continue;
            float s = texture(current, min(at + t * vec2(x, y), last)).r;
            lo = min(lo, s);
            hi = max(hi, s);
        }
    // (the motion in pixels of the image drawn: over its share of the targets)
    vec2 back = uv + texture(motion, at).rg * t / share;
    if (pc.p.z > 0.5 || any(lessThan(back, vec2(0.0))) || any(greaterThan(back, vec2(1.0)))) {
        color = vec4(c);
        return;
    }
    float h = clamp(texture(history, back).r, lo, hi);
    color = vec4(mix(h, c, pc.p.w));
}
