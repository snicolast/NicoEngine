#version 460
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_GOOGLE_include_directive : require
#ifdef RAY_TRACING
#extension GL_EXT_ray_query : require
#endif
// Real3D polygon shading: texture decode from the raw 16-bit texture RAM,
// sun + ambient lighting, fixed shading, specular and fog
// (docs/real3d_spec.md sections 6 and 7). Textures are filtered with the
// mip levels the game uploads (trilinear) plus anisotropic taps.
layout(location = 0) in vec3 view_pos;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 color;
layout(location = 4) flat in uint tex;
layout(location = 5) flat in uint flags;
layout(location = 6) in vec3 params;
layout(location = 7) flat in uint replace;
layout(location = 8) in vec4 clip_now;
layout(location = 9) in vec4 clip_before;
layout(location = 10) in vec4 dust_light;   // DUST: the light bounced onto it (rgb) and how much of the sun reaches it (a), r3d.vert
layout(location = 11) flat in uint surface;  // the renderer's own rule for it (R3DVertex::surface, SURFACE_* in r3d_texture.glsl)

layout(set = 0, binding = 0) uniform usampler2D texture_ram;   // 2048x2048 R16_UINT
layout(set = 0, binding = 1) uniform sampler2D replacements[];   // texture pack, RGBA8 with mips

layout(push_constant) uniform Viewport {
    mat4 proj;
    vec4 sun;
    vec4 fog_color;
    vec4 params;
    vec4 quality;
} vp;

layout(set = 1, binding = 0) uniform sampler2D shadow_map;     // sun shadows (depth seen from the sun)
layout(set = 1, binding = 1) uniform sampler2D scene_depth;    // the opaque world's depth (soft particles)
layout(set = 1, binding = 2) uniform sampler2D car_probes;     // the cars' light probes (car_probe.frag)
layout(set = 1, binding = 3) uniform sampler2D layer2d_back;   // the 2D layer behind, for the haze (haze_appears)

#define ATMOSPHERE_BINDING 2
#define ATMOSPHERE_BACKDROP
#include "atmosphere.glsl"

layout(location = 0) out vec4 out_color;
layout(location = 1) out vec4 out_motion;   // DLAA only: pixels from here to the previous image; w how much
                                            // of it a see-through surface lays over what is behind (blended)
layout(location = 2) out vec4 out_glow;     // bloom: the bright part of luminous world surfaces

// The opaque surfaces' depth drawn first (R3DRenderer::opaque_prepass_):
// only what decides whether a fragment is kept, so the colour pass after it
// shades each pixel once, its nearest surface, rather than every one drawn
// over another (in a jungle, leaves behind leaves, each tracing its rays to
// the sun)
layout(constant_id = 0) const bool DEPTH_PREPASS = false;

#include "r3d_texture.glsl"
#ifdef RAY_TRACING
#define RT_SET 0
#include "raytrace.glsl"
#endif

// Sun shadows (not in the original): how much of the sun reaches this point
// of the game world, 0..1, from the shadow map drawn from the sun this frame
bool sun_shadowed() {
    return atm.shadow.x > 0.0 && vp.sun.w > 0.0 && surface != SURFACE_SKY &&
           ((flags & (WORLD | NO_SHADOW)) == WORLD || ((flags & CAR) != 0u && atm.car_shadow.x > 0.0));
}
#ifdef RAY_TRACING
// Whether they are traced here (traced_shadow) instead
// (rt.x 2: on the left half only, for comparing: NICO_RT_SPLIT)
bool sun_traced() {
    return sun_shadowed() && (atm.rt.x > 1.5 ? gl_FragCoord.x * atm.backdrop.x < 0.5 : atm.rt.x > 0.0);
}
#endif
float sun_shadow(vec3 n) {
    if (!sun_shadowed()) return 1.0;
    float nl = length(n);
    vec3 pos = view_pos + (nl > 0.0 ? n / nl : vec3(0.0)) * atm.shadow.z;
    vec4 lc = atm.shadow_matrix * vec4(pos, 1.0);
    vec2 uv = lc.xy * 0.5 + 0.5;
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))) || lc.z <= 0.0) return 1.0;
    // 4x4 texels around the point, compared one by one and weighted by where
    // the point falls between them: a 3x3 box over bilinear comparisons (a
    // tent), so the edge slides smoothly from texel to texel. (An even 4x4
    // average was constant within each texel: the edges came out as stairs
    // the size of a texel, in bands of grey, without ray tracing.)
    vec2 size = vec2(1.0 / atm.shadow.y);
    vec2 st = uv * size - 0.5;
    vec2 b = floor(st), f = st - b;
    float wx[4] = float[4](1.0 - f.x, 1.0, 1.0, f.x);   // texels b-1 .. b+2
    float wy[4] = float[4](1.0 - f.y, 1.0, 1.0, f.y);
    float shade = 0.0;
    for (int y = 0; y < 2; y++)
        for (int x = 0; x < 2; x++) {
            // The 2x2 texels from (b-1, b-1) + 2 * (x, y): gathered at their shared corner
            vec4 d = textureGather(shadow_map, (b + 2.0 * vec2(x, y)) / size, 0);
            vec4 hit = vec4(greaterThan(d, vec4(lc.z + atm.shadow.w)));
            // Space: a caster far in front of the surface (a ship before a
            // planet or a station) is not near enough to shadow it
            if (atm.space.x > 0.0) hit *= vec4(lessThan(d, vec4(lc.z + atm.space.x)));
            // textureGather's order: x (0,1), y (1,1), z (1,0), w (0,0)
            shade += hit.w * wx[2 * x] * wy[2 * y] + hit.z * wx[2 * x + 1] * wy[2 * y] +
                     hit.x * wx[2 * x] * wy[2 * y + 1] + hit.y * wx[2 * x + 1] * wy[2 * y + 1];
        }
    float lit = 1.0 - shade / 9.0;
    // Fades out towards the edge of the shadow map
    vec2 edge = min(uv, 1.0 - uv);
    float fade = smoothstep(0.0, 0.08, min(edge.x, edge.y));
    return mix(1.0, lit, atm.shadow.x * fade);
}

// Light probes on the cars (not in the original): the sun and the sky at the
// car this pixel is on (CAR: the cars in viewports of their own, which take
// none of the world's shadows), from its three slices along it (rear,
// middle, front: car_probe.frag) blended by where along the car the pixel
// lies. (1, 1) elsewhere, or with them off
vec2 car_light() {
    int cars = int(atm.car_probe.x + 0.5);
    if (cars == 0 || (flags & CAR) == 0u) return vec2(1.0);
    // The car whose middle is nearest (each car's own viewport: they are far
    // apart next to their size)
    int best = 0;
    float nearest = 1e30;
    for (int c = 0; c < CAR_PROBE_CARS; c++) {
        if (c >= cars) break;
        vec3 d = view_pos - atm.car_box[c * 3].xyz;
        if (dot(d, d) < nearest) nearest = dot(d, d), best = c;
    }
    vec4 box = atm.car_box[best * 3];
    float along = dot(view_pos - box.xyz, atm.car_box[best * 3 + 1].xyz) / max(0.6 * box.w, 0.01);
    float x = clamp(along, -1.0, 1.0) + 1.0;   // 0 the rear slice, 1 the middle, 2 the front
    int i = min(int(x), 1);
    vec2 a = texelFetch(car_probes, ivec2(best * CAR_PROBES + i, 0), 0).rg;
    vec2 b = texelFetch(car_probes, ivec2(best * CAR_PROBES + i + 1, 0), 0).rg;
    vec2 l = clamp(mix(a, b, x - float(i)), 0.0, 1.0);
    return vec2(mix(1.0, l.x, atm.car_probe.y), mix(1.0, l.y, atm.car_probe.z));
}

#ifdef RAY_TRACING
// Sun shadows traced through the world: a few rays spread over the sun's
// disc, so the shadow is sharp where the caster touches the ground and
// softens with distance from it. Most pixels are fully lit or fully in
// shadow: only the penumbra takes them all. It is found with four rays at
// the rim of the disc, a quarter turn apart: where they all agree the point
// is fully lit or fully in shadow. (Two rays from the middle of the disc, as
// at first, cut the penumbra short: ragged, grainy edges.) Each pixel traces
// two of the four, opposite each other, and its neighbours to the side and
// above or below the other two (sun_probe); main() compares them across each
// block of 2x2 pixels, so half the rays find the same penumbra
struct SunRays {
    vec3 origin, near, L, X, Y;
    float turn;
    bool apart;
};
SunRays sun_rays(vec3 n) {
    SunRays r;
    float nl = length(n);
    vec3 N = nl > 0.0 ? n / nl : vec3(0.0);
    // (the cars in viewports of their own: towards the world's sun, whose
    // shadows they take, rather than the one the game lights them with)
    r.L = normalize((flags & CAR) != 0u ? atm.sun.xyz : vp.sun.xyz);
    // Off the surface by a little more as it gets farther (depth precision),
    // and more on surfaces the sun grazes (boards and walls side-on to it), whose
    // rays otherwise met the surface itself: dark specks
    float graze = 1.0 + 3.0 * (1.0 - clamp(abs(dot(N, r.L)), 0.0, 1.0));
    vec3 off = (N * 1.5 * graze + r.L * 0.5) * (0.02 + 0.0015 * length(view_pos));
    r.origin = view_pos + off;
    // That lift grows to half a metre and more on the road 100 m away under a
    // low sun, above the underside of a car standing there: the far cars cast
    // no shadow around their tyres, or none at all, and seemed to hover. Where
    // it is more than 15 cm the models that move (the cars, the people) are
    // traced apart, from 15 cm off the surface: nothing of the scenery is
    // among them to meet the ray at once. (Not for their own surfaces, which would)
    float reach = length(off);
    float lift = 0.15 * atm.world_look.x;
    r.apart = reach > lift && (flags & (ACTOR | CAR)) == 0u;
    r.near = view_pos + off * (lift / max(reach, lift));
    r.X = normalize(cross(abs(r.L.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), r.L));
    r.Y = cross(r.L, r.X);
    // The same spread for every pixel (turned each image only with DLAA,
    // which averages it): turned per pixel, the penumbra was a pattern of dots
    // fixed to the screen, which crawled over the scenery as the camera moved
    r.turn = atm.rt.w * 6.2831853;
    return r;
}
// How much of the sun's light comes from the point of its disc at the angle
// a, the share `radius` of the way out from its middle: 1, 0 behind something
// solid, in between through foliage
float sun_ray(SunRays r, float a, float radius) {
    vec3 dir = normalize(r.L + (r.X * cos(a) + r.Y * sin(a)) * radius);
    // (a car in a viewport of its own: the scenery only, not its own bodywork
    // nor the other cars)
    // (in space: what is near, not a planet far behind, atm.space.y)
    float range = atm.space.y > 0.0 ? atm.space.y : rt_sun_range();
    const uint RT_HISTORY = 16u;   // R3DRayTracer::RT_HISTORY
    const uint casters = RT_LOW | RT_HISTORY;
    if ((flags & CAR) != 0u) return rt_light(r.origin, dir, range, casters);
    if (!r.apart) return rt_light(r.origin, dir, range, casters | RT_ACTOR);
    float light = rt_light(r.origin, dir, range, casters);
    return light > 0.0 ? light * rt_light(r.near, dir, min(range, 60.0 * atm.world_look.x), RT_ACTOR) : 0.0;
}
// (A fractional part in rt.z: every pixel traces the four rim rays itself, as before, for comparing)
bool sun_probe_alone() { return fract(atm.rt.z) > 0.4; }
// (a smaller one: only the rays inside the disc are every pixel's own; without DLAA, see sun_disc)
bool sun_disc_alone() { return fract(atm.rt.z) > 0.1; }
float sun_pair() { return float((int(gl_FragCoord.x) + int(gl_FragCoord.y)) & 1); }
// The light of this pixel's two rim rays: x their sum (0 to 2), y how far apart they are
vec2 sun_probe(vec3 n) {
    SunRays r = sun_rays(n);
    float a = r.turn + sun_pair() * 1.5707963;
    float one = sun_ray(r, a, atm.rt.y), other = sun_ray(r, a + 3.1415927, atm.rt.y);
    if (!sun_probe_alone()) return vec2(one + other, abs(one - other));
    float third = sun_ray(r, a + 1.5707963, atm.rt.y), fourth = sun_ray(r, a + 4.7123890, atm.rt.y);
    return vec2(0.5 * (one + other + third + fourth),
                max(max(one, other), max(third, fourth)) - min(min(one, other), min(third, fourth)));
}
// +1: this pixel's neighbour in its block of 2x2 is the next pixel, -1: the one before
vec2 sun_first() { return vec2(1.0) - 2.0 * vec2(ivec2(gl_FragCoord.xy) & 1); }
// The rays over the inside of the disc (a golden-angle spiral), in the
// penumbra only. With DLAA they too are shared across each block of 2x2
// pixels: every pixel traces a quarter of them, a different one each, and
// main() adds the quarters of the pixel beside it and of the one above or
// below (the dappled shade of a row of trees is all penumbra: every pixel
// tracing them all, the start of the mountain took half as long again to
// draw as the rest of it). Each pixel of the block then has three quarters,
// not the same three: DLAA, which turns the rays every image, evens them
// out. Without it every pixel traces them all (shared, the penumbra was a
// pattern of dots). (All four quarters for the whole block, through the
// pair's sum: its shadows' sharp edges came out in steps of two pixels)
// probe: sun_probe here; across: its sum's change to the pixel beside and to
// the one above or below in the block of 2x2
// x: the light of this pixel's quarter, y: how many rays that is (where the
// rim rays agree: their mean, as that many), z: 1 in the penumbra, w: the
// light of the four rim rays
vec4 sun_disc(vec3 n, vec2 probe, vec2 across) {
    int quarter = max((int(atm.rt.z) - 4) / 4, 0);
    // The four rim rays (two here, two each in the neighbours) all but agree:
    // lit, in shadow, or in the even half-light under foliage; their mean
    if (sun_probe_alone()) across = vec2(0.0);
    if (max(probe.y, max(abs(across.x), abs(across.y))) <= 0.12) {
        float mean = (3.0 * probe.x + dot(sun_first(), across)) / 6.0;
        return vec4(mean * float(quarter), float(quarter), 0.0, mean * 4.0);
    }
    // The penumbra: the other two rim rays, then its quarter of the disc
    SunRays r = sun_rays(n);
    float rim = probe.x;
    if (sun_probe_alone()) {
        rim *= 2.0;
    } else {
        float a = r.turn + (1.0 - sun_pair()) * 1.5707963;
        rim += sun_ray(r, a, atm.rt.y) + sun_ray(r, a + 3.1415927, atm.rt.y);
    }
    bool alone = sun_disc_alone();
    ivec2 at = ivec2(gl_FragCoord.xy) & 1;
    int from = alone ? 0 : at.x + 2 * at.y, stride = alone ? 1 : 4, count = quarter * 4;
    float lit = 0.0;
    for (int i = from; i < count; i += stride)
        lit += sun_ray(r, float(i) * 2.3999632 + r.turn, sqrt((float(i) + 0.5) / float(count)) * atm.rt.y);
    return vec4(alone ? lit * 0.25 : lit, float(quarter), 1.0, rim);
}
// disc: sun_disc here; block: the light and the count of the disc's rays of
// this pixel and its two neighbours in the block of 2x2 (a pixel the sun's
// rays were not traced for has none)
float traced_shadow(vec4 disc, vec2 block) {
    int rays = int(atm.rt.z);
    if (disc.z == 0.0 || rays < 8) return mix(1.0, disc.w * 0.25, atm.shadow.x);
    vec2 all = sun_disc_alone() ? disc.xy : block;
    // (the rim's four rays count as four of them all, as when one pixel traced them)
    return mix(1.0, (disc.w + all.x / max(all.y, 1.0) * float(rays - 4)) / float(rays), atm.shadow.x);
}
#endif

