// The scene the renderer draws: triangles already in view space (the camera
// looks down -Z, Y up), grouped by viewport and pass.
//
// This is the form Sega Rally 2's scene builder left its frames in (see
// README.md here). The engine fills it from a Nico Frame (frame_scene.h); a
// game's own builder is no part of the engine.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

struct R3DVertex {
    float pos[3];     // view space
    float nrm[3];     // view space (divided by model scale)
    float uv[2];      // normalised over the texture rectangle
    uint32_t color;   // RGBA8 (R in the low byte), alpha includes LOD fade
    uint32_t tex;     // x:11 | y:11 (page folded in) | wcode:3 | hcode:3 | format:4
    uint32_t flags;   // R3D_* below
    float shade;      // fixed shading value
    float fog;        // per-polygon fog intensity
    float spec;       // specular coefficient
    uint32_t replace; // texture pack slot (0 = original texture)
    float prev[3];    // view-space position in the previous frame (interpolation)
    // The renderer's own rule for drawing the surface (R3D_SURFACE_*, as
    // nico::Material::Surface), 0: none
    uint32_t surface = 0;
};
static_assert(sizeof(R3DVertex) == 76, "vertex layout is shared with the shaders");

// The renderer's own rules for drawing a surface (R3DVertex::surface; the
// same numbers as nico::Material::Surface, r3d.frag's SURFACE_*)
enum : uint32_t {
    R3D_SURFACE_NONE = 0,
    R3D_SURFACE_NIGHT_LIGHTS = 1,   // a world seen from space: a lit half, a night half with specks of light
};
// An R3D_DUST particle's kind, in the same field (nico::Material::ParticleKind, r3d.frag's PARTICLE_*; 0: dust)
enum : uint32_t { R3D_PARTICLE_FIRE = 3 };
enum : uint32_t {
    R3D_SURFACE_GLOSSY_BLACK = 2,        // black that shines: a highlight and the room reflected on its dark texels
    R3D_SURFACE_GLOSSY_BLACK_HARD = 3,   // ... shinier and sharper (a helmet)
    R3D_SURFACE_UNCLIPPED_CASTER = 5,   // ignore only the height limit for sun shadows
    R3D_SURFACE_SAND = 4,                // a desert's sand: wind ripples, grain, the dunes' colour
    // The dark patch a game draws in the place of a shadow (Material::DrawnShadow)
    // of something that casts its own here: not drawn where the sun's shadows are
    R3D_SURFACE_DRAWN_SHADOW = 6,
    R3D_SURFACE_OVERHEAD = 7,            // casts no sun shadow, as if it stood over their height limit
    R3D_SURFACE_WATER = 8,               // the sea drawn anew (nico::Water): waves, the sky mirrored, the sun's glitter
    R3D_SURFACE_SKY = 9,                 // the sky as a model around the eye: no sun nor shadow on it, and it casts none
};   // an explosion's parts: r3d.frag's explosion()

enum : uint32_t {
    R3D_TEXTURED = 1 << 0,
    R3D_ALPHA_TEST = 1 << 1,
    R3D_MIRROR_U = 1 << 2,
    R3D_MIRROR_V = 1 << 3,
    R3D_SMOOTH_U = 1 << 4,
    R3D_SMOOTH_V = 1 << 5,
    R3D_LUMINOUS = 1 << 6,
    R3D_FIXED_SHADE = 1 << 7,
    R3D_SPECULAR = 1 << 8,
    R3D_TEX_ALPHA = 1 << 9,
    R3D_SHININESS_SHIFT = 10,   // 2 bits
    R3D_INVERT_RGB = 1 << 12,
    R3D_TRANSLATOR = 1 << 13,
    R3D_LAYERED = 1 << 14,     // a decal on another surface: drawn a little in front of it (Material::Layered)
    R3D_MARK = 1 << 15,        // a tool's mark (Material::Mark): self-lit, drawn as coloured whatever the game's self-lit gain
    R3D_WORLD = 1 << 16,       // part of the game world (the atmosphere applies)
    R3D_CAR = 1 << 17,         // a car drawn in a viewport of its own: the player's, the rivals near it (clear coat, glass)
    R3D_ACTOR = 1 << 18,       // a model of the world turned its own way: the other cars, people
    // Scenery that has just appeared in the distance, still dissolved into
    // the picture behind it: how much in the top 6 bits (63: wholly), which
    // it shares with R3D_LOD_FADE (one or the other). Drawn so while the
    // distance haze is on (atmosphere.glsl, haze_appears); a game's own
    // builder says it (The Lost World's), or a frame (Material::appears)
    R3D_APPEARS = 1 << 19,
    R3D_APPEARS_SHIFT = 26,
    R3D_NO_SHADOW = 1 << 20,   // receives no sun shadows (the dust's particles)
    R3D_CASTS_NO_SHADOW = 1 << 21,   // casts none: light, not a thing (Material::CastsNoShadow)
    R3D_RAIN = 1 << 22,        // a drop of the renderer's rain (r3d_rain.h), not the game's
    R3D_DUST = 1 << 23,        // DUST: ENHANCED: a particle drawn by r3d.frag's dust()
    R3D_GAME_RAIN = 1 << 24,   // the game's own rain (Material::Rain): hidden while the renderer's falls
    // Fading in or out by the game's LOD (drawn translucent only for that): it
    // still casts a traced sun shadow, as solid as the top 6 bits say (0..63).
    // (As Sega Rally 2's own; no frame says so yet: r3d_raytrace.cpp)
    R3D_LOD_FADE = 1 << 25,
    R3D_LOD_SHADOW_SHIFT = 26,
};
// A self-lit see-through sprite (fire, smoke) of a view beside the world, as r3d_texture.glsl's beside_effect()
inline bool r3d_beside_effect(uint32_t flags) {
    constexpr uint32_t IS = R3D_TEXTURED | R3D_LUMINOUS | R3D_TEX_ALPHA;
    return (flags & (IS | R3D_SPECULAR | R3D_CAR)) == IS;
}

