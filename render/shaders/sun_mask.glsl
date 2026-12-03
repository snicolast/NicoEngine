// Shared by sun_trace.frag and sun_filter.frag: the sun's traced shadows
// over the opaque world, drawn between its depth and its colour
// (R3DRenderer::record_sun_mask), and read by its colour (r3d.frag).

layout(set = 0, binding = 0) uniform sampler2D depth_tex;   // reverse Z: near / -z_view, 0 = nothing
// The 3D image as its opaque world's depth left it (r3d.frag's
// DEPTH_PREPASS): xyz the surface's normal (view space, normalised), a 1
// where its shadow is traced here, 2 the same on one of the models that
// move, 0 where it is not (the colour pass traces its own, or has none)
layout(set = 0, binding = 1) uniform sampler2D normals;

layout(push_constant) uniform SunMask {
    vec4 proj;   // the world viewport's projection: x scale, y scale, x offset, y offset (as drawn)
    vec4 rect;   // the world viewport in target pixels: x, y, width, height
    vec4 sun;    // xyz towards the sun (view space, normalised), w the size of its disc (tangent of its radius)
    vec4 misc;   // x the image's number (another point of the disc in each), yz the part of the targets drawn
                 // this image, from their top left corner, in pixels; w the filter's width, a share of the penumbra's
} mask;

const float MASK_NEAR = 1e-3;   // r3d_scene.cpp projection

// Inside the part of the targets drawn and the world viewport (another one
// beside it, as a second player's, is drawn with another projection: its
// colour traces its own)
bool mask_inside(ivec2 p) {
    vec2 c = vec2(p) + 0.5;
    return all(greaterThanEqual(p, ivec2(0))) && all(lessThan(p, ivec2(mask.misc.yz))) &&
           all(greaterThanEqual(c, mask.rect.xy)) && all(lessThan(c, mask.rect.xy + mask.rect.zw));
}

// View-space position of the surface at a target pixel (inside, and with a surface)
vec3 mask_view_pos(ivec2 p) {
    float z = -MASK_NEAR / max(texelFetch(depth_tex, p, 0).r, 1e-12);
    vec2 ndc = (vec2(p) + 0.5 - mask.rect.xy) / mask.rect.zw * 2.0 - 1.0;
    return vec3(-z * (ndc.x + mask.proj.z) / mask.proj.x, -z * (ndc.y + mask.proj.w) / mask.proj.y, z);
}

// The pixel where a point of view space lands
ivec2 mask_pixel(vec3 q) {
    vec2 ndc = vec2(q.x * mask.proj.x, q.y * mask.proj.y) / -q.z - mask.proj.zw;
    return ivec2(floor(mask.rect.xy + (ndc * 0.5 + 0.5) * mask.rect.zw));
}

// Noise 0..1 that differs from each pixel to its neighbours (interleaved gradient noise)
float mask_noise(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
