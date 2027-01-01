// Vulkan renderer for the Real3D scene plus the 2D tilegen layers.
//
// Per frame: the 3D scene is drawn into an offscreen colour+depth target at
// the output resolution (times an optional supersampling factor), with
// optional MSAA resolved into a single-sample image (or NVIDIA DLAA fed with
// depth and per-pixel motion vectors instead), then a full-screen pass composes back 2D layers, the 3D image and front 2D layers
// into the swapchain image with letterboxing.
#pragma once
#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <memory>
#include <vector>
#include <string>
#include <mutex>

#include "dlss.h"
#include "dynamic_resolution.h"
#include "temporal_sampling.h"
#include "r3d_raytrace.h"
#include "r3d_profile.h"
#include "r3d_rain.h"
#include "r3d_scene.h"
#include "r3d_shelter.h"
#include "r3d_vertex_upload.h"
namespace nico::sun_history { class History; }
namespace nico { struct MeshStore; }
#include "r3d_weather.h"
#include "image_io.h"
#include "lamp_turns.h"
#include "screen_2d.h"
#include "shadow_map.h"
#include "sky_fields.h"
#include "sky_motion.h"
#include "vk_presenter.h"
#include "mapped_buffer.h"
#include "real3d_targets.h"
#include "texture_rows.h"
#include "texture_uploads.h"

// Placement of the picture in the window. The 3D view can be wider than the
// original 4:3 screen (widescreen); the 2D layers and the gun area stay 4:3
// in the middle of it.
struct ScreenLayout {
    float view_w;    // width of the 3D view in Model 3 pixels (496 = original 4:3)
    float scale;     // window pixels per Model 3 pixel (up and down; across, times px_aspect)
    float px_aspect; // how much wider than tall a Model 3 pixel is shown (1, or 1.032: the cabinet's 4:3)
    float ox, oy;    // window position of the 3D view
    float game_x0;   // Model 3 x of the 4:3 area inside the 3D view
    float hud_x;     // how far the race HUD's corners move out of the 4:3 area: to the
                     // view's edges, but no further than a 16:9 view's (ultrawide screens;
                     // R3DRenderer::set_sides_reach for another)
};
// max_aspect <= 4/3 keeps the original 4:3 picture
ScreenLayout compute_layout(float win_w, float win_h, float max_aspect, float px_aspect = 1.0f);

class R3DRenderer : private nico::RenderTargets {
public:
    // msaa: samples per pixel (1 = off); aniso: max anisotropic taps (0 = no mipmaps);
    // dlaa: NVIDIA DLAA instead of MSAA (the presenter must have its extensions);
    // dlss_mode (with dlaa): 0 DLAA, 1 QUALITY, 2 BALANCED, 3 PERFORMANCE, 4 ULTRA
    // PERFORMANCE: the 3D drawn smaller (dlss::MODE_SCALE) and upscaled.
    // dlss_model: 0 AUTO, 1 K, 2 M, 3 L (dlss::preset_for)
    bool init(VkPresenter& vk, float supersample, int msaa, int aniso, bool dlaa = false, int dlss_mode = 0,
              int dlss_model = 0);
    int dlss_preset() const { return dlss_preset_; }   // the NGX preset in use (dlss::PRESET_*), 0 without DLSS
    // Texture pack images the GPU can hold at once (at most TEXTURE_SLOTS)
    uint32_t texture_slots() const { return texture_slots_; }
    int msaa_samples() const { return int(samples_); }
    // Changed while running, from the next picture on:
    // MSAA samples per pixel (1 = off; nothing while DLAA is on): the
    // pipelines and the targets are made again
    void set_msaa(int samples) { set_antialiasing(samples, -1, 0); }
    // The antialiasing itself: dlss -1 MSAA at msaa samples; 0 DLAA, 1 QUALITY,
    // 2 BALANCED, 3 PERFORMANCE, 4 ULTRA PERFORMANCE (as init's dlss_mode, the
    // presenter started with DLSS's extensions), dlss_model as init's. Where
    // DLSS does not start (no RTX, no nvngx_dlss.dll) MSAA is kept:
    // dlaa_active() says so once antialiasing_pending() is false
    void set_antialiasing(int msaa, int dlss, int dlss_model) {
        pending_aa_ = {true, msaa < 1 ? 1 : (msaa > 8 ? 8 : msaa), dlss < 0 ? -1 : (dlss > 4 ? 4 : dlss),
                       dlss_model < 0 ? 0 : (dlss_model > 3 ? 3 : dlss_model)};
    }
    bool antialiasing_pending() const { return pending_aa_.on; }
    // Anisotropic taps of the texture filtering (0 = no mipmaps, the original look)
    void set_aniso(int taps) { aniso_ = float(taps < 0 ? 0 : (taps > 16 ? 16 : taps)); }
    // Internal 3D resolution: this factor times the window's (the targets are made again)
    void set_supersample(float factor) { supersample_ = factor < 0.5f ? 0.5f : (factor > 4.0f ? 4.0f : factor); }
    bool dlaa_active() const { return dlaa_.ready(); }
    bool dlss_upscaling() const { return dlaa_.ready() && sampling_.upscale() > 1.0f; }

    // How much light the scene is given: a multiplier on the sun and on the ambient.
    void set_light_gain(float gain) {
        light_gain_ = gain < 0.1f ? 0.1f : (gain > 8.0f ? 8.0f : gain);
    }
    float light_gain() const { return light_gain_; }
    void shutdown();