struct R3DViewport {
    int priority = 0;
    float x = 0, y = 0, w = 496, h = 384;   // native pixels, origin top-left
    // The side of the screen it goes out with in a widescreen window (a
    // small viewport of a HUD): -1 the left, 1 the right, 0 it keeps its place
    int side = 0;
    float proj[16];                          // column-major, Vulkan clip space, reverse Z
    float sun[3] = {0, 0, 0};                // (as drawn: another in the place of one held to the camera, frame_scene.h stand_sun)
    float sun_given[3] = {0, 0, 0};          // ... and as the game gives it
    float sun_intensity = 0, ambient = 0;
    float fog_color[3] = {0, 0, 0};
    float fog_density = 0, fog_start = 0, fog_ambient = 0;
    // Scroll fog: the fog colour laid over the viewport before the 3D image,
    // so it veils the 2D layers behind; scroll attenuation and
    // spotlight-on-fog strength only decide whether it is drawn
    float scroll_fog = 0, scroll_attenuation = 0, fog_attenuation = 0;
    float spot_fog_color[3] = {0, 0, 0};
    // Spotlight: extra light in an ellipse around a point of the screen, like
    // a torch. Centre and radii as view-direction slopes (x / -z, y / -z) of
    // this viewport's own projection, so the lobe keeps its place in the
    // scene when the picture is widened
    float spot_color[3] = {0, 0, 0};
    float spot_center[2] = {0, 0}, spot_radius[2] = {1, 1};
    float spot_start = 0, spot_extent = 0;
    uint32_t opaque_first = 0, opaque_count = 0;
    uint32_t trans_first = 0, trans_count = 0;
    // Its solid one-sided polygons turned away from the camera, which are not
    // drawn (R3DScene::backs): the traced sun shadows need the whole car, and
    // the world's far side casts shadow too (the rays' and the shadow map's)
    uint32_t back_first = 0, back_count = 0;
    // If present, this range was copied verbatim from the main vertex list.
    uint32_t back_source = ~0u;
    // Atmosphere: the viewport showing the game world gets its orientation
    // and a camera position tracked from the scenery
    bool world = false;
    // Drawn with the world's camera beside the world's own viewport (a
    // game's actors in a viewport of their own: nico::View::Role::WithWorld)
    bool with_world = false;
    // Its solid polygons cast the sun's shadows: the world's own viewport,
    // and one drawn with its camera whose things are part of the world (Star
    // Wars Trilogy's walkers and ships). Not a car (R3D_CAR): the shadow map
    // and the rays have rules of their own for it
    bool casts = false;
    float world_axes[9] = {};   // world x, y (up), z axes in view space
    float camera[3] = {};       // camera position in the tracked world frame
    float ground = 0;           // world height of the ground around the camera
    float scenery_far = 0;      // distance of the farthest scenery (most of it is nearer)
    // The world in space (nico::Frame::in_space): no ground, no haze, every
    // thing casts the sun's shadows
    bool space = false;
    // The world has air of its own (nico::Frame::clear_air): no distance haze
    bool clear_air = false;
    // It is the sea drawn anew (R3D_SURFACE_WATER): in after the ambient
    // occlusion, where the depth of what is under it can be read
    bool water = false;
    // The game's star field (nico::Frame::starfield): drawn anew, in its
    // place, as the renderer's own space (R3DScene::star_axes) where that is on
    bool stars = false;
};

