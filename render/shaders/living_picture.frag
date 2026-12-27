#version 450
// The menus' picture with life in it (viewer/living_picture.h): a slow zoom
// and drift, what is in front floating over what is behind, a fire that boils
// and lights what is around it, its embers, traffic that flows, a glow that
// beats, lamps that flash, haze, and a glint along what is in front. Where
// each one is and how strong comes from the game's res/menu/backdrop.ini, in
// fractions of the picture. Behind the options it is the blurred picture,
// drifting, with the fire's light.
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
layout(set = 0, binding = 0) uniform sampler2D pic;
layout(set = 1, binding = 0) uniform sampler2D soft_pic;   // small and out of focus
layout(set = 2, binding = 0) uniform sampler2D front_pic;  // red: what is in front; green: the same, wide and soft;
                                                           // blue: what may flow
const int LAMPS = 8;
struct Lamp {
    vec4 at;     // x, y, radius (picture heights), seconds of a beat
    vec4 look;   // its colour times its strength; where in the beat it starts
};
layout(set = 3, binding = 0, std140) uniform Effects {
    vec4 zoom;        // x, y of what stays in place; how far it breathes; how far it drifts
    vec4 front;       // how far it floats (picture heights); seconds; how far it tilts (radians); glint's seconds
    vec4 front_at;    // x, y it tilts about; parallax (picture heights); how much of it follows the pointer
    vec4 fire;        // x, y, half its width, half its height (picture heights)
    vec4 fire_look;   // strength, embers, haze, -
    vec4 flow;        // x, y, half its width, half its height
    vec4 flow_look;   // x, y it comes from; strength; seconds
    vec4 glow;        // x, y, radius, seconds of a beat
    vec4 glow_look;   // colour times strength
    vec4 haze_look;   // the haze's colour
    Lamp lamps[LAMPS];
} e;
layout(push_constant) uniform Params {
    float t;               // seconds
    float screen_aspect;   // width / height of the window
    float pic_aspect;      // ... of the picture
    float blurred;         // 1: behind the options
    vec2 look;             // where the pointer looks, -1 to 1 from the middle
} pc;

const float TAU = 6.2831853;

// The picture covering the window (cut at the sides or at the top and bottom)
vec2 cover(vec2 s) {
    float sa = pc.screen_aspect, pa = pc.pic_aspect;
    if (sa > pa) return vec2(s.x, 0.5 + (s.y - 0.5) * pa / sa);
    return vec2(0.5 + (s.x - 0.5) * sa / pa, s.y);
}

// Smooth (B-spline) filtering from four bilinear taps: plain bilinear would
// show the small picture's grid while it moves
vec4 cubic(float v) {
    vec4 n = vec4(1.0, 2.0, 3.0, 4.0) - v;
    vec4 s = n * n * n;
    float x = s.x, y = s.y - 4.0 * s.x, z = s.z - 4.0 * s.y + 6.0 * s.x;
    return vec4(x, y, z, 6.0 - x - y - z) / 6.0;
}
vec3 smooth_sample(vec2 p) {
    vec2 size = vec2(textureSize(soft_pic, 0));
    p = p * size - 0.5;
    vec2 f = fract(p);
    p -= f;
    vec4 xc = cubic(f.x), yc = cubic(f.y);
    vec4 c = p.xxyy + vec2(-0.5, 1.5).xyxy;
    vec4 s = vec4(xc.xz + xc.yw, yc.xz + yc.yw);
    vec4 o = (c + vec4(xc.yw, yc.yw) / s) / size.xxyy;
    vec3 s0 = texture(soft_pic, o.xz).rgb, s1 = texture(soft_pic, o.yz).rgb;
    vec3 s2 = texture(soft_pic, o.xw).rgb, s3 = texture(soft_pic, o.yw).rgb;
    float sx = s.x / (s.x + s.y), sy = s.z / (s.z + s.w);
    return mix(mix(s3, s2, sx), mix(s1, s0, sx), sy);
}