    // Thread-safe sources are read by the caller; these just stage data
    // Called once per new game frame
    const nico::sun_history::History* shadow_history() const { return history_.get(); }
    bool ran_history_map() const { return history_map_; }
    bool ran_history_rt() const { return history_ray_; }
    uint32_t uploaded_prefix(const std::shared_ptr<const nico::MeshStore>& bank) const;
    void set_scene(const R3DScene* scene) {
        scene_ = scene;
        scene_serial_++;
        if (scene) {
            step_weather(*scene);
            rain_.observe(*scene);
        }
    }
    void set_layers(const uint32_t* back, const uint32_t* front);   // 496x384 BGRA each
    // What shows under `front` and stays whole while a HUD's ends go out to
    // the sides (Frame::over_lower), as large as it. nullptr: nothing.
    // `once`: none of it beside the 4:3 area, and `across` how far to the
    // right it goes (Frame::over_lower_once)
    void set_front_low(const uint32_t* low, bool once = false, float across = 0);
    // High-resolution text: the glyph atlas (once) and, with every set_layers,
    // the text cells (TEXT_CELLS_X x TEXT_CELLS_Y x TEXT_CELL_TEXELS BGRA texels)
    void set_text_atlas(int w, int h, const std::vector<uint8_t>& rgba);
    void set_text_cells(const uint32_t* cells);
    void upload_texture_rows(const std::vector<uint16_t>& rows, int y0, int y1);
    void upload_texture_snapshot(const std::vector<uint16_t>& now, const std::vector<uint16_t>* previous);
    // Texture pack images, uploaded with a full mip chain into their slots
    void add_replacements(const std::vector<RgbaImage>& images);
    // 2D replacement pictures (those on screen are listed in the text cells,
    // see screen_2d.h) and the fade offset applied to them
    void add_overlays(const std::vector<RgbaImage>& images);
    void set_overlay_brightness(float brightness) { overlay_brightness_ = brightness; }
    // Backdrop replacement pictures, and with every set_layers which one each
    // back layer pixel shows (SKY_COORDS_W x SKY_COORDS_H BGRA texels)
    void add_sky_pictures(const std::vector<RgbaImage>& images);
    void set_sky_coords(const uint32_t* coords);
    void set_fixed_clouds(bool fixed) { fixed_clouds_ = fixed; }
    // How the back layers scrolled in a game frame (nico::Scroll::rows: per
    // screen row the layer, x and y), fed once per such frame for their
    // motion between frames (sky_motion.h)
    void set_sky_rows(uint64_t frame, const int32_t* rows) { sky_motion_.feed(frame, rows); }
    // (for a program's debugging aids: the motion solved, whether the back
    // layer is all black, how much of the night sky shows)
    const SkyMotion& sky_motion() const { return sky_motion_; }
    bool back_black() const { return back_black_; }
    float night_level() const { return night_level_; }
    // How far the back layers scroll as the world's camera turns, in their
    // pixels per radian (0: not known: their motion goes by their scroll alone)
    void set_back_turn(float px_per_radian) { back_turn_ = px_per_radian; }

    // A gun's sight drawn over the picture where the player's gun points (a
    // fraction of the game's 4:3 screen), for a game's own program: a ring
    // and cross, player 1's yellow, player 2's cyan. (The engine's editor
    // draws the sights itself, over its own windows too)
    void set_sight(int player, bool visible, float x, float y) {
        sight_visible_[player & 1] = visible;
        sight_x_[player & 1] = x;
        sight_y_[player & 1] = y;
    }
    // A player's own picture for it (RGBA; its pixels those of a 1080-line
    // screen), centred on the gun instead of the ring; empty: the ring again
    void set_sight_picture(int player, int w, int h, const std::vector<uint8_t>& rgba);

