// The renderer's extras: what it can add to a frame that the arcade board
// did not draw (shadows cast by the sun, haze, bloom, light traced through
// the world). Each can be had or not: here they are as values a program
// keeps, as settings of a menu's page (settings.h), and as the strengths
// the renderer takes them at, which are the ones the game they were made
// for (Sega Rally 2) gives them.
//
// Nothing here needs a window or a graphics card: tests/render_test.cpp
// runs it by itself.
#pragma once
#include <string>
#include <vector>

#include "settings.h"
#include "source.h"

namespace nico {

struct Extras {
    bool haze = false;         // the far scenery fades into the sky
    int bloom = 0;             // a glow around what is bright: 0 off, 1 low, 2 medium, 3 high
    bool occlusion = false;    // corners and the ground around things go darker
    bool sun = false;          // a stronger, warmer sunlight where the sky is clear, and deeper shade (as strong as the game's Look says)
    bool shadows = false;      // the world casts shadows away from the sun
    // The cars drawn in views of their own (Material::Bodywork: Sega Rally
    // 2's) darken in the world's shade, from light probes over them...
    bool car_probes = false;
    bool car_shadows = false;  // ...and take its sun shadows pixel by pixel
    // The shadows traced through the world, not read from a map drawn from
    // the sun: 0 off, 1 the shadows, 2 the occlusion too. Only a graphics
    // card with ray queries does it
    int ray_tracing = 0;
    bool reflections = false;  // the world mirrored on the cars (with ray tracing)
    bool bounced = false;      // the sun's light bounced once off the world (with ray tracing)
    bool soft = false;         // dust and smoke fade where they meet what is behind them
    bool hdr = false;          // light above white is kept and rolled off, the exposure adapts
    // A world seen from space that a game marks (Material::Surface::NightLights):
    // its sunlit half lit, its night half dark with its lights
    bool night_lights = false;
    // The scenery fading into the dark ahead where a game says so
    // (Frame::dark_far): a trench comes out of the black instead of popping up
    bool dark_ahead = false;
    // The renderer's own space in place of a game's star field (Frame::starfield):
    // stars, the Milky Way and nebulae, turning with it
    bool space_backdrop = false;
    // Space as the films show it where a game's world is in space
    // (Frame::in_space): grey hulls, the glow of the dark, the films' grade
    bool space_look = false;
    // Explosions drawn anew where a game asks (Frame's Material::Particle of
    // ParticleKind::Fire): a fireball, sparks, smoke and torn hull, in place
    // of the game's own pictures of them. The game itself swaps them in when
    // a player has it on (touches_on, frame/settings.h)
    bool explosions = false;
    // A game's sea drawn anew where it asks (Material::Surface::Water): waves,
    // the sky and the scenery mirrored, the sun's glitter, foam. Put in the
    // place of the game's own before the renderer, as the explosions are
    bool water = false;
    // What glows in a game's world lights what is near it (Frame::glows): a
    // blade, a bolt, a fireball, with a glint on what shines
    bool glow_light = false;
    // The shine of black armour and helmets a game marks (Material::Surface::GlossyBlack)
    bool glossy_black = false;
    // Wind ripples and grain on the sand a game marks (Material::Surface::Sand)
    bool sand = false;
    // Thin gaps between the pieces a game's scenery is built of, which let
    // what is behind through as flickering lines, filled from both sides
    bool fill_gaps = false;
    // The textures' light and dark read as relief under the light, near the
    // camera: the grain of stone, bark, sheet metal and skin
    bool relief = false;
    // An edge of light along the silhouettes of the world's creatures, people
    // and vehicles. Not in Extras::all(): made for The Lost World, whose own
    // program starts with it on
    bool rim = false;
    // The night's spotlight as a modern torch: shaded, soft, glowing in the
    // air. Not in Extras::all(): as rim
    bool torch = false;
    // A night sky behind dark scenes the game leaves on black. Not in Extras::all(): as rim
    bool night_sky = false;
    bool fixed_clouds = false;   // the game's panorama follows the horizon without wind
    // Shafts of sunlight from the sun in or near the picture. Not in Extras::all(): as rim
    bool shafts = false;
    // The weather over the game's light, outdoors in daylight: 0 the game's
    // own, then R3DWeather::NAMES (Sunny, Cloudy, Fog, Rain, Storm). Not in Extras::all(): as rim
    int weather = 0;
    // Rain where the game rains or the weather asks for it: 0 off, 1 light,
    // 2 heavy; the world gets wet. Not in Extras::all(): as rim
    int rain = 0;
    // Lightning in storms, in the game's own rain and its dark grey fog. Not in Extras::all(): as rim
    bool lightning = false;
    // Edges smoothed over the finished picture (FXAA): what a card without
    // DLSS gets in Sega Rally 2 in the place of MSAA. Not in Extras::all()
    bool fxaa = false;
    bool sharpen = false;
    // The screen's 2D (its letters, the HUD, its pictures) with the edges
    // redrawn smooth (xBR); false: in the square pixels the board drew
    bool smooth_2d = true;
    int saturation = 100;      // of the colours, in %: 0 grey, 100 as they are
    int gamma = 100;           // in %: 100 as it is, more is brighter mid-tones

