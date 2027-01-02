#include "extras.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "r3d_weather.h"

namespace nico {

namespace {

// (Sega Rally 2's own: its settings_bridge.cpp and app.cpp)
constexpr float BLOOM[4] = {0.0f, 0.6f, 1.0f, 1.6f};
// Surface relief: how far the texture's slopes tilt the light (r3d.frag relief_normal)
constexpr float RELIEF = 2.5f;
constexpr float SHARPEN = 0.5f;
constexpr const char* NEEDS_RAYS = "Needs ray tracing on the card: NVIDIA RTX, AMD RX 6000 or newer, Intel Arc";

// A switch of the page: its id and the value it is
struct Switch {
    const char* id;
    bool Extras::* value;
    const char* label;
    const char* hint;
    bool rays;   // only with ray queries
    // What a game asks of the renderer's own drawing (Game::touches): the
    // switch is listed only for a game that asks for it (0: for every game)
    uint32_t touch = 0;
};
constexpr Switch SWITCHES[] = {
    {"fx_haze", &Extras::haze, "Distance haze", "Far scenery fades into the sky instead of appearing suddenly", false},
    {"fx_occlusion", &Extras::occlusion, "Ambient occlusion", "Soft shadows in corners, under things and on the ground around them", false},
    {"fx_sun", &Extras::sun, "Sun", "Stronger, warmer sunlight and deeper shade, as calibrated for the game", false},
    {"fx_shadows", &Extras::shadows, "Sun shadows", "The scenery and what moves in it cast shadows away from the sun", false},
    {"fx_car_probes", &Extras::car_probes, "Car light probes", "The cars darken in the shade of trees and stands and under roofs (with Sun shadows on)", false},
    {"fx_car_shadows", &Extras::car_shadows, "Car shadows", "The shadows of trees and scenery fall on the cars themselves (with Sun shadows on)", false},
    {"fx_soft_particles", &Extras::soft, "Soft particles", "Dust, smoke and spray blend softly where they touch the ground and other things", false},
    {"fx_rim", &Extras::rim, "Rim light", "A soft edge of light on creatures, people and vehicles lifts them off the background", false},
    {"fx_torch", &Extras::torch, "Modern torch", "The night's spotlight as a modern torch: shaded, soft, its beam glowing in the air", false},
    {"fx_night_sky", &Extras::night_sky, "Night sky", "Faint moonlit clouds on a deep blue behind dark scenes the game leaves black", false},
    {"fx_shafts", &Extras::shafts, "Light shafts", "Shafts of sunlight stream out between trees and silhouettes when the sun is in view", false},
    {"fx_lightning", &Extras::lightning, "Lightning", "Lightning flashes and bolts in storms, in the game's own rain and its grey fog", false},
    {"fx_night_lights", &Extras::night_lights, "Night side lights", "A planet or station seen from space: its night side dark, with its lights", false, TouchNightLights},
    {"fx_dark_ahead", &Extras::dark_ahead, "Fade into the dark", "Scenery far ahead fades to black where the game asks (a trench) instead of popping in", false, TouchDarkAhead},
    {"fx_space_backdrop", &Extras::space_backdrop, "Space backdrop", "Stars, the Milky Way and nebulae in place of the game's own star field", false, TouchSpaceBackdrop},
    {"fx_space_look", &Extras::space_look, "Space film look", "In space: weathered grey hulls, the glow of engines and lasers, the films' grade", false, TouchSpaceLook},
    {"fx_glow_light", &Extras::glow_light, "Light from glows", "Blades, bolts and fireballs light up what is near them, with a glint on what shines", false, TouchGlowLight},
    {"fx_glossy_black", &Extras::glossy_black, "Glossy black", "Black armour and helmets shine, with the room reflected in them", false, TouchGlossyBlack},
    {"fx_sand", &Extras::sand, "Sand ripples", "Wind ripples and fine grain on the sand, and the dunes' changing colour", false, TouchSand},
    {"fx_fill_gaps", &Extras::fill_gaps, "Fill gaps", "Thin cracks between pieces of scenery are filled instead of flickering", false, TouchFillGaps},
    {"fx_relief", &Extras::relief, "Surface relief", "The grain of stone, bark, metal and skin stands out under the light, near the camera", false, TouchRelief},
    {"fx_explosions", &Extras::explosions, "HD explosions", "Explosions and smoke drawn anew: billowing fire, sparks, lit smoke and torn metal", false, TouchExplosions},
    {"fx_water", &Extras::water, "HD water", "The sea drawn anew: waves, sky and scenery mirrored in it, sun glitter and foam", false, TouchWater},
    {"fx_hdr", &Extras::hdr, "HDR lighting", "Bright light keeps its detail instead of clipping to white; exposure adapts gently", false},
    {"fx_reflections", &Extras::reflections, "RT reflections", "The scenery and the other cars mirrored on the cars' paint and glass (ray tracing on)", true},
    {"fx_bounced_light", &Extras::bounced, "Global illumination", "The sun's light bounced off the road and the scenery (ray tracing on)", true},
    {"fx_fxaa", &Extras::fxaa, "FXAA", "Smooths the edges over the finished picture: cheaper than MSAA on older cards", false},
    {"fx_sharpen", &Extras::sharpen, "Sharpen", "Brings back texture detail after the edge smoothing, without halos", false},
};
// The order they are listed in: as the game's own menu has them
constexpr const char* ORDER[] = {"fx_haze",   "fx_bloom", "fx_occlusion",   "fx_sun",           "fx_shadows", "fx_car_probes", "fx_car_shadows", "fx_ray_tracing", "fx_soft_particles",
                                 "fx_rim",    "fx_torch", "fx_night_sky", "fx_shafts", "fx_weather", "fx_rain", "fx_lightning", "fx_hdr",    "fx_reflections", "fx_bounced_light", "fx_saturation", "fx_gamma", "fx_fxaa", "fx_filter_2d", "fx_sharpen",
                                 // (then what a game asks for, under a heading of their own)
                                 "fx_night_lights", "fx_dark_ahead", "fx_space_backdrop", "fx_space_look", "fx_explosions", "fx_water",
                                 "fx_glow_light", "fx_glossy_black", "fx_sand", "fx_fill_gaps", "fx_relief"};
// The heading of the switches a game asks for (Switch::touch)
constexpr const char* FOR_THIS_GAME = "For this game";

}   // namespace

Extras Extras::all() {
    Extras e;
    e.haze = e.occlusion = e.sun = e.shadows = e.car_probes = e.car_shadows = e.reflections = e.bounced = e.soft = e.hdr = e.sharpen = e.night_lights = e.dark_ahead = e.space_backdrop = e.space_look = e.explosions = e.water = e.glow_light = e.glossy_black = e.sand = e.fill_gaps = e.relief = true;
    e.bloom = 2;
    e.ray_tracing = 2;
    return e;
}

Extras Extras::started(uint32_t on) {
    Extras e = (on & ExtrasAll) ? all() : Extras{};
    // (and what not every game starts with: as the game's own program does)
    if (on & ExtrasNightSky) e.night_sky = true;
    if (on & ExtrasShafts) e.shafts = true;
    if (on & ExtrasFixedClouds) e.fixed_clouds = true;
    if (on & ExtrasHaze) e.haze = true;
    if (on & ExtrasBloom) e.bloom = 2;
    if (on & ExtrasShadows) e.shadows = true;
    if (on & ExtrasOcclusion) e.occlusion = true;
    if (on & ExtrasSun) e.sun = true;
    if (on & ExtrasHdr) e.hdr = true;
    if (on & ExtrasRayTracing) e.ray_tracing = 2;
    if (on & ExtrasSoft) e.soft = true;
    if (on & ExtrasRim) e.rim = true;
    if (on & ExtrasSharpen) e.sharpen = true;
    if (on & ExtrasExplosions) e.explosions = true;
    if (on & ExtrasWater) e.water = true;
    return e;
}

std::vector<Setting> extras_settings(const Extras& now, const Extras& initial, bool ray_queries, uint32_t touches) {
    std::vector<Setting> out;
    auto add = [&](const char* id, const char* label, Setting::Kind kind, int value, int first, const char* hint, bool rays) -> Setting& {
        Setting& s = out.emplace_back();
        s.id = id, s.group = EXTRAS_PAGE, s.label = label, s.kind = kind, s.value = value, s.initial = first, s.hint = hint;
        if (rays && !ray_queries) s.value = 0, s.fixed = true, s.hint = NEEDS_RAYS;
        return s;
    };
    for (const char* id : ORDER) {
        const std::string name = id;
        if (name == "fx_bloom") {
            add(id, "Bloom", Setting::Kind::Choice, now.bloom, initial.bloom, "Soft glow around the sun, lights and bright reflections", false).choices = {
                "Off", "Low", "Medium", "High"};
        } else if (name == "fx_ray_tracing") {
            Setting& s = add(id, "Ray tracing", Setting::Kind::Choice, now.ray_tracing, initial.ray_tracing,
                             "Shadows, occlusion and bounced light found with rays instead of from the picture", true);
            s.choices = {"Off", "Shadows", "Shadows + occlusion"};
            if (!s.fixed)
                s.hints = {"Sun shadows from a shadow map, and Ambient occlusion from the picture's depth",
                           "The sun's shadows traced, exact and soft (with Sun shadows on)",
                           "The occlusion traced too, even off screen: it takes Ambient occlusion's place"};
        } else if (name == "fx_weather") {
            Setting& s = add(id, "Weather", Setting::Kind::Choice, now.weather, initial.weather,
                             "Clouds, fog, rain or a storm over the game's own light, outdoors in daylight", false);
            s.choices = {"Game's own"};
            for (const char* n : R3DWeather::NAMES) s.choices.push_back(n);
        } else if (name == "fx_rain") {
            add(id, "Rain", Setting::Kind::Choice, now.rain, initial.rain,
                "A dense fall of rain where the game or the weather rains; the world gets wet", false)
                .choices = {"Off", "Light", "Heavy"};
        } else if (name == "fx_saturation") {
            Setting& s = add(id, "Colour saturation", Setting::Kind::Level, now.saturation, initial.saturation, "How vivid the colours are (100% = original)", false);
            s.least = 0, s.most = 200, s.step = 10, s.unit = "%";
        } else if (name == "fx_gamma") {
            Setting& s = add(id, "Gamma", Setting::Kind::Level, now.gamma, initial.gamma, "Brightness of the mid-tones (100% = original)", false);
            s.least = 50, s.most = 150, s.step = 5, s.unit = "%";
        } else if (name == "fx_filter_2d") {
            add(id, "2D filter", Setting::Kind::Choice, now.smooth_2d, initial.smooth_2d,
                "The game's own letters and HUD: the board's square pixels, or their edges redrawn", false)
                .choices = {"Pixels", "Smooth"};
        } else {
            for (const Switch& w : SWITCHES)
                if (name == w.id && (!w.touch || (touches & w.touch)))
                    add(id, w.label, Setting::Kind::Switch, now.*w.value, initial.*w.value, w.hint, w.rays).section = w.touch ? FOR_THIS_GAME : "";
        }
    }
    return out;
}

bool set_extra(Extras& extras, const std::string& id, int value) {
    // (what a value may be is the setting's own word)
    for (const Setting& s : extras_settings(extras, extras, true)) {
        if (s.id != id) continue;
        if (!s.takes(value)) return false;
        if (id == "fx_bloom") extras.bloom = value;
        else if (id == "fx_ray_tracing") extras.ray_tracing = value;
        else if (id == "fx_weather") extras.weather = value;
        else if (id == "fx_rain") extras.rain = value;
        else if (id == "fx_saturation") extras.saturation = value;
        else if (id == "fx_gamma") extras.gamma = value;
        else if (id == "fx_filter_2d") extras.smooth_2d = value != 0;
        else
            for (const Switch& w : SWITCHES)
                if (id == w.id) extras.*w.value = value != 0;
        return true;
    }
    return false;
}

uint32_t touches_of(const Extras& extras) {
    uint32_t on = 0;
    for (const Switch& w : SWITCHES)
        if (w.touch && extras.*w.value) on |= w.touch;
    return on;
}

bool traces_shadows(const Extras& extras, bool ray_queries) { return extras.shadows && extras.ray_tracing >= 1 && ray_queries; }

bool draws_occlusion(const Extras& extras, bool ray_queries) { return extras.occlusion || (extras.ray_tracing >= 2 && ray_queries); }

ExtraLevels levels_of(const Extras& e, const Look& look) {
    ExtraLevels l;
    l.haze = e.haze ? 1.0f : 0.0f;
    l.haze_most = std::clamp(look.haze_most, 0.0f, 1.0f);
    l.haze_start = std::clamp(look.haze_start, 0.0f, 1.0f);
    l.haze_reach = std::clamp(look.haze_reach, 0.05f, 4.0f);
    l.haze_sky = std::clamp(look.haze_sky, 0.0f, 1.0f);
    l.haze_backdrop = std::clamp(look.haze_backdrop, 0.0f, 1.0f);
    l.haze_low = std::clamp(look.haze_low, 0.0f, 1.0f);
    l.bloom = BLOOM[std::clamp(e.bloom, 0, int(std::size(BLOOM)) - 1)];
    l.occlusion = e.occlusion ? 1.0f : 0.0f;
    l.shadows = e.shadows ? 1.0f : 0.0f;
    l.sharpen = e.sharpen ? SHARPEN : 0.0f;
    l.smooth_2d = e.smooth_2d;
    l.saturation = float(std::clamp(e.saturation, 0, 200)) / 100.0f;
    l.gamma = float(std::clamp(e.gamma, 50, 150)) / 100.0f;
    l.ray_tracing = std::clamp(e.ray_tracing, 0, 2);
    l.bounced = e.bounced ? 1 : 0;
    l.sun = e.sun ? std::clamp(look.sun, 0.0f, 1.0f) : 0.0f;
    l.self_lit = std::clamp(look.self_lit, 0.0f, 4.0f);
    l.contrast = std::clamp(look.contrast, 0.0f, 1.0f);
    l.hdr_knee = std::clamp(look.hdr_knee, 0.5f, 0.99f);
    l.hdr_least = std::clamp(look.hdr_least, 0.5f, 1.15f);
    l.sky_glow = std::clamp(look.sky_glow, 0.0f, 1.0f);
    l.shadow_depth = std::clamp(look.shadow_depth, 0.0f, 1.0f);
    // (the most a distance may be is in metres: a game of small units has its world farther)
    l.metre = std::clamp(look.metre, 0.01f, 1000.0f);
    const float far_metre = std::max(l.metre, 1.0f);
    l.shadow_range = std::clamp(look.shadow_range, 20.0f, 1000.0f * far_metre);
    l.shadow_indoors = std::clamp(look.shadow_indoors, 0.0f, 1000.0f * far_metre);
    l.painted_shadow = std::clamp(look.painted_shadow, 0.0f, 1.0f);
    l.shadow_daylight = std::clamp(look.shadow_daylight, 0.0f, 1.0f);
    l.ao_radius = std::clamp(look.ao_radius, 0.0f, 50.0f * far_metre);
    l.ao_high = std::max(look.ao_high, 0.0f);
    l.ao_low = std::clamp(look.ao_low, 0.0f, l.ao_high);
    l.ao_traced = std::clamp(look.ao_traced, 0.0f, 4.0f);
    l.ao_actors = look.ao_actors;
    l.actors_solid = look.actors_solid;
    l.alpha_dlaa = look.alpha_dlaa;
    l.lamp_turns = look.lamp_turns;
    l.ao_rays = std::clamp(look.ao_rays, 1, 64);
    l.shadow_rays = std::clamp(look.shadow_rays, 4, 64);
    l.ao_share = std::clamp(look.ao_share, 0.001f, 0.2f);
    l.ao_most = std::clamp(look.ao_most, 1.5f, 50.0f * far_metre);
    l.ao_traced_cap = look.ao_traced_cap;
    l.ao_with_world = look.ao_with_world;
    l.relief = e.relief ? RELIEF : 0.0f;
    l.relief_reach = std::clamp(look.relief_reach, 10.0f, 2000.0f * far_metre);
    l.soft = e.soft, l.hdr = e.hdr, l.reflections = e.reflections, l.fxaa = e.fxaa, l.night_lights = e.night_lights, l.dark_ahead = e.dark_ahead;
    l.space_backdrop = e.space_backdrop, l.space_look = e.space_look;
    l.glow_light = e.glow_light, l.glossy_black = e.glossy_black, l.sand = e.sand, l.fill_gaps = e.fill_gaps;
    l.car_probes = e.car_probes, l.car_shadows = e.car_shadows;
    l.rim = e.rim, l.torch = e.torch, l.night_sky = e.night_sky, l.shafts = e.shafts;
    l.weather = std::clamp(e.weather, 0, int(std::size(R3DWeather::NAMES))), l.rain = std::clamp(e.rain, 0, 2);
    l.lightning = e.lightning;
    return l;
}

bool save_look(const std::string& path, const Look& look) {
    FILE* f = fopen(path.c_str(), "w");
    if (!f) return false;
    fprintf(f, "// How strong NicoEngine's effects are for this game when a player turns\n"
               "// them on: its calibration (the engine's frame/source.h, nico::Look),\n"
               "// compiled into the game's own program and into the engine. Written by the\n"
               "// engine's editor (Game > Calibrate the effects): change it there\n"
               "#pragma once\n\n"
               "namespace look {\n\n"
               "// SUN: 1 the strongest (the sun +45%%, the shade 40%% darker), less keeps detail in the shade\n"
               "constexpr float SUN = %.2ff;\n\n"
               "// SELF_LIT: how bright a self-lit polygon without a shade of its own is drawn: 1 as coloured\n"
               "constexpr float SELF_LIT = %.2ff;\n\n"
               "// CONTRAST: how much of a gentle S-curve about the mid-tones the world's picture takes (0: as drawn)\n"
               "constexpr float CONTRAST = %.2ff;\n\n"
               "// HDR_KNEE: HDR lighting: where the highlights start to roll off towards white\n"
               "constexpr float HDR_KNEE = %.2ff;\n\n"
               "// HDR_LEAST: HDR lighting: the least exposure a bright scene is given (1: never darker than drawn)\n"
               "constexpr float HDR_LEAST = %.2ff;\n\n"
               "// SKY_GLOW: bloom: how much of a bright sky glows away from the sun (0.2: around the sun; 1: all of it)\n"
               "constexpr float SKY_GLOW = %.2ff;\n\n"
               "// SHADOW_DEPTH: sun shadows: how much of the sun's light a shadow cuts (1: all of it)\n"
               "constexpr float SHADOW_DEPTH = %.2ff;\n\n"
               "// SHADOW_RANGE: sun shadows: how far ahead of the camera they are drawn, in the world's units\n"
               "constexpr float SHADOW_RANGE = %.1ff;\n\n"
               "// SHADOW_INDOORS: sun shadows: none in a world smaller than this, taken to be indoors (0: in every one)\n"
               "constexpr float SHADOW_INDOORS = %.1ff;\n\n"
               "// AO_RADIUS: ambient occlusion: its radius in the world's units (0: by the size of the world)\n"
               "constexpr float AO_RADIUS = %.1ff;\n\n"
               "// AO_LOW, AO_HIGH: ambient occlusion: it fades out between these heights above the ground (0: at no height)\n"
               "constexpr float AO_LOW = %.1ff;\n"
               "constexpr float AO_HIGH = %.1ff;\n\n"
               "// AO_TRACED: ambient occlusion with ray tracing: how much the rays that meet something darken\n"
               "constexpr float AO_TRACED = %.2ff;\n\n"
               "// AO_ACTORS: ambient occlusion with ray tracing: the rays also meet the models that move\n"
               "constexpr bool AO_ACTORS = %s;\n\n"
               "// ACTORS_SOLID: ray tracing: the models that move stop the sun's rays whole (their cut-outs, their glass, at any height)\n"
               "constexpr bool ACTORS_SOLID = %s;\n\n"
               "// ALPHA_DLAA: DLAA and DLSS: the 3D image's alpha goes through DLAA too (exact outlines against the picture behind)\n"
               "constexpr bool ALPHA_DLAA = %s;\n\n"
               "// LAMP_TURNS: two players' torches take turns with the spotlight, a game frame each: both drawn steady\n"
               "constexpr bool LAMP_TURNS = %s;\n\n"
               "// AO_RAYS: ambient occlusion with ray tracing: the rays each pixel sends (fewer cost the graphics card less)\n"
               "constexpr int AO_RAYS = %d;\n\n"
               "// SHADOW_RAYS: traced sun shadows: the rays over the sun's disc at a soft edge (under 8: the four on its rim)\n"
               "constexpr int SHADOW_RAYS = %d;\n\n"
               "// AO_SHARE, AO_MOST: ambient occlusion by the size of the world: that share of its farthest scenery, at most so many units\n"
               "constexpr float AO_SHARE = %.3ff;\n"
               "constexpr float AO_MOST = %.1ff;\n\n"
               "// AO_TRACED_CAP: ambient occlusion with ray tracing: the rays no longer than its radius on screen (small worlds)\n"
               "constexpr bool AO_TRACED_CAP = %s;\n\n"
               "// AO_WITH_WORLD: ambient occlusion: it falls on the views drawn with the world's camera beside it too\n"
               "constexpr bool AO_WITH_WORLD = %s;\n\n"
               "// RELIEF_REACH: surface relief: how far from the camera the textures read as relief, in the world's units\n"
               "constexpr float RELIEF_REACH = %.1ff;\n\n"
               "// SATURATION: the colour saturation a player starts with (1: as the game drew it)\n"
               "constexpr float SATURATION = %.2ff;\n\n"
               "// HAZE_MOST, HAZE_START, HAZE_REACH: distance haze: how much of its colour the farthest scenery takes; where it starts and\n"
               "// how far past that it is most of the way there, in shares of the farthest scenery (less: nearer)\n"
               "constexpr float HAZE_MOST = %.2ff;\n"
               "constexpr float HAZE_START = %.2ff;\n"
               "constexpr float HAZE_REACH = %.2ff;\n\n"
               "// HAZE_SKY, HAZE_BACKDROP: distance haze: how much of its colour is the picture's behind the world, and how much of it that picture takes\n"
               "constexpr float HAZE_SKY = %.2ff;\n"
               "constexpr float HAZE_BACKDROP = %.2ff;\n\n"
               "// HAZE_LOW: distance haze: how much the far haze keeps to the horizon, for a sky that is part of the game's world (0: it is hazed whole)\n"
               "constexpr float HAZE_LOW = %.2ff;\n\n"
               "// SMOOTH_2D: the 2D filter a player starts with: the game's letters, HUD and pictures smoothed (false: the board's square pixels)\n"
               "constexpr bool SMOOTH_2D = %s;\n\n"
               "// METRE: the world's units in a metre, which the effects' own distances are told in\n"
               "constexpr float METRE = %.2ff;\n\n"
               "// PAINTED_SHADOW: sun shadows on the surfaces the game shaded by itself: how much of their light one takes (0: none falls on them)\n"
               "constexpr float PAINTED_SHADOW = %.2ff;\n\n"
               "// SHADOW_DAYLIGHT: sun shadows: none where the game's ambient light is under this, taken for a place without daylight (0: in every one)\n"
               "constexpr float SHADOW_DAYLIGHT = %.2ff;\n\n"
               "// SUN_HELD_X, SUN_HELD_Y, SUN_HELD_Z: the light of a game whose sun turns with the camera (right, up, back; all 0: none does)\n"
               "constexpr float SUN_HELD_X = %.3ff;\n"
               "constexpr float SUN_HELD_Y = %.3ff;\n"
               "constexpr float SUN_HELD_Z = %.3ff;\n\n"
               "// SUN_ROUND, SUN_HEIGHT: where the sun stands in the world in its place, with the sun's shadows on: degrees round from its x to its z, and up\n"
               "constexpr float SUN_ROUND = %.1ff;\n"
               "constexpr float SUN_HEIGHT = %.1ff;\n\n"
               "}   // namespace look\n",
            look.sun, look.self_lit, look.contrast, look.hdr_knee, look.hdr_least, look.sky_glow, look.shadow_depth,
            look.shadow_range, look.shadow_indoors, look.ao_radius, look.ao_low, look.ao_high, look.ao_traced, look.ao_actors ? "true" : "false",
            look.actors_solid ? "true" : "false", look.alpha_dlaa ? "true" : "false", look.lamp_turns ? "true" : "false",
            look.ao_rays, look.shadow_rays, look.ao_share, look.ao_most, look.ao_traced_cap ? "true" : "false",
            look.ao_with_world ? "true" : "false", look.relief_reach, look.saturation,
            look.haze_most, look.haze_start, look.haze_reach, look.haze_sky, look.haze_backdrop, look.haze_low,
            look.smooth_2d ? "true" : "false", look.metre, look.painted_shadow, look.shadow_daylight,
            look.sun_held[0], look.sun_held[1], look.sun_held[2], look.sun_round, look.sun_height);
    return fclose(f) == 0;
}

}   // namespace nico