    void record(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent);
    // The picture of the last record() composed again, with the guns' sights
    // where they are now, and nothing else drawn
    // (Max FPS below the screen's rate: the refreshes in between, as The Lost
    // World's own program does); a full record() if there is none to repeat
    // or the window changed size
    void record_repeat(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent);
    // Dynamic resolution (DLAA and DLSS): the graphics card's time for an
    // image, in ms, it should stay within (the time until the next picture
    // drawn; 0: none, always the full size). Where an image takes nearly all
    // of it the 3D is drawn a little smaller for a while, and DLSS brings it
    // to the full size (The Lost World's, as its program has it)
    void set_gpu_budget(float ms) { resolution_.set_budget(ms); }
    // The share of the 3D's size drawn each way in the last image (1: all of it)
    float drawn_share() const { return resolution_.share(); }
    void set_max_aspect(float aspect) { max_aspect_ = aspect; }
    // How wide a picture a HUD's ends go out to its edges in (set_hud_edges):
    // in a wider one they stay where that one's are. 16:9 unless the owner
    // says (The Lost World's own program: 2.4)
    void set_sides_reach(float aspect) { sides_reach_ = aspect; }
    // The part of the window the picture goes in (an editor's panels around
    // it), in window pixels; a width or height of 0: the whole window
    void set_area(float x, float y, float w, float h) {
        if (area_[0] == x && area_[1] == y && area_[2] == w && area_[3] == h) return;
        area_[0] = x, area_[1] = y, area_[2] = w, area_[3] = h;
        // Switching views can leave the swapchain the same size. Even a
        // repeated frame (Max FPS) must draw into the new area immediately.
        repeat_frame_.reset();
        repeat_push_.reset();
    }
    void set_pixel_aspect(float a) { px_aspect_ = a; }   // Options::pixel_aspect
    // true: 2D layers upscaled with xBR; false: plain square pixels
    void set_smooth_2d(bool smooth) { smooth_2d_ = smooth; }
    // true: HUD elements at the sides go to the edges of a widescreen window
    void set_hud_edges(bool edges) { hud_edges_ = edges; }
    // false while the top of the 2D screen is a picture rather than a HUD
    void set_hud_band(bool hud) { hud_band_ = hud; }
    // Position between the previous (0) and the current (1) game frame
    void set_interpolation(float t) { interp_ = t; }
    // How many game frames the back layers go on by from where their last
    // frame put them, by each row's velocity (sky_motion.h): the 2D of a
    // frame is what the game wrote in the frame before it, so as far as the
    // 3D has gone towards the frame built, in game frames; 0 = as composed.
    // `camera`: their frames are those of the two 3D frames drawn between,
    // so the world camera's turn between them leads their motion. The motion
    // of the layers fed last is solved here
    void set_back_shift(float frames, bool camera);
    // Distance haze (not in the original): the scenery takes the colour of the
    // horizon with distance and fades into the 2D backdrop before it stops
    // being drawn; 0 = off, 1 = default strength
    void set_distance_haze(float strength) { haze_strength_ = strength; }
    // ... as calibrated for the game (nico::Look's haze_most, haze_start,
    // haze_reach, haze_sky, haze_backdrop, haze_low)
    void set_haze_look(float most, float start, float reach, float sky, float backdrop, float low) {
        haze_most_ = most, haze_start_ = start, haze_reach_ = reach, haze_sky_ = sky, haze_backdrop_ = backdrop, haze_low_ = low;
    }
    // Bloom (not in the original): soft glow around the bright parts of
    // luminous surfaces (fire, explosions, lights); 0 = off, 1 = default
    void set_bloom(float strength) { bloom_strength_ = strength; }
    // Picture settings over the final image: colour saturation (0 = grey,
    // 1 = original) and gamma (1 = original, higher = brighter mid-tones)
    void set_picture(float saturation, float gamma) {
        saturation_ = saturation < 0 ? 0 : (saturation > 2 ? 2 : saturation);
        gamma_ = gamma < 0.3f ? 0.3f : (gamma > 3 ? 3 : gamma);
    }
    // Ambient occlusion (not in the original): corners, creases and the ground
    // around objects darken, from the depth of the game world; 0 = off, 1 = default
    void set_ambient_occlusion(float strength) { ao_strength_ = strength; }
    // SUN: a stronger, warmer sunlight and a softer ambient in clear outdoor
    // scenes (not in the original): 0 off, 1 the strongest
    void set_sun(float strength) { sun_ = strength; }
    // How bright a self-lit polygon without a fixed shade is drawn: 1 as
    // coloured (the default), a game's own figure otherwise (1.5 in two of the
    // Model 3 ports). Part of the game's picture, not an effect
    void set_self_lit(float gain) { self_lit_ = gain; }
    // HDR lighting's tone curve as the game is calibrated: where the highlights
    // start to roll off, and the least exposure a bright scene is given
    void set_hdr_tone(float knee, float least) { hdr_knee_ = knee, hdr_least_ = least; }
    // Bloom: how much of a bright sky glows away from the sun: 0.2 keeps it
    // around the sun and fades it as the whole sky gets bright, 1 is all of it
    void set_sky_glow(float away) { sky_glow_ = away; }
    // How much of a gentle S-curve about the mid-tones a world's picture
    // takes under its HUD (compose.frag): 0 as drawn. A game's own, always on
    void set_contrast(float share) { contrast_ = share; }
    // Sun shadows as the game is calibrated: how much of the sun's light they
    // cut (1: all of it) and how far ahead of the camera they are drawn (view
    // units; the map is spread over that reach)
    void set_shadow_look(float depth, float range, float indoors) {
        shadow_depth_ = depth, shadow_range_ = range, shadow_indoors_ = indoors;
    }
    // ... on the surfaces the game shaded by itself (R3D_FIXED_SHADE): how
    // much of their light a shadow takes (0: it does not fall on them); and
    // the ambient light under which a world is taken for one without daylight
    // (a cave, a hall, night), where the sun casts none (0: it always does)
    void set_painted_shadows(float share, float daylight) { painted_shadow_ = share, shadow_daylight_ = daylight; }
    // The world's units in a metre: the renderer's own distances (how far the
    // sun's rays go, how high a caster may stand, how soft a particle's edge
    // is) are metres
    void set_metre(float units) { metre_ = units; }
    // Ambient occlusion as the game is calibrated: its radius in view units
    // (0: by the size of the world, and gentler in a small one); the heights
    // above the ground between which it fades out (high 0: at no height); and
    // how much the hidden share of the traced rays darkens; and whether
    // those rays also meet the models that move (the tracer's third level)
    // ... by the size of the world (no radius of the game's own): that share of
    // its farthest scenery, at most `most` units; the traced rays no longer
    // than its radius on screen (cap); and whether it falls on the views
    // drawn with the world's camera beside it (with_world; false: their
    // opaque surfaces are drawn after it)
    void set_occlusion_reach(float share, float most, bool cap, bool with_world) {
        ao_share_ = share, ao_most_ = most, ao_traced_cap_ = cap, ao_with_world_ = with_world;
    }
    // Surface relief (Extras::relief): how far the textures' slopes tilt the
    // light (0: off), out to `reach` world units from the camera
    void set_relief(float strength, float reach) { relief_ = strength, relief_reach_ = reach; }
    void set_occlusion_look(float radius, float low, float high, float traced, bool actors) {
        ao_look_radius_ = radius, ao_look_low_ = low, ao_look_high_ = high, ao_look_traced_ = traced;
        ao_look_actors_ = actors;
    }
    // Ray tracing as the game is calibrated: whether the models that move
    // stop the sun's rays whole (R3DRayTracer::prepare's actors_solid), as a
    // game of cars has it: those of them that shine take the cars' fill light
    // too (NICO_CAR_FILL)
    void set_actors_solid(bool on) { actors_solid_ = on; }
    // Ray tracing as the game is calibrated: how many rays each pixel of the
    // traced ambient occlusion sends (ao.frag: 9 or more, about half of them
    // first and the rest only where one of those meets something), and how
    // many cover the sun's disc at a shadow's soft edge (r3d.frag
    // traced_shadow: under 8, only the four on its rim). Fewer cost the
    // graphics card less. (NICO_AO_RAYS and NICO_SHADOW_RAYS override them)
    void set_ray_counts(int occlusion, int sun) {
        ao_rays_ = std::clamp(occlusion, 1, 64), sun_rays_ = std::clamp(sun, 4, 64);
    }
    // DLAA and DLSS as the game is calibrated: the 3D image's alpha through
    // DLAA too, a second run (as The Lost World's own program does), instead
    // of the plain filter over time (alpha_taa.frag). From the next picture
    void set_alpha_through_dlaa(bool on) { alpha_dlaa_ = on; }
    // The world viewport's spotlight as the game uses it: the lamps of two
    // players taking turns with it, a game frame each (lamp_turns.h), both
    // drawn in every picture instead of each in every other frame
    void set_lamp_turns(bool on) { lamp_turns_on_ = on; }
    void set_reflections(bool on) { reflections_ = on; }   // the cars mirror the world (with ray tracing)
    // CAR LIGHT PROBES, CAR SHADOWS: the cars in viewports of their own darken in the shade
    // (probes over them), and take the world's sun shadows pixel by pixel
    void set_car_light(bool probes, bool shadows) { car_probes_on_ = probes, car_shadows_on_ = shadows; }
    void set_global_illumination(int level) { gi_ = level ? 1 : 0; }   // the sun's light bounced once off the world (with ray tracing): 0 off, 1 on
    // The slowest image on the GPU since the last call, pass by pass (out/slow.log)
    std::string worst_gpu_frame();
    // The images of late on the GPU, pass by pass (each pass's time eased over
    // the last twenty or so images): Motion Smooth's check (F9)
    std::string recent_gpu();
    // Contrast adaptive sharpening of the 3D image: 0 = off, 1 = strongest
    void set_sharpen(float amount) { sharpen_ = amount; }
    // FXAA over the finished 3D image (compose.frag): cheap edge smoothing for cards without DLAA
    void set_fxaa(bool on) { fxaa_ = on; }
    bool fxaa() const { return (fxaa_ || fxaa_fallback_) && !dlaa_.ready(); }
    // Before init(): where DLAA/DLSS is asked for and the GPU has none, FXAA
    // over one sample instead of the MSAA asked for (an owner without an FXAA
    // switch of its own)
    void set_fxaa_without_dlss(bool on) { fxaa_without_dlss_ = on; }
    // The next full picture applies the last choice. A failed allocation keeps the old map.
    void set_shadow_map_quality(nico::ShadowMapQuality quality) { shadow_quality_ = quality; }
    nico::ShadowMapQuality shadow_map_quality() const { return shadow_quality_; }
    // Sun shadows (not in the original): the game world casts shadows along
    // the game's own light direction; 0 = off, 1 = default strength
    void set_shadows(float strength) { shadow_strength_ = strength; }
    // Ray tracing (not in the original): 1 = the sun shadows are traced
    // through the game world instead of read from a shadow map, 2 = the
    // ambient occlusion too instead of taken from the depth; 0 = off. Only on
    // GPUs with ray queries (ray_tracing_available)
    void set_ray_tracing(int mode) { ray_tracing_ = mode; }
    bool ray_tracing_available() const { return rt_.ready(); }
    // Soft particles (not in the original): translucent surfaces of the world
    // fade where they meet the geometry behind them
    void set_soft_particles(bool on) { soft_particles_ = on; }
    // HDR lighting (not in the original): the 3D image keeps highlights above
    // white and the composition rolls them off, with a gently adapting exposure
    void set_hdr(bool on) { hdr_ = on; }
    // Rim light on the world's creatures, people and vehicles (R3D_ACTOR; not in the original)
    void set_rim_light(bool on) { rim_ = on; }
    // The spotlight (spec 7.1) drawn as a modern torch: shaded by the
    // surfaces, soft rim, glowing in the air (not in the original)
    void set_modern_torch(bool on) { modern_torch_ = on; }
    // A night sky behind a dim world the game leaves on a black backdrop:
    // the drawn skies' clouds, faintly moonlit on a deep blue (not in the original)
    void set_night_sky(bool on) { night_sky_ = on; }
    // A world seen from space that a game marks (R3DVertex::surface,
    // R3D_SURFACE_NIGHT_LIGHTS): its night side dark, with its lights
    void set_night_lights(bool on) { night_lights_ = on; }
    // The scenery fading into the dark ahead where a game says so (R3DScene::dark_far)
    void set_dark_ahead(bool on) { dark_ahead_ = on; }
    // The renderer's own space (stars, the Milky Way and nebulae) in place of
    // the star field a game names (R3DViewport::stars), turning with it
    void set_space_backdrop(bool on) { space_backdrop_ = on; }
    // Space as the films show it where a game's world is in space
    // (R3DViewport::space): grey hulls, the full glow of the dark, their grade
    void set_space_look(bool on) { space_look_ = on; }
    // What glows in a game's world (R3DScene::glows) lights what is near it
    void set_glow_light(bool on) { glow_light_ = on; }
    // The surfaces a game marks R3D_SURFACE_GLOSSY_BLACK(_HARD) shine, and
    // those it marks R3D_SURFACE_SAND have wind ripples and grain
    void set_glossy_black(bool on) { glossy_black_ = on; }
    void set_sand(bool on) { sand_ = on; }
    // Thin gaps between pieces of scenery filled from both sides (compose.frag)
    void set_fill_gaps(bool on) { fill_gaps_ = on; }
    // Shafts of sunlight streaming out between trees and silhouettes where
    // the sun is in or near the picture (not in the original); 0 = off, 1 = default
    void set_light_shafts(float strength) { rays_strength_ = strength; }
    // Rain where the game has its own (Material::Rain) or the weather asks
    // for it (not in the original): 0 = off, 1 = light, 2 = heavy
    void set_rain(int level) { rain_.set_level(level); }
    // Lightning where it rains or in a dark grey fog (not in the original):
    // flashes light up the fog now and then, so the trees stand out against it
    void set_lightning(bool on) { lightning_ = on; }
    // Weather over the game's light (r3d_weather.h); it changes over a few seconds
    void set_weather(const R3DWeather& w) { weather_target_ = w; }
    // For the weather's sound: how much of the renderer's own rain falls now
    // (0..1), and the lightning strikes begun so far, with the last one's id
    float own_rain() const { return std::min(rain_.amount(), weather_.rain * outdoor_); }
    int strikes() const { return strikes_; }
    int last_strike() const { return bolt_id_; }
    static constexpr int BOLT_SEGMENTS = 24;   // atmosphere.glsl: segments of a lightning channel

private:
    static constexpr int IN_FLIGHT = VkPresenter::MAX_IN_FLIGHT;
    using Buffer = nico::MappedBuffer;
    using Image = nico::RenderImage;

