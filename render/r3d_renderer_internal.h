// What the 3D renderer's own files (r3d_renderer.cpp and its parts,
// r3d_*.cpp) share and no one else needs: the push constants' and the
// atmosphere uniform's layouts (as the shaders have them), a few sizes and
// formats, the passes' frame. Included by those files alone; what only one
// of them uses stays in that one.
#pragma once

#include "r3d_renderer.h"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <mutex>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "nico_frame.h"   // sides_out
#include "switches.h"

namespace {

constexpr size_t TEXT_CELLS_BYTES = TEXT_ROW_TEXELS * TEXT_ROWS * 4;
constexpr size_t SKY_COORDS_BYTES = size_t(SKY_COORDS_W) * SKY_COORDS_H * 4;

struct ViewportPush {
    float proj[16];
    float sun[4];
    float fog_color[4];
    float params[4];    // ambient, fog density, fog start, interpolation of the previous image
    float quality[4];   // MSAA samples (negative: translucent pass; fraction: DLAA alpha noise seed),
                        // max anisotropic taps
};
static_assert(sizeof(ViewportPush) <= 128, "push constant budget");

// Uniform block of atmosphere.glsl
struct AtmosphereUniform {
    float axes[12];
    float camera[4];
    float sun[4];
    float view[4];
    float haze[4];
    float range[4];
    float backdrop[4];
    float scroll_fog[4];
    float scroll_rect[4];
    float shadow_matrix[16];
    float shadow[4];
    float soft[4];
    float mist[4];
    float sunlight[4];
    float spot[4];
    float spot_color[4];
    float spot_fog[4];
    float gi[4];
    float mirror[4];
    float rt[4];
    float dust_mv[4];
    float car_probe[4];
    float car_box[48];
    float car_shadow[4];
    float looks[4];
    float sky_sun[4];
    // The weather (r3d_weather.h, r3d_rain.h): rain x amount; wind x, z drift;
    // the lightning's flash, its channel and the weather's grey over the sky
    float rain[4];
    float wind[4];
    float bolt[4];
    float bolt_light[4];
    float bolt_seg[R3DRenderer::BOLT_SEGMENTS * 4];
    float weather[4];
    float tone[4];   // x: the contrast curve's share (set_contrast); y: fogged scenery's glow (sky_glow_share)
    float spot2[4];  // the other player's lamp (set_lamp_turns): as spot (z 0: none)
    float surfaces[4];   // x: night lights on (set_night_lights); y, z: the dark ahead's distance and amount (set_dark_ahead, R3DScene::dark_far)
    // The world in space (R3DViewport::space): x how far past what it shadows a
    // caster may be in the shadow map's depth (0: any), y the sun rays' reach
    // (0: rt_sun_range), z hulls toned to the films' grey (set_space_look)
    float space[4];
    // x: the full glow of a dark scene, y: the films' grade (set_space_look),
    // z: 1 = the renderer's space drawn behind (set_space_backdrop; compose.frag)
    float space_look[4];
    // The renderer's space in place of the game's star field (R3DScene::star_axes):
    // its axes in view space (w of the first: 1 = drawn), its viewport's
    // projection (as view) and its rectangle in the 3D image (fractions)
    float stars[12];
    float stars_view[4];
    float stars_rect[4];
    float glow[R3DScene::MAX_GLOWS * 12];   // the lights of what glows (R3DScene::glows): an end + radius, the other + strength, colour
    float glow_info[4];   // x how many; y glossy black (set_glossy_black), z sand (set_sand)
    // The HUD's bands as they are (R3DScene::hud_bands; compose.frag), where
    // the composition's three cannot be them: rows y0, y1, columns left,
    // right; how many rows lower each right end goes, four to a vec4; x of
    // hud_info how many (0: the three, or none), y: 1 = a picture is under
    // the front layer (set_front_low), 2 = and none of it goes on to the
    // sides; z: how far to the right that one goes, of the screen's width
    float hud_band[R3DScene::MAX_HUD_BANDS * 4];
    float hud_band_down[R3DScene::MAX_HUD_BANDS];
    float hud_info[4];
    // x: 1 = a sky with clouds in the place of the sky dome the game left out
    // (R3DScene::open_sky), in the world viewport's rectangle (open_sky_rect,
    // fractions of the 3D image) and of its colours (top, horizon, haze);
    // y: 1 = the thin gaps between pieces of scenery filled (set_fill_gaps)
    float open_sky[4];
    float open_sky_rect[4];
    float open_sky_colour[12];
    // Surface relief (set_relief): x how far the textures' slopes tilt the
    // light (0: off), y the distance where it has faded out (view units)
    float relief[4];
    // Things fixed about the camera with casters of their own (R3DScene::
    // casters: a cockpit): x 1 = their sun shadows traced through them, y
    // how much their traced occlusion darkens them (0: none)
    float fixed_things[4];
    // The distance haze as calibrated (set_haze_look): x the most of it the
    // scenery takes, y how fast it gets there, z how much the 2D layer behind takes, w how much
    // of the far one keeps to the horizon
    float haze_look[4];
    // The game's world (set_metre, set_painted_shadows): x its units in a
    // metre, y how much of the light a sun shadow takes off a surface the
    // game shaded by itself
    float world_look[4];
};

// The 3D pass's depth, with a stencil for the cars' patch (blob_)
constexpr VkFormat DEPTH_STENCIL = VK_FORMAT_D32_SFLOAT_S8_UINT;

}  // namespace

// Push constants of compose.frag (layout(push_constant) uniform Compose), in
// its order; what each field means is documented there
struct R3DRenderer::ComposePush {
    float scale[2], offset[2], sight1[2], sight2[2], window[2], layer2d[2], filter2d[2], sharpen[2];
    float hud[4], sky[4], effects[4], bands[4];
};

// Whether the vertices may go to the GPU's own memory (debugging aid:
// NICO_VERTICES_SYSTEM_MEMORY keeps them in the system's, to compare).
// inline: one answer for every file that asks (r3d_pipelines.cpp, r3d_uploads.cpp)
inline bool vertices_in_gpu() {
    static const bool system_only = nico::env("NICO_VERTICES_SYSTEM_MEMORY") != nullptr;
    return !system_only;
}

// What every pass of a frame needs
struct R3DRenderer::Frame {
    VkBuffer vertex_buffer = VK_NULL_HANDLE;
    VkDescriptorSet rigid_set = VK_NULL_HANDLE;
    VkCommandBuffer cmd;
    nico::profile::Image* profile = nullptr;
    bool repeat = false;
    void draw(nico::profile::Pass pass, uint32_t count, uint32_t first = 0) const {
        if (profile) {
            if (repeat) ++profile->repeats;
            else profile->count(pass);
        }
        vkCmdDraw(cmd, count, 1, first, 0);
    }
    VkExtent2D extent;       // the window
    ScreenLayout lay;        // placement of the game screen in it
    uint32_t out_w, out_h;   // internal 3D resolution: what is drawn this image
    uint32_t full_w, full_h; // ... and the targets' size: the same, or larger with dynamic resolution
                             // (the image in their top left corner)
    uint32_t up_w, up_h;     // what DLSS makes of it (the same as full, but with DLSS upscaling)
    size_t vcount;           // vertices of the scene
    float before;            // motion vectors: how far back the previously displayed image was
    float jitter_x, jitter_y, alpha_seed;   // DLAA: sub-pixel shift and alpha-test noise seed
};
