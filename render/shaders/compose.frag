#version 450
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_GOOGLE_include_directive : require
// Final composition: background 2D layers, 3D image and foreground 2D layers,
// with black bars to preserve the Model 3 aspect ratio.
// The 2D layers are upscaled with xBR (Hyllian's xBR-lv2), which rebuilds
// smooth edges from the pixel art instead of blurring or blocking it.
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
layout(set = 0, binding = 0) uniform sampler2D scene3d;
layout(set = 0, binding = 1) uniform sampler2D layer2d_front;
layout(set = 0, binding = 2) uniform sampler2D layer2d_back;
layout(set = 0, binding = 3) uniform sampler2D overlays[64];   // 2D replacement pictures (pack2d.h)
#define ATMOSPHERE_BINDING 4
#include "atmosphere.glsl"
layout(set = 0, binding = 5) uniform sampler2D text_atlas;   // high-resolution text (text_hd.h)
layout(set = 0, binding = 6) uniform sampler2D text_cells;
layout(set = 1, binding = 0) uniform sampler2D bloom;   // blurred glow of luminous surfaces (bloom.frag)
layout(set = 0, binding = 7) uniform sampler2D scene3d_alpha;   // alpha of the 3D image, in red
layout(set = 0, binding = 9) uniform sampler2D sky_coords;   // backdrop replacements (sky_pack.h, tilegen.h)
layout(set = 0, binding = 8) uniform sampler2D sight_pictures[2];   // the players' own gun sights (set_sight_picture)
layout(set = 0, binding = 11) uniform sampler2D layer2d_low;   // what is under the front layer, where the two part (set_front_low)
layout(set = 0, binding = 10) uniform sampler2D sky_fields_panorama;   // the drawn skies' clouds (sky_fields.frag)
layout(set = 1, binding = 2) uniform sampler2D diffusion;   // the picture behind the HUD, blurred (bloom.frag)
layout(set = 1, binding = 1) uniform sampler2D exposure_log;   // 1x1: average log brightness of the 3D image, eased
layout(set = 1, binding = 3) uniform sampler2D bloom_tight;   // the same glow, blurred only a little (halos)
layout(set = 1, binding = 4) uniform sampler2D light_shafts;   // rays.frag

layout(push_constant) uniform Compose {
    vec2 scale;       // image size relative to the window
    vec2 offset;      // top-left corner
    // The guns' sights, in window pixels; a negative x: none. Here, near the
    // start, and each its own member: as the last four floats of the block
    // (bytes 112 to 127) a Radeon 890M read player 1's x wrong, and the sight
    // stayed at the window's left edge (The Lost World's issue 259)
    vec2 sight1;      // player 1's
    vec2 sight2;      // player 2's
    vec2 window;      // window size in pixels
    vec2 layer2d;     // x offset and width of the 4:3 2D area inside the 3D view
    vec2 filter2d;    // x: 1 = xBR, 0 = plain pixels; y: window pixels per 2D pixel
    vec2 sharpen;     // x: sharpening of the 3D image (0 = off); y: 1 = FXAA on the 3D image
    vec4 hud;         // x: shift of the race HUD's corners towards the screen edges (2D pixels, 0 = none; at most a 16:9 view's); y: 1 = HDR lighting;
                      // z: brightness offset of the foreground layers (fades), applied to the overlays;
                      // w: 1 = background layers continue beside the 4:3 area
    vec4 sky;         // x: how many game frames the back layers go on by from where their
                      // last frame put them, by each row's velocity (in sky_coords: sky_motion.h);
                      // y > 0: glow mode, for the bloom: only the bright part of the sky, times y;
                      // z: 1 = a sun in the drawn skies (sky_sun);
                      // w: 1 = mask mode, for the light shafts: the visible sky around the sun;
                      // 2 = measure mode: average log brightness of the 3D image;
                      // 3 = scene mode: the picture behind the HUD (backdrop and 3D), for the diffusion;
                      // 4 = a black picture
    vec4 effects;     // x: bloom strength (0 = off); y: colour saturation (1 = original);
                      // z: gamma (1 = original, higher = brighter mid-tones); w: 1 = light shafts
    vec4 bands;       // x: nothing (the first of those last four floats is left free);
                      // w: where the HUD's bands split, and y: the rows they end and
                      // begin at (R3DRenderer::compose_push);
                      // z: which players' gun sights are their own picture (1 = player 1, 2 = player 2)
} pc;

const ivec2 SIZE_2D = ivec2(496, 384);
const int BACK_MARGIN = 440;   // tilegen.h: the back layers extend beyond both sides
const ivec2 SIZE_BACK = ivec2(496 + 2 * BACK_MARGIN, 384);

// A gun's sight (R3DRenderer::set_sight, for a game's own program: the
// engine's editor draws them itself): ring and cross with a dark outline so
// it reads on any background; player 1's yellow, player 2's cyan
vec4 sight_ring(vec2 frag, vec2 at, vec3 tint) {
    vec2 d = frag - at;
    float size = max(10.0, pc.window.y / 60.0);
    float r = length(d);
    float ring = abs(r - size);
    float cross = min(abs(d.x), abs(d.y));
    bool in_cross = max(abs(d.x), abs(d.y)) < size * 1.6 && r > size * 0.35;
    float core = min(ring, in_cross ? cross : 1e9);
    if (core < 1.2) return vec4(tint, 1.0);
    if (core < 3.0) return vec4(0.0, 0.0, 0.0, 0.85);   // outline
    if (r < 1.8) return vec4(tint, 1.0);                // centre dot
    return vec4(0.0);
}

// A player's own picture, centred on the gun: its pixels count as pixels of
// a 1080-line screen, so it keeps its size at any resolution
vec4 sight_picture(vec2 frag, vec2 at, int player) {
    vec2 size = vec2(textureSize(sight_pictures[player], 0)) * (pc.window.y / 1080.0);
    vec2 t = (frag - at) / size + 0.5;
    if (any(lessThan(t, vec2(0.0))) || any(greaterThan(t, vec2(1.0)))) return vec4(0.0);
    return texture(sight_pictures[player], t);
}

// Player 1 or 2's sight: their own picture if there is one, else the ring
vec4 player_sight(vec2 frag, vec2 at, int player, vec3 tint) {
    if ((int(pc.bands.z) & (1 << player)) != 0) return sight_picture(frag, at, player);
    return sight_ring(frag, at, tint);
}

// ---- xBR-lv2 ---------------------------------------------------------------

const vec4 Ao = vec4(1.0, -1.0, -1.0, 1.0);
const vec4 Bo = vec4(1.0, 1.0, -1.0, -1.0);
const vec4 Co = vec4(1.5, 0.5, -0.5, 0.5);
const vec4 Ax = vec4(1.0, -1.0, -1.0, 1.0);
const vec4 Bx = vec4(0.5, 2.0, -0.5, -2.0);
const vec4 Cx = vec4(1.0, 1.0, -0.5, 0.0);
const vec4 Ay = vec4(1.0, -1.0, -1.0, 1.0);
const vec4 By = vec4(2.0, 0.5, -2.0, -0.5);
const vec4 Cy = vec4(2.0, 0.0, -1.0, 0.5);
const vec4 Ci = vec4(0.25);
const float EQ_THRESHOLD = 15.0;
const float LV2_COEFFICIENT = 2.0;

// Edge-detection value of a texel: luma, with transparency far from any colour
float val(vec4 c) {
    return c.a < 0.5 ? -128.0 : dot(c.rgb, vec3(0.2126, 0.7152, 0.0722)) * 255.0;
}
vec4 df(vec4 a, vec4 b) { return abs(a - b); }
bvec4 eq(vec4 a, vec4 b) { return lessThan(df(a, b), vec4(EQ_THRESHOLD)); }
bvec4 neq(vec4 a, vec4 b) { return not(eq(a, b)); }
bvec4 band(bvec4 a, bvec4 b) { return bvec4(a.x && b.x, a.y && b.y, a.z && b.z, a.w && b.w); }
bvec4 bor(bvec4 a, bvec4 b) { return bvec4(a.x || b.x, a.y || b.y, a.z || b.z, a.w || b.w); }
vec4 wdist(vec4 a, vec4 b, vec4 c, vec4 d, vec4 e, vec4 f, vec4 g, vec4 h) {
    return df(a, b) + df(a, c) + df(d, e) + df(d, f) + 4.0 * df(g, h);
}
float cdist(vec4 a, vec4 b) { return dot(abs(a - b), vec4(1.0)); }