    // Host-visible, mapped. device_local: in memory the GPU reads at full speed
    // when it has some the host can write (never read back: write-combined)
    bool create_buffer(Buffer& b, size_t size, VkBufferUsageFlags usage, bool device_local = false);
    void destroy_buffer(Buffer& b);
    bool create_image(Image& img, uint32_t w, uint32_t h, VkFormat format, VkImageUsageFlags usage,
                      VkImageAspectFlags aspect, VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT);
    void destroy_image(Image& img);
    void transition(VkCommandBuffer cmd, Image& img, VkImageLayout to,
                    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT);
    bool create_pipelines(bool startup);
    void destroy_pipelines();
    VkSampleCountFlagBits msaa_level(int samples) const;   // the highest the GPU has, not above `samples`
    void apply_pending();   // set_msaa: pipelines and targets again, at the start of a picture
    // What a pipeline differs in; the rest (triangle list, no culling, reverse
    // Z, dynamic viewport and scissor) is the same for all
    struct PipelineDesc {
        VkShaderModule vs, fs;
        VkPipelineLayout layout;
        VkFormat color;                        // UNDEFINED = depth only (shadows)
        bool depth = false, depth_write = false;
        bool blend = false;                    // alpha blending (translucent surfaces)
        bool vertex_input = false;             // R3DVertex attributes (full-screen passes have none)
        VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
        bool motion = false;                   // second attachment: motion vectors (DLAA)
        bool glow = false;                     // third attachment: bloom source
        bool multiply = false;                 // colour *= output (ambient occlusion)
        bool additive = false;                 // colour += output (sky glow)
        float ease = 0;                        // > 0: colour moves this fraction towards the output
        bool depth_only = false;               // no colour writes
        bool stencil = false;                  // the depth image has a stencil (the 3D pass)
        bool once = false;                     // blended once at each pixel: only where the stencil
                                               // is still clear, and it is marked (the cars' patch, blob_)
        bool prepass = false;                  // r3d.frag's DEPTH_PREPASS: what decides the depth only
    };
    VkPipeline make_pipeline(const PipelineDesc& d);
    void bind_scene_image(VkImageView view, VkImageView alpha);
    void update_atmosphere(VkCommandBuffer cmd, const ScreenLayout& lay, uint32_t target_w, uint32_t target_h);
    bool back_layer_extended() const;
    bool ensure_targets(uint32_t w, uint32_t h, uint32_t up_w, uint32_t up_h);

