// The sea drawn anew (SURFACE_WATER; frame/water.h makes its mesh; not in the
// original): the light on it, pixel by pixel. The waves of the mesh again
// (frame/water_waves.h) and the ripples on them too short for it, each worked
// out only as far as its crests are wider than a pixel; what is left of them
// past that is how rough the sea is there, so it goes from ripples at the
// eye's feet to a smooth sheen by the horizon and never crawls. It mirrors
// the sky and, with ray tracing, what stands over it; the sun glitters on it;
// there is foam on the crests and where something comes out of the water.
// For r3d.frag, after its sun shadows
#include "../../frame/water_waves.h"

struct Sea {
    vec2 slope;    // of the water, along the world's x and z
    float rough;   // the spread of the slopes too small to see one by one (their variance)
    float height;  // over the middle of the waves, metres
    float crest;   // 0..1: how near its breaking the steepest wave is here
};
// A wave under a pixel: how much of it can be seen (1) and how much is a blur (0).
// cycles: how many of its lengths the pixel spans, along the picture's x and y
float wave_seen(vec2 cycles) { return exp(-6.0 * dot(cycles, cycles)); }

void sea_wave(inout Sea s, inout vec2 at, vec2 p, vec2 px, vec2 py, vec2 way, float len, float high, float times, float seconds) {
    const float TURN = 6.2831853;
    float round = seconds / WATER_LOOP, on = dot(way, p) / len, along = (way.x * p.y - way.y * p.x) / len;
    float group = on / WATER_GROUP_LONG + along / WATER_GROUP_WIDE - floor(times / (2.0 * WATER_GROUP_LONG) + 0.5) * round;
    high *= 1.0 + WATER_GROUP * sin(fract(group) * TURN);
    float bend = along / WATER_BEND_LONG * TURN, k = TURN / len;
    float a = fract(on + WATER_BEND * sin(bend) - times * round) * TURN;
    float top = 2.0 * exp(sin(a) - 1.0), steep = top * cos(a) * high * k;
    vec2 faces = way + vec2(-way.y, way.x) * (WATER_BEND * TURN / WATER_BEND_LONG * cos(bend));   // (bent, it does not face the way it runs)
    float seen = wave_seen(vec2(dot(way, px), dot(way, py)) / len);
    s.slope += faces * steep * seen;
    s.rough += 0.55 * (high * k) * (high * k) * (1.0 - seen * seen);
    s.height += high * (top - WATER_MEAN);
    s.crest += seen * high * k * (top - 1.0);
    at -= way * (high * cos(a));   // (the ripples gather on the crests, as the water under them does)
}

// p: the place, in metres; px, py: how far it is to the next pixel
Sea sea_at(vec2 p, vec2 px, vec2 py, float seconds) {
    Sea s = Sea(vec2(0.0), 0.0006, 0.0, 0.0);
    vec2 at = p;
#define WATER_WAVE(x, z, len, high, times) sea_wave(s, at, p, px, py, vec2(x, z), len, high, times, seconds);
    WATER_WAVES(WATER_WAVE)
#undef WATER_WAVE
    // The wind comes in gusts: patches of more and of fewer ripples
    float wide = max(length(px), length(py));
    float gust = mix(atm_noise(vec3(p * 0.021, 2.3)), atm_noise(vec3(p * 0.0052, 7.9)), 0.45);
    gust = mix(gust, 0.5, smoothstep(20.0, 90.0, wide));
    float wind = 0.55 + 0.9 * smoothstep(0.25, 0.75, gust);
    at += 2.6 * vec2(atm_noise(vec3(p * 0.13, 4.7)), atm_noise(vec3(p * 0.13, 11.3))) + 0.8 * vec2(atm_noise(vec3(p * 0.47, 6.1)), atm_noise(vec3(p * 0.47, 13.9)));
    // The ripples: shorter and shorter, more and more to the sides of the wind
    float len = 3.7, turn = 2.35;
    for (int i = 0; i < 14; i++) {
        float side = (fract(float(i) * 0.618034 + 0.37) - 0.5) * (1.7 + 0.14 * float(i));
        vec2 way = vec2(cos(turn + side), sin(turn + side));
        float times = floor(74.94 / sqrt(len) + 0.5);
        float a = dot(way, at) / len - times * seconds / WATER_LOOP + fract(float(i) * 0.7548777);
        a = (a - floor(a)) * 6.2831853;
        float top = 2.0 * exp(sin(a) - 1.0), steep = (i < 5 ? 0.060 : 0.052) * wind;
        float seen = wave_seen(vec2(dot(way, px), dot(way, py)) / len);
        s.slope += way * (top * cos(a) * steep * seen);
        s.rough += 0.55 * steep * steep * (1.0 - seen * seen);
        at += way * (top * cos(a) * steep * len * 0.11);   // (each bends those after it: no grid of them)
        len *= 0.815;
    }
    return s;
}