vec4 fetch(ivec2 base, ivec2 size, ivec2 c, uint fmt) {
    c.x = wrap(c.x, size.x, (flags & MIRROR_U) != 0u);
    c.y = wrap(c.y, size.y, (flags & MIRROR_V) != 0u);
    ivec2 p = ivec2((base.x + c.x) & 2047, (base.y & 1024) | ((base.y + c.y) & 1023));
    vec4 t = decode(texelFetch(texture_ram, p, 0).r, fmt);
    // Polygons without texture alpha show every texel, including the ones
    // marked transparent: their colour must survive the premultiplied filter
    if ((flags & (TEX_ALPHA | ALPHA_TEST)) == 0u) t.a = 1.0;
    return t;
}

// Mip level positions inside a texture page (spec 6.4)
const int MIP_X[12] = int[](0, 1024, 1536, 1792, 1920, 1984, 2016, 2032, 2040, 2044, 2046, 2047);
const int MIP_Y[11] = int[](0, 512, 768, 896, 960, 992, 1008, 1016, 1020, 1022, 1023);

// Bilinear sample of one mip level; st in level-0 texels. Premultiplied
// result: the colour of transparent texels (often sky blue in the texture
// data) must not bleed into the edges of foliage.
vec4 bilinear(ivec2 base, ivec2 size, vec2 st, int level, uint fmt) {
    ivec2 b = ivec2(MIP_X[level] + (base.x >> level), (base.y & 1024) | (MIP_Y[level] + ((base.y & 1023) >> level)));
    ivec2 s = max(size >> level, ivec2(1));
    vec2 p = st / float(1 << level) - 0.5;
    ivec2 i0 = ivec2(floor(p));
    vec2 f = p - vec2(i0);
    ivec2 i1 = i0 + 1;
    // Axes without wrap smoothing (and all of an alpha-tested texture) repeat
    // without blending across the edge: both taps stay in the repetition the
    // sample falls in (spec 6.6)
    bvec2 smooth_edge = bvec2((flags & SMOOTH_U) != 0u, (flags & SMOOTH_V) != 0u);
    if ((flags & ALPHA_TEST) != 0u) smooth_edge = bvec2(false);
    ivec2 first = ivec2(floor((p + 0.5) / vec2(s))) * s;
    for (int k = 0; k < 2; k++)
        if (!smooth_edge[k]) {
            i0[k] = clamp(i0[k], first[k], first[k] + s[k] - 1);
            i1[k] = clamp(i1[k], first[k], first[k] + s[k] - 1);
        }
    vec4 a = fetch(b, s, i0, fmt);
    vec4 bb = fetch(b, s, ivec2(i1.x, i0.y), fmt);
    vec4 c = fetch(b, s, ivec2(i0.x, i1.y), fmt);
    vec4 d = fetch(b, s, i1, fmt);
    a.rgb *= a.a;
    bb.rgb *= bb.a;
    c.rgb *= c.a;
    d.rgb *= d.a;
    return mix(mix(a, bb, f.x), mix(c, d, f.x), f.y);
}

// Surface relief (Extras::relief; a game asks for it): the texture's own
// light and dark read as height, so the light, the shadows and the rim pick
// out the grain of stone, bark, sheet metal and skin. Brightness at an
// offset (uv units)
float relief_height(vec2 offset, int level) {
    ivec2 base = ivec2(int(tex & 2047u), int((tex >> 11) & 2047u));
    ivec2 size = ivec2(32 << int((tex >> 22) & 7u), 32 << int((tex >> 25) & 7u));
    vec4 s = bilinear(base, size, (uv + offset) * vec2(size), level, (tex >> 28) & 15u);
    s.rgb = s.a > 0.0 ? s.rgb / s.a : vec3(0.0);
    return dot(s.rgb, vec3(0.2126, 0.7152, 0.0722));
}

// The normal tilted by the texture's height slopes, in the surface's own
// frame worked out from the screen derivatives (no tangents in the data),
// fading out by atm.relief.y from the camera
vec3 relief_normal(vec3 n, float h0, vec3 dpx, vec3 dpy, vec2 duv_dx, vec2 duv_dy) {
    float strength = atm.relief.x * clamp(1.0 - (-view_pos.z) / atm.relief.y, 0.0, 1.0);
    float nl = length(n);
    if (strength <= 0.0 || nl <= 0.0) return n;
    vec3 N = n / nl;
    vec2 size = vec2(32 << int((tex >> 22) & 7u), 32 << int((tex >> 25) & 7u));
    // One step = the pixel's footprint (at least a texel), at the matching mip level
    vec2 footprint = max(abs(duv_dx), abs(duv_dy)) * size;
    float texels = max(max(footprint.x, footprint.y), 1.0);
    int max_level = max(findMSB(int(min(size.x, size.y))) - 1, 0);
    int level = clamp(int(floor(log2(texels))), 0, max_level);
    float hu = relief_height(vec2(texels / size.x, 0.0), level);
    float hv = relief_height(vec2(0.0, texels / size.y), level);
    vec3 dp2perp = cross(dpy, N), dp1perp = cross(N, dpx);
    vec3 T = dp2perp * duv_dx.x + dp1perp * duv_dy.x;
    vec3 B = dp2perp * duv_dx.y + dp1perp * duv_dy.y;
    float inv = inversesqrt(max(max(dot(T, T), dot(B, B)), 1e-30));
    vec3 tilted = normalize(N - strength * ((hu - h0) * T * inv + (hv - h0) * B * inv));
    return tilted * nl;
}

// duv_dx/duv_dy: screen-space derivatives of uv, taken in uniform control flow
vec4 sample_texture(vec2 duv_dx, vec2 duv_dy) {
    if (replace != 0u) {   // texture pack image: hardware trilinear + anisotropic filtering
        vec2 u = uv;
        if ((flags & MIRROR_U) != 0u) { float m = mod(u.x, 2.0); u.x = m > 1.0 ? 2.0 - m : m; }
        if ((flags & MIRROR_V) != 0u) { float m = mod(u.y, 2.0); u.y = m > 1.0 ? 2.0 - m : m; }
        vec4 c = textureGrad(replacements[nonuniformEXT(replace & 0xFFFFu)], u, duv_dx, duv_dy);
        uint dirt = replace >> 16;   // the game's dirt over it (texture_pack.h): colour and amount
        if (dirt != 0u) {
            vec4 d = textureGrad(replacements[nonuniformEXT(dirt)], u, duv_dx, duv_dy);
            c.rgb = mix(c.rgb, d.rgb, d.a);
        }
        return c;
    }
    ivec2 base = ivec2(int(tex & 2047u), int((tex >> 11) & 2047u));
    ivec2 size = ivec2(32 << int((tex >> 22) & 7u), 32 << int((tex >> 25) & 7u));
    uint fmt = (tex >> 28) & 15u;
    vec2 st = uv * vec2(size);
    vec4 sum;
    // (below 0: a pass that leaves something out, r3d.vert's never_drawn)
    float max_aniso = vp.quality.y >= 0.0 ? vp.quality.y : vp.quality.y > -1000.0 ? -1.0 - vp.quality.y : -1001.0 - vp.quality.y;
    if (max_aniso < 1.0) {
        sum = bilinear(base, size, st, 0, fmt);   // original look: base level only
    } else {
        // Footprint of the pixel in level-0 texels: the long axis gets several
        // taps, the short one picks the mip level. No more than eight to a
        // texel: near the eye a pixel is a small part of one, and the taps
        // all read the same four texels (two for a picture facing the eye,
        // up to max_aniso on the ground at one's feet)
        vec2 dx = duv_dx * vec2(size), dy = duv_dy * vec2(size);
        float lx = length(dx), ly = length(dy);
        float pmax = max(lx, ly), pmin = max(min(lx, ly), 1e-6);
        float taps = clamp(ceil(min(pmax / pmin, pmax * 8.0)), 1.0, max_aniso);
        // Levels are stored while both sides are >= 4 before halving
        int max_level = max(findMSB(min(size.x, size.y)) - 1, 0);
        float lod = clamp(log2(max(pmax / taps, 1e-6)), 0.0, float(max_level));
        int l0 = int(floor(lod));
        int l1 = min(l0 + 1, max_level);
        float lf = lod - float(l0);
        vec2 axis = lx > ly ? dx : dy;
        sum = vec4(0.0);
        int n = int(taps);
        for (int i = 0; i < n; i++) {
            vec2 p = st + axis * ((float(i) + 0.5) / taps - 0.5);
            vec4 s = bilinear(base, size, p, l0, fmt);
            if (lf > 0.0 && l1 != l0) s = mix(s, bilinear(base, size, p, l1, fmt), lf);
            sum += s;
        }
        sum /= taps;
    }
    sum.rgb = sum.a > 0.0 ? sum.rgb / sum.a : vec3(0.0);
    return sum;
}