    // record(), pass by pass. Frame: what they all need; ComposePush: the
    // push constants of compose.frag (both defined in r3d_renderer_internal.h)
    struct Frame;
    struct ComposePush;
    void record_uploads(Frame& f);
    struct ResidentDraw;
    ResidentDraw* resident_ = nullptr;
    void end_resident();
    bool record_resident(Frame& f, size_t nbacks);
    void record_shadows(const Frame& f);
    void record_world(const Frame& f);
    void record_world_depth(const Frame& f, const R3DViewport& w, bool msaa, bool ao_on);
    void record_dlaa(const Frame& f);
    void record_alpha(const Frame& f);
    ComposePush compose_push(const Frame& f) const;
    void place_sights(const ScreenLayout& lay, ComposePush& pc) const;
    static ComposePush reduced(const ComposePush& pc, const Image& to);
    void begin_quarter(VkCommandBuffer cmd, Image& to, VkAttachmentLoadOp load);
    void record_bloom(const Frame& f, const ComposePush& pc);
    float sky_glow_share() const;
    void record_light_shafts(const Frame& f, const ComposePush& pc, bool shafts);
    void record_diffusion(const Frame& f, const ComposePush& pc);
    void record_exposure(const Frame& f, const ComposePush& pc);
    void record_compose(const Frame& f, const ComposePush& pc, VkImageView target);
    std::shared_ptr<Frame> repeat_frame_;          // the last record()'s, for record_repeat()
    std::shared_ptr<ComposePush> repeat_push_;

    VkPresenter* vk_ = nullptr;
    VkDevice dev_ = VK_NULL_HANDLE;
    float supersample_ = 1.0f;
    VkSampleCountFlagBits samples_ = VK_SAMPLE_COUNT_1_BIT;
    int msaa_wanted_ = 1;   // init's / set_antialiasing's
    struct PendingAa {
        bool on = false;   // set_antialiasing not applied yet
        int msaa = 1, dlss = -1, model = 0;
    } pending_aa_;
    int dlss_mode_ = -1, dlss_model_ = 0;   // DLSS as it was started (start_dlaa); -1: MSAA
    // DLAA / DLSS started in that mode with that model (init's dlss_mode, dlss_model): false where it cannot
    bool start_dlaa(int mode, int model);
    float aniso_ = 0.0f;
    uint32_t texture_slots_ = 0;   // texture pack images the GPU can hold at once (init)
    const R3DScene* scene_ = nullptr;