vec4 texel(sampler2D layer, ivec2 size, ivec2 p) { return texelFetch(layer, clamp(p, ivec2(0), size - 1), 0); }

vec4 xbr(sampler2D layer, vec2 q, ivec2 size) {
    vec2 pos = q * vec2(size);
    ivec2 e0 = ivec2(floor(pos));
    vec2 fp = pos - vec2(e0);
    //    A1 B1 C1
    // A0 A  B  C  C4
    // D0 D  E  F  F4
    // G0 G  H  I  I4
    //    G5 H5 I5
    vec4 A1 = texel(layer, size, e0 + ivec2(-1, -2)), B1 = texel(layer, size, e0 + ivec2(0, -2)), C1 = texel(layer, size, e0 + ivec2(1, -2));
    vec4 A0 = texel(layer, size, e0 + ivec2(-2, -1)), A = texel(layer, size, e0 + ivec2(-1, -1)), B = texel(layer, size, e0 + ivec2(0, -1));
    vec4 C = texel(layer, size, e0 + ivec2(1, -1)), C4 = texel(layer, size, e0 + ivec2(2, -1));
    vec4 D0 = texel(layer, size, e0 + ivec2(-2, 0)), D = texel(layer, size, e0 + ivec2(-1, 0)), E = texel(layer, size, e0);
    vec4 F = texel(layer, size, e0 + ivec2(1, 0)), F4 = texel(layer, size, e0 + ivec2(2, 0));
    vec4 G0 = texel(layer, size, e0 + ivec2(-2, 1)), G = texel(layer, size, e0 + ivec2(-1, 1)), H = texel(layer, size, e0 + ivec2(0, 1));
    vec4 I = texel(layer, size, e0 + ivec2(1, 1)), I4 = texel(layer, size, e0 + ivec2(2, 1));
    vec4 G5 = texel(layer, size, e0 + ivec2(-1, 2)), H5 = texel(layer, size, e0 + ivec2(0, 2)), I5 = texel(layer, size, e0 + ivec2(1, 2));

    // The four corner rotations are evaluated at once in the vector lanes
    vec4 b = vec4(val(B), val(D), val(H), val(F));
    vec4 c = vec4(val(C), val(A), val(G), val(I));
    vec4 e = vec4(val(E));
    vec4 d = b.yzwx, f = b.wxyz, g = c.zwxy, h = b.zwxy, i = c.wxyz;
    vec4 i4 = vec4(val(I4), val(C1), val(A0), val(G5));
    vec4 i5 = vec4(val(I5), val(C4), val(A1), val(G0));
    vec4 h5 = vec4(val(H5), val(F4), val(B1), val(D0));
    vec4 f4 = h5.yzwx;

    // Straight-line inequations for 45, 30 and 60 degree edges
    vec4 fx = Ao * fp.y + Bo * fp.x;
    vec4 fx_left = Ax * fp.y + Bx * fp.x;
    vec4 fx_up = Ay * fp.y + By * fp.x;

    bvec4 restriction_lv1 = band(neq(e, f), neq(e, h));
    bvec4 lv2_extra = bor(bor(band(neq(f, b), neq(f, c)), band(neq(h, d), neq(h, g))),
                          bor(band(eq(e, i), bor(band(neq(f, f4), neq(f, i4)), band(neq(h, h5), neq(h, i5)))),
                              bor(eq(e, g), eq(e, c))));
    restriction_lv1 = band(restriction_lv1, lv2_extra);
    bvec4 restriction_left = band(neq(e, g), neq(d, g));
    bvec4 restriction_up = band(neq(e, c), neq(b, c));

    // Edge smoothing about one window pixel wide
    vec4 delta = vec4(1.0 / max(pc.filter2d.y, 1.0));
    vec4 deltaL = vec4(0.5, 1.0, 0.5, 1.0) * delta;
    vec4 deltaU = deltaL.yxwz;
    vec4 fx45i = clamp((fx + delta - Co - Ci) / (2.0 * delta), 0.0, 1.0);
    vec4 fx45 = clamp((fx + delta - Co) / (2.0 * delta), 0.0, 1.0);
    vec4 fx30 = clamp((fx_left + deltaL - Cx) / (2.0 * deltaL), 0.0, 1.0);
    vec4 fx60 = clamp((fx_up + deltaU - Cy) / (2.0 * deltaU), 0.0, 1.0);

    vec4 wd1 = wdist(e, c, g, i, h5, f4, h, f);
    vec4 wd2 = wdist(h, d, i5, f, i4, b, e, i);
    bvec4 edri = band(lessThanEqual(wd1, wd2), restriction_lv1);
    bvec4 edr = band(lessThan(wd1, wd2), restriction_lv1);
    bvec4 edr_left = band(band(lessThanEqual(LV2_COEFFICIENT * df(f, g), df(h, c)), restriction_left), edr);
    bvec4 edr_up = band(band(greaterThanEqual(df(f, g), LV2_COEFFICIENT * df(h, c)), restriction_up), edr);

    fx45 = vec4(edr) * fx45;
    fx30 = vec4(edr_left) * fx30;
    fx60 = vec4(edr_up) * fx60;
    fx45i = vec4(edri) * fx45i;

    bvec4 px = lessThanEqual(df(e, f), df(e, h));
    vec4 maximos = max(max(fx30, fx60), max(fx45, fx45i));

    vec4 res1 = E;
    res1 = mix(res1, px.x ? F : H, maximos.x);
    res1 = mix(res1, px.z ? D : B, maximos.z);
    vec4 res2 = E;
    res2 = mix(res2, px.y ? B : F, maximos.y);
    res2 = mix(res2, px.w ? H : D, maximos.w);
    return cdist(E, res2) >= cdist(E, res1) ? res2 : res1;
}

vec4 layer(sampler2D tex, vec2 q, ivec2 size) {
    return pc.filter2d.x > 0.5 ? xbr(tex, q, size) : texture(tex, q);
}

#include "sky_procedural.glsl"

// A drawn sky at a point of the layers (sky_procedural), with the clouds read
// from the panorama sky_fields.frag keeps drawn (x wraps around)
vec3 sky_panorama(vec2 at, vec3 sky, vec3 lit) {
    float t = sky_t(at.y);
    vec3 f = texture(sky_fields_panorama, vec2(at.x / 512.0, t)).xyz;
    return sky_shade(f, t, sky, lit);
}

// ---- Backdrop replacements ---------------------------------------------------
// The back layer pixels that show a replaced backdrop say which picture and
// which point of its 512x512 layer they show; the picture is sampled in
// between at full resolution, following the game's scroll.

const uint SKY_FIRST_SLOT = 56u;        // screen_2d.h: SKY_FIRST_SLOT