    // All of them, as the game's own program starts with
    static Extras all();
    // Those a game starts with, where a player never said (Game::extras: ExtrasOn)
    static Extras started(uint32_t on);
    bool operator==(const Extras&) const = default;
};

// The page of a menu they are on
constexpr const char* EXTRAS_PAGE = "Effects";

// As settings, with the values they have now. `initial`: what they are where
// nothing was ever set. `ray_queries`: whether the graphics card can trace
// rays; where it cannot, what needs them is listed as off and never changed
// touches: what the game asks of the renderer's own drawing (Game::touches):
// the switches only such a game uses are listed for it alone, at the end
// under a heading of their own (all of them: every switch)
std::vector<Setting> extras_settings(const Extras& now, const Extras& initial, bool ray_queries, uint32_t touches = ~0u);
// One of them set by its setting's id. false: it is not one of them, or not
// a value it may have (`extras` is left as it was)
bool set_extra(Extras& extras, const std::string& id, int value);
// Which of a game's own touches (Game::touches) a player has on: what the
// engine tells the game it runs (set_touches_on, NicoHost::touches_on)
uint32_t touches_of(const Extras& extras);

// Whether a sun held to the camera is to stand in the world (frame_scene.h's
// stand_sun): for its shadows, for the light thrown back, and for a stronger
// sun on a world whose game painted its own light
inline bool stands_sun(const Extras& on, const Look& look) { return on.shadows || on.bounced || (on.sun && look.painted_shadow > 0); }

// Whether the sun's shadows are traced: then everything casts one, and the
// dark patches a game draws in the place of a shadow (Material::DrawnShadow)
// are left out
bool traces_shadows(const Extras& extras, bool ray_queries);

// Whether the ambient occlusion is drawn: by its own switch (from the depth, or
// traced), or because Ray tracing says "Shadows + occlusion" on a card that can.
// Traced, it takes the place of the other: they never add up
bool draws_occlusion(const Extras& extras, bool ray_queries);

// What the renderer is told (R3DRenderer's set_...)
struct ExtraLevels {
    bool smooth_2d = true;
    float haze = 0, bloom = 0, occlusion = 0, shadows = 0, sharpen = 0;
    float sun = 0;   // how strong (R3DRenderer::set_sun): 0 off, 1 the strongest
    float self_lit = 1;   // R3DRenderer::set_self_lit: the game's, whatever is on
    float contrast = 0.22f;   // R3DRenderer::set_contrast: the game's, whatever is on
    float hdr_knee = 0.9f, hdr_least = 1.0f;   // R3DRenderer::set_hdr_tone: the game's
    float sky_glow = 0.2f;                     // R3DRenderer::set_sky_glow: the game's
    float shadow_depth = 1, shadow_range = 100, shadow_indoors = 120;   // R3DRenderer::set_shadow_look: the game's
    float painted_shadow = 0, shadow_daylight = 0;   // R3DRenderer::set_painted_shadows: the game's
    float metre = 1;                                 // R3DRenderer::set_metre: the game's
    float ao_radius = 0, ao_low = 0, ao_high = 0, ao_traced = 1.3f;   // R3DRenderer::set_occlusion_look: the game's
    bool ao_actors = false;
    float ao_share = 0.01f, ao_most = 6.0f;   // R3DRenderer::set_occlusion_reach: the game's
    bool ao_traced_cap = false, ao_with_world = true;
    float haze_most = 0.4f, haze_start = 0.1f, haze_reach = 0.5f, haze_sky = 0.3f, haze_backdrop = 0, haze_low = 0;   // R3DRenderer::set_haze_look: the game's
    float relief = 0, relief_reach = 120;   // R3DRenderer::set_relief: 0 off, its strength; the game's reach
    bool actors_solid = true;   // R3DRenderer::set_actors_solid: the game's
    bool alpha_dlaa = false;    // R3DRenderer::set_alpha_through_dlaa: the game's
    bool lamp_turns = false;    // R3DRenderer::set_lamp_turns: the game's
    int ao_rays = 20, shadow_rays = 24;   // R3DRenderer::set_ray_counts: the game's
    float saturation = 1, gamma = 1;
    int ray_tracing = 0, bounced = 0;
    bool soft = false, hdr = false, reflections = false, fxaa = false, car_probes = false, car_shadows = false;
    bool night_lights = false, dark_ahead = false, space_backdrop = false, space_look = false;
    bool glow_light = false, glossy_black = false, sand = false, fill_gaps = false;
    bool rim = false, torch = false, night_sky = false, shafts = false;
    int weather = 0, rain = 0;   // as Extras'
    bool lightning = false;
    bool operator==(const ExtraLevels&) const = default;
};
// Where a game keeps its calibration of the extras (nico::Look, frame/source.h),
// from its folder: a header the game's own program compiles in, and the engine
// too (model3/game_look.h). Written by the editor (Game > Calibrate the effects)
constexpr const char* LOOK_FILE = "src/video/look.h";
bool save_look(const std::string& path, const Look& look);

ExtraLevels levels_of(const Extras& extras, const Look& look = {});

}   // namespace nico