    Image text_cells_;   // per 8x8 cell of the foreground: high-resolution text slot and colours
    Image sky_coords_;   // per back layer pixel: backdrop replacement picture and position (tilegen.h)
    // The drawn skies' clouds (sky_fields.frag) as a panorama of the pair of
    // sky layers that the composition shades and samples, in place of working
    // the clouds out for every pixel of the sky. Animated skies refresh a
    // strip per picture. Fixed clouds reuse the full panorama.
    static constexpr uint32_t SKY_FIELDS_W = 1024, SKY_FIELDS_H = 2048;   // 2 texels per layer pixel each way
    Image sky_fields_;
    VkSampler sky_sampler_ = VK_NULL_HANDLE;   // linear, wrapping around
    VkPipelineLayout sky_layout_ = VK_NULL_HANDLE;
    VkPipeline sky_fields_pipe_ = VK_NULL_HANDLE;
    SkyFieldsUpdate sky_update_;
    bool fixed_clouds_ = false;
    bool sky_drawn_ = false;            // some back layer pixel shows a drawn sky (set_sky_coords)
    void record_sky_fields(const Frame& f);
    Image texture_ram_, back_, front_, front_low_;
    bool alpha_history_valid_ = false;
    bool alpha_dlaa_ = false;
    bool lamp_turns_on_ = false;
    LampTurns lamp_turns_;   // (set_lamp_turns) the players' lamps, fed each game frame by update_atmosphere
    float bloom_strength_ = 0;
    float saturation_ = 1, gamma_ = 1;
    bool ao_hist_valid_ = false;      // the one to read holds the last image's
    int ao_hist_k_ = 0;               // the last written
    uint32_t ao_image_ = 0;           // the images' count (which rays of the spread each pixel traces, ao.frag)
    float ao_prev_w_ = 0, ao_prev_h_ = 0;   // the part drawn in the last image
    float ao_strength_ = 0;
    float sun_ = 0;
    float self_lit_ = 1;
    float hdr_knee_ = 0.9f, hdr_least_ = 1.0f;
    float sky_glow_ = 0.2f;
    float contrast_ = 0.22f;
    float shadow_depth_ = 1, shadow_range_ = 100, shadow_indoors_ = 120;
    float painted_shadow_ = 0, shadow_daylight_ = 0;   // set_painted_shadows
    float metre_ = 1;   // set_metre
    float ao_look_radius_ = 0, ao_look_low_ = 0, ao_look_high_ = 0, ao_look_traced_ = 1.3f;
    bool ao_look_actors_ = false;
    float ao_share_ = 0.01f, ao_most_ = 6.0f;
    bool ao_traced_cap_ = false, ao_with_world_ = true;
    float relief_ = 0, relief_reach_ = 120;
    int ao_rays_ = 20, sun_rays_ = 24;
    bool actors_solid_ = true;
    bool reflections_ = true;
    float sharpen_ = 0;
    bool fxaa_ = false;
    bool fxaa_without_dlss_ = false, fxaa_fallback_ = false;   // set_fxaa_without_dlss, and it happened
    nico::ShadowMapQuality shadow_quality_ = nico::ShadowMapQuality::High;
    bool create_shadow_map(Image& image);
    void bind_shadow_map();
    void apply_shadow_map(VkCommandBuffer cmd);
    Image shadow_map_;                 // depth seen from the sun
    float shadow_strength_ = 0;
    float shadow_matrix_[16] = {};     // view space -> shadow map, this frame
    float shadow_up_[3] = {}, shadow_height_ = 0;   // world up in view space, camera height above the ground
    bool shadow_frame_ = false;        // the shadow map is drawn this frame
    size_t backs_uploaded_ = 0;       // the world's back faces after the scene's vertices (shadowmap_backs)
    VkPipeline shadow_ = VK_NULL_HANDLE;
    R3DRayTracer rt_;
    int ray_tracing_ = 2;
    bool rt_frame_ = false;            // something is traced this frame (the structures are built)
    bool rt_ao_ = false;               // the ambient occlusion is traced this frame
    int gi_ = 1;                       // GLOBAL ILLUMINATION: 0 off, 1 on
    bool rt_gi_ = false;               // ... and traced this frame
    struct GiTune { float strength, rays, reach; };
    GiTune gi_tune() const;
    float gi_turn() const;
    const R3DViewport* rt_world_ = nullptr;   // the world viewport they are traced in
    uint32_t rt_generation_ = 0;       // R3DRayTracer::generation() the descriptors point to
    void record_ray_tracing(const Frame& f);
    // Light probes on the cars drawn in viewports of their own (CAR; car_probe.frag):
    // three slices along each of up to CAR_PROBE_CARS cars, one texel each in car_probe_
    // (r the sun, g the sky), blended from image to image. A car keeps its place among
    // them while it is there (its middle, from image to image), so its stored probes go on being its own
    static constexpr int CAR_PROBE_CARS = 4, CAR_PROBES = 3;   // (atmosphere.glsl)
    static constexpr float CAR_SLOT_REACH = 4.0f;   // how far a car's middle moves from one image to the next, at most
    struct CarSlot {
        float middle[3] = {};      // where it was then (view space): the same car is the nearest
        uint64_t frame = 0;        // the game frame it was last seen in
        float forward[3] = {};     // its length's direction then (view space): the front stays the front
        bool used = false;
    };
    CarSlot car_slots_[CAR_PROBE_CARS];
    bool car_probes_on_ = true, car_shadows_on_ = true;
    int car_probe_cars_ = 0;       // cars with probes this image (0: no probe pass)
    double car_probe_time_ = 0;    // when the previous image's probes were taken (seconds)
    uint32_t car_probe_images_ = 0;
    Image car_probe_;
    VkPipeline car_probe_pass_ = VK_NULL_HANDLE;
    void car_boxes(float* box, float* count, const float* up);
    void record_car_probes(const Frame& f);
    // Measurement (NICO_GPU_TIME): GPU time of each pass of the
    // frame, averaged over 300 frames and printed. Timestamps in this order
    enum GpuMark : uint32_t {
        GPU_START, GPU_UPLOADS, GPU_RT, GPU_SHADOWS, GPU_AO_FROM, GPU_AO_TO, GPU_WORLD, GPU_DLAA, GPU_BLOOM,
        GPU_DIFFUSION, GPU_EXPOSURE, GPU_COMPOSE, GPU_MARKS
    };
    nico::profile::RenderProfile profile_;
    struct GpuTimed {   // a picture's marks, read once it is done
        VkQueryPool marks = VK_NULL_HANDLE;
        bool pending = false;
        uint32_t w = 0, h = 0;   // the size it was drawn at
    };
    GpuTimed gpu_timed_[IN_FLIGHT];
    VkQueryPool gpu_times_ = VK_NULL_HANDLE;   // this picture's
    float timestamp_period_ = 1;
    double gpu_recent_[GPU_MARKS] = {};
    uint32_t recent_w_ = 0, recent_h_ = 0;   // ms of the pass that ends at each mark ([0]: the whole image), eased
    double gpu_sum_[GPU_MARKS] = {};   // ms of the pass that ends at each mark, summed
    int gpu_frames_ = 0;
    double gpu_worst_ms_ = 0;
    std::string gpu_worst_;
    std::mutex gpu_worst_mutex_;
    bool gpu_ao_marked_ = false;       // this frame's ambient occlusion has its two marks
    void gpu_time_mark(VkCommandBuffer cmd, uint32_t index);
    void gpu_time_report(int slot, bool last = false);
    bool dynamic_resolution() const;
    nico::DynamicResolution resolution_;
    VkDescriptorSet diff_sets_[2] = {};   // sources: diff_a_, diff_b_
    bool soft_particles_ = false;
    bool hdr_ = false;
    bool rim_ = false, modern_torch_ = false;
    bool night_sky_ = false;
    bool night_lights_ = false, dark_ahead_ = false, space_backdrop_ = false, space_look_ = false;
    bool glow_light_ = false, glossy_black_ = false, sand_ = false, fill_gaps_ = false;
    // The star field's axes of the game's frame before and now, eased between
    // them (R3DScene::star_axes)
    float star_prev_[9] = {}, star_now_[9] = {};
    bool star_valid_ = false;
    uint64_t star_serial_ = ~0ull;
    // The dark ahead (R3DScene::dark_far) as drawn: how much of it, eased in
    // and out, and its distance, eased towards the frame's
    float dark_amount_ = 0, dark_far_ = 0;
    bool back_black_ = false;   // the back layer is all black in the 4:3 area (set_layers)
    float night_level_ = 0;     // how much of the night sky shows, eased towards 0 or 1
    // Light shafts: the visible sky around the sun (the composition in mask
    // mode, into rays_a_), then smeared towards the sun (rays.frag, into
    // rays_b_). Quarter size
    VkDescriptorSet rays_set_ = VK_NULL_HANDLE;   // source: rays_a_
    VkPipeline rays_ = VK_NULL_HANDLE;
    float rays_strength_ = 0;
    float sun_uv_[2] = {}, sun_light_ = 0;   // the sky's sun in the 3D image this frame; 0: none to stream from
    // The weather (r3d_weather.h, r3d_rain.h, r3d_shelter.h)
    bool lightning_ = false;
    int bolt_id_ = -1, bolt_count_ = 0, bolt_main_ = 0;   // the lightning channel of the current strike
    int strikes_ = 0;                                     // strikes begun (strikes)
    float bolt_azimuth_ = 0;
    float bolt_seg_[BOLT_SEGMENTS * 4] = {};
    R3DRain rain_;
    R3DWeather weather_target_, weather_;   // asked for, and shown (eased towards it)
    float outdoor_ = 0;    // 0..1: how much the weather shows (daylight, a backdrop behind the world)
    R3DShelter shelter_;   // a roof over the camera
    void step_weather(const R3DScene& scene);
    // The weather's light and fog on a viewport of the world
    void weather_light(const R3DViewport& v, float& sun, float& ambient, float& fog_density, float fog_color[4]) const;
    std::vector<R3DVertex> rain_vertices_;   // this image's drops, after the scene's vertices (and the backs)
    Image exposure_;   // 1x1 R16F: average log brightness of the 3D image, eased from frame to frame
    VkPipeline compose_measure_ = VK_NULL_HANDLE;   // the composition in measure mode, blended into exposure_
    dlss::Dlaa dlaa_;
    nico::TemporalSampling sampling_;
    int dlss_preset_ = 0;
    float light_gain_ = 1.0f;   // the --light-gain multiplier
    bool motion_pass_ = false;   // pipelines and targets carry motion vectors (DLAA started)
    VkImageView composed_view_ = VK_NULL_HANDLE;   // 3D image the composition samples
    VkImageView composed_alpha_ = VK_NULL_HANDLE;  // ... and its alpha
    uint64_t scene_serial_ = 0;
    // What the CPU writes for a picture, kept apart from what the GPU may
    // still be reading for those before (VkPresenter::set_in_flight): written
    // while it is recorded, one for each in flight (slot()); before that, a ring
    nico::StagingRing<IN_FLIGHT + 1> texture_staging_, layer_staging_;
    Buffer vertices_[IN_FLIGHT];
    std::shared_ptr<nico::sun_history::History> history_;
    Buffer history_buffer_[IN_FLIGHT];
    bool history_cast_ = false;
    bool history_map_ = false, history_ray_ = false;
    R3DVertexUpload vertex_upload_[IN_FLIGHT];
    Buffer atmosphere_uniform_;   // atmosphere.glsl parameters, rewritten every frame
    float haze_strength_ = 0;
    float haze_most_ = 0.4f, haze_start_ = 0.1f, haze_reach_ = 0.5f, haze_sky_ = 0.3f, haze_backdrop_ = 0, haze_low_ = 0;
    float haze_color_[3] = {0.6f, 0.66f, 0.64f};   // horizon colour, eased from frame to frame
    std::vector<float> back_rows_ = std::vector<float>(384 * 4);   // per back layer row: colour sum, pixels
    float back_luma_ = 0;   // average brightness of the back layer (0..1, set_layers)
    // A HUD whose ends go to the sides of a widescreen window
    // (r3d_post.cpp, hud_to_corners; Sega Rally 2's race, its corners). The
    // 2D columns where the top left (the rows above hud_rows_[1]) and the
    // top right (those above hud_rows_[0]) part from the middle, and where
    // the bottom band (from row hud_rows_[2] down) splits into left / right
    // (0: no split there). All of them even (frame_scene.h, bands_to_splits)
    bool hud_over_picture_ = false;
    int hud_split_[3] = {0, 0, 0};       // top left, top right, bottom
    int hud_rows_[3] = {128, 200, 264};   // (the race's)
public:
    void set_hud_splits(const int* s, const int* rows) {
        std::copy(s, s + 3, hud_split_);
        std::copy(rows, rows + 3, hud_rows_);
    }
    // the race HUD's texts are up over a 2D picture that fills the screen (hud_between_screens)
    void set_hud_over_picture(bool on) { hud_over_picture_ = on; }
    bool hud_between_screens() const;
private:
    bool hud_to_corners() const;   // the race HUD is on screen and goes to the corners
    // The 2D layers as they go to the graphics card: the two layers, the
    // text's cells, the sky's coordinates and those coordinates' last two
    // rows, and what is under the front layer
    enum LayerPart : unsigned { PART_LAYERS = 1, PART_TEXT = 2, PART_SKY = 4, PART_SKY_MOTION = 8, PART_LOW = 16 };
    unsigned layers_dirty_ = 0;   // the parts written since the last picture
    bool front_low_shown_ = false;   // (set_front_low)
    bool front_low_once_ = false;
    float front_low_across_ = 0;
    uint8_t* layer_part(LayerPart part);
    nico::TextureRows texture_rows_;