// Which sky and which point of it each back layer pixel shows (a frame's
// drawn skies: frame_scene.h, fit_skies): a picture sampled in between, or
// a sky drawn anew at that point, with soft clouds that drift
// (sky_procedural.glsl, its clouds read from their panorama). dx, dy:
// screen derivatives of qb * SIZE_BACK / 512 (explicit, as the position
// wraps every 512 pixels)
bool sky_layer(vec2 qb, vec2 dx, vec2 dy, inout vec4 back) {
    vec2 pos = qb * vec2(SIZE_BACK);
    ivec2 t = clamp(ivec2(floor(pos)), ivec2(0), SIZE_BACK - 1);
    vec4 v = texelFetch(sky_coords, t, 0);
    if (v.a < 0.5) return false;
    uvec4 b = uvec4(round(v * 255.0));
    vec2 at = vec2(b.r | ((b.b & 1u) << 8), b.g | (((b.b >> 1) & 1u) << 8)) + clamp(pos - vec2(t), 0.0, 1.0);
    uint slot = SKY_FIRST_SLOT + ((b.b >> 2) & 7u);
    vec4 s;
    if ((b.b & 128u) == 0u) {
        s = textureGrad(overlays[nonuniformEXT(slot)], fract(at / 512.0), dx, dy);
    } else {
        // The colours of this sky's band of rows, taken from its own picture (the row after the screen's)
        float y = mod(at.y, 512.0);
        float fy = clamp(y / 16.0 - 0.5, 0.0, 31.0);
        int band = int(fy), table = 8 + int((b.b >> 2) & 7u) * 64;
        int next = min(band + 1, 31);
        vec3 sky = mix(texelFetch(sky_coords, ivec2(table + band * 2, SIZE_BACK.y), 0).rgb,
                       texelFetch(sky_coords, ivec2(table + next * 2, SIZE_BACK.y), 0).rgb, fy - float(band));
        vec3 lit = mix(texelFetch(sky_coords, ivec2(table + band * 2 + 1, SIZE_BACK.y), 0).rgb,
                       texelFetch(sky_coords, ivec2(table + next * 2 + 1, SIZE_BACK.y), 0).rgb, fy - float(band));
        if ((b.b & 64u) != 0u) {   // the sky above the one with the horizon
            s = vec4(sky_panorama(vec2(at.x, y - 512.0), sky, lit), 1.0);
        } else {
            vec3 c = sky_panorama(vec2(at.x, y), sky, lit);
            // The trees along the horizon: the dark parts of the bottom rows
            // of its own picture, where the card has it
            if (y > 455.0 && texelFetch(sky_coords, ivec2(table, SIZE_BACK.y), 0).a > 0.5) {
                vec4 o = textureGrad(overlays[nonuniformEXT(slot)], fract(at / 512.0), dx, dy);
                c = mix(c, o.rgb * 0.9, 1.0 - smoothstep(0.10, 0.20, dot(o.rgb, vec3(0.2126, 0.7152, 0.0722))));
            }
            s = vec4(c, 1.0);
        }
    }
    // Fade offset of the layer pair, in the last row
    vec3 offset = (texelFetch(sky_coords, ivec2((b.b >> 5) & 1u, SIZE_BACK.y), 0).rgb * 255.0 - 128.0) * (2.0 / 255.0);
    back = vec4(clamp(s.rgb + offset, 0.0, 1.0) * s.a, s.a);
    return (b.b & 128u) != 0u;
}

// The sun in the drawn skies (SUN), where the game's own light comes from: a
// small bright disc with a warm halo around it. p: position in the 3D image
vec3 sky_sun(vec3 c, vec2 p) {
    if (atm.sun.w <= 0.0 || atm.view.x == 0.0 || atm.view.y == 0.0) return c;
    vec2 ndc = p * 2.0 - 1.0;
    vec3 dir = normalize(vec3((ndc.x + atm.view.z) / atm.view.x, (ndc.y + atm.view.w) / atm.view.y, -1.0));
    float mu = dot(dir, atm.sky_sun.xyz);
    if (mu <= 0.0) return c;
    // Clouds (grey, where the clear sky is blue) hide the disc and dim the halo
    float clear = smoothstep(0.05, 0.22, c.b - c.r);
    float disc = smoothstep(0.99990, 0.99994, mu) * clear;   // about half a degree across
    float halo = (0.55 * pow(mu, 900.0) + 0.18 * pow(mu, 60.0)) * mix(0.45, 1.0, clear);
    return min(c + disc * vec3(1.0, 0.97, 0.88) + halo * vec3(1.0, 0.86, 0.62) * atm.sun.w, vec3(1.0));
}

