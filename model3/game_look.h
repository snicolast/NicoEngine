// A game's calibration of the extras (nico::Look, frame/source.h), as the
// game has it compiled in: its src/video/look.h, which its own program
// compiles too and the editor writes (Game > Calibrate the effects). A game
// without one gets the strongest. Compiled inside the game's namespace.
#pragma once
#include "source.h"

#if __has_include("look.h")
#include "look.h"
// A look.h written before a value existed lacks it: the name is then found
// here, one namespace out, instead of in the game's look (plain name lookup,
// innermost first), and that value is the engine's default
namespace look_missing {
constexpr float SELF_LIT = nico::Look{}.self_lit;
constexpr float CONTRAST = nico::Look{}.contrast;
constexpr float HDR_KNEE = nico::Look{}.hdr_knee;
constexpr float HDR_LEAST = nico::Look{}.hdr_least;
constexpr float SKY_GLOW = nico::Look{}.sky_glow;
constexpr float SHADOW_DEPTH = nico::Look{}.shadow_depth;
constexpr float SHADOW_RANGE = nico::Look{}.shadow_range;
constexpr float SHADOW_INDOORS = nico::Look{}.shadow_indoors;
constexpr float AO_RADIUS = nico::Look{}.ao_radius;
constexpr float AO_LOW = nico::Look{}.ao_low;
constexpr float AO_HIGH = nico::Look{}.ao_high;
constexpr float AO_TRACED = nico::Look{}.ao_traced;
constexpr bool AO_ACTORS = nico::Look{}.ao_actors;
constexpr bool ACTORS_SOLID = nico::Look{}.actors_solid;
constexpr bool ALPHA_DLAA = nico::Look{}.alpha_dlaa;
constexpr bool LAMP_TURNS = nico::Look{}.lamp_turns;
constexpr int AO_RAYS = nico::Look{}.ao_rays;
constexpr int SHADOW_RAYS = nico::Look{}.shadow_rays;
constexpr float AO_SHARE = nico::Look{}.ao_share;
constexpr float AO_MOST = nico::Look{}.ao_most;
constexpr bool AO_TRACED_CAP = nico::Look{}.ao_traced_cap;
constexpr bool AO_WITH_WORLD = nico::Look{}.ao_with_world;
constexpr float RELIEF_REACH = nico::Look{}.relief_reach;
constexpr float SATURATION = nico::Look{}.saturation;
constexpr float HAZE_MOST = nico::Look{}.haze_most;
constexpr float HAZE_START = nico::Look{}.haze_start;
constexpr float HAZE_REACH = nico::Look{}.haze_reach;
constexpr float HAZE_SKY = nico::Look{}.haze_sky;
constexpr float HAZE_BACKDROP = nico::Look{}.haze_backdrop;
constexpr float HAZE_LOW = nico::Look{}.haze_low;
constexpr bool SMOOTH_2D = nico::Look{}.smooth_2d;
constexpr float METRE = nico::Look{}.metre;
constexpr float PAINTED_SHADOW = nico::Look{}.painted_shadow;
constexpr float SHADOW_DAYLIGHT = nico::Look{}.shadow_daylight;
constexpr float SUN_HELD_X = nico::Look{}.sun_held[0];
constexpr float SUN_HELD_Y = nico::Look{}.sun_held[1];
constexpr float SUN_HELD_Z = nico::Look{}.sun_held[2];
constexpr float SUN_ROUND = nico::Look{}.sun_round;
constexpr float SUN_HEIGHT = nico::Look{}.sun_height;
}   // namespace look_missing
namespace look::as_read {
using namespace look_missing;
constexpr float self_lit = SELF_LIT;
constexpr float contrast = CONTRAST;
constexpr float hdr_knee = HDR_KNEE;
constexpr float hdr_least = HDR_LEAST;
constexpr float sky_glow = SKY_GLOW;
constexpr float shadow_depth = SHADOW_DEPTH;
constexpr float shadow_range = SHADOW_RANGE;
constexpr float shadow_indoors = SHADOW_INDOORS;
constexpr float ao_radius = AO_RADIUS;
constexpr float ao_low = AO_LOW;
constexpr float ao_high = AO_HIGH;
constexpr float ao_traced = AO_TRACED;
constexpr bool ao_actors = AO_ACTORS;
constexpr bool actors_solid = ACTORS_SOLID;
constexpr bool alpha_dlaa = ALPHA_DLAA;
constexpr bool lamp_turns = LAMP_TURNS;
constexpr int ao_rays = AO_RAYS;
constexpr int shadow_rays = SHADOW_RAYS;
constexpr float ao_share = AO_SHARE;
constexpr float ao_most = AO_MOST;
constexpr bool ao_traced_cap = AO_TRACED_CAP;
constexpr bool ao_with_world = AO_WITH_WORLD;
constexpr float relief_reach = RELIEF_REACH;
constexpr float saturation = SATURATION;
constexpr float haze_most = HAZE_MOST;
constexpr float haze_start = HAZE_START;
constexpr float haze_reach = HAZE_REACH;
constexpr float haze_sky = HAZE_SKY;
constexpr float haze_backdrop = HAZE_BACKDROP;
constexpr float haze_low = HAZE_LOW;
constexpr bool smooth_2d = SMOOTH_2D;
constexpr float metre = METRE;
constexpr float painted_shadow = PAINTED_SHADOW;
constexpr float shadow_daylight = SHADOW_DAYLIGHT;
constexpr float sun_held_x = SUN_HELD_X;
constexpr float sun_held_y = SUN_HELD_Y;
constexpr float sun_held_z = SUN_HELD_Z;
constexpr float sun_round = SUN_ROUND;
constexpr float sun_height = SUN_HEIGHT;
}   // namespace look::as_read
inline nico::Look game_look() {
    nico::Look l;
    l.sun = look::SUN;
    l.self_lit = look::as_read::self_lit;
    l.contrast = look::as_read::contrast;
    l.hdr_knee = look::as_read::hdr_knee;
    l.hdr_least = look::as_read::hdr_least;
    l.sky_glow = look::as_read::sky_glow;
    l.shadow_depth = look::as_read::shadow_depth;
    l.shadow_range = look::as_read::shadow_range;
    l.shadow_indoors = look::as_read::shadow_indoors;
    l.ao_radius = look::as_read::ao_radius;
    l.ao_low = look::as_read::ao_low;
    l.ao_high = look::as_read::ao_high;
    l.ao_traced = look::as_read::ao_traced;
    l.ao_actors = look::as_read::ao_actors;
    l.actors_solid = look::as_read::actors_solid;
    l.alpha_dlaa = look::as_read::alpha_dlaa;
    l.lamp_turns = look::as_read::lamp_turns;
    l.ao_rays = look::as_read::ao_rays;
    l.shadow_rays = look::as_read::shadow_rays;
    l.ao_share = look::as_read::ao_share;
    l.ao_most = look::as_read::ao_most;
    l.ao_traced_cap = look::as_read::ao_traced_cap;
    l.ao_with_world = look::as_read::ao_with_world;
    l.relief_reach = look::as_read::relief_reach;
    l.saturation = look::as_read::saturation;
    l.haze_most = look::as_read::haze_most;
    l.haze_start = look::as_read::haze_start;
    l.haze_reach = look::as_read::haze_reach;
    l.haze_sky = look::as_read::haze_sky;
    l.haze_backdrop = look::as_read::haze_backdrop;
    l.haze_low = look::as_read::haze_low;
    l.smooth_2d = look::as_read::smooth_2d;
    l.metre = look::as_read::metre;
    l.painted_shadow = look::as_read::painted_shadow;
    l.shadow_daylight = look::as_read::shadow_daylight;
    l.sun_held[0] = look::as_read::sun_held_x;
    l.sun_held[1] = look::as_read::sun_held_y;
    l.sun_held[2] = look::as_read::sun_held_z;
    l.sun_round = look::as_read::sun_round;
    l.sun_height = look::as_read::sun_height;
    return l;
}
#else
inline nico::Look game_look() { return {}; }
#endif