    nico::TextureUploads uploads_;
    std::unordered_map<uint32_t, Image> overlay_images_;   // 2D replacement and backdrop pictures by slot
    std::unordered_map<uint32_t, Image> sight_images_;     // the players' own sight pictures
    bool sight_visible_[2] = {}, sight_picture_[2] = {};
    float sight_x_[2] = {}, sight_y_[2] = {};
    VkSampler nearest_ = VK_NULL_HANDLE, linear_ = VK_NULL_HANDLE, replace_sampler_ = VK_NULL_HANDLE,
              overlay_sampler_ = VK_NULL_HANDLE;
    float overlay_brightness_ = 0;
    VkDescriptorSetLayout r3d_set_layout_ = VK_NULL_HANDLE, compose_set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet r3d_set_ = VK_NULL_HANDLE, compose_set_ = VK_NULL_HANDLE;
    // The images a pass may itself be drawing into, in a second set of their
    // own (issue #158: an image bound for reading while it is drawn into, even
    // where the shader leaves it unread that time, is invalid usage that Intel's
    // driver may not survive). The passes that draw into one of them bind a set
    // with a 1x1 stand-in in its place (blank_color_, blank_depth_: always readable)
    Image blank_color_, blank_depth_;
    // 3D pass, set 1: 0 sun shadow map, 1 the opaque world's depth (soft particles).
    // r3d_aux_set_: both; r3d_aux_opaque_set_: the depth a stand-in (the 3D pass
    // before the depth is made readable); r3d_aux_shadow_set_: both stand-ins (shadow pass)
    VkDescriptorSetLayout r3d_aux_layout_ = VK_NULL_HANDLE;
    VkDescriptorSet r3d_aux_set_ = VK_NULL_HANDLE, r3d_aux_opaque_set_ = VK_NULL_HANDLE,
                    r3d_aux_shadow_set_ = VK_NULL_HANDLE;
    // (2: the cars' light probes, car_probe_; r3d_aux_probe_set_: the shadow map, the
    // others stand-ins, for the pass that takes the probes into car_probe_)
    VkDescriptorSet r3d_aux_probe_set_ = VK_NULL_HANDLE;
    // Composition, set 1: 0 bloom, 1 exposure, 2 diffusion, 3 tight bloom.
    // compose_fx_set_: all four; compose_fx_inner_set_: the bloom and diffusion
    // stand-ins (the sky glow into bloom_a_, the scene into diff_a_);
    // compose_fx_measure_set_: all stand-ins (the measure into exposure_)
    VkDescriptorSetLayout compose_fx_layout_ = VK_NULL_HANDLE;
    VkDescriptorSet compose_fx_set_ = VK_NULL_HANDLE, compose_fx_inner_set_ = VK_NULL_HANDLE,
                    compose_fx_measure_set_ = VK_NULL_HANDLE;
    void bind_compose_sets(VkCommandBuffer cmd, VkDescriptorSet fx);
    void bind_r3d_sets(VkCommandBuffer cmd, VkDescriptorSet aux, VkDescriptorSet rigid = VK_NULL_HANDLE);
    // The optional variants have no fixed vertex input. A frame switches as
    // a whole, so every pass uses the same vertex positions and thresholds.
    struct RigidPipelines {
        VkPipeline opaque{}, prepass{}, shaded{}, translucent{}, depth{}, blob{}, shadow{};
        bool ready = false;
    } rigid_;
    VkDescriptorSetLayout rigid_layout_{};
    VkPipelineLayout r3d_layout_ = VK_NULL_HANDLE, compose_layout_ = VK_NULL_HANDLE;
    VkPipeline opaque_ = VK_NULL_HANDLE, translucent_ = VK_NULL_HANDLE, blob_ = VK_NULL_HANDLE, compose_ = VK_NULL_HANDLE;
    VkPipeline trans_depth_ = VK_NULL_HANDLE;   // nearest translucent surface, depth only (spec 7.2)
    // The opaque surfaces' depth first, then their colour where it is the
    // nearest only (each pixel shaded once; r3d.frag's DEPTH_PREPASS)
    VkPipeline opaque_prepass_ = VK_NULL_HANDLE, opaque_shaded_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout bloom_set_layout_ = VK_NULL_HANDLE;
    VkDescriptorSet bloom_sets_[4] = {};   // sources: glow_, bloom_a_, bloom_b_, bloom_c_
    VkPipelineLayout bloom_layout_ = VK_NULL_HANDLE;
    VkPipeline bloom_ = VK_NULL_HANDLE;
    VkPipeline compose_glow_ = VK_NULL_HANDLE;   // the composition in glow mode: the sky's share of the bloom
    VkDescriptorSetLayout ao_set_layout_ = VK_NULL_HANDLE;
    VkDescriptorSet ao_set_ = VK_NULL_HANDLE;   // world depth + raw occlusion
    // Over time: world depth, raw occlusion, motion vectors, the history to
    // read (to write ao_hist_[k]); and world depth, ao_hist_[k] for ao_apply
    VkDescriptorSet ao_gather_sets_[2] = {}, ao_gathered_sets_[2] = {};
    VkPipeline ao_history_ = VK_NULL_HANDLE;
    VkPipelineLayout ao_layout_ = VK_NULL_HANDLE;
    VkPipeline ao_pass_ = VK_NULL_HANDLE, ao_apply_ = VK_NULL_HANDLE, ao_apply_glow_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout alpha_set_layout_ = VK_NULL_HANDLE;
    VkDescriptorSet alpha_set_ = VK_NULL_HANDLE;   // jittered alpha, motion vectors, history
    VkPipelineLayout alpha_layout_ = VK_NULL_HANDLE;
    VkPipeline alpha_taa_ = VK_NULL_HANDLE;
    VkFormat compose_format_ = VK_FORMAT_UNDEFINED;
    float max_aspect_ = 16.0f / 9.0f;
    float sides_reach_ = 16.0f / 9.0f;
    float area_[4] = {0, 0, 0, 0};   // set_area
    float px_aspect_ = 1.0f;
    bool smooth_2d_ = true;
    bool hud_edges_ = true, hud_band_ = true;
    float interp_ = 1.0f;
    // Where the world viewport's camera stood (world axes in view space, camera
    // position, direction of the sun) in the latest game frame and the one
    // before, for the atmosphere and the shadows between game frames
    struct WorldPose {
        float axes[9], camera[3], sun[3];
        bool valid = false;
    };
    WorldPose pose_now_, pose_prev_;
    uint64_t pose_serial_ = 0;
    bool pose_cut_ = false;   // the latest game frame cut to another shot
    void refresh_pose(const R3DViewport* w);   // pose_now_ and pose_prev_ for the scene given last
    WorldPose world_pose(const R3DViewport* w);
    // The back layers between game frames (set_back_shift, sky_motion.h)
    float back_shift_ = 0.0f, back_turn_ = 0.0f;
    bool back_shift_camera_ = false;
    SkyMotion sky_motion_;
    uint64_t sky_motion_serial_ = 0, sky_sun_serial_ = 0;   // (one more for each motion solved)
    void solve_sky_motion();
    void update_sky_motion();   // ... and its texels into the sky coordinates' last two rows
    // The sun drawn in the drawn skies goes with their clouds (step_sky_sun)
    bool sky_sun_carried_ = false;   // sky_sun_uv_ goes with the sky
    float sky_sun_uv_[2] = {};       // where the sky's sun is in the 3D image
    float sky_sun_rate_[2] = {};     // how far it moves there with the sky per game frame (between frames)
    void step_sky_sun(const WorldPose& pose, const float view[4], float view_w, float out[3]);
};