vec3 hash3(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yxz + 33.33);
    return fract((q.xxy + q.yzz) * q.zyx);
}
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash3(i).x, b = hash3(i + vec2(1, 0)).x, c = hash3(i + vec2(0, 1)).x, d = hash3(i + vec2(1, 1)).x;
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}
float fbm(vec2 p) {
    const mat2 turn = mat2(0.8, -0.6, 0.6, 0.8);
    float v = 0.0, a = 0.5;
    for (int i = 0; i < 4; i++) {
        v += a * vnoise(p);
        p = turn * p * 2.03 + 11.7;
        a *= 0.5;
    }
    return v / 0.9375;
}

// 1 well inside an ellipse of the picture, 0 outside
float inside(vec2 p, vec4 where, float edge) {
    vec2 d = (p - where.xy) * vec2(pc.pic_aspect, 1.0) / max(where.zw, vec2(1e-4));
    return 1.0 - smoothstep(1.0 - edge, 1.0, length(d));
}

// What is behind, carried along `by` for ever: two copies half a turn apart,
// each fading out before it jumps back. Never takes what is in front along,
// nor, `kept` 1, what may not flow
vec3 carried(vec2 p, vec2 by, float turn, float kept, vec3 still) {
    vec3 sum = vec3(0.0);
    for (int i = 0; i < 2; i++) {
        float ph = fract(turn + 0.5 * float(i));
        vec2 from = p - by * (ph - 0.5);
        vec4 mask = texture(front_pic, from);
        float clear = (1.0 - smoothstep(0.0, 0.25, mask.r)) * mix(1.0, mask.b, kept);
        sum += mix(still, texture(pic, from).rgb, clear) * (1.0 - abs(2.0 * ph - 1.0));
    }
    return sum;
}

// One depth of embers: at most one per cell, a short bright dash along its
// way, that lives a while and dies
float embers(vec2 q, float t, float cells, vec2 vel, float many, float seed) {
    q.x += 0.012 * sin(q.y * 9.0 + t * 0.9 + seed * 4.0);
    vec2 g = (q - vel * t) * cells + seed * 17.3;
    vec2 cell = floor(g);
    vec3 h = hash3(cell + seed * 31.0);
    if (h.z > many) return 0.0;
    float life = fract(t * (0.16 + 0.2 * h.x) + h.y);
    vec2 d = fract(g) - (0.25 + 0.5 * h.xy);
    vec2 along = normalize(vel);
    d = vec2(dot(d, along) * 0.45, dot(d, vec2(-along.y, along.x)));
    float size = 0.020 + 0.030 * fract(h.z * 57.3);
    float r = length(d) / size;
    float flick = 0.7 + 0.3 * sin(t * 13.0 + h.x * 40.0);
    return (exp(-r * r) + 0.16 * exp(-r * 0.55)) * sin(3.14159 * life) * flick * smoothstep(0.5, 0.38, max(abs(fract(g.x) - 0.5), abs(fract(g.y) - 0.5)));
}

