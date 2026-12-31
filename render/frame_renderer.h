// The engine's renderer: a Nico Frame (frame/nico_frame.h) drawn in a window.
//
// It is the Vulkan renderer of the Model 3 games (README.md here), which
// draws a scene of its own kind: a frame is turned into one (frame_scene.h),
// its pictures become the 2D layers, with the letters and the pictures a
// pack draws sharp in their place, and its texture memory goes to the
// graphics card as it is. The picture is the one the arcade board drew
// until the renderer's extras are asked for (extras.h: the sun's shadows,
// haze, bloom, light traced through the world), each by itself.
#pragma once
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include "extras.h"
#include "frame_scene.h"
#include "free_view.h"
#include "nico_frame.h"
#include "r3d_renderer.h"

namespace nico {

class Renderer {
public:
    // msaa: samples per pixel (1, 2, 4 or 8). max_aspect: how wide the
    // picture may get in a wide window (16 / 9), over the game's own 4:3
    bool init(VkPresenter& presenter, int msaa, float max_aspect);
    void shutdown();

    // The frame that is drawn from now on. Its pictures and its texture
    // memory are sent again only when they are others than the last frame's
    void show(const Frame& frame);
    // Original player camera only. False asks the viewer to take its usual path.
    bool show_game(const Frame& base, const Options& options, const Layout& layout);
    // Pictures of a pack, kept for the frames that name them: the textures
    // in their slots (Material::replacement), the sheet of letters, and the
    // pictures placed on the screen, of which the graphics card has the ones
    // in use (ScreenSlots)
    void add_images(std::vector<Image>&& images);
    uint32_t image_slots() const { return r3d_.texture_slots(); }   // how many textures it can keep

    // What is added to the frames that the game did not draw, from now on:
    // none of it after init. The patches a game draws in the place of a
    // shadow go, or come back, with the next frame shown
    // As a player has them, as strong as the game has them calibrated
    void set_extras(const Extras& extras, const Look& look = {});
    const Extras& extras() const { return extras_; }
    const Look& look() const { return look_; }
    // Whether the graphics card can trace rays (what of the extras needs it
    // does nothing where it cannot)
    bool ray_queries() const { return r3d_.ray_tracing_available(); }
    const R3DRenderer& inspection() const { return r3d_; }
    void mute_instances(const std::vector<uint64_t>& hidden) { scene_.muted_instances = hidden; }

    // How wide the picture may get from now on (init's max_aspect)
    void set_max_aspect(float max_aspect) {
        max_aspect_ = max_aspect;
        r3d_.set_max_aspect(max_aspect);
    }
    // The part of the window the picture goes in, in its pixels (0 wide: all of it)
    void set_area(float x, float y, float w, float h) { r3d_.set_area(x, y, w, h); }
    // Where the picture is in a window of this size (in a part of it this
    // size: then the part's corner is to be added to ox, oy)
    Layout layout(float win_w, float win_h) const;
    void record(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent) { r3d_.record(cmd, target, extent); }
    // The picture before composed again, nothing else drawn (a refresh between two pictures drawn: Max FPS)
    void record_repeat(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent) { r3d_.record_repeat(cmd, target, extent); }
    std::string recent_gpu() { return r3d_.recent_gpu(); }   // the last images' time on the GPU, pass by pass

    // Motion Smooth: how far the picture is drawn from the frame before
    // towards the frame shown, by how far each vertex went between them
    // (Vertex::moved): 0 where it was in the frame before, 1 the frame as it
    // is (as after init). For pictures between a game's frames
    // Move a paired sky with the 3D, relative to whichever end of the
    // step its tiles represent (Frame::behind_moves).
    void set_between(float t) {
        t = t < 0 ? 0 : (t > 1 ? 1 : t);
        r3d_.set_interpolation(t);
        r3d_.set_back_shift(Frame::back_shift(behind_moves_, t), behind_moves_ != 0);
    }

    // The picture's quality, changed while it is drawn (from the next picture on):
    void set_shadow_map_quality(ShadowMapQuality quality) { r3d_.set_shadow_map_quality(quality); }
    ShadowMapQuality shadow_map_quality() const { return r3d_.shadow_map_quality(); }
    // MSAA's samples per pixel (1 off, 2, 4, 8: the most the card has, not above it),
    void set_msaa(int samples) { r3d_.set_msaa(samples); }
    // or NVIDIA's DLAA / DLSS instead (R3DRenderer::set_antialiasing: dlss -1
    // MSAA, 0 DLAA, 1 to 4 DLSS Quality to Ultra Performance; dlss_model
    // 0 auto, 1 K, 2 M, 3 L). Where it cannot start, MSAA: dlss_active() says
    // which once antialiasing_pending() is false,
    void set_antialiasing(int msaa, int dlss, int dlss_model) { r3d_.set_antialiasing(msaa, dlss, dlss_model); }
    bool antialiasing_pending() const { return r3d_.antialiasing_pending(); }
    bool dlss_active() const { return r3d_.dlaa_active(); }
    // With DLAA or DLSS: the graphics card's time a picture should stay
    // within (ms; 0: none). Where one takes nearly all of it the 3D is drawn
    // a little smaller for a while and DLSS brings it to the full size
    // (dynamic resolution); drawn_share: how much of it each way, 1 all
    void set_gpu_budget(float ms) { r3d_.set_gpu_budget(ms); }
    float drawn_share() const { return r3d_.drawn_share(); }
    // The weather a game asks for (NicoWeather), shown where the Effects
    // page's Weather is the game's own (0); and what of it is heard
    void set_game_weather(int weather);
    float own_rain() const { return r3d_.own_rain(); }
    int strikes() const { return r3d_.strikes(); }
    int last_strike() const { return r3d_.last_strike(); }
    // the texture filtering's anisotropic taps (0 no mipmaps, the board's own look; up to 16),
    void set_filtering(int taps) { r3d_.set_aniso(taps); }
    // and the 3D's size against the window's, each way (0.5 to 4)
    void set_render_scale(float scale) { r3d_.set_supersample(scale); }

private:
    R3DRenderer r3d_;
    R3DScene scene_;
    void submit_scene(const Frame& frame);
    bool play_failed_ = false;
    uint64_t play_checked_ = 0;
    float max_aspect_ = 4.0f / 3.0f;
    Extras extras_;
    Look look_;
    int game_weather_ = -1;   // set_game_weather
    // What the graphics card has now
    std::shared_ptr<const Picture> behind_, over_;
    std::shared_ptr<const Skies> skies_;
    std::shared_ptr<const Scroll> scroll_;   // the last fed to the renderer (show)
    float behind_moves_ = 0;                 // the frame shown's (set_between)
    uint32_t sky_pictures_[SKY_SLOTS] = {};   // the picture (Image::slot) the card has in each sky's slot; 0: none
    std::shared_ptr<const Texels> texels_;
    bool layers_sent_ = false;
    uint64_t layers_number_ = 0;   // the frame (Frame::number) the 2D layers were last sent for
    std::shared_ptr<const Picture> over_lower_;   // the one under front_ on the card; nullptr: none (Frame::over_lower)
    std::vector<uint32_t> back_, front_, front_low_, text_cells_, sky_coords_, cells_;
    // The pictures a frame can place, by their number, and where the
    // graphics card has them
    std::unordered_map<uint32_t, Image> screen_;
    ScreenSlots slots_;
    std::vector<uint32_t> placed_;
    std::vector<std::pair<uint32_t, uint32_t>> fresh_;
    uint64_t letters_ = 0;   // the sheet of letters the graphics card has (a hash of it; 0: none)
};

}   // namespace nico