// Global illumination (not in the original): the colour of the ambient
// light on a surface facing `n`. It is the light of the sky: blue from
// straight above, the pale colour of the horizon from the sides, and from
// below what the ground sends up, warmer. As bright as white (it changes
// the hue of the light, not how much there is): what the sun does not reach
// turns towards blue, as shadows do outdoors on a clear day, against the
// warm light of the sun
vec3 sky_ambient(vec3 n) {
    vec3 up = normalize(atm.axes[1].xyz);
    float h = length(n) > 0.0 ? dot(normalize(n), up) : 0.5;
    vec3 horizon = dot(atm.haze.rgb, vec3(1.0)) > 0.05 ? atm.haze.rgb : vec3(0.85, 0.9, 1.0);
    vec3 zenith = horizon * vec3(0.5, 0.72, 1.15);
    vec3 ground = horizon * vec3(1.0, 0.86, 0.66);
    vec3 c = h >= 0.0 ? mix(horizon, zenith, h) : mix(horizon, ground, -h);
    c /= max(dot(c, vec3(0.2126, 0.7152, 0.0722)), 1e-3);
    // A third of the way to that colour: in full, the ambient light being
    // much of the light even in the sun, the grey road was blue all over.
    // (The fogged and dark scenes keep the game's light)
    return mix(vec3(1.0), c, 0.35 * atm.sunlight.z);
}

// Where lightning lights the world from (view space): above the strike, or
// straight overhead
vec3 lightning_dir() {
    return dot(atm.bolt_light.xyz, atm.bolt_light.xyz) > 0.0 ? atm.bolt_light.xyz : atm.axes[1].xyz;
}

// Rain on the world (r3d_rain.h): soaked surfaces are darker and reflect the
// light of the fog around them (and the lightning) with a Fresnel sheen,
// strongest on the ground, where puddles gather and falling drops ring the
// water. lit: the lit colour; n: the normal (view space); p: world position;
// px: size of a pixel there (world units). Returns the wet colour.
vec3 wet_surface(vec3 lit, vec3 n, vec3 p, float px) {
    float wet = atm.rain.x;
    vec3 N = normalize(n);
    float up = dot(atm.axes[1].xyz, N);
    float ground = smoothstep(0.55, 0.9, up);
    // Puddles in the hollows of a slow noise, with ragged edges
    float hollow = 0.7 * atm_noise(vec3(p.xz * 0.06, 0.5)) + 0.3 * atm_noise(vec3(p.xz * 0.3, 2.5));
    float puddle = ground * smoothstep(0.6, 0.65, hollow);
    lit *= 1.0 - wet * (0.15 + 0.2 * ground + 0.25 * puddle);
    // Ripples: in each cell of the ground a drop lands now and then, splashes
    // and a ring spreads from it; they fade out where a ring gets thinner
    // than a pixel. Splashes also land on whatever faces up (an animal's back).
    float ripple = 0.0, splash = 0.0;
    float detail = 1.0 - smoothstep(0.1, 0.35, px);
    if (up > 0.5) {
        const float CELL = 3.0;
        vec2 cell = floor(p.xz / CELL);
        for (int k = 0; k < 2; k++) {   // two drops per cell, out of step
            vec3 h = vec3(cell, float(k) * 7.31);
            float t = fract(atm.camera.w * 1.3 + atm_hash(h + 0.17));
            vec2 at = (cell + 0.25 + 0.5 * vec2(atm_hash(h + 3.1), atm_hash(h + 5.7))) * CELL;
            float r = length(p.xz - at);
            float d = r - t * 0.9;
            ripple += exp(-d * d / 0.012) * (1.0 - t) * (1.0 - t);
            splash += exp(-r * r / 0.06) * (1.0 - smoothstep(0.0, 0.12, t));
        }
        ripple *= detail * smoothstep(0.85, 0.97, up) * wet;
        splash *= smoothstep(0.5, 0.8, up) * wet;
    }
    vec3 V = normalize(view_pos);
    vec3 R = reflect(V, N);
    float facing = clamp(dot(-V, N), 0.0, 1.0);
    float fresnel = 0.02 + 0.98 * pow(1.0 - facing, 5.0);
    float gloss = wet * mix(0.2, 1.6, max(0.25 * ground, puddle));
    vec3 sky = vp.fog_color.rgb * vp.fog_color.a;
    if (max(sky.r, max(sky.g, sky.b)) < 0.02) sky = atm.haze.rgb * 0.4;
    // Low reflections meet the trees around, dark; high ones the lit fog
    float rise = dot(atm.axes[1].xyz, R);
    vec3 env = sky * (min(mist_light(R), vec3(2.5)) * mix(0.5, 1.3, smoothstep(0.0, 0.4, rise)) + lightning_glow(R) * puddle);
    // Lightning glints on the wet ground, from overhead
    float glint = pow(max(dot(R, lightning_dir()), 0.0), 16.0) * atm.mist.w * 0.6;
    // Rings catch the light of the fog, most of all on the puddles
    vec3 rings = (ripple * (0.2 + 0.8 * puddle) + splash * 1.5) * sky * mist_light(N);
    return mix(lit, env, min(fresnel * gloss, 1.0)) + rings + glint * gloss * vec3(0.9, 0.95, 1.0);
}

// Spotlight of the original (spec 7.1): a lobe around a point of the view
// (spot_lobe), fading with distance past the extent. x: lobe on the light,
// y: lobe on the fog
vec2 spotlight() {
    float z = -view_pos.z;
    if (z <= 0.0 || atm.spot.z <= 0.0) return vec2(0.0);
    float ellipse = spot_lobe(view_pos.xy / z);
    float extent = atm.spot_fog.w, range = 0.0;
    if (extent > 0.0) {
        float d = min(0.0, atm.spot_color.w + extent - z);
        float k = d / (1.0 + extent) - 1.0;
        range = 1.0 / (k * k);
    }
    return vec2(range, z >= atm.spot_color.w ? 1.0 : 0.0) * ellipse;
}

// Explosions drawn anew (Extras::explosions; a game's particles of the kind
// PARTICLE_FIRE, in place of its own pictures of them): a fireball of billowing
// noise, white hot at first, then orange, red and soot that breaks up into
// wisps; sparks (streaks), puffs of smoke and tumbling pieces of hull lit by
// the sun. tex: the part in bits 0-1 (0 fireball, 1 spark, 2 smoke, 3 hull),
// a seed in bits 8-23; params.x: age 0..1; params.z: the fireball's radius, a
// spark's brightness, a puff's size, a piece's heat. Bit 2: one of the
// engine's own (frame/blasts.h), whose smoke is a cloud in the world's light
float expl_fbm(vec3 p, int octaves) {
    float s = 0.0, a = 0.5;
    for (int i = 0; i < octaves; i++) {
        s += a * atm_noise(p);
        p = p * 2.07 + vec3(1.7, 9.2, 3.1);
        a *= 0.5;
    }
    return s / (1.0 - 2.0 * a);
}
float expl_fbm(vec3 p) { return expl_fbm(p, 4); }

// Fire by its heat: 0 soot, then deep red, orange, yellow, 1 white hot
vec3 expl_fire(float h) {
    vec3 c = mix(vec3(0.05, 0.04, 0.035), vec3(0.55, 0.07, 0.015), smoothstep(0.0, 0.3, h));
    c = mix(c, vec3(1.0, 0.38, 0.06), smoothstep(0.25, 0.55, h));
    c = mix(c, vec3(1.0, 0.78, 0.32), smoothstep(0.5, 0.8, h));
    return mix(c, vec3(1.0, 0.97, 0.9), smoothstep(0.78, 1.0, h));
}

