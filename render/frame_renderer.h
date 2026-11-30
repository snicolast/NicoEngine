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

    // The picture's quality, changed while it is drawn (from the next picture on):
    // MSAA's samples per pixel (1 off, 2, 4, 8: the most the card has, not above it),
    void set_msaa(int samples) { r3d_.set_msaa(samples); }
    // the texture filtering's anisotropic taps (0 no mipmaps, the board's own look; up to 16),
    void set_filtering(int taps) { r3d_.set_aniso(taps); }
    // and the 3D's size against the window's, each way (0.5 to 4)
    void set_render_scale(float scale) { r3d_.set_supersample(scale); }

private:
    R3DRenderer r3d_;
    R3DScene scene_;
    float max_aspect_ = 4.0f / 3.0f;
    Extras extras_;
    Look look_;
    // What the graphics card has now
    std::shared_ptr<const Picture> behind_, over_;
    std::shared_ptr<const Skies> skies_;
    uint32_t sky_pictures_[SKY_SLOTS] = {};   // the picture (Image::slot) the card has in each sky's slot; 0: none
    std::shared_ptr<const Texels> texels_;
    bool layers_sent_ = false;
    std::vector<uint32_t> back_, front_, text_cells_, sky_coords_, cells_;
    // The pictures a frame can place, by their number, and where the
    // graphics card has them
    std::unordered_map<uint32_t, Image> screen_;
    ScreenSlots slots_;
    std::vector<uint32_t> placed_;
    std::vector<std::pair<uint32_t, uint32_t>> fresh_;
    uint64_t letters_ = 0;   // the sheet of letters the graphics card has (a hash of it; 0: none)
};

}   // namespace nico
