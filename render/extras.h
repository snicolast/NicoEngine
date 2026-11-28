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
    // Edges smoothed over the finished picture (FXAA): what a card without
    // DLSS gets in Sega Rally 2 in the place of MSAA. Not in Extras::all()
    bool fxaa = false;
    bool sharpen = false;
    int saturation = 100;      // of the colours, in %: 0 grey, 100 as they are
    int gamma = 100;           // in %: 100 as it is, more is brighter mid-tones

    // All of them, as the game's own program starts with
    static Extras all();
    bool operator==(const Extras&) const = default;
};

// The page of a menu they are on
constexpr const char* EXTRAS_PAGE = "Effects";

// As settings, with the values they have now. `initial`: what they are where
// nothing was ever set. `ray_queries`: whether the graphics card can trace
// rays; where it cannot, what needs them is listed as off and never changed
std::vector<Setting> extras_settings(const Extras& now, const Extras& initial, bool ray_queries);
// One of them set by its setting's id. false: it is not one of them, or not
// a value it may have (`extras` is left as it was)
bool set_extra(Extras& extras, const std::string& id, int value);

// Whether the sun's shadows are traced: then everything casts one, and the
// dark patches a game draws in the place of a shadow (Material::DrawnShadow)
// are left out
bool traces_shadows(const Extras& extras, bool ray_queries);

// What the renderer is told (R3DRenderer's set_...)
struct ExtraLevels {
    float haze = 0, bloom = 0, occlusion = 0, shadows = 0, sharpen = 0;
    float sun = 0;   // how strong (R3DRenderer::set_sun): 0 off, 1 the strongest
    float saturation = 1, gamma = 1;
    int ray_tracing = 0, bounced = 0;
    bool soft = false, hdr = false, reflections = false, fxaa = false, car_probes = false, car_shadows = false;
    bool operator==(const ExtraLevels&) const = default;
};
// A game's calibration of the extras: how strong each is when a player
// turns it on. Set by whoever ports the game, in the editor (Game >
// Calibrate the effects), and kept with the game, in LOOK_FILE of its
// folder, which the game's own program reads too: a player only turns each
// on or off, in the game's own menu or in the engine's (Extras)
struct Look {
    // Sun: 1 the strongest (the sun +45%, and the ambient, all the light the
    // shade has, -40%: made for Sega Rally 2's bright desert), 0.4 the shade
    // keeps its detail
    float sun = 1.0f;
    bool operator==(const Look&) const = default;
};
// Where a game keeps it, from its folder (not in its src/engine/: the game reads it)
constexpr const char* LOOK_FILE = "look.ini";
// false: no such file (`look` is left as it was). Lines `name = number`, '#' a note
bool load_look(const std::string& path, Look& look);
bool save_look(const std::string& path, const Look& look);

ExtraLevels levels_of(const Extras& extras, const Look& look = {});

}   // namespace nico