// glow_k: how much of it glows (bloom): smoke none, a piece of hull by its heat
vec4 explosion(out float glow_k) {
    uint part = tex & 3u;
    float seed = float((tex >> 8) & 0xFFFFu) / 65535.0;
    float t = params.x;
    vec2 q = uv;
    vec4 c = vec4(0.0);
    glow_k = 1.0;
    bool own = (tex & 4u) != 0u;   // frame/blasts.h's
    if (part == 0u) {   // the fireball; |q| = 1 is the sprite's radius
        float grow = 1.0 - pow(1.0 - clamp(t * 2.8, 0.0, 1.0), 3.0);
        float rad = mix(0.3, 0.95, grow) + 0.12 * t;
        float d = length(q) / rad;
        if (own && d > 1.45 && t > 0.12) return c;   // (nothing of it reaches so far, but its flash)
        vec3 sp = vec3(q / rad, sqrt(max(1.0 - d * d, 0.0)));   // as if on a ball
        // (several of the engine's own overlap: a ball's rim, drawn round, showed them as rings)
        if (own) sp.z = 0.95 - 0.5 * min(d * d, 1.6);
        vec3 off = vec3(37.0, 11.0, 23.0) * seed;
        // (its own, with less of the detail that n2 has too: they are many, and near the eye each is the whole screen)
        float n = expl_fbm(sp * 1.7 - normalize(sp + vec3(0.0, 0.0, 1e-3)) * t * 2.0 + off, own ? 2 : 4);   // billows rolling out
        float n2 = expl_fbm(sp * 5.5 + off.zxy + vec3(0.0, 0.0, t * 1.5));
        float shape = 1.0 - d + (n - 0.5) * (own ? 1.9 : 1.4) + (n2 - 0.5) * (own ? 0.6 : 0.4);
        if (own) shape -= smoothstep(1.1, 1.4, length(q));
        float density = smoothstep(0.0, 0.3, shape);
        float cool = smoothstep(0.08, 0.8, t);
        float heat = clamp((shape * 1.1 + (n2 - 0.5) * 0.9) * (1.0 - cool) * 1.25 + (1.0 - cool) * 0.1, 0.0, 1.0);
        // (its own, less: many are seen through one another, and all came out white)
        vec3 fire = expl_fire(own ? heat * 0.93 : heat) * (0.8 + (own ? 2.2 : 4.0) * heat * heat * heat);
        // soot that breaks up into wisps as it thins out (not one round veil)
        float ns = expl_fbm(sp * vec3(3.0, 3.0, 1.5) + off * 1.3 + vec3(0.0, t * 0.9, t * 0.4), own ? 3 : 4);
        vec3 soot = (own ? vec3(0.115, 0.105, 0.095) : vec3(0.07, 0.065, 0.06)) * (0.4 + 1.4 * ns) + expl_fire(heat) * 0.15;
        float hot = smoothstep(0.12, 0.4, heat);
        c.rgb = mix(soot, fire, hot);
        float diss = -0.15 + smoothstep(0.2, 0.95, t);
        float wisp = smoothstep(diss, diss + (own ? 0.4 : 0.18), ns * 1.15 - 0.1 + (1.0 - d) * 0.2);
        float sa = 0.75 * wisp * (1.0 - smoothstep(own ? 0.5 : 0.75, own ? 0.9 : 1.0, t));   // (its own: the smoke takes over)
        c.a = density * mix(sa, 1.0, hot);
        // the first flash: a white-hot core, ragged like the rest
        float flash = (1.0 - smoothstep(0.0, 0.12, t)) * exp(-dot(q, q) * 5.0) * (0.7 + 0.6 * n);
        if ((tex & 8u) != 0u) flash *= 0.25;   // (the next of a chain: a full one each time made the picture blink)
        c.rgb += own ? vec3(1.0, 0.86, 0.6) * flash * 4.5 : vec3(1.0, 0.95, 0.85) * flash * 8.0;
        c.a = max(c.a, clamp(flash * 1.5, 0.0, 1.0));
        c.rgb *= color.rgb;   // its tint (white = none)
        if (own) c.a *= color.a;
    } else if (part == 1u) {   // a spark: a streak, its head (x = 1) brightest
        float across = 1.0 - q.y * q.y;
        float along = smoothstep(0.0, 1.0, q.x);
        c.rgb = color.rgb * params.z * (0.5 + 0.5 * along) * mix(1.0, 0.6, t);
        c.a = across * across * along * (1.0 - smoothstep(0.5, 1.0, t));
        if (own) c.a *= 1.0 - smoothstep(0.8, 1.0, q.x + q.y * q.y * 0.1);   // (near the eye: a rounded head)
    } else if (part == 2u && own) {   // a puff of smoke in daylight: a lit cloud, as dust()'s
        float r = length(q);
        if (r >= 1.0) return c;
        vec3 eye = normalize(normal), up = normalize(atm.axes[1].xyz);
        vec3 sun_dir = length(vp.sun.xyz) > 0.01 ? normalize(vp.sun.xyz) : up;
        float sun = vp.sun.w, ambient = vp.params.x;
        if (atm.sunlight.z > 0.0) sun *= atm.sunlight.x, ambient *= atm.sunlight.y;   // (as the world is lit)
        float turn = (seed - 0.5) * (6.2831853 + t * 2.0);
        vec2 qr = mat2(cos(turn), sin(turn), -sin(turn), cos(turn)) * q;
        float n = expl_fbm(vec3(qr * 1.5, seed * 40.0 + t * 0.9), 3);
        float n2 = expl_fbm(vec3(qr * 3.6 + 7.0, seed * 13.0 + t * 0.7), 3);
        float body = (1.0 - smoothstep(0.3, 1.0, r + (n - 0.5) * 0.9)) * (1.0 - smoothstep(0.75, 1.0, r));
        float wisp = smoothstep(0.7 * t - 0.2, 0.7 * t + 0.25, n2 + (1.0 - r) * 0.35);
        vec3 rx = normalize(cross(up, eye) + vec3(1e-5, 0.0, 0.0)), ux = cross(eye, rx);
        vec2 lump = q + (vec2(n, n2) - 0.5) * 0.9;
        vec3 N = normalize(rx * lump.x + ux * lump.y + eye * (sqrt(max(1.0 - r * r, 0.0)) * 0.8 + 0.15));
        float wrap = 0.5 + 0.5 * dot(N, sun_dir);
        // (its colour is what it looks like in daylight, however strong this
        // game's sun is: the light gives it its shape, and dims it in the dark)
        float lit = (ambient * (0.8 + 0.2 * dot(N, up)) + sun * wrap * wrap) / max(ambient * 0.8 + sun * 0.4, 0.05);
        c.rgb = color.rgb * mix(0.7, 1.2, n2) * lit * clamp(ambient + 0.6 * sun, 0.45, 1.05);
        c.a = body * wisp * color.a * smoothstep(0.0, 0.12, t) * (1.0 - smoothstep(0.55, 1.0, t));
        glow_k = 0.0;
    } else if (part == 2u) {   // a puff of smoke: ragged, thinning into wisps
        float n = expl_fbm(vec3(q * 1.6, seed * 40.0 + t * 0.8));
        float n2 = expl_fbm(vec3(q * 3.5 + 7.0, seed * 13.0 + t * 0.5));
        float a = 1.0 - smoothstep(0.2, 1.0, length(q) + (n - 0.5) * 0.9);
        a *= smoothstep(0.6 * t, 0.6 * t + 0.25, n2);
        c.rgb = color.rgb * mix(0.7, 1.2, n2) * clamp(vp.params.x + 0.3 * vp.sun.w, 0.4, 1.2);
        c.a = a * color.a * smoothstep(0.0, 0.12, t) * (1.0 - smoothstep(0.5, 1.0, t));
        glow_k = 0.0;
    } else {   // a piece of hull: lit by the sun, red hot at first
        vec3 n = normalize(normal);
        if (dot(n, view_pos) > 0.0) n = -n;
        vec3 l = length(vp.sun.xyz) > 0.0 ? normalize(vp.sun.xyz) : vec3(0.0, 1.0, 0.0);
        float s = max(dot(l, n), 0.0) * vp.sun.w + 0.5 * vp.params.x;
        c.rgb = color.rgb * min(s, 1.4);
        vec3 h = normalize(l + normalize(-view_pos));
        c.rgb += vec3(pow(max(dot(n, h), 0.0), 24.0) * vp.sun.w * 0.6);
        float heat = params.z;
        c.rgb += expl_fire(0.35 + 0.5 * heat) * heat * heat * 3.0 * (0.6 + 0.4 * atm_noise(vec3(q * 3.0, seed * 30.0)));
        c.a = 1.0 - smoothstep(0.75, 1.0, t);
        glow_k = heat;
    }
    return c;
}

// Sega Rally 2, DUST: ENHANCED (r3d_dust.cpp, not in the original): the
// particles that take the place of the game's flat fans of dust behind the
// wheels. tex: kind in bits 0-1, a seed in bits 8-23; params.x: age 0..1;
// params.z: a puff's radius, a clod's length over its width. The normal is
// the direction to the eye (they face it)
float dust_fbm(vec3 p) {
    float s = 0.0, a = 0.5;
    for (int i = 0; i < 3; i++) {
        s += a * atm_noise(p);
        p = p * 2.07 + vec3(1.7, 9.2, 3.1);
        a *= 0.5;
    }
    return s / 0.875;
}

vec4 dust() {
    uint kind = tex & 3u;
    float seed = float((tex >> 8) & 0xFFFFu) / 65535.0;
    float t = params.x;
    vec3 eye = normalize(normal);
    vec3 up = normalize(atm.axes[1].xyz);
    vec3 sun_dir = length(vp.sun.xyz) > 0.01 ? normalize(vp.sun.xyz) : up;
    float sun = vp.sun.w, ambient = vp.params.x;
    if (atm.sunlight.z > 0.0) {   // clear outdoor scenes (SUN), as the world is lit
        sun *= atm.sunlight.x;
        ambient *= atm.sunlight.y;
    }
    vec2 q = uv;
    vec4 c = vec4(0.0);
    if (kind == 0u) {
        // A puff: a ragged ball of dust that thins out into wisps as it ages.
        // Its pattern is its own (seed), turning slowly and churning with age
        float r = length(q);
        if (r >= 1.0) return c;
        float turn = seed * 6.2831853 + (seed - 0.5) * t * 2.5;
        vec2 qr = mat2(cos(turn), sin(turn), -sin(turn), cos(turn)) * q;
        float n = dust_fbm(vec3(qr * 1.5, seed * 40.0 + t * 1.3));
        float n2 = dust_fbm(vec3(qr * 3.3 + 7.0, seed * 13.0 + t * 0.9));
        float body = (1.0 - smoothstep(0.35, 1.0, r + (n - 0.5) * 0.9)) * (1.0 - smoothstep(0.75, 1.0, r));
        float wisp = smoothstep(0.65 * t - 0.2, 0.65 * t + 0.3, n2 + (1.0 - r) * 0.35);
        // Lit as a ball would be, roughened by its billows; the light wraps
        // far round it (dust lets it through), and against the sun the whole
        // cloud glows
        vec3 rx = normalize(cross(up, eye) + vec3(1e-5, 0.0, 0.0)), ux = cross(eye, rx);
        vec2 lump = q + (vec2(n, n2) - 0.5) * 0.7;
        vec3 N = normalize(rx * lump.x + ux * lump.y + eye * sqrt(max(1.0 - r * r, 0.0)) * 0.8 + eye * 0.15);
        float wrap = 0.5 + 0.5 * dot(N, sun_dir);
        float through = pow(max(dot(normalize(view_pos), sun_dir), 0.0), 5.0);
        // (the sun, where it reaches the puff: under the trees and behind a
        // car the dust is in their shade, with what the ground throws back)
        // (and not all of it: the low cloud glared in full sun)
        vec3 light = vec3(ambient) + dust_light.rgb +
                     sun * ((tex & 8u) != 0u ? 1.0 : 0.6) * dust_light.a * (vec3(1.0, 0.97, 0.91) * (0.3 + 0.8 * wrap * wrap) + 0.45 * through);
        light *= mix(1.0, 0.86, body * body);   // darker in its thick middle
        c.rgb = color.rgb * light * mix(0.82, 1.1, n2) * (0.9 + 0.2 * fract(seed * 7.31));
        c.a = body * wisp * mix(0.7, 1.0, smoothstep(0.3, 0.7, n2)) * color.a * pow(1.0 - t, 1.3);
    } else {
        // A clod or a stone in flight: a short rounded streak, lit from above
        float aspect = max(params.z, 1.0);
        vec2 p = vec2(max(abs(q.x) * aspect - (aspect - 1.0), 0.0), q.y);
        float d = length(p);
        c.rgb = color.rgb * (ambient + dust_light.rgb + sun * dust_light.a * 0.85) * (1.0 - 0.35 * d * d);
        if ((tex & 4u) != 0u) {   // (bit 2: all but a puddle's drops)
            // A solid lump of earth: opaque, with a ragged edge of its own
            // (round its outline from its seed, and finer bumps), dark and
            // dull in the light, and it shrinks away at the end rather than
            // fading into a smudge
            c.rgb = color.rgb * (ambient + dust_light.rgb + sun * dust_light.a * 0.4) * (0.75 - 0.25 * d);
            if ((tex & 8u) != 0u)   // a clump of snow: bright, catching the sun
                c.rgb = color.rgb * (ambient + dust_light.rgb + sun * dust_light.a * 0.9) * (0.95 - 0.15 * d);
            vec2 dir = d > 1e-4 ? p / d : vec2(1.0, 0.0);
            float lump = atm_noise(vec3(dir * 1.6, seed * 57.0)) - 0.5;
            float bump = atm_noise(vec3(q * 4.0, seed * 31.0 + 5.0)) - 0.5;
            float edge = 0.72 - 0.3 * smoothstep(0.7, 1.0, t) + 0.45 * lump + 0.12 * bump;
            float aa = max(fwidth(d), 0.02);
            c.a = 1.0 - smoothstep(edge - aa, edge + aa, d);
        } else {
            c.a = (1.0 - smoothstep(0.55, 1.0, d)) * (1.0 - smoothstep(0.75, 1.0, t)) / mix(1.0, aspect, 0.5);
        }
    }
    return c;
}

// The opaque pass's alpha-tested edges: with MSAA partial sample coverage
// instead (smooth foliage outlines); with DLAA kept with probability alpha
// (quality.x: the samples, and in its fraction the image's noise seed)
void opaque_coverage(float alpha) {
    int samples = int(vp.quality.x);
    // DLAA: per-frame noise seed in the fractional part (0 = none)
    float seed = fract(vp.quality.x);
    if (samples > 1 && (flags & ALPHA_TEST) != 0u) {
        int covered = clamp(int(alpha * float(samples) + 0.5), 0, samples);
        if (covered == 0) discard;
        gl_SampleMask[0] = (1 << covered) - 1;
    } else if (seed > 0.0 && (flags & ALPHA_TEST) != 0u) {
        // The same partial coverage spread over frames: the pixel is kept
        // with probability alpha and DLAA averages the frames into a
        // smooth outline. Interleaved gradient noise, shifted every frame.
        float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
        if (alpha < fract(noise + seed)) discard;
    }
}

#ifdef RAY_TRACING
// The sun inside things fixed about the camera with casters of their own
// (R3DScene::casters: a cockpit): how much of it gets past those casters
// (the canopy's frame over the dashboard). Everything is within arm's
// reach, so the rays start a couple of millimetres off the surface
float fixed_shadow(vec3 n) {
    float nl = length(n);
    vec3 N = nl > 0.0 ? n / nl : vec3(0.0);
    vec3 L = normalize(vp.sun.xyz);
    vec3 origin = view_pos + N * 0.003 + L * 0.001;
    vec3 X = normalize(cross(abs(L.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), L));
    vec3 Y = cross(L, X);
    int rays = max(int(atm.rt.z), 1);
    float turn = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))) + atm.rt.w) * 6.2831853;
    float lit = 0.0;
    for (int i = 0; i < rays; i++) {
        float r = sqrt((float(i) + 0.5) / float(rays)) * atm.rt.y;
        float a = float(i) * 2.3999632 + turn;
        vec3 dir = normalize(L + (X * cos(a) + Y * sin(a)) * r);
        if (rt_trace(origin, dir, 8.0, RT_FIXED, true) < 0.0) lit += 1.0;
        if (i == 1 && rays > 2 && (lit == 0.0 || lit == 2.0)) return lit * 0.5;
    }
    return lit / float(rays);
}

