// Shared by ao.frag and ao_apply.frag: the depth of the game world (taken
// before the HUD viewports clear it) and the view-space position of a pixel.

layout(set = 0, binding = 0) uniform sampler2D depth_tex;   // reverse Z: near / -z_view, 0 = nothing
layout(set = 0, binding = 1) uniform sampler2D ao_tex;      // raw occlusion in a, bounced light in rgb (ao.frag)

layout(push_constant) uniform AmbientOcclusion {
    vec4 proj;     // world viewport projection: x scale, y scale, x offset, y offset (as drawn)
    vec4 rect;     // world viewport in target pixels: x, y, width, height
    vec4 params;   // radius (view units), strength, fog density, fog start
    vec4 misc;     // x: noise seed, y: largest radius in pixels, z: rays per pixel when traced (0 = from the depth),
                   // w: 1 = traced on the left half only (NICO_RT_SPLIT)
    vec4 gi;       // global illumination (traced): x strength (0 = off; negative: shown alone, for looking at it),
                   // y rays per pixel, z their reach (view units), w a turn of the rays (0: the same in every image)
    vec4 light;    // x: the world's ambient light; yz: the part of the targets drawn this image, from their
                   // top left corner, in pixels (smaller than them with the dynamic resolution: what lies
                   // beyond is an older image's); w: the traced rays gathered over time (ao_history.frag):
                   // the image's number, and in 64ths the rays each image traces (0: all, every image)
    vec4 up;      // world up in view space, camera height above the ground (0, 0, 0, 0: unknown)
    vec4 tune;     // the game's (R3DRenderer::set_occlusion_look): xy: the heights above the ground between
                   // which the occlusion fades out (y 0: at no height); z: how much the traced rays' hidden
                   // share darkens; w: 1 where those rays also meet the models that move, + 2 where they
                   // are no longer than the radius on screen (R3DRenderer::set_occlusion_reach)
} ao;

const float AO_NEAR = 1e-3;   // r3d_scene.cpp projection

// 1 where a point of the world (view space) may take part in the occlusion,
// fading to 0 high up where the game says so (ao.tune.xy): high above the
// ground its scenery is a stage set, a flat ceiling of foliage over a forest,
// the tops of painted backdrop walls, and occlusion there (and from there)
// only traces the corners where those planes meet
float ao_low(vec3 p) {
    if (ao.tune.y <= 0.0 || dot(ao.up.xyz, ao.up.xyz) < 0.5) return 1.0;
    return 1.0 - smoothstep(ao.tune.x, ao.tune.y, dot(p, ao.up.xyz) + ao.up.w);
}

// View-space position of the surface at a target pixel; z >= 0: no surface
vec3 ao_view_pos(vec2 frag) {
    if (any(lessThan(frag, vec2(0.0))) || any(greaterThanEqual(frag, ao.light.yz))) return vec3(0.0, 0.0, 1.0);
    float d = texelFetch(depth_tex, ivec2(frag), 0).r;
    if (d <= 0.0) return vec3(0.0, 0.0, 1.0);
    float z = -AO_NEAR / d;
    vec2 ndc = (floor(frag) + 0.5 - ao.rect.xy) / ao.rect.zw * 2.0 - 1.0;
    return vec3(-z * (ndc.x + ao.proj.z) / ao.proj.x, -z * (ndc.y + ao.proj.w) / ao.proj.y, z);
}