// SUN (`strength` 0..1): more contrast in clear outdoor scenes (sunlit, little
// of the game's own fog), the fogged, dark and indoor ones keep the game's
// light. The world viewport's gains on the sun and the ambient, and how clear
// it is, times the strength (0: the game's own light; R3DRenderer's
// atmosphere, r3d.frag). At 1 the ambient, all the shade has, loses 40%
// (weather_fog, overcast: the renderer's own weather where it shows, r3d_weather.h).
// metre: the world's units in one, that fog is told by. painted: a game that
// painted the light of its world (Look::painted_shadow), whose layers' fog
// says nothing of its scenery's; it has a sun where there is `daylight`
inline float r3d_sun_gains(const R3DViewport& w, float strength, float& sun_gain, float& ambient_gain,
                           float weather_fog = 0.0f, float overcast = 0.0f, float metre = 1.0f, bool painted = false,
                           float daylight = 1.0f) {
    sun_gain = ambient_gain = 1.0f;
    if (strength <= 0.0f || w.sun_intensity <= 0.3f) return 0.0f;
    float fogged = std::clamp((painted ? 0.0f : w.scroll_fog * 2.0f) + std::max(w.fog_density * metre, weather_fog) * 300.0f + overcast, 0.0f, 1.0f);
    float k = (1.0f - fogged) * std::min(strength, 1.0f) * (painted ? daylight : 1.0f);
    sun_gain = 1.0f + 0.45f * k;
    ambient_gain = 1.0f - 0.4f * k;
    return k;
}

namespace nico { struct MeshFrame; struct FrameInstances; }

struct R3DScene {
    std::vector<R3DVertex> vertices;
    std::vector<R3DViewport> viewports;   // sorted by priority, then list order
    // The polygons the back-face test left out (R3DViewport::back_first), as
    // triangles, never drawn: the ray tracer takes the player's car's, whose
    // shadow otherwise had holes where the sun's rays left the car through
    // its sides turned away from the camera, and both shadows take the
    // world's (a hill's far side shades the road beyond it)
    std::vector<R3DVertex> backs;
    uint64_t frame = 0;
    size_t polygons = 0;
    size_t moving = 0;   // vertices whose position changed since the previous frame
    // How far ahead of the world's camera its scenery has faded into the
    // dark (nico::Frame::dark_far), 0: it does not
    float dark_far = 0;
    // The star field's x, y, z axes in view space (nico::Frame::starfield_axes),
    // when a viewport is one (R3DViewport::stars)
    float star_axes[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    // The lights of what glows in the world (nico::Frame::glows): a segment
    // in view space lighting what is near it, the nearest first
    struct Glow {
        float a[3], b[3];   // its ends (equal for a point)
        float color[3];
        float radius;       // distance where its light has fallen to half
        float strength;
    };
    static constexpr int MAX_GLOWS = 8;
    std::vector<Glow> glows;
    // Things fixed about the camera that shade one another (a cockpit about
    // a scene's camera; their polygons R3D_NO_SHADOW without R3D_WORLD): their
    // shadow casters, triangles (9 floats each) placed in the world
    // viewport's view space by casters_m, rows of a 3x4 matrix, now and in
    // the frame before. The ray tracer keeps them in a structure of their
    // own, built once (R3DRayTracer::set_fixed)
    std::shared_ptr<const std::vector<float>> casters;
    float casters_m[12] = {}, casters_was[12] = {};
    // The average brightness the HDR exposure takes for this frame instead of
    // the picture's own (0: the picture's own): a scene that knows how bright
    // it is meant to look
    float exposure_average = 0;
    // The HUD's bands that go out to the sides of a wider picture, as they
    // are (nico::Frame::bands), where the three the composition is told
    // otherwise cannot be them (frame_scene.h, bands_to_splits; empty then):
    // rows y0 to y1, what is before `left` to the left, from `right` on to
    // the right and `down` rows lower
    struct HudBand {
        float y0, y1, left, right, down;
    };
    static constexpr int MAX_HUD_BANDS = 8;
    std::vector<HudBand> hud_bands;
    // The world's sky dome left out by the game, for a sky with drifting
    // clouds in its place (nico::Frame::open_sky): its colours at the top, at
    // the horizon, and of the haze below it
    bool open_sky = false;
    float open_sky_colours[9] = {};
    std::shared_ptr<const nico::MeshFrame> mesh;
    std::shared_ptr<const nico::FrameInstances> instances;
    // Temporary viewer visibility, in this frame's world. No game edits.
    std::vector<uint64_t> muted_instances;
    // A vertex of the actual draw, including the appended shadow backs.
    uint64_t instance_at(size_t vertex) const;
    std::vector<uint32_t> mesh_order;  // source triangle per rendered triangle, then shadow backs
};