// ... and how open each point of them is to the light that fills the
// inside: short rays over the hemisphere above the surface (as ao.frag's,
// which only sees the world); the gaps between panels and under the pipes
// go dark
float fixed_open(vec3 n) {
    const float radius = 0.12;
    float nl = length(n);
    vec3 N = nl > 0.0 ? n / nl : vec3(0.0, 0.0, 1.0);
    vec3 origin = view_pos + N * 0.003;
    vec3 T = normalize(cross(abs(N.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), N));
    vec3 B = cross(N, T);
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))) + atm.rt.w);
    const int rays = 4;
    float hidden = 0.0;
    for (int i = 0; i < rays; i++) {
        float u = (float(i) + 0.5) / float(rays);
        float a = (float(i) * 0.618034 + noise) * 6.2831853;
        float r = sqrt(u);
        vec3 dir = normalize(T * (r * cos(a)) + B * (r * sin(a)) + N * sqrt(1.0 - u));
        float hit = rt_trace(origin, dir, radius, RT_FIXED, false);
        if (hit >= 0.0) hidden += (1.0 - hit / radius) * (1.0 - hit / radius);
    }
    return 1.0 - clamp(hidden / float(rays) * 2.0, 0.0, 1.0);
}
#endif

#include "water.glsl"

void main() {
    // (quality.z: with DLSS upscaling, the size of the 3D image over that of
    // the picture it makes: the textures are filtered for the latter)
    float lod_scale = vp.quality.z > 0.0 ? vp.quality.z : 1.0;
    vec2 duv_dx = dFdx(uv) * lod_scale, duv_dy = dFdy(uv) * lod_scale;
    vec3 dpx = dFdx(view_pos), dpy = dFdy(view_pos);   // the surface's frame, for its relief
    // World position (rain on the world), and its size of a pixel
    vec3 world_pos = atm.camera.xyz + vec3(dot(atm.axes[0].xyz, view_pos), dot(atm.axes[1].xyz, view_pos),
                                          dot(atm.axes[2].xyz, view_pos));
    float world_px = length(fwidth(world_pos));
    // Motion vector in pixels; NDC is linear across the screen, so its
    // derivatives give the viewport size without passing it in
    vec2 ndc = clip_now.xy / clip_now.w;
    vec2 px_per_ndc = 1.0 / vec2(dFdx(ndc.x), dFdy(ndc.y));
    out_motion = vec4((clip_before.xy / clip_before.w - ndc) * px_per_ndc, 0.0, 0.0);
    gl_SampleMask[0] = -1;   // a statically written mask must be set on every path
    vec4 col = color;
    if ((flags & DUST) != 0u) {   // only in the translucent pass
        if (vp.quality.x <= -1000.0 || vp.quality.x > 0.0 || vp.fog_color.w < 0.0) discard;
        if (surface == PARTICLE_FIRE) {   // an explosion's part (explosion())
            float glow_k;
            vec4 c = explosion(glow_k);
            uint part = tex & 3u;
            bool own = (tex & 4u) != 0u;   // (one of the engine's own: soft whenever the depth behind it can be read)
            if (own ? atm.dust_mv.w > 0.0 && (part == 0u || part == 2u) : atm.soft.x > 0.0) {   // soft where it meets the hulls behind, over its size
                float d = texelFetch(scene_depth, ivec2(gl_FragCoord.xy), 0).r;
                float soft = own ? params.z * 0.5 : part == 0u || part == 2u ? max(atm.soft.y, params.z * 0.4) : atm.soft.y;
                float gap = view_pos.z + 1e-3 / d;   // how far behind it lies
                if (own) {
                    // The ground runs away from under a cloud so quickly that the gap alone left a
                    // straight cut along it: the distance to that surface itself (1 / depth is
                    // linear over a plane, so its slope gives the plane), and never under a
                    // quarter of the gap, where the slope is an outline's and not a surface's
                    vec2 ray = view_pos.xy / -view_pos.z;
                    float w = d * 1e3;
                    vec2 slope = vec2(dFdx(w) / dFdx(ray.x), dFdy(w) / dFdy(ray.y));
                    float along = dot(slope, ray) - w;   // the plane's third term
                    gap = max((1.0 + view_pos.z * w) / max(length(vec3(slope, along)), 1e-6), gap * 0.25);
                }
                if (d > 0.0) c.a *= clamp(gap / soft, 0.0, 1.0);
            }
            if (c.a < 1.0 / 255.0) discard;
            c.rgb = min(c.rgb, vec3(atm.soft.z > 0.5 ? 8.0 : 1.0));
            float fog = params.y * clamp(vp.params.z + (-view_pos.z) * vp.params.y, 0.0, 1.0);
            if (fog > 0.0) c.rgb = mix(c.rgb, vp.fog_color.rgb * vp.fog_color.a, fog);
            if (atm.haze.a > 0.0) c.rgb = distance_haze(c.rgb, view_pos, fog);
            out_color = c;
            float peak = max(c.r, max(c.g, c.b));
            out_glow = vec4(c.rgb * smoothstep(0.6, 1.0, peak) * glow_k, c.a);
            return;
        }
        bool puff = (tex & 3u) == 0u;
        // Not in the eye's face: the cloud the camera drives through thins out
        // over the last few metres before it (it would wall the picture off)
        // (the player's own car's cloud, tex bit 4, a little closer: it is only
        // a few metres in front of the chase camera)
        float fade = puff ? ((tex & 16u) != 0u ? smoothstep(0.5, 2.5, -view_pos.z) : smoothstep(0.8, 4.0, -view_pos.z))
                          : smoothstep(0.8, 2.2, -view_pos.z);
        if (atm.soft.x > 0.0) {   // soft where it meets the road and what stands behind, over its size
            float d = texelFetch(scene_depth, ivec2(gl_FragCoord.xy), 0).r;
            // (a puff's own soft edge is short: the cloud lies low over the road,
            // and over its whole size it faded into nothing against it)
            float soft = puff ? clamp(params.z * 0.2, 0.1, 0.35) : 0.05;
            if (d > 0.0) fade *= clamp((view_pos.z + 1e-3 / d) / soft, 0.0, 1.0);
        }
        // Where it will not show whatever its pattern is (in the eye's face, at
        // the road, its faded last moments), the pattern is not worked out:
        // a cloud about the camera is many puffs, each over much of the picture
        if (fade * (puff ? color.a * (1.0 - params.x) : 1.0) < 1.0 / 255.0) discard;
        vec4 c = dust();
        c.a *= fade;
        if (c.a < 1.0 / 255.0) discard;
        c.rgb = min(c.rgb, vec3(atm.soft.z > 0.5 ? 8.0 : 1.0));
        float fog = params.y * clamp(vp.params.z + (-view_pos.z) * vp.params.y, 0.0, 1.0);
        if (fog > 0.0) c.rgb = mix(c.rgb, vp.fog_color.rgb * vp.fog_color.a * mist_light(view_pos), fog);
        if (atm.haze.a > 0.0) c.rgb = distance_haze(c.rgb, view_pos, fog);
        out_color = c;
        out_glow = vec4(0.0, 0.0, 0.0, c.a);
        // Where the cloud is dense its own motion, not that of the road behind
        // it: DLAA/DLSS looked for the history of the road there, a frame's
        // travel up the screen, and found the car's bumper (a ghost of it in
        // the dust under the car). Blended over what is behind as the cloud is
        out_motion.w = atm.dust_mv.x > 0.0 ? smoothstep(atm.dust_mv.y, atm.dust_mv.z, c.a) : 0.0;
        return;
    }
    // The sea drawn anew (water.glsl)
    if (surface == SURFACE_WATER) {
        if (vp.fog_color.w < 0.0 || vp.quality.x <= 0.0) discard;   // (solid, and no caster)
        if (DEPTH_PREPASS) return;
        vec3 c = min(sea(color.rgb, duv_dx, duv_dy, dpx, dpy), vec3(atm.soft.z > 0.5 ? 8.0 : 1.0));
        float fog = params.y * clamp(vp.params.z + (-view_pos.z) * vp.params.y, 0.0, 1.0);
        if (fog > 0.0) c = mix(c, vp.fog_color.rgb * vp.fog_color.a * (mist_light(view_pos) + lightning_glow(view_pos)), fog);
        if (atm.haze.a > 0.0) c = distance_haze(c, view_pos, fog);
        out_color = vec4(c, 1.0);
        out_glow = vec4(c * smoothstep(0.9, 2.4, max(c.r, max(c.g, c.b))) * 0.5, 1.0);
        return;
    }
    // The patch a game draws for the shadow of something that casts its own
    if (surface == SURFACE_DRAWN_SHADOW && atm.shadow.x > 0.0) discard;
    if ((flags & TRANSLATOR) != 0u) col.rgb *= 16.0;

    // Sun shadow pass (fog_color.w < 0): only what stands near the ground casts
    // shadows; canopies and roofs high above would put whole scenes in the dark
    if (vp.fog_color.w < 0.0 && surface != SURFACE_UNCLIPPED_CASTER &&
        (surface == SURFACE_OVERHEAD || surface == SURFACE_SKY || dot(view_pos, vp.sun.xyz) + vp.fog_color.x > vp.fog_color.y)) discard;
    if (vp.fog_color.w < 0.0 && glow_sprite(flags)) discard;   // (a camera flash casts no shadow, nor what gives off light: Material::CastsNoShadow)

    vec4 t = vec4(1.0);
    if ((flags & TEXTURED) != 0u) {
        t = sample_texture(duv_dx, duv_dy);
        if ((flags & INVERT_RGB) != 0u) t.rgb = 1.0 - t.rgb;
        if ((flags & (TEX_ALPHA | ALPHA_TEST)) == 0u) t.a = 1.0;
        if ((flags & ALPHA_TEST) != 0u && t.a < 32.0 / 255.0) discard;
    }

    // Space (R3DViewport::space; not in the original): the hulls of the films
    // are a weathered light grey, not the game's clean white: whites come down
    // more than the darker panel lines, with a faint grime from panel to panel.
    // Not what gives off light (engines, lasers), nor a planet hundreds of
    // thousands of units away, where its panels of grime were big squares over
    // its clouds; a world's surface seen from space stays lighter
    float hull_far = 1.0 - smoothstep(40000.0, 80000.0, length(view_pos));
    if (atm.space.z > 0.0 && hull_far > 0.0 && (flags & (WORLD | LUMINOUS | TEXTURED)) == (WORLD | TEXTURED)) {
        float k = atm.space.z * hull_far * (surface == SURFACE_NIGHT_LIGHTS ? 0.45 : 1.0);
        vec3 g = pow(t.rgb, vec3(1.35)) * 0.86;
        float lum = dot(g, vec3(0.2126, 0.7152, 0.0722));
        g = mix(vec3(lum), g, 0.85) * vec3(0.98, 0.985, 1.0);
        ivec2 tsize = ivec2(32 << int((tex >> 22) & 7u), 32 << int((tex >> 25) & 7u));
        vec2 panel = floor(uv * vec2(tsize) / 8.0);
        float grime = fract(sin(dot(panel, vec2(41.31, 289.17))) * 15731.743);
        g *= 0.92 + 0.12 * grime;
        t.rgb = mix(t.rgb, g, k);
    }

    // A desert's sand a game marks (SURFACE_SAND; not in the original): its
    // texture is small and stretched, so near the eye it is a flat colour.
    // Wind ripples (a long wave bent by a slow noise, a lit and a shaded side)
    // and fine grains, both in the texture's space so they lie on the ground;
    // they fade where they would be smaller than a pixel, and the dunes
    // change colour slowly, also far away
    bool sand = atm.glow_info.z > 0.0 && surface == SURFACE_SAND;
    if (sand) {
        ivec2 tsize = ivec2(32 << int((tex >> 22) & 7u), 32 << int((tex >> 25) & 7u));
        vec2 st = uv * vec2(tsize);
        // (texels to a pixel from the derivatives taken in uniform control flow, main's first lines)
        float texel_px = max(length(duv_dx * vec2(tsize)), length(duv_dy * vec2(tsize))) / lod_scale;
        vec2 q = st * 0.35;
        float warp = atm_noise(vec3(q * 0.18, 1.7)) * 6.0 + atm_noise(vec3(q * 0.6, 4.1)) * 1.2;
        float phase = dot(q, vec2(0.92, 0.38)) + warp;
        float ripple = sin(phase * 6.2831853);
        float lit = ripple + 0.6 * sin(phase * 12.566 + 1.1);   // sharper crests on one side
        float ripple_fade = 1.0 - smoothstep(0.06, 0.25, texel_px);   // ~ 3 to 1 pixels per ripple
        float grain = atm_noise(vec3(st * 9.0, 0.3)) * 0.6 + atm_noise(vec3(st * 23.0, 2.9)) * 0.4;
        float grain_fade = 1.0 - smoothstep(0.02, 0.09, texel_px);
        float tone = 1.0 + 0.07 * lit * ripple_fade + 0.16 * (grain - 0.5) * grain_fade;
        float dune = atm_noise(vec3(st * 0.045, 7.3));
        t.rgb *= tone * mix(vec3(0.93, 0.9, 0.86), vec3(1.03, 1.01, 0.97), dune);
    }

    float ambient = vp.params.x;
    float fixed_shade = params.x;
    // Self-lit polygons: brighter by their fixed shade where they have one;
    // the others as the game's own program draws them (atm.looks.w: 1 as
    // coloured, the menus, the selection screens, the cars' painted shine and
    // glass; a game's own figure otherwise). A tool's mark always as coloured
    if ((flags & LUMINOUS) != 0u)
        col.rgb *= (flags & FIXED_SHADE) != 0u ? 1.0 + fixed_shade + ambient : (flags & MARK) != 0u ? 1.0 : atm.looks.w * (sand ? 0.8 : 1.0);

    vec4 c = t * col;
    if (c.a < 1.0 / 32.0) discard;
    // Depth of the nearest see-through surface (spec 7.2); effects stay out of
    // it. Not the game's black patch under each car (its shadow: untextured,
    // self-lit): it is made of several shapes laid over each other, which
    // blended one over another came out nearly black; only the nearest shows
    if (vp.quality.x <= -1000.0) {
        bool blob = (flags & (WORLD | LUMINOUS | TEXTURED)) == (WORLD | LUMINOUS) && max(col.r, max(col.g, col.b)) == 0.0;
        if ((flags & (TEX_ALPHA | ALPHA_TEST | LUMINOUS)) != 0u && !blob) discard;
        return;
    }
    // Texture alpha (spec 7.2): solid texels belong to the opaque pass, the
    // see-through ones to the translucent pass.
    // A self-lit see-through sprite of the world (fire, an explosion, a lamp's
    // halo) goes whole to the translucent pass: its solid texels drawn opaque
    // took the ambient occlusion (a grain over Star Wars Trilogy's
    // explosions) and stood in the depth the soft particles fade against (a
    // ragged rim where its solid and see-through texels meet). One carried by
    // a model that moves (ACTOR) as well: the solid middle of the halo over a
    // vehicle's lamp came out a grey grain in the middle of the light. Not
    // the layers of the player's car (CAR), nor what shines (SPECULAR). Not
    // in the sun shadows' pass (fog_color.w < 0), which keeps its rules
    bool effect = vp.fog_color.w >= 0.0 && whole_effect(flags);
    // (solid to within the card's rounding: a vertex alpha of 1 carried across
    // the polygon, or four solid texels averaged, is a hair under 1 at one
    // pixel and not at the next. Those fell to the translucent pass, under the
    // depth of whatever solid was in front, and smoke of many pictures came
    // out in stripes of dark dots)
    bool solid = c.a >= 1.0 - 1.0 / 512.0;
    if ((flags & TEX_ALPHA) != 0u && (vp.quality.x > 0.0 ? !solid || effect : solid && !effect)) discard;
    if (DEPTH_PREPASS) {
        opaque_coverage(t.a);
        return;
    }
    // Our rain (r3d_rain.cpp): a streak lit like the fog around it, brightest
    // along its middle and towards its head; lightning makes it flash
    if ((flags & RAIN) != 0u) {
        float across = 1.0 - uv.x * uv.x;
        float along = smoothstep(0.0, 0.12, uv.y) * (1.0 - 0.7 * uv.y);
        vec3 air = vp.fog_color.rgb * vp.fog_color.a;
        if (max(air.r, max(air.g, air.b)) < 0.02) air = atm.haze.rgb * 0.4;
        vec3 lit = air * mist_light(view_pos) * 1.5 + 0.05 + atm.mist.w * vec3(0.9, 0.95, 1.0);
        c = vec4(lit, c.a * across * along);
    }

    vec3 n = normal;
    // (the game's own textures: a pack's picture has detail of its own)
    if (atm.relief.x > 0.0 && replace == 0u && (flags & (WORLD | TEXTURED | LUMINOUS | RAIN | FIXED_SHADE)) == (WORLD | TEXTURED))
        n = relief_normal(n, dot(t.rgb, vec3(0.2126, 0.7152, 0.0722)), dpx, dpy, duv_dx, duv_dy);
    float s = 0.0;
    bool sunlit = false;      // the sun lights it: its shadows are looked for
    vec3 face = n;            // the way it faces for them
    float sunny = -1.0;       // ... and for a stronger sun on it (SUN), the shadows apart
    float painted = -1.0;     // of a surface the game shaded by itself: how much it faces the sun (-1: not one that takes its shadows)
    vec2 sun_count = vec2(-1.0, 0.0);   // traced shadows: this pixel's two rays (sun_probe), -1 where there are none
    if ((flags & (LUMINOUS | RAIN)) == 0u) {
        s = (flags & FIXED_SHADE) != 0u ? fixed_shade : dot(vp.sun.xyz, n);
        s = clamp(s, -1.0, 1.0);
        s = max(s, 0.0);
        sunlit = (flags & FIXED_SHADE) == 0u && s > 0.0;
        // A surface the game shaded by itself (no normal the light counts
        // on): its shade says how the world was painted, not what stands
        // between it and the sun. Where the game asks for it (world_look.y)
        // the sun's shadows fall on it too, by the way the polygon faces
        if ((flags & FIXED_SHADE) != 0u && atm.world_look.y > 0.0 && surface != SURFACE_SKY && (sun_shadowed() || atm.sunlight.z > 0.0)) {
            vec3 across = cross(dpx, dpy);
            float size = length(across);
            if (size > 0.0) {
                face = across * ((dot(across, view_pos) > 0.0 ? -1.0 : 1.0) / size);
                float facing = dot(normalize(vp.sun.xyz), face);
                if (atm.sunlight.z > 0.0 && (flags & WORLD) != 0u) sunny = smoothstep(-0.1, 0.8, facing);
                if (sun_shadowed()) painted = smoothstep(0.0, 0.2, facing);
                sunlit = painted > 0.0;
            }
        }
#ifdef RAY_TRACING
        if (sunlit && sun_traced()) sun_count = sun_probe(face);
#endif
    }
    // Its neighbours' counts in the block of 2x2 pixels, taken here where
    // every pixel of the block comes by (a pixel that traced none differs)
    vec2 sun_across = vec2(dFdx(sun_count.x), dFdy(sun_count.x));
#ifdef RAY_TRACING
    // The penumbra's rays over the disc, a quarter here; with them, those of
    // the pixel beside it and of the one above or below
    vec4 sun_part = vec4(0.0);
    if (sun_count.x >= 0.0) sun_part = sun_disc(face, sun_count, sun_across);
    vec2 sun_block = 3.0 * sun_part.xy + sun_first().x * dFdxFine(sun_part.xy) + sun_first().y * dFdyFine(sun_part.xy);
#endif
    // The car's light probes: the sun and the sky where it is (1, 1 for the rest)
    vec2 probe = car_light();
    // The car's sun pixel by pixel (car_shadow), where it is lit at all: the
    // probes' smooth sun stays for its glint and fill
    bool car_pixel = (flags & CAR) != 0u && sun_shadowed();
    float car_sun = probe.x;
    if ((flags & (LUMINOUS | RAIN)) == 0u) {
        if (sunlit) {
#ifdef RAY_TRACING
            float shade = sun_count.x >= 0.0 ? traced_shadow(sun_part, sun_block) : sun_shadow(face);
#else
            float shade = sun_shadow(face);
#endif
            if (painted >= 0.0) painted *= shade, sunny *= shade;
            else s *= shade;
            if (car_pixel) car_sun = shade;
        }
#ifdef RAY_TRACING
        // Things fixed about the camera with casters of their own (R3D_NO_SHADOW
        // without R3D_WORLD, R3DScene::casters: a cockpit): their own shadows
        // and the dark between their panels
        if ((flags & (WORLD | NO_SHADOW | FIXED_SHADE)) == NO_SHADOW) {
            if (s > 0.0 && atm.fixed_things.x > 0.0) s *= fixed_shadow(n);
            if (atm.fixed_things.y > 0.0) ambient *= mix(1.0, fixed_open(n), atm.fixed_things.y);
        }
#endif
        // (the car in the shade: its sun, and the highlights with it, go;
        // under a roof or beside a wall, some of its sky too)
        if (!car_pixel) s *= probe.x;
        ambient *= probe.y;
        // (and there the open sky lights it more than the game's ambient alone
        // does: a share of the sun it lost, car_shadow.w, less under a roof)
        if ((flags & CAR) != 0u) ambient += atm.car_shadow.w * max(vp.sun.w, 0.0) * (1.0 - car_sun) * probe.y;
        vec3 light = vec3(s * vp.sun.w + ambient);
        // The sky as a model around the eye (SURFACE_SKY): far air, lit by no
        // rule for things. A game may well light it past white (the sun and
        // the sky's own light together), where its board clips: most of its
        // clouds went there, and its blues turned to cyan. Beside a world
        // with the renderer's sun or shadows it is little more than as painted
        const float SKY_MOST = 1.2;
        bool sky = surface == SURFACE_SKY;
        if (sky && (atm.sunlight.z > 0.0 || (atm.shadow.x > 0.0 && vp.sun.w > 0.0))) light = min(light, vec3(SKY_MOST));
        // Clear outdoor scenes (SUN): a stronger, warmer sun and a softer,
        // slightly bluer ambient (light from the sky) for more contrast
        if (atm.sunlight.z > 0.0 && (flags & WORLD) != 0u && !sky) {
            float w = atm.sunlight.z;
            // (a surface the game shaded by itself has its light in its shade,
            // sun and sky together, and is often as bright as it gets already:
            // it takes more or less of it by the way it faces the sun. Under
            // the sun's shadows, which darken its shade already, that is only
            // cooler)
            if (sunny >= 0.0) {
                vec3 away = mix(vec3(1.0 - 0.34 * w, 1.0 - 0.28 * w, 1.0 - 0.18 * w), vec3(1.0 - 0.06 * w, 1.0, 1.0 + 0.08 * w),
                                painted >= 0.0 ? clamp(atm.shadow.x, 0.0, 1.0) : 0.0);
                light *= mix(away, vec3(1.0 + 0.50 * w, 1.0 + 0.40 * w, 1.0 + 0.22 * w), sunny);
            } else
                light = s * vp.sun.w * atm.sunlight.x * vec3(1.0, 1.0 - 0.05 * w, 1.0 - 0.14 * w) +
                        ambient * atm.sunlight.y * vec3(1.0 - 0.06 * w, 1.0, 1.0 + 0.08 * w);
        }
        // (a surface the game shaded by itself, in the shade: by day alone,
        // the less daylight the game gives it, the less there is to take)
        if (painted >= 0.0) light *= 1.0 - atm.world_look.y * atm.shadow.x * (1.0 - painted) * clamp(ambient, 0.0, 1.0);
        // Rim light (not in the original; RIM LIGHT): creatures, people and
        // vehicles of the world get a soft edge of light along their
        // silhouette, cool from the sky above and warm towards the sun, which
        // lifts them off what is behind them as on a film set
        if (atm.looks.x > 0.0 && (flags & (ACTOR | WORLD)) == (ACTOR | WORLD) && length(n) > 0.0) {
            vec3 nn = normalize(n);
            float rim = pow(1.0 - clamp(dot(nn, normalize(-view_pos)), 0.0, 1.0), 4.0);
            float sky = 0.45 + 0.55 * max(dot(nn, atm.axes[1].xyz), 0.0);
            float sunward = max(dot(nn, vp.sun.xyz), 0.0) * clamp(vp.sun.w, 0.0, 1.0);
            light += rim * atm.looks.x * (vec3(0.62, 0.72, 0.9) * sky + vec3(1.0, 0.82, 0.58) * sunward);
        }
        // Lightning lights the world for a moment from where it strikes:
        // what faces it stands out, what faces away stays dark
        if (atm.mist.w > 0.0 && (flags & WORLD) != 0u && length(n) > 0.0)
            light += atm.mist.w * (0.12 + 0.75 * max(dot(normalize(n), lightning_dir()), 0.0));
        // Global illumination: the ambient light in the colour of the sky
        if (atm.gi.y > 0.0 && atm.sunlight.z > 0.0 && !sky) {
            bool clear = (flags & WORLD) != 0u;
            float w = atm.sunlight.z;
            float a = ambient * (clear ? atm.sunlight.y : 1.0);
            light += a * (sky_ambient(n) - (clear ? vec3(1.0 - 0.06 * w, 1.0, 1.0 + 0.08 * w) : vec3(1.0)));
        }
#ifdef RAY_TRACING
        // Global illumination (not in the original; GLOBAL ILLUMINATION): the
        // player's car takes the light the ground and the scenery around it
        // throw back (the rest of the world gets it with the ambient occlusion,
        // ao.frag: this car, in a viewport of its own, is drawn after it. Not
        // the other cars and the people, ACTOR, which are in the world's and
        // have it from there: given both, the flagman at the start, with the
        // sunlit ground all round him, shone like plastic). A few rays over the hemisphere
        // above the bodywork, the same spread for every pixel and every image
        // (smooth over the smoothed normals, and steady)
        if (atm.gi.y > 0.0 && (flags & CAR) != 0u && length(normal) > 0.0) {
            vec3 gn = normalize(normal);
            if (dot(gn, view_pos) > 0.0) gn = -gn;
            vec3 from = view_pos + gn * (0.03 + 0.002 * length(view_pos));
            vec3 gt = normalize(cross(abs(gn.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), gn));
            vec3 gb = cross(gn, gt);
            float world_sun = max(vp.sun.w, 0.0) * (atm.sunlight.z > 0.0 ? atm.sunlight.x : 1.0);
            float world_ambient = ambient * (atm.sunlight.z > 0.0 ? atm.sunlight.y : 1.0);
            vec3 back = vec3(0.0);
            int RAYS = int(atm.gi.z);
            for (int i = 0; i < RAYS; i++) {
                float u = (float(i) + 0.5) / float(RAYS);
                float a = float(i) * 0.618034 * 6.2831853;
                float r = sqrt(u);
                vec3 dir = normalize(gt * (r * cos(a)) + gb * (r * sin(a)) + gn * sqrt(1.0 - u));
                back += rt_bounce(from, dir, atm.gi.w, normalize(vp.sun.xyz), world_sun, world_ambient);
            }
            // (0.6 of it: in full, a white car on the yellow dirt came out cream all over)
            light += back * (0.6 * atm.gi.y / float(RAYS));
        }
#endif
        // Without the traced bounce above (no ray tracing, or GLOBAL
        // ILLUMINATION off) the player's car had only the game's ambient on
        // the sides away from the sun (the other cars, in the world, miss the
        // bounce of the ambient occlusion pass too): beside the arcade, and beside the same
        // car with ray tracing, its white paint came out a dull grey. A fixed
        // fill (0.2 of the sun; 0.1 with the bounce) in the colour of the sunlit dirt road, stronger on the faces
        // turned to the ground, stands in for the light the ground throws back
        // (and the other cars, ACTOR with specular paint, as in the replays
        // and the attract: not the people, who are self-lit cards. In a game
        // of cars alone, mirror.y: elsewhere what moves and shines is a ship,
        // a planet turning in space or an animal, and came out too bright)
        bool car_body = (flags & CAR) != 0u || (atm.mirror.y > 0.5 && (flags & (ACTOR | SPECULAR)) == (ACTOR | SPECULAR));
        // (with the traced bounce, a smaller share: the cars in the world are
        // also darkened by the occlusion pass, and the bounce alone left them
        // darker than without ray tracing)
        float fill = atm.gi.y > 0.0 ? atm.mirror.x : atm.gi.x;
        if (fill > 0.0 && car_body && length(normal) > 0.0) {
            vec3 fn = normalize(normal);
            if (dot(fn, view_pos) > 0.0) fn = -fn;
            float down = 0.5 - 0.5 * dot(fn, normalize(atm.axes[1].xyz));
            float world_sun = max(vp.sun.w, 0.0) * (atm.sunlight.z > 0.0 ? atm.sunlight.x : 1.0);
            // (the ground round a car in the shade is mostly in the shade too: less
            // of it, car_shadow.y; at 0.35 the car came out darker than that ground)
            light += vec3(1.0, 0.92, 0.80) * world_sun * fill * (0.6 + 0.4 * down) * mix(atm.car_shadow.y, 1.0, probe.x) * probe.y;
        }
        // What glows in the world (R3DScene::glows; not in the original): a
        // light along each blade or bolt, or round a fireball, falling off with
        // the distance to its nearest point, wrapped a little round the
        // surfaces it meets; a glint of it on what shines
        vec3 glow_hi = vec3(0.0);
        bool glossy = atm.glow_info.y > 0.0 && (surface == SURFACE_GLOSSY_BLACK || surface == SURFACE_GLOSSY_BLACK_HARD);
        for (int i = 0; i < int(atm.glow_info.x); i++) {
            vec3 ga = atm.glow[i * 3].xyz, gb = atm.glow[i * 3 + 1].xyz, ab = gb - ga;
            float gr = atm.glow[i * 3].w;
            float h = clamp(dot(view_pos - ga, ab) / max(dot(ab, ab), 1e-10), 0.0, 1.0);
            vec3 d = ga + ab * h - view_pos;
            float dist2 = dot(d, d);
            if (dist2 > 36.0 * gr * gr) continue;   // too far to matter (under 3%)
            float dist = sqrt(dist2);
            float att = 1.0 / (1.0 + dist2 / (gr * gr));
            vec3 gl = d / max(dist, 1e-6);
            float ndl = length(n) > 0.0 ? max(dot(normalize(n), gl), 0.0) * 0.8 + 0.2 : 0.6;
            vec3 gcol = atm.glow[i * 3 + 2].rgb * atm.glow[i * 3 + 1].w * att;
            light += gcol * ndl;
            if (length(n) > 0.0 && ((flags & SPECULAR) != 0u || glossy))
                glow_hi += gcol * pow(max(dot(normalize(n), normalize(gl + normalize(-view_pos))), 0.0), 48.0) * (glossy ? 1.0 : 0.5);
        }
        // The spotlight: in the original a flat lobe. The modern torch (not in
        // the original; MODERN TORCH) comes from the eye, so it shades the
        // surfaces it meets (faces turned away get less), is warm, and glints
        // on what it hits head-on
        float glint = 0.0;
        if ((flags & WORLD) != 0u && atm.spot.z > 0.0) {
            float lobe = spotlight().x;
            if (atm.looks.y > 0.5 && lobe > 0.0) {
                float ndl = length(n) > 0.0 ? max(dot(normalize(n), normalize(-view_pos)), 0.0) : 1.0;
                light += atm.spot_color.rgb * TORCH_TINT * lobe * (0.25 + 1.3 * ndl);
                glint = lobe * pow(ndl, 48.0) * (0.12 + ((flags & SPECULAR) != 0u ? 0.6 * params.z : 0.0));
            } else {
                light += atm.spot_color.rgb * lobe;
            }
        }
        // A world seen from space (SURFACE_NIGHT_LIGHTS; not in the
        // original): a sunlit half and a night half almost black, a thin
        // bright edge along the lit limb, and on the night side specks of
        // warm light in its darker texels (its cities, its trenches): one
        // texel in some seventy, their average glow where the texels are
        // smaller than a pixel
        vec3 night_lights = vec3(0.0);
        if (atm.surfaces.x > 0.0 && surface == SURFACE_NIGHT_LIGHTS && length(n) > 0.0 && length(vp.sun.xyz) > 0.01) {
            vec3 nn = normalize(n);
            float ndl = dot(nn, normalize(vp.sun.xyz));
            float day = smoothstep(-0.08, 0.35, ndl);
            light = vec3(0.035, 0.04, 0.055) + day * (light * 1.25 + vec3(0.05));
            float limb = pow(1.0 - clamp(dot(nn, normalize(-view_pos)), 0.0, 1.0), 3.0);
            light += limb * smoothstep(-0.1, 0.5, ndl) * vec3(0.55, 0.6, 0.7);
            ivec2 size = ivec2(32 << int((tex >> 22) & 7u), 32 << int((tex >> 25) & 7u));
            vec2 st = uv * vec2(size);
            vec2 cell = floor(st);
            float h = fract(sin(dot(cell, vec2(12.9898, 78.233))) * 43758.5453);
            float dark = 1.0 - smoothstep(0.22, 0.42, dot(t.rgb, vec3(0.2126, 0.7152, 0.0722)));
            float speck = step(0.985, h) * dark * (1.0 - smoothstep(0.25, 0.5, length(fract(st) - 0.5)));
            // (texels to a pixel from the derivatives taken in uniform control flow, main's first lines)
            float texel_px = max(length(duv_dx * vec2(size)), length(duv_dy * vec2(size))) / lod_scale;
            speck = mix(speck, 0.015 * 0.35 * dark, clamp(texel_px - 0.7, 0.0, 1.0));
            float tint = fract(h * 7.31);
            night_lights = (1.0 - day) * speck * 2.4 * mix(vec3(1.0, 0.72, 0.38), vec3(1.0, 0.9, 0.7), step(0.8, tint));
        }
        c.rgb *= light;
        c.rgb += night_lights + glow_hi;
        // Black that shines (SURFACE_GLOSSY_BLACK; not in the original):
        // armour and a helmet are glossy, as in the films. A sharp highlight
        // of the key light, and the room reflected at grazing angles (a cool
        // blue from above, dark below); only on the dark texels, buttons and
        // grey parts keep their look. _HARD: shinier, sharper (a helmet)
        if (glossy && length(n) > 0.0) {
            vec3 nn = normalize(n), eye = normalize(-view_pos);
            float black = 1.0 - smoothstep(0.08, 0.3, dot(t.rgb, vec3(0.2126, 0.7152, 0.0722)));
            bool hard = surface == SURFACE_GLOSSY_BLACK_HARD;
            float ndv = clamp(dot(nn, eye), 0.0, 1.0);
            float fres = 0.04 + 0.96 * pow(1.0 - ndv, 5.0);
            vec3 r = reflect(-eye, nn);
            float up = dot(r, atm.axes[1].xyz);
            vec3 room = mix(vec3(0.015, 0.018, 0.03), vec3(0.2, 0.27, 0.42), smoothstep(-0.3, 0.7, up));
            vec3 key = length(vp.sun.xyz) > 0.01 ? normalize(vp.sun.xyz) : normalize(atm.axes[1].xyz + eye + vec3(1e-4));
            vec3 hl = normalize(key + eye);
            float hi = pow(max(dot(nn, hl), 0.0), hard ? 90.0 : 40.0) * (hard ? 1.6 : 0.7) * max(vp.sun.w, 0.35);
            // a broad soft sheen too, so the folds read in the dark
            float sheen = pow(max(dot(nn, hl), 0.0), 8.0) * 0.06;
            c.rgb += black * ((room * fres * (hard ? 1.4 : 0.8)) + vec3(hi + sheen) * vec3(0.9, 0.95, 1.0));
        }
        c.rgb += glint * atm.spot_color.rgb * TORCH_TINT;
        if ((flags & SPECULAR) != 0u) {
            uint shin = (flags >> 10) & 3u;
            float powers[4] = float[](8.0, 16.0, 32.0, 64.0);
            float scales[4] = float[](1.6, 1.6, 2.4, 3.2);
            float f = pow(max(s, 0.0), powers[shin]) * scales[shin] * params.z * vp.sun.w *
                      (atm.sunlight.z > 0.0 && (flags & WORLD) != 0u ? atm.sunlight.x : 1.0);
            c.rgb += f;
        }
        if (atm.rain.x > 0.0 && (flags & WORLD) != 0u && vp.quality.x > 0.0 && length(n) > 0.0)
            c.rgb = wet_surface(c.rgb, n, world_pos, world_px);
    }
    // Sega Rally 2 (not in the original): clear coat on the cars' paint, and
    // their glass. The game marks both specular; the cars are the player's
    // (CAR: its own viewport) and the others (ACTOR), whose paint is
    // specular. The player's car is in layers: the paint (untextured), its
    // decals, a see-through self-lit shine over the bodywork (with texture
    // alpha: the original's painted reflection, left as it is) and the glass,
    // a see-through self-lit texture without texture alpha over a black base.
    // The sky and the ground are mirrored with the Fresnel rise at grazing
    // angles, and the sun as a glint
    bool shine_layer = (flags & (LUMINOUS | TEX_ALPHA)) == (LUMINOUS | TEX_ALPHA);
    if ((flags & (CAR | ACTOR)) != 0u && (flags & SPECULAR) != 0u && !shine_layer && length(normal) > 0.0) {
        // The cars' normals rebuilt smooth over the bodywork
        // (R3DSceneBuilder::smooth_car_normals): the reflection glides over
        // the panels instead of jumping from facet to facet
        vec3 nn = normalize(normal), eye = normalize(-view_pos);
        if (dot(nn, eye) < 0.0) nn = -nn;
        bool glass = (flags & (LUMINOUS | TEXTURED)) == (LUMINOUS | TEXTURED);
        float ndv = clamp(dot(nn, eye), 0.0, 1.0);
        // Rally cars are not showroom cars: a satin, dusty paint. Less of a
        // mirror (the Fresnel rise held back too), and dirtier low down and on
        // the sides, where the wheels throw the dust, than on the roof and bonnet
        vec3 world_up = normalize(atm.axes[1].xyz);
        float clean = mix(0.35, 1.0, smoothstep(-0.3, 0.7, dot(nn, world_up)));
        // The glass: blotches of dried mud and dust, fixed to it (its texture
        // coordinates), that break the reflection up and veil it, heavier towards
        // its lower edge
        float grime = 0.0;
        if (glass) {
            vec2 g = uv * vec2(9.0, 5.0);
            float blotch = atm_noise(vec3(g, 0.0)) * 0.6 + atm_noise(vec3(g * 3.1, 1.7)) * 0.3 + atm_noise(vec3(g * 9.0, 3.3)) * 0.1;
            grime = smoothstep(0.30, 0.62, blotch + 0.25 * (1.0 - clamp(uv.y, 0.0, 1.0)));
            clean = mix(1.0, 0.15, grime);
        }
        float f0 = glass ? 0.12 : 0.06;
        float fres = (f0 + (0.55 - f0) * pow(1.0 - ndv, 5.0)) * clean;
        vec3 r = reflect(-eye, nn);
        float up = dot(r, world_up);
        // Rough: a soft horizon and sky (the glass sharper)
        float soft_h = glass ? 0.04 : 0.18;
        vec3 sky = mix(vec3(0.90, 0.92, 0.95), vec3(0.40, 0.56, 0.85), smoothstep(0.0, 0.6, up));
        vec3 env = mix(vec3(0.42, 0.37, 0.30), sky, smoothstep(-soft_h, soft_h, up));   // below: the sunlit dirt road
        // What the paint mirrors, as bright as it is (multiplied by the
        // car's own light, sun plus an ambient of 1, it laid a white veil over it)
        vec3 refl = env * 0.85;
#ifdef RAY_TRACING
        // With ray tracing the world itself: the scenery, the stands and the
        // other cars mirrored where the reflected ray meets them, lit by the
        // sun and the ambient as the scene is, fading into the sky with distance
        if (atm.rt.x > 0.0 && atm.mirror.w > 0.5) {
            vec3 hit_colour;
            float hit_dist;
            vec3 from = view_pos + nn * (0.03 + 0.002 * length(view_pos));
            if (rt_trace_surface(from, r, 250.0, RT_LOW | RT_HIGH | RT_ACTOR, hit_colour, hit_dist)) {
                vec3 lit = hit_colour * clamp(0.45 + 0.55 * max(vp.sun.w, 0.0), 0.0, 1.0);
                // The paint blurs what it mirrors (half the sharp image, half
                // the soft surroundings); the glass keeps it
                lit = mix(lit, refl, glass ? 0.15 : 0.5);
                refl = mix(lit, refl, smoothstep(60.0, 250.0, hit_dist));
            }
        }
#endif
        c.rgb = mix(c.rgb, refl, clamp(fres, 0.0, 1.0));
        if (glass)   // the dust itself: a dull, light brown film, lit like the car
            c.rgb = mix(c.rgb, vec3(0.55, 0.48, 0.38) * (ambient + 0.6 * max(vp.sun.w, 0.0)), 0.6 * grime);
        if (length(vp.sun.xyz) > 0.01) {
            // a sharp glint on the glass, a broad sheen on the satin paint
            float glint = pow(max(dot(r, normalize(vp.sun.xyz)), 0.0), glass ? 900.0 : 60.0);
            // (in the shade the glass's goes; some of the paint's broad sheen stays, car_shadow.z)
            float sheen_sun = glass ? car_sun : mix(atm.car_shadow.z, 1.0, car_sun);
            c.rgb += vec3(1.0, 0.97, 0.9) * glint * (glass ? 2.0 : 0.35) * clean * vp.sun.w * sheen_sun;
        }
    }
    // The original clips the light at white; with HDR lighting the highlights
    // (sunlit surfaces, fire, specular) keep going and the composition's tone
    // curve rolls them off
    c.rgb = min(c.rgb, vec3(atm.soft.z > 0.5 ? 8.0 : 1.0));

    float fog = params.y * clamp(vp.params.z + (-view_pos.z) * vp.params.y, 0.0, 1.0);
    vec3 fog_color = vp.fog_color.rgb * vp.fog_color.a;
    // The lightning channel shows only where the fog hides almost everything
    if ((flags & WORLD) != 0u && fog > 0.0)
        fog_color = fog_color * (mist_light(view_pos) + lightning_glow(view_pos) * pow(fog, 6.0) * smoothstep(0.9, 1.0, fog)) +
                    atm.spot_fog.rgb * spotlight().y;
    c.rgb = mix(c.rgb, fog_color, fog);
    // The modern torch's beam in the air between the eye and this surface
    if ((flags & WORLD) != 0u && -view_pos.z > 0.0) c.rgb += torch_air(view_pos.xy / -view_pos.z, length(view_pos));
    // Optional distance haze
    if ((flags & WORLD) != 0u && atm.haze.a > 0.0) {
        c.rgb = distance_haze(c.rgb, view_pos, fog);
        if ((flags & APPEARS) != 0u) c.rgb = haze_appears(c.rgb, view_pos, float(flags >> 26u) / 63.0);
    }
    // The world fading into the dark ahead where the game says so (not in
    // the original): scenery it adds a stretch at a time at its far end (a
    // trench) comes out of the black instead of popping up
    if ((flags & WORLD) != 0u && atm.surfaces.y > 0.0) {
        float far = atm.surfaces.y;
        c.rgb *= 1.0 - atm.surfaces.z * smoothstep(0.35 * far, 0.95 * far, length(view_pos));
    }
    // Opaque pass: the colour written is always solid, since a filtered alpha
    // would let the 2D background show through. With MSAA, alpha-tested edges
    // become partial sample coverage instead (smooth foliage outlines).
    // (Here, after the lighting, rather than with the other discards: the
    // pixels of a block of 2x2 share their sun rays through derivatives)
    if (vp.quality.x > 0.0) {
        opaque_coverage(t.a);
        c.a = 1.0;
    }
    // Soft particles: smoke, fire and other translucent surfaces of the world
    // fade out where they meet what stands behind them, instead of a hard line.
    // Textured ones only: the game's untextured black patch under each car (its
    // shadow) lies 3 cm over the road once the car is set down on it
    // (settle_player_car), and faded over 2 m it was gone
    // Not what lies on the surface behind it (atm.soft.x 2): the tyre tracks
    // the game lays on the sand, a few centimetres over it, were faded to
    // nothing. Told by its distance from the eye changing across the screen
    // as that of the surface behind does (a sprite standing in the ground, a
    // cloud, change otherwise)
    if (vp.quality.x < 0.0 && atm.soft.x > 0.0 && (flags & (WORLD | TEXTURED)) == (WORLD | TEXTURED)) {
        ivec2 at = ivec2(gl_FragCoord.xy), last = textureSize(scene_depth, 0) - 1;
        float d = texelFetch(scene_depth, at, 0).r;
        bool lying = false;
        if (atm.soft.x > 1.5 && d > 0.0 && at.x < last.x && at.y < last.y) {
            float dx = texelFetch(scene_depth, at + ivec2(1, 0), 0).r, dy = texelFetch(scene_depth, at + ivec2(0, 1), 0).r;
            if (dx > 0.0 && dy > 0.0) {
                vec2 behind = vec2(1e-3 / dx - 1e-3 / d, 1e-3 / dy - 1e-3 / d);   // the surface behind: its distance's change a pixel on
                vec2 own = vec2(dFdx(-view_pos.z), dFdy(-view_pos.z));
                float size = abs(behind.x) + abs(behind.y) + abs(own.x) + abs(own.y);
                lying = size > 1e-6 && abs(behind.x - own.x) + abs(behind.y - own.y) < 0.15 * size;
            }
        }
        if (d > 0.0 && !lying) c.a *= clamp((view_pos.z + 1e-3 / d) / atm.soft.y, 0.0, 1.0);
    }
    out_color = c;
    // Bloom source: fire, explosions and lights are drawn unlit (luminous);
    // only their bright part glows. Everything else writes no glow, so it
    // hides the glow of what is behind it.
    float peak = max(c.r, max(c.g, c.b));
    bool glows = (flags & (LUMINOUS | WORLD)) == (LUMINOUS | WORLD);
    // ... and, more gently, whatever else of the world is very bright (sunlit
    // surfaces and highlights above white with HDR lighting)
    vec3 glow = glows ? c.rgb * smoothstep(0.6, 1.0, peak)
                      : (flags & WORLD) != 0u ? c.rgb * smoothstep(0.75, 1.6, peak) * 0.6 : vec3(0.0);
    // What the game's fog hides glows as the fogged sky behind it does
    // (compose.frag, glow mode; atm.tone.y its share, R3DRenderer::sky_glow_share):
    // a fogged tree, the very colour of the sky, glowed less than it, and the
    // sky's blurred glow spilt over its outline as a light halo while the
    // tree stood out darker than the fog around it, as a silhouette
    if (!glows && (flags & WORLD) != 0u && atm.tone.y > 0.0 && fog > 0.0) {
        vec3 dir = normalize(view_pos);
        float near_sun = mix(atm.sky_sun.w, 1.0, pow(max(dot(dir, atm.sun.xyz), 0.0), 8.0));
        float hidden = 1.0 - scroll_fog_amount(gl_FragCoord.xy * atm.backdrop.xy);
        vec3 as_sky = c.rgb * smoothstep(0.55, 1.0, peak) * near_sun * hidden * atm.tone.y;
        glow = mix(glow, as_sky, fog);
    }
    if ((flags & MARK) != 0u) glow = vec3(0.0);   // (a tool's mark is no light)
    out_glow = vec4(glow, c.a);
}