// ---- The renderer's space (REMADE SPACE, not in the original) ---------------
// In place of the star field a game names (R3DViewport::stars): stars of many
// brightnesses and colours, the Milky Way with its dust lanes and a few faint
// nebulae, fixed to the game's star field so they turn as it does
float space_h31(vec3 p) {
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}
vec3 space_h33(vec3 p) {
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.xxy + p.yxx) * p.zyx);
}
float space_noise(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(space_h31(i), space_h31(i + vec3(1, 0, 0)), f.x),
                   mix(space_h31(i + vec3(0, 1, 0)), space_h31(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(space_h31(i + vec3(0, 0, 1)), space_h31(i + vec3(1, 0, 1)), f.x),
                   mix(space_h31(i + vec3(0, 1, 1)), space_h31(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
float space_fbm(vec3 p) {
    float s = 0.0, a = 0.5;
    for (int i = 0; i < 5; i++) {
        s += a * space_noise(p);
        p = p * 2.03 + vec3(1.7, 9.2, 5.3);
        a *= 0.5;
    }
    return s;
}
// One layer of stars: a grid on each face of a cube around the camera, at
// most one star per cell (chance), the four cells around the nearest corner
// looked at. px: size of a pixel (radians)
vec3 space_stars(vec3 d, float cells, float chance, float bright, float px, float seed) {
    vec3 a = abs(d);
    float face;
    vec2 uv;
    if (a.x >= a.y && a.x >= a.z) { face = d.x > 0.0 ? 0.0 : 1.0; uv = d.yz / a.x; }
    else if (a.y >= a.z) { face = d.y > 0.0 ? 2.0 : 3.0; uv = d.xz / a.y; }
    else { face = d.z > 0.0 ? 4.0 : 5.0; uv = d.xy / a.z; }
    vec2 g = (uv * 0.5 + 0.5) * cells;
    float rad = 2.0 / cells / (1.0 + dot(uv, uv));   // one cell in radians, about
    vec2 base = floor(g - 0.5);
    vec3 c = vec3(0.0);
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 2; i++) {
            vec2 cell = base + vec2(i, j);
            vec3 h = space_h33(vec3(cell, face * 517.0 + seed));
            if (h.z > chance) continue;
            float k = h.z / chance;   // 0..1: brightness and colour
            float mag = bright * pow(fract(k * 7.31 + h.x), 3.0);
            vec2 at = cell + 0.05 + 0.9 * h.xy;
            float r = length(g - at) * rad;
            float sigma = px * (0.55 + 0.9 * mag);
            float lit = mag * exp(-r * r / (2.0 * sigma * sigma));
            float temp = fract(k * 3.17 + h.y * 5.3);
            vec3 tint = temp < 0.2 ? vec3(1.0, 0.72, 0.52) : temp < 0.45 ? vec3(1.0, 0.92, 0.80)
                      : temp < 0.8 ? vec3(1.0) : vec3(0.70, 0.80, 1.0);
            c += lit * tint;
        }
    return c;
}
vec3 sky_space(vec2 p) {
    vec2 ndc = p * 2.0 - 1.0;
    vec3 dir = normalize(vec3((ndc.x + atm.stars_view.z) / atm.stars_view.x,
                              (ndc.y + atm.stars_view.w) / atm.stars_view.y, -1.0));
    vec3 d = normalize(vec3(dot(atm.stars[0].xyz, dir), dot(atm.stars[1].xyz, dir), dot(atm.stars[2].xyz, dir)));
    float px = 2.0 * atm.backdrop.y / abs(atm.stars_view.y);
    // The Milky Way: a band around the sky, with dark dust lanes along it
    vec3 n = normalize(vec3(0.32, 0.86, 0.40));
    float lat = dot(d, n);
    float band = exp(-lat * lat / 0.035);
    float core = exp(-lat * lat / 0.006);
    float cloud = space_fbm(d * 3.0 + 4.1);
    float dust = smoothstep(0.42, 0.68, space_fbm(d * 7.0 + vec3(2.3, 0.4, 7.7)));
    float milky = band * (0.2 + 1.2 * smoothstep(0.3, 0.75, cloud)) * (1.0 - 0.8 * dust * band);
    vec3 col = vec3(0.004, 0.005, 0.010);
    col += milky * mix(vec3(0.104, 0.104, 0.136), vec3(0.176, 0.152, 0.120), core);
    // Faint nebulae, blue and violet, here and there
    float neb = smoothstep(0.48, 0.78, space_fbm(d * 1.6 + vec3(8.2, 3.1, 1.4)));
    float hue = space_fbm(d * 1.1 + 11.0);
    col += neb * mix(vec3(0.105, 0.038, 0.150), vec3(0.022, 0.090, 0.135), smoothstep(0.35, 0.65, hue)) *
           (0.6 + 0.8 * space_fbm(d * 5.0));
    // Stars: a few bright ones, more dim ones, and many faint ones, crowded in the Milky Way
    col += space_stars(d, 34.0, 0.45, 1.00, px, 1.0);
    col += space_stars(d, 110.0, 0.55, 0.55, px, 2.0);
    col += space_stars(d, 300.0, 0.18 + 0.6 * band, 0.30, px, 3.0);
    return min(col, vec3(1.0));
}

// The night sky (NIGHT SKY, not in the original) where the game leaves a
// black backdrop behind a dark world (The Lost World's T-Rex at the
// trailer): the drawn skies' clouds, faintly moonlit on a deep blue, laid
// around the camera by the world's own directions since there is no layer
// scroll to follow. p: position in the 3D image
vec3 sky_night(vec2 p) {
    vec2 ndc = p * 2.0 - 1.0;
    vec3 dir = normalize(vec3((ndc.x + atm.view.z) / atm.view.x, (ndc.y + atm.view.w) / atm.view.y, -1.0));
    vec3 d = normalize(vec3(dot(atm.axes[0].xyz, dir), dot(atm.axes[1].xyz, dir), dot(atm.axes[2].xyz, dir)));
    float el = asin(clamp(d.y, -1.0, 1.0));
    float t = clamp((el - 0.03) / 1.5, 0.0, 1.0);   // as in sky_procedural
    vec2 at = vec2(fract(atan(d.z, d.x) / 6.2831853) * 512.0, 500.0 - 1012.0 * t);
    // The day sky's clouds in dark colours: made at a third of the
    // brightness, from colours three times as bright
    const float DIM = 0.33;
    vec3 sky = mix(vec3(0.050, 0.070, 0.130), vec3(0.012, 0.020, 0.050), smoothstep(0.0, 0.6, t)) / DIM;
    vec3 lit = vec3(0.17, 0.19, 0.25) / DIM;
    return min(sky_panorama(at, sky, lit) * DIM, vec3(1.0));
}

// A sky with drifting clouds in the place of the sky dome a game left out
// (R3DScene::open_sky; not in the original): the drawn skies' clouds, laid
// around the camera by the world's directions, of the game's colours: at the
// top, at the horizon, and the haze over the ground at and below it.
// p: position in the 3D image
bool in_open_sky(vec2 p) {
    return atm.open_sky.x > 0.5 && atm.view.x != 0.0 && atm.view.y != 0.0 &&
           all(greaterThanEqual(p, atm.open_sky_rect.xy)) && all(lessThanEqual(p, atm.open_sky_rect.zw));
}
vec3 sky_open(vec2 p) {
    vec2 ndc = p * 2.0 - 1.0;
    vec3 dir = normalize(vec3((ndc.x + atm.view.z) / atm.view.x, (ndc.y + atm.view.w) / atm.view.y, -1.0));
    vec3 d = normalize(vec3(dot(atm.axes[0].xyz, dir), dot(atm.axes[1].xyz, dir), dot(atm.axes[2].xyz, dir)));
    float el = asin(clamp(d.y, -1.0, 1.0));
    float t = clamp((el - 0.03) / 1.5, 0.0, 1.0);   // as in sky_procedural
    vec2 at = vec2(fract(atan(d.z, d.x) / 6.2831853) * 512.0, 500.0 - 1012.0 * t);
    vec3 sky = mix(atm.open_sky_colour[1].rgb, atm.open_sky_colour[0].rgb, smoothstep(0.0, 0.7, t));
    vec3 c = sky_panorama(at, sky, vec3(0.98, 0.99, 1.0));
    // The haze over the ground at the horizon (and below it, behind the hills)
    c = mix(c, atm.open_sky_colour[2].rgb, 1.0 - smoothstep(-0.02, 0.16, el));
    return min(c, vec3(1.0));
}

// ---- High-resolution text ----------------------------------------------------
// Cells that hold known letters were left out of the foreground layer; the
// letter is drawn here from the vector-font atlas with the game's colours.

const int TEXT_CELL_TEXELS = 4;
const int OVERLAY_ROW = 48;          // after the cells: the replacement pictures on screen

// The 2D replacement pictures (pack2d.h) of the foreground or of the layers
// below the 3D image over `under` (premultiplied), at `pos` in 2D pixels.
// Listed in the last row of the text cells (text_hd.h): rectangle in cells,
// then slot in R and 1 in G for the layers below the 3D image.
vec4 replacement_pictures(vec4 under, vec2 pos, bool below_3d) {
    int pictures = int(texelFetch(text_cells, ivec2(0, OVERLAY_ROW), 0).r * 255.0 + 0.5);
    for (int i = 0; i < pictures; i++) {
        // its box first: most pixels are outside every picture
        vec4 rect = round(texelFetch(text_cells, ivec2(1 + 2 * i, OVERLAY_ROW), 0) * 255.0) * 8.0;
        vec2 r = (pos - rect.xy) / (rect.zw - rect.xy);
        if (any(lessThan(r, vec2(0.0))) || any(greaterThanEqual(r, vec2(1.0)))) continue;
        vec4 info = texelFetch(text_cells, ivec2(2 + 2 * i, OVERLAY_ROW), 0);
        if ((info.g > 0.5) != below_3d) continue;
        float cover = 1.0;
        if (info.b * 255.0 > 0.5) {
            // a lit state (pack2d.h): only in the cells marked with its slot
            ivec2 cell = clamp(ivec2(pos / 8.0), ivec2(0), SIZE_2D / 8 - 1);
            vec4 mark = texelFetch(text_cells, ivec2(cell.x * TEXT_CELL_TEXELS + 1, cell.y), 0);
            if (mark.a < 0.5 || abs(mark.r - info.r) > 0.5 / 255.0) continue;
            // with a segment map (R: its slot, B: the last lit segment): lit where
            // the map's number is up to that one, smoothed over the window pixel
            // (four samples of the map, whose numbers cannot be filtered)
            vec4 seg = texelFetch(text_cells, ivec2(cell.x * TEXT_CELL_TEXELS + 2, cell.y), 0);
            bool numbered = false;
            if (seg.a > 0.5) {
                uint map = uint(seg.r * 255.0 + 0.5), last = uint(seg.b * 255.0 + 0.5);
                ivec2 size = textureSize(overlays[nonuniformEXT(map)], 0);
                vec2 quarter = 0.25 / (max(pc.filter2d.y, 1e-3) * (rect.zw - rect.xy));
                int lit = 0, counted = 0;
                for (int k = 0; k < 4; k++) {
                    vec2 at = r + quarter * vec2((k & 1) * 2 - 1, (k & 2) - 1);
                    ivec2 t = clamp(ivec2(at * vec2(size)), ivec2(0), size - 1);
                    uint n = uint(texelFetch(overlays[nonuniformEXT(map)], t, 0).r * 255.0 + 0.5);
                    if (n == 0u) continue;
                    counted++;
                    lit += int(n <= last);
                }
                numbered = counted > 0;
                if (numbered) cover = float(lit) / float(counted);
                if (cover <= 0.0) continue;
            }
            // else only some of its 2x2-pixel blocks (G, B: bit y * 4 + x; none = the whole cell)
            uint blocks = uint(mark.g * 255.0 + 0.5) << 8 | uint(mark.b * 255.0 + 0.5);
            ivec2 block = clamp(ivec2((pos - vec2(cell) * 8.0) / 2.0), ivec2(0), ivec2(3));
            if (!numbered && blocks != 0u && ((blocks >> uint(block.y * 4 + block.x)) & 1u) == 0u) continue;
        }
        vec4 o = texture(overlays[nonuniformEXT(uint(info.r * 255.0 + 0.5))], r);
        o.a *= cover;
        under = under * (1.0 - o.a) + vec4(clamp(o.rgb + pc.hud.z, 0.0, 1.0) * o.a, o.a);
    }
    return under;
}
const int ATLAS_COLS = 16;           // tools/make_text_atlas.py
const float ATLAS_SLOT = 80.0;       // (8 + 2 * PAD) * SCALE
const float ATLAS_PAD = 8.0;         // PAD * SCALE
const float ATLAS_CELL = 64.0;       // 8 * SCALE

vec4 front_layer(vec2 q) {
    vec4 f = layer(layer2d_front, q, SIZE_2D);
    vec2 pos = q * vec2(SIZE_2D) / 8.0;
    ivec2 cell = clamp(ivec2(pos), ivec2(0), SIZE_2D / 8 - 1);
    ivec2 t = ivec2(cell.x * TEXT_CELL_TEXELS, cell.y);
    vec4 info = texelFetch(text_cells, t, 0);
    if (info.a < 0.5) return f;
    int slot = int(info.r * 255.0 + 0.5) + 256 * int(info.g * 255.0 + 0.5);
    vec2 local = clamp(pos - vec2(cell), 0.0, 1.0);
    vec2 corner = vec2(slot % ATLAS_COLS, slot / ATLAS_COLS) * ATLAS_SLOT + ATLAS_PAD;
    // Explicit mip level: screen derivatives jump at the cell edges, where the
    // atlas coordinates change slot
    float lod = max(log2(ATLAS_CELL / 8.0 / max(pc.filter2d.y, 1e-3)), 0.0);
    vec4 g = textureLod(text_atlas, (corner + local * ATLAS_CELL) / vec2(textureSize(text_atlas, 0)), lod);
    vec4 top = texelFetch(text_cells, t + ivec2(1, 0), 0);
    vec4 bottom = texelFetch(text_cells, t + ivec2(2, 0), 0);
    vec4 edge = texelFetch(text_cells, t + ivec2(3, 0), 0);
    float ea = g.g * edge.a, fa = g.r * top.a;
    f = f * (1.0 - ea) + vec4(edge.rgb, 1.0) * ea;   // premultiplied, like the layer
    f = f * (1.0 - fa) + vec4(mix(top.rgb, bottom.rgb, g.b), 1.0) * fa;
    return f;
}

// HDR lighting: below the knee the image is left as the original drew it;
// above it the highlights roll off smoothly towards white instead of clipping
vec3 tone_curve(vec3 x) {
    // (0.8 until the comparison with the arcade: its white paint and sunlit
    // whites came out light grey, 0.93 at most; at 0.9, 0.96)
    float knee = atm.soft.w > 0.0 ? atm.soft.w : 0.8;
    vec3 over = max(x - knee, 0.0);
    return min(x, vec3(knee)) + (1.0 - knee) * (1.0 - exp(-over / (1.0 - knee)));
}

// How much the eased average brightness opens or closes the exposure: gently,
// within a narrow range, so dark scenes stay dark and bright ones bright
float exposure() {
    // Menus and selection screens (no game world): as the original drew them
    if (atm.view.x == 0.0) return 1.0;
    float average = exp(texelFetch(exposure_log, ivec2(0), 0).r);
    // (a bright stage used to be closed down to 0.9: in the sunlit desert,
    // already brighter with SUN, everything came out darker than the arcade)
    float least = atm.sunlight.w > 0.0 ? atm.sunlight.w : 0.9;
    return clamp(pow(0.17 / max(average, 1e-3), 0.35), least, max(least, 1.15));
}

// ---- FXAA (after Timothy Lottes' FXAA 3.11, quality preset 12) ----------------
// Anti-aliasing for cards without DLAA: finds the edges in the finished 3D
// image by their brightness and samples across them. Far cheaper than MSAA on
// an old card, a little softer.

float fxaa_luma(vec2 q) {
    float l = dot(texture(scene3d, q).rgb, vec3(0.299, 0.587, 0.114));
    return sqrt(l / (1.0 + l));   // HDR values to a perceptual 0..1
}

// Where to sample the 3D image at p (p itself away from edges)
vec2 fxaa(vec2 p) {
    vec2 t = 1.0 / vec2(textureSize(scene3d, 0));
    float lM = fxaa_luma(p);
    float lN = fxaa_luma(p - vec2(0.0, t.y)), lS = fxaa_luma(p + vec2(0.0, t.y));
    float lW = fxaa_luma(p - vec2(t.x, 0.0)), lE = fxaa_luma(p + vec2(t.x, 0.0));
    float lo = min(lM, min(min(lN, lS), min(lW, lE))), hi = max(lM, max(max(lN, lS), max(lW, lE)));
    float range = hi - lo;
    if (range < max(0.0833, hi * 0.166)) return p;
    float lNW = fxaa_luma(p - t), lSE = fxaa_luma(p + t);
    float lNE = fxaa_luma(p + vec2(t.x, -t.y)), lSW = fxaa_luma(p + vec2(-t.x, t.y));
    // Sub-pixel aliasing (thin lines, single pixels): how far the centre is from its neighbours
    float sub = clamp(abs((2.0 * (lN + lS + lW + lE) + lNW + lNE + lSW + lSE) / 12.0 - lM) / range, 0.0, 1.0);
    sub = smoothstep(0.0, 1.0, sub);
    sub = sub * sub * 0.75;
    // The edge's direction, and its side the steeper one
    float edge_h = abs(lNW + lSW - 2.0 * lW) + 2.0 * abs(lN + lS - 2.0 * lM) + abs(lNE + lSE - 2.0 * lE);
    float edge_v = abs(lNW + lNE - 2.0 * lN) + 2.0 * abs(lW + lE - 2.0 * lM) + abs(lSW + lSE - 2.0 * lS);
    bool horz = edge_h >= edge_v;
    float across = horz ? t.y : t.x;
    float l1 = horz ? lN : lW, l2 = horz ? lS : lE;
    bool first = abs(l1 - lM) >= abs(l2 - lM);
    float grad = 0.25 * max(abs(l1 - lM), abs(l2 - lM));
    if (first) across = -across;
    float l_edge = 0.5 * ((first ? l1 : l2) + lM);
    // Along the edge both ways, in growing steps, to where it ends
    vec2 e = p + (horz ? vec2(0.0, 0.5 * across) : vec2(0.5 * across, 0.0));
    vec2 along = horz ? vec2(t.x, 0.0) : vec2(0.0, t.y);
    vec2 p1 = e - along, p2 = e + along;
    float d1 = fxaa_luma(p1) - l_edge, d2 = fxaa_luma(p2) - l_edge;
    bool done1 = abs(d1) >= grad, done2 = abs(d2) >= grad;
    for (int i = 1; i < 8 && !(done1 && done2); i++) {
        float k = i == 1 ? 1.5 : i < 6 ? 2.0 : i == 6 ? 4.0 : 8.0;
        if (!done1) {
            p1 -= along * k;
            d1 = fxaa_luma(p1) - l_edge;
            done1 = abs(d1) >= grad;
        }
        if (!done2) {
            p2 += along * k;
            d2 = fxaa_luma(p2) - l_edge;
            done2 = abs(d2) >= grad;
        }
    }
    float dist1 = horz ? p.x - p1.x : p.y - p1.y, dist2 = horz ? p2.x - p.x : p2.y - p.y;
    bool near1 = dist1 < dist2;
    // Only the end where the edge turns away from the centre's side
    bool good = ((near1 ? d1 : d2) < 0.0) != (lM < l_edge);
    float shift = max(good ? 0.5 - min(dist1, dist2) / (dist1 + dist2) : 0.0, sub);
    return p + (horz ? vec2(0.0, shift * across) : vec2(shift * across, 0.0));
}

void main() {
    if (pc.sky.w > 3.5) {   // nothing to show (R3DRenderer::hud_between_screens)
        color = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    if (pc.sky.w > 1.5 && pc.sky.w < 2.5) {   // measure mode (one pixel): log-average brightness of the 3D image
        // (sky.y > 0: taken to be this instead, R3DScene::exposure_average)
        if (pc.sky.y > 0.0) {
            color = vec4(log(pc.sky.y));
            return;
        }
        float sum = 0.0, n = 0.0;
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++) {
                vec2 q = (vec2(x, y) + 0.5) / 16.0;
                vec4 s = texture(scene3d, q);
                if (texture(scene3d_alpha, q).r < 0.5) continue;
                sum += log(max(dot(s.rgb, vec3(0.2126, 0.7152, 0.0722)), 1e-3));
                n += 1.0;
            }
        color = vec4(n > 0.0 ? sum / n : log(0.17));
        return;
    }
    vec2 p = (uv - pc.offset) / pc.scale;
    vec3 c = vec3(0.0);
    if (p.x >= 0.0 && p.y >= 0.0 && p.x <= 1.0 && p.y <= 1.0) {
        // FXAA: the 3D image (and its alpha, premultiplied alike) sampled across the edges
        vec2 pf = pc.sharpen.y > 0.5 ? fxaa(p) : p;
        vec4 s = texture(scene3d, pf);
        // With DLAA the alpha comes from its own anti-aliasing pass, steady
        // from frame to frame like the colour
        s.a = texture(scene3d_alpha, pf).r;
        // The gaps between the pieces a game's scenery is built of (FILL GAPS;
        // not in the original) let what is behind through as thin flickering
        // lines: a gap of up to 3 pixels with the 3D image on both sides is
        // filled from them
        if (atm.open_sky.y > 0.5 && s.a < 0.99) {
            vec2 t = 1.0 / vec2(textureSize(scene3d, 0));
            for (int k = 1; k <= 3; k++) {
                vec2 dx = vec2(t.x * float(k), 0.0), dy = vec2(0.0, t.y * float(k));
                bool fill_x = texture(scene3d_alpha, pf - dx).r > 0.99 && texture(scene3d_alpha, pf + dx).r > 0.99;
                bool fill_y = texture(scene3d_alpha, pf - dy).r > 0.99 && texture(scene3d_alpha, pf + dy).r > 0.99;
                if (fill_x || fill_y) {
                    vec2 d = fill_x ? dx : dy;
                    s = vec4(0.5 * (texture(scene3d, pf - d).rgb + texture(scene3d, pf + d).rgb), 1.0);
                    break;
                }
            }
        }
        // Sharpening (SHARPEN), contrast adaptive like AMD's CAS: detail comes
        // back after the anti-aliasing and the diffusion, flat areas and
        // strong edges are left alone (no halos); not on the edges FXAA smoothed
        if (pc.sharpen.x > 0.0 && s.a > 0.0 && pf == p) {
            vec2 t = 1.0 / vec2(textureSize(scene3d, 0));
            vec3 a = texture(scene3d, p - vec2(0.0, t.y)).rgb, b = texture(scene3d, p - vec2(t.x, 0.0)).rgb;
            vec3 d = texture(scene3d, p + vec2(t.x, 0.0)).rgb, e = texture(scene3d, p + vec2(0.0, t.y)).rgb;
            vec3 lo = min(s.rgb, min(min(a, b), min(d, e))), hi = max(s.rgb, max(max(a, b), max(d, e)));
            vec3 amp = sqrt(clamp(min(lo, 1.0 - hi) / max(hi, vec3(1e-4)), 0.0, 1.0));
            vec3 w = -amp * mix(0.125, 0.2, pc.sharpen.x);
            s.rgb = max((a + b + d + e) * w + s.rgb, 0.0) / (1.0 + 4.0 * w);
        }
        if (pc.hud.y > 0.5 && s.a > 0.0) {   // HDR lighting: exposure and tone curve (premultiplied)
            vec3 lit = s.rgb / max(s.a, 1e-4) * exposure();
            s.rgb = tone_curve(lit) * s.a;
        }
        vec2 q = vec2((p.x - pc.layer2d.x) / pc.layer2d.y, p.y);
        // The back layers (sky) were drawn wider than the screen; beyond that
        // and for the front layers the outermost column is repeated
        vec2 qb = vec2((q.x * float(SIZE_2D.x) + float(BACK_MARGIN)) / float(SIZE_BACK.x), q.y);
        // The back layers (sky) at their sub-pixel position, going on between
        // game frames like the 3D image in front of them (sky_motion.h): per
        // row and axis the offset from the game's scroll and the velocity
        {
            int row = clamp(int(q.y * 384.0), 0, 383);
            vec4 mx = texelFetch(sky_coords, ivec2(row, SIZE_BACK.y + 1), 0);
            vec4 my = texelFetch(sky_coords, ivec2(row, SIZE_BACK.y + 2), 0);
            if (mx.r > 0.0) qb.x += ((mx.g - 0.5) * 2.0 + (round(mx.b * 255.0) * 256.0 + round(mx.a * 255.0) - 32768.0) / 256.0 * pc.sky.x) / float(SIZE_BACK.x);
            if (my.r > 0.0) qb.y += ((my.g - 0.5) * 2.0 + (round(my.b * 255.0) * 256.0 + round(my.a * 255.0) - 32768.0) / 256.0 * pc.sky.x) / float(SIZE_BACK.y);
        }
        qb.x = clamp(qb.x, 0.5 / float(SIZE_BACK.x), 1.0 - 0.5 / float(SIZE_BACK.x));
        q.x = clamp(q.x, 0.5 / 496.0, 1.0 - 0.5 / 496.0);
        bool inside_43 = p.x >= pc.layer2d.x && p.x <= pc.layer2d.x + pc.layer2d.y;
        vec2 sky_dx = dFdx(qb * vec2(SIZE_BACK)) / 512.0, sky_dy = dFdy(qb * vec2(SIZE_BACK)) / 512.0;
        vec4 back = vec4(0.0);
        if (pc.hud.w > 0.5 || inside_43) {
            back = layer(layer2d_back, qb, SIZE_BACK);
            if (sky_layer(qb, sky_dx, sky_dy, back) && pc.sky.z > 0.5) back.rgb = sky_sun(back.rgb, p);
            else if (atm.stars[0].w > 0.5 && max(back.r, max(back.g, back.b)) < 0.002 &&
                     all(greaterThanEqual(p, atm.stars_rect.xy)) && all(lessThanEqual(p, atm.stars_rect.zw)))
                back = vec4(sky_space(p), 1.0);
            else if (in_open_sky(p))
                back = vec4(sky_open(p), 1.0);
            else if (atm.looks.z > 0.01 && atm.view.x != 0.0 && atm.view.y != 0.0 && max(back.r, max(back.g, back.b)) < 0.002)
                back = vec4(sky_night(p) * atm.looks.z, 1.0);
            // The weather's cloud grey over the sky (r3d_weather.h), lit by its lightning
            if (atm.weather.x > 0.0 && atm.view.x != 0.0 && atm.view.y != 0.0) {
                vec2 ndc = p * 2.0 - 1.0;
                vec3 dir = vec3((ndc.x + atm.view.z) / atm.view.x, (ndc.y + atm.view.w) / atm.view.y, -1.0);
                float l = dot(back.rgb, vec3(0.2126, 0.7152, 0.0722));
                vec3 grey = atm.weather.yzw * (0.4 * back.a + 0.6 * l) * mist_light(dir);
                back.rgb = mix(back.rgb, grey, atm.weather.x) + lightning_glow(dir) * 0.5 * atm.weather.x * back.a;
            }
            // The modern torch's beam in the air in front of the sky (rays as
            // long as the scenery's), as over the 3D world (r3d.frag)
            if (atm.view.x != 0.0 && atm.view.y != 0.0) {
                vec2 ndc = p * 2.0 - 1.0;
                vec2 slope = vec2((ndc.x + atm.view.z) / atm.view.x, (ndc.y + atm.view.w) / atm.view.y);
                back.rgb += torch_air(slope, atm.range.y) * back.a;
            }
        } else if (atm.stars[0].w > 0.5 && all(greaterThanEqual(p, atm.stars_rect.xy)) &&
                   all(lessThanEqual(p, atm.stars_rect.zw))) {
            back = vec4(sky_space(p), 1.0);   // space beside the 4:3 area too
        } else if (in_open_sky(p)) {
            back = vec4(sky_open(p), 1.0);   // the open sky too
        }
        // 2D replacement pictures of the layers below the 3D image (title and
        // tutorial screens), inside the 4:3 area
        if (inside_43) back = replacement_pictures(back, q * vec2(SIZE_2D), true);
        vec4 front;
        float shift = pc.hud.x;
        float row = q.y * 384.0;
        // Where the foreground's replacement pictures are looked up (2D pixels):
        // moved with the HUD like the foreground itself (-1: none there).
        // Beside the 4:3 area the outermost column is repeated, as for the
        // foreground: a picture over the whole screen (Sega Rally 2's FOREST
        // START!!) fills the sides like the game's own screens instead of
        // leaving them black
        vec2 pic_pos = vec2(q.x * 496.0, p.y * 384.0);
        if (shift > 0.0 && atm.hud_info.x > 0.0) {
            // A HUD's ends to the sides, the bands as the game gives them
            // (Frame::bands): what is before a band's left column goes to the
            // left, from its right column on to the right, that many rows
            // lower (Frame::band_right_down), and the middle stays. A row in
            // no band stays as it is; a row in one, outside its parts, is
            // empty (what went out left a gap). The left end and the middle
            // by the band's own rows, the right end by the rows it goes to
            float x = (p.x - pc.layer2d.x) / pc.layer2d.y * 496.0;
            float xl = x + shift, xr = x - shift;
            int n = int(atm.hud_info.x);
            bool done = false, in_band = false;
            for (int i = 0; i < n && !done; i++) {
                vec4 b = atm.hud_band[i];
                if (row < b.x || row >= b.y) continue;
                in_band = true;
                if (xl >= 0.0 && xl < b.z) {
                    front = front_layer(vec2(max(xl, 0.5) / 496.0, q.y));
                    pic_pos = vec2(xl, row);
                    done = true;
                }
            }
            for (int i = 0; i < n && !done; i++) {
                vec4 b = atm.hud_band[i];
                float from = row - atm.hud_band_down[i >> 2][i & 3];
                if (from < b.x || from >= b.y || xr < b.w || xr >= 496.0) continue;
                front = front_layer(vec2(min(xr, 495.5) / 496.0, from / 384.0));
                pic_pos = vec2(xr, from);
                done = true;
            }
            for (int i = 0; i < n && !done; i++) {
                vec4 b = atm.hud_band[i];
                if (row < b.x || row >= b.y || x < b.z || x >= b.w) continue;
                front = front_layer(q);
                done = true;
            }
            if (!done && !in_band) {
                front = front_layer(q);
                done = true;
            }
            if (!done) {
                front = vec4(0.0);
                pic_pos = vec2(-1.0);
            }
        } else if (shift > 0.0) {
            // A HUD's ends to the sides. Sega Rally 2's race, to the corners:
            // on top the times (left) and the position / stage top 3
            // (right), the time left and the co-driver's arrow staying in
            // the middle; below the rev counter and the speed (left) and
            // the car / driver (right). The Lost World's scores: the top
            // rows alone, each half to its side. The splits are columns and
            // the bands rows that whoever gives the frames says (Frame::bands)
            uint split = uint(pc.bands.w), rows = uint(pc.bands.y);
            float x = (p.x - pc.layer2d.x) / pc.layer2d.y * 496.0;
            float xl = x + shift, xr = x - shift;
            // (the race's top left goes further down than its top right: practice's list of laps)
            float top_right = float(rows & 0xFFu) * 2.0, top_left = float(rows >> 8 & 0xFFu) * 2.0;
            bool bottom = row >= float(rows >> 16 & 0xFFu) * 2.0;
            float to_left = row < top_left ? float(split & 0xFFu) * 2.0 : bottom ? float(split >> 16 & 0xFFu) * 2.0 : 0.0;
            float to_right = row < top_right ? float(split >> 8 & 0xFFu) * 2.0 : bottom ? to_left : 0.0;
            if (to_right <= 0.0) to_right = 496.0;
            if (to_left <= 0.0 && to_right >= 496.0) {
                front = front_layer(q);
            } else if (xl >= 0.0 && xl < to_left) {
                front = front_layer(vec2(max(xl, 0.5) / 496.0, q.y));
                pic_pos = vec2(xl, row);
            } else if (xr >= to_right && xr < 496.0) {
                front = front_layer(vec2(min(xr, 495.5) / 496.0, q.y));
                pic_pos = vec2(xr, row);
            } else if (x >= to_left && x < to_right) {
                front = front_layer(q);
            } else {
                front = vec4(0.0);
                pic_pos = vec2(-1.0);
            }
        } else {
            front = front_layer(q);
        }
        // The original's scroll fog veils the 2D layers behind the 3D image
        vec2 ndc_view = p * 2.0 - 1.0;
        vec3 dir_view = vec3((ndc_view.x + atm.view.z) / atm.view.x, (ndc_view.y + atm.view.w) / atm.view.y, -1.0);
        // (the distance haze over it first, for a game that asks for it)
        if (atm.view.x != 0.0 && atm.view.y != 0.0 && back.a > 0.0) back.rgb = backdrop_haze(back.rgb / back.a, dir_view) * back.a;
        back.rgb = scroll_fog(back.rgb, p, atm.view.x != 0.0 && atm.view.y != 0.0 ? mist_light(dir_view) + lightning_glow(dir_view)
                                                                               : vec3(1.0));
        // The sky behind a game world gets the same exposure as the 3D image
        // in front of it, or fully fogged scenery (the same fog colour as the
        // fogged sky) would stand out as a slightly darker silhouette
        if (pc.hud.y > 0.5 && atm.view.x != 0.0 && back.a > 0.0)
            back.rgb = tone_curve(back.rgb / back.a * exposure()) * back.a;
        if (pc.sky.w > 0.5 && pc.sky.w < 1.5) {   // light shaft mask: the visible sky, more of it near the sun
            vec3 b = back.rgb * (1.0 - s.a);
            float mu = 0.0;
            if (atm.view.x != 0.0 && atm.view.y != 0.0) {
                vec2 ndc = p * 2.0 - 1.0;
                vec3 dir = normalize(vec3((ndc.x + atm.view.z) / atm.view.x, (ndc.y + atm.view.w) / atm.view.y, -1.0));
                mu = max(dot(dir, atm.sky_sun.xyz), 0.0);
            }
            color = vec4(vec3(dot(b, vec3(0.2126, 0.7152, 0.0722)) * pow(mu, 20.0)), 0.0);
            return;
        }
        // Glow mode (r3d_post.cpp, bloom): the sky's bright part where the 3D leaves it visible
        if (pc.sky.y > 0.0) {
            // A sky hidden by the scroll fog is just fog: it glows no more than
            // the fogged scenery in front of it
            vec3 b = back.rgb * (1.0 - s.a) * (1.0 - scroll_fog_amount(p));
            float peak = max(b.r, max(b.g, b.b));
            // Mostly around the sun: a bright sky all over (Hoth) glowing
            // everywhere only washed the picture out in white
            // (how much away from it is the game's: atm.sky_sun.w, 0.2 here, 1 all of the sky)
            float near_sun = atm.sky_sun.w;
            if (atm.view.x != 0.0 && atm.view.y != 0.0) {
                vec2 ndc = p * 2.0 - 1.0;
                vec3 dir = normalize(vec3((ndc.x + atm.view.z) / atm.view.x, (ndc.y + atm.view.w) / atm.view.y, -1.0));
                near_sun = mix(atm.sky_sun.w, 1.0, pow(max(dot(dir, atm.sun.xyz), 0.0), 8.0));
            }
            color = vec4(b * smoothstep(0.55, 1.0, peak) * near_sun * pc.sky.y, 0.0);
            return;
        }
        // Transparent 2D texels are all zero, so filtered 2D colours are
        // premultiplied by their alpha
        c = back.rgb;
        // The 3D image is premultiplied too: it starts cleared to zero, MSAA
        // averages partly covered edges with that zero, and the translucent
        // pass blends over it
        c = c * (1.0 - s.a) + s.rgb;
        if (pc.sky.w > 2.5) {   // scene mode
            color = vec4(c, 0.0);
            return;
        }
        // Diffusion (part of BLOOM): the picture mixed with a blurred copy of
        // itself, light spilling into the dark around it more than the other
        // way round, like a soft-focus filter: the hard contrasts soften while
        // the overall brightness stays where it was
        // Neither on the menus and selection screens (no game world): their
        // bright art and white cards glowed into a burnt-looking picture
        float bloom_strength = atm.view.x != 0.0 ? pc.effects.x : 0.0;
        if (bloom_strength > 0.0) {
            vec3 soft = texture(diffusion, p).rgb;
            float k = 0.3 * bloom_strength * (0.45 + 0.55 * dot(soft, vec3(0.2126, 0.7152, 0.0722)));
            c = mix(c, soft, clamp(k, 0.0, 0.5));
        }
        // Glow of fire, explosions and lights over the 3D image and the backdrop
        // (less the part every pixel of a bright scene shares: a sunlit
        // snowfield glows all over, which only veiled the picture in white)
        if (bloom_strength > 0.0) {
            // and less what is already bright around it: glow should spill
            // into the dark, a lit explosion over sunlit snow needs none
            float average = exp(texelFetch(exposure_log, ivec2(0), 0).r);
            // In a dark scene (space) the glow of engines, lasers and
            // explosions is the light that matters: up to twice as strong,
            // and only a bright scene loses the part its surroundings share
            // Space (atm.space_look.x) gets it in full: a dark tunnel on the
            // ground would blow its bright exit up into a blocky white blob
            float dark = max(0.35 * (1.0 - smoothstep(0.04, 0.25, average)), atm.space_look.x);
            vec3 around = texture(diffusion, p).rgb * (1.0 - dark);
            vec3 cut = vec3(0.5 * average) + 0.7 * around;
            vec3 wide = max(texture(bloom, p).rgb - cut, vec3(0.0));
            // ... and a tight halo hugging lasers, engines and explosions,
            // the coloured glow of the films, strongest in the dark of space
            vec3 tight = max(texture(bloom_tight, p).rgb - cut, vec3(0.0));
            c += (wide * 0.5 * (1.0 + dark) + tight * (0.3 + 1.7 * dark)) * bloom_strength;
        }
        // Shafts of sunlight between trees and silhouettes, warm like the sun
        if (pc.effects.w > 0.0) c += texture(light_shafts, p).r * vec3(1.0, 0.9, 0.72);
        // Space as the films show it (atm.space_look.y, under the HUD): lights
        // streak sideways like through an anamorphic lens, cool shadows and
        // warm highlights, a gentle S-curve, a darker frame edge and a little
        // film grain
        float cine = atm.space_look.y;
        if (cine > 0.0) {
            vec3 streak = vec3(0.0);
            if (bloom_strength > 0.0)
                for (int i = 1; i <= 8; i++) {
                    float d = float(i) * 0.014;
                    streak += (texture(bloom_tight, p + vec2(d, 0.0)).rgb + texture(bloom_tight, p - vec2(d, 0.0)).rgb) *
                              exp(-float(i) * 0.38);
                }
            c += dot(streak, vec3(0.3, 0.5, 0.2)) * vec3(0.35, 0.55, 1.0) * 0.22 * cine;
            float l = clamp(dot(c, vec3(0.2126, 0.7152, 0.0722)), 0.0, 1.0);
            c += cine * (vec3(-0.012, 0.0, 0.018) * (1.0 - l) * smoothstep(0.0, 0.25, l) + vec3(0.04, 0.012, -0.035) * l * l);
            vec3 s_curve = clamp(c, 0.0, 1.0);
            s_curve = s_curve * s_curve * (3.0 - 2.0 * s_curve);
            c = mix(c, s_curve, 0.22 * cine);
            vec2 e = (p - 0.5) * vec2(1.25, 1.0);
            c *= mix(1.0, 0.72 + 0.28 * smoothstep(0.85, 0.25, length(e)), cine);
            float grain = fract(sin(dot(gl_FragCoord.xy + fract(atm.camera.w * 13.7) * 517.0, vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
            c += grain * 0.022 * cine * (0.35 + l);
        }
        // With the renderer's space behind, the ships and stations a little
        // brighter (gamma), the sky itself as it is
        if (atm.space_look.z > 0.5) c = mix(c, pow(max(c, vec3(0.0)), vec3(0.85)), clamp(s.a, 0.0, 1.0));
        // A little more contrast where the game asks for it (a gentle S-curve
        // about the mid-tones; atm.tone.x of it, R3DRenderer::set_contrast).
        // The haze, the diffusion and the lifted shadows of the added
        // lighting each take a little of it, and beside an arcade's hard,
        // clean picture a stage can look flat. Under the HUD; not the menus
        // and selection screens (no game world)
        if (atm.view.x != 0.0 && atm.tone.x > 0.0) {
            vec3 s_curve = clamp(c, 0.0, 1.0);
            s_curve = s_curve * s_curve * (3.0 - 2.0 * s_curve);
            c = mix(c, s_curve, atm.tone.x);
        }
        // 2D replacement pictures of the foreground: above the 3D image, below
        // what changed in the 2D layer
        vec4 pictures = replacement_pictures(vec4(c, 1.0), pic_pos, false);
        c = pictures.rgb;
        // What is under the front layer and stays whole as a HUD's ends go
        // out over it. It goes on beside the 4:3 area mirrored: it is static,
        // and its outermost column repeated would be streaks. A thing by
        // itself (the points of an enemy) is there once, where it belongs
        if (atm.hud_info.y > 0.5) {
            bool once = atm.hud_info.y > 1.5;
            float across = (p.x - pc.layer2d.x) / pc.layer2d.y - (once ? atm.hud_info.z : 0.0);
            if (!once) across = 1.0 - abs(1.0 - abs(across));
            if (!once || (across >= 0.0 && across < 1.0)) {
                vec4 low = layer(layer2d_low, vec2(clamp(across, 0.5 / 496.0, 1.0 - 0.5 / 496.0), q.y), SIZE_2D);
                c = c * (1.0 - low.a) + low.rgb;
            }
        }
        c = c * (1.0 - front.a) + front.rgb;
    }
    // Picture settings from the menu: saturation, then gamma
    float luma = dot(c, vec3(0.2126, 0.7152, 0.0722));
    c = clamp(mix(vec3(luma), c, pc.effects.y), 0.0, 1.0);
    c = pow(c, vec3(1.0 / pc.effects.z));
    if (pc.sight2.x >= 0.0) {
        vec4 x = player_sight(uv * pc.window, pc.sight2, 1, vec3(0.2, 0.9, 1.0));
        c = mix(c, x.rgb, x.a);
    }
    if (pc.sight1.x >= 0.0) {
        vec4 x = player_sight(uv * pc.window, pc.sight1, 0, vec3(1.0, 0.95, 0.2));
        c = mix(c, x.rgb, x.a);
    }
    color = vec4(c, 1.0);
}