void main() {
    float t = pc.t;
    vec2 square = vec2(pc.pic_aspect, 1.0);

    // How strong the fire burns now: always unsteady, and every few seconds it
    // flares up
    float burns = 0.65 * vnoise(vec2(t * 2.3, 3.0)) + 0.35 * vnoise(vec2(t * 6.1, 7.0));
    float flares = pow(vnoise(vec2(t * 0.55, 19.0)), 3.0);
    float fire_level = e.fire_look.x * (0.55 * burns + 1.1 * flares);

    if (pc.blurred > 0.5) {
        float zoom = 1.08 + 0.04 * sin(TAU * t / 15.0);
        float room = (1.0 - 1.0 / zoom) * 0.45;
        vec2 p = cover((uv - 0.5) / zoom + 0.5 + room * vec2(sin(TAU * t / 22.5), sin(TAU * t / 18.5 + 1.3)));
        vec3 col = smooth_sample(p);
        vec2 d = (p - e.fire.xy) * square;
        col *= 1.0 + 0.5 * (fire_level - 0.4 * e.fire_look.x) * exp(-dot(d, d) / 0.35);
        col += (hash3(gl_FragCoord.xy + fract(t) * 91.0).x - 0.5) / 255.0;
        color = vec4(col, 1.0);
        return;
    }

    // 1. Where in the picture this is: zoomed about a place, breathing and
    // drifting, never past its edges
    float breath = e.zoom.z * (1.0 + sin(TAU * t / 19.0)) + 2.2 * e.zoom.w;
    vec2 pan = e.zoom.w * vec2(sin(TAU * t / 23.5), 0.6 * sin(TAU * t / 17.0 + 0.7));
    // (the parallax: as if whoever looks moved, by themselves and with the
    // pointer. What is behind goes one way, what is in front the other)
    vec2 side = e.front_at.z * mix(vec2(sin(TAU * t / 11.0), 0.45 * sin(TAU * t / 8.3 + 1.0)), pc.look, e.front_at.w);
    pan += 0.75 * side / square;
    breath += 1.7 * e.front_at.z;
    vec2 p = cover(clamp(e.zoom.xy + (uv - e.zoom.xy) / (1.0 + breath) + pan, 0.0, 1.0));

    // 2. What is in front floats: it goes up and down and tilts, and takes
    // with it, less and less, what is just around it
    vec2 bob = side + e.front.x * vec2(0.55 * sin(TAU * t / (e.front.y * 1.7) + 0.9), sin(TAU * t / e.front.y));
    float tilt = e.front.z * sin(TAU * t / (e.front.y * 1.3) + 2.0);
    vec2 arm = (p - e.front_at.xy) * square;
    float held = smoothstep(0.02, 0.5, texture(front_pic, p).g);
    p -= (bob + tilt * vec2(-arm.y, arm.x)) * held / square;
    float front = texture(front_pic, p).r, behind = 1.0 - front;
    vec3 still = texture(pic, p).rgb, col = still;
    vec2 q = p * square;   // picture height = 1

    // 3. Traffic, water, clouds: a part of the picture that flows away from a
    // point (faster the farther from it)
    float flows = e.flow_look.z * inside(p, e.flow, 0.45) * behind * texture(front_pic, p).b;
    if (flows > 0.001) {
        vec2 away = (p - e.flow_look.xy) * square;
        col = mix(col, carried(p, 0.30 * away / square, t / e.flow_look.w, 1.0, still), min(flows, 1.0));
    }

    // 4. The fire: it swells from its middle and boils, brighter and darker in
    // patches, and lights what is around it
    vec2 from_fire = (p - e.fire.xy) * square;
    float hot = min(e.fire_look.x, 1.0) * inside(p, e.fire, 0.35) * behind;
    if (hot > 0.001) {
        vec2 boil = vec2(fbm(q * 9.0 + vec2(0.0, t * 0.55)), fbm(q * 9.0 + vec2(31.0, -t * 0.5))) - 0.5;
        vec2 middle = 0.05 * vec2(sin(t * 0.31), cos(t * 0.23)) + boil * 0.25;   // (no star where it all comes from)
        vec2 swell = (from_fire - middle) * 0.24 + boil * 0.10;
        vec3 burning = carried(p, swell / square, t / 3.4 + 0.35 * vnoise(q * 5.0), 0.0, still);
        float patches = fbm(q * 6.0 + boil * 1.5 + vec2(-t * 0.10, t * 0.42));
        // (what dims cools to orange, never to grey: what is white hot stays so)
        vec3 cooler = mix(vec3(1.0, 0.62, 0.22), vec3(1.0), smoothstep(0.45, 0.95, burning.b));
        burning *= mix(cooler, vec3(1.05, 1.03, 1.02), clamp(smoothstep(0.32, 0.66, patches) + 0.35 * fire_level, 0.0, 1.0)) * (0.96 + 0.14 * fire_level);
        col = mix(col, burning, hot);
    }
    float near_fire = exp(-dot(from_fire, from_fire) / (3.2 * max(dot(e.fire.zw, e.fire.zw), 1e-4)));
    col += vec3(1.0, 0.46, 0.14) * near_fire * fire_level * (0.04 + 0.36 * still * (1.0 - hot)) * mix(1.0, 0.6, front);
    vec3 around = smooth_sample(p);   // (its shine: what is bright, out of focus, over everything near)
    col += around * around * vec3(1.0, 0.74, 0.50) * near_fire * fire_level * mix(0.42, 0.30, front);

    // 5. A glow behind what is in front, beating, with rays running out of it
    if (e.glow.z > 0.0) {
        vec2 d = (p - e.glow.xy) * square;
        float r = length(d) / e.glow.z, angle = atan(d.y, d.x);
        float rays = vnoise(vec2(angle * 9.0, r * 2.2 - t * 2.4)) * vnoise(vec2(angle * 23.0 + 5.0, r * 1.5 - t * 3.1));
        float surge = pow(vnoise(vec2(t * 0.7, 53.0)), 3.0);   // (now and then a burst of it)
        float beat = 0.62 + 0.30 * sin(TAU * t / e.glow.w) + 0.25 * (vnoise(vec2(t * 9.0, 41.0)) - 0.5) + 1.1 * surge;
        float wrap = smoothstep(0.0, 1.0, 1.0 - texture(front_pic, p).g) * front;   // (over the edge of what is in front)
        col += e.glow_look.rgb * beat * (behind * exp(-r * r * 1.1) * (0.35 + 1.6 * rays) + (0.10 * front + 0.7 * wrap) * exp(-r * r * 1.6));
        col += around * around * e.glow_look.rgb * exp(-r * r * 1.4) * beat * mix(0.9, 0.35, front);
    }

    // 6. Haze rolling over the dark of what is behind, warm near the fire
    if (e.fire_look.z > 0.0) {
        float dark = 1.0 - smoothstep(0.10, 0.50, dot(still, vec3(0.3, 0.5, 0.2)));
        float haze = fbm(vec2(q.x * 1.6 - t * 0.045, q.y * 2.4 + t * 0.015)) * fbm(vec2(q.x * 0.8 - t * 0.07, q.y * 1.5) + 4.1);
        col += mix(e.haze_look.rgb, vec3(0.9, 0.4, 0.15), 0.6 * near_fire) * e.fire_look.z * smoothstep(0.14, 0.52, haze) * dark * behind;
    }

    // 7. Lamps on what is in front: a bright middle and the light around it
    for (int i = 0; i < LAMPS; i++) {
        vec4 at = e.lamps[i].at;
        if (at.z <= 0.0) break;
        float r = length((p - at.xy) * square) / at.z;
        float lit = at.w > 0.0 ? pow(0.5 + 0.5 * sin(TAU * (t / at.w + e.lamps[i].look.w)), 3.0) : 0.85 + 0.15 * sin(t * 1.7);
        col += e.lamps[i].look.rgb * lit * (exp(-r * r) + 0.30 * exp(-r * 0.75) + 0.05 * exp(-r * 0.22));
    }

    // 8. A glint going along what is in front, more on what is bright
    if (e.front.w > 0.0) {
        vec2 dir = normalize(vec2(0.55, 1.0));
        float phase = fract(t / e.front.w) * 3.0;   // (a third of the time crossing, the rest out of the picture)
        float sweep = exp(-pow((q.x * dir.y - q.y * dir.x - mix(-0.7, pc.pic_aspect + 0.1, phase)) / 0.05, 2.0));
        col += vec3(1.0, 0.95, 0.85) * sweep * front * (0.05 + 0.40 * smoothstep(0.25, 0.8, max(still.r, max(still.g, still.b))));
    }

    // 9. Embers thrown by the fire: the far ones go behind what is in front.
    // They thin out away from it
    if (e.fire_look.y > 0.0) {
        float d = length(from_fire);
        float thin = exp(-pow(d / 0.85, 2.0));
        float back = embers(q, t, 11.0, vec2(0.050, -0.085), 0.55, 1.0) + embers(q, t, 17.0, vec2(0.030, -0.060), 0.45, 2.0);
        float fore = embers(q, t, 5.5, vec2(0.105, -0.130), 0.40, 3.0);
        float lit = (back * behind + fore * 0.9) * thin * e.fire_look.y * (0.8 + 0.6 * flares);
        col += mix(vec3(1.0, 0.36, 0.07), vec3(1.0, 0.86, 0.55), clamp(lit * 0.8, 0.0, 1.0)) * lit * 1.3;
    }

    // a little noise so the slow gradients do not band
    col += (hash3(gl_FragCoord.xy + fract(t) * 91.0).x - 0.5) / 255.0;
    color = vec4(col, 1.0);
}