// The sky it mirrors, along a direction of the world
vec3 sea_sky(vec3 way, vec3 sun, float sun_power) {
    vec3 low = vec3(float((tex >> 11) & 31u) / 31.0, float((tex >> 5) & 63u) / 63.0, float(tex & 31u) / 31.0);
    vec3 high = vec3(float((tex >> 27) & 31u) / 31.0, float((tex >> 21) & 63u) / 63.0, float((tex >> 16) & 31u) / 31.0);
    vec3 c = mix(low, high, smoothstep(0.05, 0.65, way.y));
    float near_sun = max(dot(way, sun), 0.0);
    return c + vec3(1.0, 0.86, 0.66) * (sun_power * (0.16 * pow(near_sun, 6.0) + 0.35 * pow(near_sun, 48.0)));
}

// Foam, as thick as `much` (0..1): a lace of bubbles, holes in it where it is thin
float sea_foam(vec2 p, float much, float wide, float seconds) {
    if (much <= 0.0) return 0.0;
    vec2 q = p + 0.15 * vec2(sin(seconds * 0.837758 + p.y * 0.9), cos(seconds * 0.628319 + p.x * 0.8));   // (8 and 6 turns in WATER_LOOP)
    float lace = 0.5 * abs(atm_noise(vec3(q * 1.1, 0.7)) * 2.0 - 1.0) + 0.3 * abs(atm_noise(vec3(q * 2.9, 3.1)) * 2.0 - 1.0) +
                 0.2 * abs(atm_noise(vec3(q * 7.3, 5.3)) * 2.0 - 1.0);
    float sharp = mix(1.0 - smoothstep(0.55 * much - 0.12, 0.55 * much + 0.12, lace), much, smoothstep(0.25, 1.2, wide));
    return clamp(sharp, 0.0, 1.0) * smoothstep(0.0, 0.25, much);
}

// The foam where something comes out of the water (0..1), from the depth of the
// world without the sea: a thin line on what is just under the surface, by how
// deep it is there, and a ring a metre wide round what stands in it. (By how
// far behind the surface it is seen, a post was white for metres under the
// water, its whole outline cut out of the sea.) dx, dy: view_pos to the next
// pixel; up: how high the eye looks from
float sea_edge(vec3 dx, vec3 dy, float seconds, float up) {
    float metre = atm.world_look.x, z = -view_pos.z;
    vec2 ray = view_pos.xy / max(z, 1e-3);
    vec2 pixel = vec2(dx.x + ray.x * dx.z, dy.y + ray.y * dy.z) / max(z, 1e-3);   // (ray, to the next pixel)
    float swash = 1.0 + 0.3 * sin(seconds * 1.2566371 + atm_noise(vec3(uv * 0.35, 1.9)) * 9.0);   // (12 turns in WATER_LOOP)
    float much = 0.0;
    float d = texelFetch(scene_depth, ivec2(gl_FragCoord.xy), 0).r;
    if (d > 0.0) {
        float gap = (1e-3 / d - z) * length(vec3(ray, 1.0)) / metre;
        much = 0.7 * (1.0 - smoothstep(0.05, 0.45 * swash, max(gap, 0.0) * up));
    }
    float seen = 1.0 - smoothstep(90.0, 220.0, z / metre);
    if (seen <= 0.0 || pixel.x == 0.0 || pixel.y == 0.0) return much * (1.0 - smoothstep(400.0, 900.0, z / metre));
    float ring = 0.0;
    ivec2 last = textureSize(scene_depth, 0) - 1;
    for (int i = 0; i < 8; i++) {
        float a = (float(i) + 0.5 * float(i & 1)) * 0.7853982;
        float far = ((i & 1) != 0 ? 1.1 : 0.5) * swash * metre;
        vec3 at = view_pos + atm.axes[0].xyz * (cos(a) * far) + atm.axes[2].xyz * (sin(a) * far);
        if (at.z > -1e-3) continue;
        vec2 there = gl_FragCoord.xy + (at.xy / -at.z - ray) / pixel;
        float e = texelFetch(scene_depth, clamp(ivec2(there), ivec2(0), last), 0).r;
        if (e > 0.0) ring += 1.0 - smoothstep(0.35, 1.1, abs(1e-3 / e + at.z) / metre);
    }
    return max(much, 0.62 * seen * smoothstep(0.0, 3.0, ring));
}

