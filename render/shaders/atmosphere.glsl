// Optional atmosphere, shared by the 3D pass (in front of the polygons) and
// the composition (in front of the 2D sky). Not part of the original hardware.
//
// Distance haze (--haze): aerial perspective that tints and desaturates the
// scenery towards the colour of the horizon as it gets farther.

#ifndef ATMOSPHERE_SET
#define ATMOSPHERE_SET 0
#endif
layout(set = ATMOSPHERE_SET, binding = ATMOSPHERE_BINDING) uniform Atmosphere {
    vec4 axes[3];    // world x, y (up), z axes in view space
    vec4 camera;     // camera position in the tracked world frame; w = time in seconds
    vec4 sun;        // direction towards the sun in view space; w = sun intensity
    vec4 view;       // projection of the world viewport: x and y scale, x and y offset
    vec4 haze;      // horizon colour; a = haze strength (0 = off)
    vec4 range;      // haze: distance where the tint starts, distance of the farthest scenery, desaturation,
                     // 1 = the 2D layer behind goes on beyond the 4:3 area (haze_appears)
    vec4 backdrop;   // 3D target: 1 / width, 1 / height; 4:3 area: x offset and width (fractions)
    vec4 scroll_fog; // the original's scroll fog: colour, a = amount (0 = none)
    vec4 scroll_rect;// its rectangle in the 3D image: x0, y0, x1, y1 (fractions)
    mat4 shadow_matrix;  // sun shadows: view space -> shadow map (xy: -1..1, z: 0 far .. 1 near the sun)
    vec4 shadow;     // strength (0 = off), texel size, normal offset (view units), depth bias
    vec4 soft;       // soft particles: x 1 = on, y: distance over which they fade into what is behind (view units);
                     // z: 1 = HDR lighting (no clipping at white in the 3D image)
    vec4 mist;       // light in the game's fog: x strength (0 = off), y brighter upwards, z drifting banks,
                     // w lightning flash (0 = none)
    vec4 sunlight;   // clear outdoor scenes (SUN): x sun gain, y ambient gain, z warmth (0 = the game's own light)
    vec4 spot;       // spotlight of the world viewport (spec 7.1): centre as view slopes (x / -z, y / -z), 1 / radii
    vec4 spot_color; // its light colour (0 = none); w: distance where it starts
    vec4 spot_fog;   // its colour on the fog (spot-on-fog colour * fog attenuation * fog colour); w: extent
    vec4 gi;         // global illumination on the player's car (r3d.frag) and on the dust (r3d.vert): y strength (0 = off),
                     // z how many rays for each of the car's pixels, w their reach (view units)
    vec4 mirror;     // w: 1 = ray traced reflections on the cars (r3d.frag); x: the cars' fill with the traced bounce,
                     // y: 1 = the models that move and shine are cars too (R3DRenderer::set_actors_solid)
    vec4 rt;         // ray traced sun shadows: x 1 = on (2: left half only), y size of the sun (tangent of its radius),
                     // z rays per point, w noise seed (changes every image with DLAA)
    vec4 dust_mv;    // DLAA/DLSS: x 1 = the dust writes its own motion vectors where it is dense (r3d.frag),
                     // fully from opacity z, none below y; w 1 = the world's depth can be read by what is see-through
    // Light probes on the cars drawn in viewports of their own (CAR; car_probe.frag, r3d.frag):
    // x how many cars have them (0 = off), y how much of the probes' sun the cars take,
    // z how much of their sky, w the probes' rays turned this image (0..1)
    vec4 car_probe;
    // Each car's box (CAR_PROBE_CARS of them), three each: [0] its middle (view space), w half its
    // length; [1] its length's direction (unit), w half its width; [2] x half its height, y how
    // far this image's probes move the stored ones (1 = taken as they are: a car just come)
    vec4 car_box[12];
    // x 1: the same cars take the world's sun shadows pixel by pixel too, from the
    // scenery only (r3d.frag), the probes' sun then left to their glint and fill;
    // y how much of the fill a car in the shade keeps, z how much of its paint's sheen,
    // w the share of its sun it takes back as sky light there
    vec4 car_shadow;
    // x: rim light on the world's creatures, people and vehicles (ACTOR; 0 = off);
    // y: 1 = the spotlight (spec 7.1) as a modern torch: shaded, soft, glowing in the air;
    // z: how much of the night sky shows behind the world, 0..1 (compose.frag, sky_night);
    // w: how bright a self-lit polygon without a fixed shade is drawn, 1 = as coloured
    //    (R3DRenderer::set_self_lit)
    vec4 looks;
    // The sun drawn in the drawn skies and its light shafts: direction in view
    // space, unit length (R3DRenderer::step_sky_sun); w: how much of a bright
    // sky glows away from the sun, for the bloom (R3DRenderer::set_sky_glow)
    vec4 sky_sun;
    // The weather (r3d_weather.h, r3d_rain.h; all 0 when off):
    vec4 rain;       // x: how much it rains, 0..1: drops in the air, the world wet
    vec4 wind;       // R3DRain::wind: direction across the ground (world x, z), gust 0..1, distance carried
    vec4 bolt;       // lightning channel: x brightness (0 = none), y segments, z its azimuth in the world frame
                     // (radians), w segments of the main channel (the rest are branches)
    vec4 bolt_light; // xyz: direction the lightning lights the world from (view space; 0 = none)
    vec4 bolt_seg[24];   // segments: azimuth (from bolt.z) and elevation of both ends, radians (R3DRenderer::BOLT_SEGMENTS)
    vec4 weather;    // x how much the backdrop turns to a cloud grey, yzw that grey
    vec4 tone;       // x: how much of the contrast curve the world's picture takes (compose.frag; R3DRenderer::set_contrast);
                     // y: how much fogged scenery glows, as the sky behind it (r3d.frag; R3DRenderer::sky_glow_share)
    vec4 spot2;      // the other player's lamp, both drawn (R3DRenderer::set_lamp_turns): as spot, its colour and reach spot's (z 0: none)
    vec4 surfaces;   // x: 1 = night lights on the surfaces a game marks (r3d.frag, SURFACE_NIGHT_LIGHTS; R3DRenderer::set_night_lights);
                     // y: distance ahead where the world's scenery has faded into the dark (0 = none), z: how much of that dark
    // The world in space (R3DViewport::space): x how far past what it shadows a
    // caster may be in the shadow map's depth (0: any), y the sun rays' reach
    // (0: rt_sun_range), z hulls toned to the films' grey (r3d.frag)
    vec4 space;
    // x: the full glow of a dark scene, y: the films' grade, z: 1 = the
    // renderer's space drawn behind (compose.frag)
    vec4 space_look;
    // The renderer's space in place of the game's star field: its axes in view
    // space (w of the first: 1 = drawn), its viewport's projection (as view)
    // and its rectangle in the 3D image (fractions; compose.frag's sky_space)
    vec4 stars[3];
    vec4 stars_view;
    vec4 stars_rect;
    // The lights of what glows (R3DScene::glows; r3d.frag), three each: [0]
    // one end in view space, w the distance where its light has fallen to
    // half; [1] the other end, w how strong; [2] its colour
    vec4 glow[24];
    // x: how many glows; y: 1 = the glossy black a game marks shines
    // (SURFACE_GLOSSY_BLACK); z: 1 = its sand has ripples (SURFACE_SAND)
    vec4 glow_info;
    // The HUD's bands as they are (R3DScene::hud_bands; compose.frag), where
    // the three of the push constants cannot be them: rows y0, y1, columns
    // left, right; how many rows lower each right end goes (four to a vec4);
    // x of hud_info: how many (0: the three of the push constants, or none);
    // y: 1 = a picture is under the front layer, that stays whole as the
    // HUD's ends go out (compose.frag, layer2d_low) and goes on to the sides,
    // 2 = one that does not; z: how far to the right that one goes, of the
    // 4:3 area's width
    vec4 hud_band[8];
    vec4 hud_band_down[2];
    vec4 hud_info;
    // x: 1 = a sky with clouds in the place of the sky dome a game left out,
    // inside open_sky_rect (the world viewport, fractions of the 3D image), of
    // the colours open_sky_colour: [0] at the top, [1] at the horizon, [2] the
    // haze below it (compose.frag, sky_open); y: 1 = thin gaps between pieces
    // of scenery filled (compose.frag)
    vec4 open_sky;
    vec4 open_sky_rect;
    vec4 open_sky_colour[3];
    // Surface relief (R3DRenderer::set_relief): x how far the textures'
    // slopes tilt the light (0: off), y the distance where it has faded out
    // (view units)
    vec4 relief;
    // Things fixed about the camera with shadow casters of their own
    // (R3DScene::casters: a cockpit): x 1 = their sun shadows traced through
    // them (RT_FIXED), y how much their traced occlusion darkens them
    vec4 fixed_things;
    // The distance haze as the game has it (R3DRenderer::set_haze_look): x the
    // most of it the scenery takes, y how fast it gets there with the distance
    // (in farthest sceneries), z how much of it the 2D layer behind takes, w
    // how much of the far one keeps to the horizon
    vec4 haze_look;
    // The game's world (R3DRenderer::set_metre, set_painted_shadows): x its
    // units in a metre, y how much of the light a sun shadow takes off a
    // surface the game shaded by itself (FIXED_SHADE; 0: none falls on them)
    vec4 world_look;
} atm;
const int CAR_PROBE_CARS = 4, CAR_PROBES = 3;   // (R3DRenderer::CAR_PROBE_CARS, CAR_PROBES)

