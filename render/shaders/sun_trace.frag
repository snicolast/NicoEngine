#version 460
// The sun's traced shadows over the opaque world, one ray a pixel
// (R3DRenderer::record_sun_mask): towards a point of the sun's disc, another
// one in every image (DLAA averages them), and how far away what it met is,
// for how wide the penumbra is there (sun_filter.frag smooths over it). The
// idea is Unreal Engine's ray traced shadows (one ray a pixel, and its hit
// distance for the denoiser); none of its code.
// Output: r the light that came (0 behind something solid, in between
// through foliage), g how far away what took some of it is (0: nothing did)
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_ray_query : require
#include "sun_mask.glsl"
// The 3D pass's descriptor set, as set 1: the texture RAM and the texture pack
// for the cut-out triangles, the acceleration structure and the cut-outs
layout(set = 1, binding = 0) uniform usampler2D texture_ram;
layout(set = 1, binding = 1) uniform sampler2D replacements[];
#define RT_SET 1
#include "raytrace.glsl"
#include "sun_rays.glsl"

layout(location = 0) out vec2 out_sun;

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec4 n = texelFetch(normals, p, 0);
    if (n.a < 0.5 || !mask_inside(p)) {   // not traced here (sun_filter.frag leaves it out)
        out_sun = vec2(1.0, 0.0);
        return;
    }
    // (2: one of the models that move, as r3d.frag's sun_rays)
    SunRays r = sun_rays_at(mask_view_pos(p), n.xyz, mask.sun.xyz, n.a > 1.5);
    // The point of the disc: spread over it among the pixels around, and
    // moved on in each image
    float image = mask.misc.x;
    float a = 6.2831853 * mask_noise(gl_FragCoord.xy + 5.588238 * mod(image, 64.0));
    float out_share = sqrt(fract(mask_noise(gl_FragCoord.yx + vec2(31.0, 17.0)) + 0.618034 * image));
    float hit;
    float light = sun_light_hit(r, sun_dir(r, a, out_share * mask.sun.w), false, hit);
    out_sun = vec2(light, light < 1.0 ? max(hit, 1e-3) : 0.0);
}