// What is seen of it from the eye: its light, before the game's fog
// (px, py: its place to the next pixel; dx, dy: view_pos to it)
vec3 sea(vec3 deep, vec2 px, vec2 py, vec3 dx, vec3 dy) {
    float metre = atm.world_look.x, away = length(view_pos);
    float seconds = params.x - (1.0 - vp.quality.w) * params.z;   // (between two frames of the game)
    mat3 to_view = mat3(atm.axes[0].xyz, atm.axes[1].xyz, atm.axes[2].xyz);
    vec3 eye = -(view_pos * to_view) / max(away, 1e-6);           // the way to the eye, in the world
    vec3 sun = vp.sun.xyz * to_view;
    float sun_power = clamp(vp.sun.w, 0.0, 2.0), ambient = vp.params.x;
    sun = length(sun) > 0.01 ? normalize(sun) : vec3(0.0, 1.0, 0.0);
    Sea s = sea_at(uv, px, py, seconds);
    float wide = max(length(px), length(py));

    vec3 n = normalize(vec3(-s.slope.x, 1.0, -s.slope.y));
    float up = max(eye.y, 0.015);
    // (a slope turned from the eye is hidden by the wave before it: what is
    // seen of the sea from low down is what leans towards the eye)
    float facing = dot(n, eye);
    if (facing < 0.04) n = normalize(n + eye * (0.04 - facing)), facing = max(dot(n, eye), 0.04);
    float spread = sqrt(s.rough);
    // How much it mirrors: Schlick's, for a rough sea (less by the horizon,
    // where a flat one would be a mirror)
    float mirror = 0.02 + 0.98 * pow(1.0 - facing, 5.0 * exp(-2.69 * spread)) / (1.0 + 22.7 * pow(spread, 1.5));
    vec3 way = reflect(-eye, n);
    way.y += 0.6 * spread * (1.0 - up);   // (and the waves one cannot tell apart lean to the eye as well)
    way.y = abs(way.y) + 0.01;
    way = normalize(way);

    // The sun on it here
    vec3 from = view_pos + to_view[1] * (0.15 * metre + 0.002 * away);
    float lit = 1.0;
    vec3 mirrored = sea_sky(way, sun, sun_power);
#ifdef RAY_TRACING
    if (atm.rt.x > 0.0) {
        if (sun_power > 0.0) lit = mix(1.0, rt_light(from, normalize(vp.sun.xyz), rt_sun_range(), RT_LOW | RT_ACTOR), atm.shadow.x);
        // What stands over it: the coast, the boats, what flies by
        vec3 colour;
        float far_off;
        const float reach = 900.0 * metre;
        if (mirror > 0.03 && rt_trace_surface(from, to_view * way, reach, RT_LOW | RT_HIGH | RT_ACTOR, colour, far_off)) {
            vec3 seen = colour * (0.35 + 0.5 * ambient + 0.35 * sun_power);
            seen = min(seen, vec3(1.0));
            mirrored = mix(seen, mirrored, smoothstep(0.55 * reach, reach, far_off));
        }
    } else
#endif
        lit = sun_shadow(to_view[1]);

    // The water itself: the light that comes back out of it, greener and
    // brighter through the thin of a crest with the sun behind it
    float day = clamp(0.45 * ambient + 0.65 * sun_power * mix(0.55, 1.0, lit), 0.0, 1.3);
    vec3 body = deep * day;
    float thin = smoothstep(0.05, 0.75, s.height) * (1.0 - smoothstep(20.0, 260.0, away / metre));
    float through = 0.35 + 0.65 * pow(max(dot(-eye, sun), 0.0), 3.0);
    body += vec3(0.015, 0.16, 0.14) * (thin * through * day * (0.4 + 0.6 * lit));
    vec3 c = mix(body, mirrored, clamp(mirror, 0.0, 1.0));

    // The sun's glitter: as many of the slopes here as would throw it to the eye
    if (sun_power > 0.0 && sun.y > 0.0) {
        vec3 half_way = normalize(eye + sun);
        vec2 off = half_way.xz / max(half_way.y, 0.05) - n.xz / max(n.y, 0.05);
        float v = s.rough + 0.0022;
        float many = exp(-dot(off, off) / (2.0 * v)) / (6.2831853 * v * pow(max(half_way.y, 0.2), 4.0));
        float part = 0.02 + 0.98 * pow(1.0 - clamp(dot(half_way, eye), 0.0, 1.0), 5.0);
        float glitter = part * many / (4.0 * max(facing, 0.12));
        c += vec3(1.0, 0.90, 0.74) * (min(glitter * 0.34, 3.5) * sun_power * lit);
    }

    // Foam: on the crests that break, and where something comes out of the water
    float much = smoothstep(0.085, 0.20, s.crest) * 0.8 * smoothstep(0.30, 0.70, atm_noise(vec3(uv * 0.045, 9.1)));
    if (atm.dust_mv.w > 0.0) much = max(much, sea_edge(dx, dy, seconds, eye.y));
    float foam = sea_foam(uv, much, wide, seconds);
    c = mix(c, vec3(0.80, 0.86, 0.90) * clamp(0.45 * ambient + 0.6 * sun_power * (0.35 + 0.65 * lit), 0.0, 1.2), 0.88 * foam);
    return c;
}