// Spotlight lobe across the view (spec 7.1) for a view direction given as
// slopes (x / -z, y / -z): the original's ellipse 1 - r^2, or for the modern
// torch a bright core fading softly into a dim spill a little past the
// original rim, with the faint rings of a reflector. lamp: centre and 1 / radii
float lamp_lobe(vec2 slope, vec4 lamp) {
    vec2 e = (slope - lamp.xy) * lamp.zw;
    float r2 = dot(e, e);
    if (atm.looks.y < 0.5) return max(1.0 - r2, 0.0);
    float r = sqrt(r2);
    float beam = pow(1.0 - smoothstep(0.0, 1.5, r), 1.3) + 0.35 * exp(-r2 * 5.0);
    return beam * (1.0 + 0.05 * sin(r * 19.0) * (1.0 - smoothstep(0.6, 1.2, r)));
}

// The world viewport's lamps: the spotlight, and the other player's beside it
float spot_lobe(vec2 slope) {
    float lobe = lamp_lobe(slope, atm.spot);
    return atm.spot2.z > 0.0 ? lobe + lamp_lobe(slope, atm.spot2) : lobe;
}

// The modern torch: its warm colour, and the light it leaves in the night
// air along a view ray of length d (in-scattering), so the beam itself shows
const vec3 TORCH_TINT = vec3(1.0, 0.93, 0.8);
vec3 torch_air(vec2 slope, float d) {
    if (atm.looks.y < 0.5 || atm.spot.z <= 0.0) return vec3(0.0);
    return atm.spot_color.rgb * TORCH_TINT * spot_lobe(slope) * (1.0 - exp(-d / 250.0)) * 0.11;
}

// Scroll fog of the original hardware over a colour of the 2D layers behind
// the 3D image, at a position in the 3D image (fractions); light: mist_light()
// in that direction
float scroll_fog_amount(vec2 p) {
    bool inside = all(greaterThanEqual(p, atm.scroll_rect.xy)) && all(lessThan(p, atm.scroll_rect.zw));
    return inside ? atm.scroll_fog.a : 0.0;
}

vec3 scroll_fog(vec3 c, vec2 p, vec3 light) {
    float a = scroll_fog_amount(p);
    if (a > 0.0) c = mix(c, atm.scroll_fog.rgb * light, a);
    return c;
}

float atm_hash(vec3 p) {
    p = fract(p * 0.3183099 + 0.1);
    p *= 17.0;
    return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float atm_noise(vec3 x) {
    vec3 i = floor(x);
    vec3 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(atm_hash(i + vec3(0, 0, 0)), atm_hash(i + vec3(1, 0, 0)), f.x),
                   mix(atm_hash(i + vec3(0, 1, 0)), atm_hash(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(atm_hash(i + vec3(0, 0, 1)), atm_hash(i + vec3(1, 0, 1)), f.x),
                   mix(atm_hash(i + vec3(0, 1, 1)), atm_hash(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}

// The lightning channel (r3d_atmosphere.cpp) seen in a world direction d: a
// thin white core with a glow around it, the branches fainter. It shows in
// the light of the fog (lightning_glow), so scenery in front hides it.
float lightning_channel(vec3 d) {
    if (atm.bolt.x <= 0.0) return 0.0;
    float el = asin(clamp(d.y, -1.0, 1.0));
    float a = atan(d.z, d.x) - atm.bolt.z;
    a = mod(a + 3.14159265, 6.2831853) - 3.14159265;
    float squeeze = cos(el);   // azimuth spans less of the view higher up
    vec2 p = vec2(a * squeeze, el);
    float core = 0.0, glow = 0.0;
    int count = int(atm.bolt.y), main = int(atm.bolt.w);
    for (int i = 0; i < count; i++) {
        vec4 s = atm.bolt_seg[i];
        vec2 p0 = vec2(s.x * squeeze, s.y), p1 = vec2(s.z * squeeze, s.w);
        vec2 e = p1 - p0;
        float t = clamp(dot(p - p0, e) / max(dot(e, e), 1e-8), 0.0, 1.0);
        float dist = length(p - p0 - e * t);
        float weight = i < main ? 1.0 : 0.45;
        core = max(core, weight * exp(-dist * dist / 0.0000008));
        glow += weight * exp(-dist / 0.006);
    }
    // Brighter towards the clouds it comes from
    float above = smoothstep(-0.02, 0.2, el);
    return atm.bolt.x * above * (30.0 * core + 1.2 * min(glow, 2.0));
}

// Light in the game's own fog (not in the original): instead of one flat
// colour it gets brighter upwards, where the light comes in between the
// treetops, with big banks drifting slowly. It depends on the view direction
// only, so a fogged surface and the fogged sky behind it always match and
// scenery the fog hides stays hidden. Multiplies the fog colour.
vec3 mist_light(vec3 dir_view) {
    if (atm.mist.x <= 0.0 && atm.mist.w <= 0.0) return vec3(1.0);
    vec3 d = vec3(dot(atm.axes[0].xyz, dir_view), dot(atm.axes[1].xyz, dir_view), dot(atm.axes[2].xyz, dir_view));
    d /= max(length(d), 1e-6);
    float up = smoothstep(-0.2, 0.75, d.y);
    // The banks drift, faster with the wind when it rains
    vec3 drift = vec3(1.0, 0.15, 0.6) * atm.camera.w * 0.012 + vec3(atm.wind.x, 0.0, atm.wind.y) * atm.wind.w * 0.004 * atm.rain.x;
    float n = 0.65 * atm_noise(d * 2.5 + drift) + 0.35 * atm_noise(d * 6.0 - drift * 1.7 + vec3(3.1, 7.7, 1.3));
    float m = 1.0 + atm.mist.y * (up - 0.2) + atm.mist.z * (n - 0.5) * 2.0;
    // Rain: tall curtains, lighter and darker, sweep across the far fog
    if (atm.rain.x > 0.0) {
        float c = atm_noise(vec3(atan(d.z, d.x) * 7.0 - atm.wind.w * 0.012, d.y * 1.2, atm.wind.w * 0.004));
        m *= 1.0 + atm.rain.x * 0.35 * (c - 0.5) * (1.0 - smoothstep(0.05, 0.6, d.y));
    }
    vec3 light = vec3(mix(1.0, max(m, 0.0), atm.mist.x));
    // Lightning: the whole fog lights up, most of all overhead and towards
    // the strike, cold white; its channel shows through the fog
    float toward = 0.0;
    if (atm.bolt.y > 0.0) {
        float a = atan(d.z, d.x) - atm.bolt.z;
        a = mod(a + 3.14159265, 6.2831853) - 3.14159265;
        toward = exp(-a * a / 0.35) * smoothstep(-0.1, 0.4, d.y);
    }
    return light + atm.mist.w * (1.5 + 2.0 * up + 1.5 * toward) * (0.8 + 0.4 * n) * vec3(0.9, 0.96, 1.1);
}

// The lightning channel in a view direction, as light added to mist_light()
// where nothing but the fog stands in front of it
vec3 lightning_glow(vec3 dir_view) {
    if (atm.bolt.x <= 0.0) return vec3(0.0);
    vec3 d = vec3(dot(atm.axes[0].xyz, dir_view), dot(atm.axes[1].xyz, dir_view), dot(atm.axes[2].xyz, dir_view));
    return lightning_channel(d / max(length(d), 1e-6)) * vec3(0.85, 0.9, 1.15);
}

// Aerial perspective for a world surface at a view-space point, with its
// colour; game_fog: how much of it the game's own fog already covers
vec3 distance_haze(vec3 c, vec3 view_point, float game_fog) {
    float d = length(view_point);
    float far = atm.range.y;
    // Tint and desaturation grow steadily with distance, past the near scenery
    float k = atm.haze.a * atm.haze_look.x * (1.0 - exp(-atm.haze_look.y * max(d - atm.range.x, 0.0) / far));
    // Where the game's fog already hides the scenery the haze adds nothing:
    // a fully fogged surface keeps the fog colour, like the fogged sky behind
    // it, so far scenery the game moves around (the T-Rex chase loops the
    // forest) cannot show through as a lighter silhouette
    k *= 1.0 - game_fog;
    // Sega Rally 2 draws its sky as a dome of polygons several times as far
    // as the farthest scenery: hazed like scenery, all of it lost a third of
    // its blue, up to the top of the picture (a pale, greyish sky, and with
    // it a picture that looked yellow beside the arcade's). What is that far
    // takes the haze near the horizon only, where the air is thickest
    float beyond = smoothstep(1.5 * far, 3.0 * far, d);
    if (beyond > 0.0) {
        float up = dot(view_point / d, normalize(atm.axes[1].xyz));
        k *= mix(1.0, 1.0 - smoothstep(0.02, 0.22, up), beyond);
    }
    // A sky no farther than that is told by its height in the picture alone:
    // the far haze stays low, for a game calibrated so
    float low = atm.haze_look.w * smoothstep(0.5 * far, 0.9 * far, d);
    if (low > 0.0) k *= 1.0 - low * smoothstep(0.02, 0.22, dot(view_point / d, normalize(atm.axes[1].xyz)));
    float luma = dot(c, vec3(0.2126, 0.7152, 0.0722));
    c = mix(c, vec3(luma), atm.range.z * k);
    c = mix(c, atm.haze.rgb, k);
    return c;
}

// The same air before the 2D layer behind the world, seen that way (view
// space): the far scenery painted on it by the horizon and below, and none of
// the sky above. A game whose own is calibrated so (haze_look.z)
vec3 backdrop_haze(vec3 c, vec3 dir_view) {
    float k = atm.haze.a * atm.haze_look.z;
    if (k <= 0.0) return c;
    float up = dot(normalize(dir_view), normalize(atm.axes[1].xyz));
    k *= 1.0 - smoothstep(0.02, 0.35, up);
    c = mix(c, vec3(dot(c, vec3(0.2126, 0.7152, 0.0722))), atm.range.z * k);
    return mix(c, atm.haze.rgb, k);
}

#ifdef ATMOSPHERE_BACKDROP
// Scenery that has just appeared in the distance (R3D_APPEARS; appear: 1
// when it does, falling to 0) fades in from what the game drew behind it,
// after distance_haze: the 2D layer there where there is one, the horizon's
// colour elsewhere. (The Lost World's own program's, where models at the
// horizon would pop in otherwise)
vec3 haze_appears(vec3 c, vec3 view_point, float appear) {
    float fade = min(atm.haze.a, 1.0) * appear * appear;
    if (fade <= 0.0) return c;
    vec2 p = gl_FragCoord.xy * atm.backdrop.xy;
    float x = (p.x - atm.backdrop.z) / atm.backdrop.w;
    bool inside = atm.range.w > 0.5 || (x >= 0.0 && x <= 1.0);
    // The back layer is drawn 440 pixels wider on each side (screen_2d.h, BACK_MARGIN)
    vec2 q = vec2((x * 496.0 + 440.0) / 1376.0, p.y);
    vec4 b = inside && q.x > 0.0 && q.x < 1.0 ? texture(layer2d_back, q) : vec4(0.0);
    vec3 behind = b.a > 0.5 ? scroll_fog(backdrop_haze(b.rgb / b.a, view_point), p, mist_light(view_point) + lightning_glow(view_point)) : atm.haze.rgb;
    return mix(c, behind, fade);
}
#endif
