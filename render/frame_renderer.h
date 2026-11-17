// The engine's renderer: a Nico Frame (frame/nico_frame.h) drawn in a window.
//
// It is the Vulkan renderer of the Model 3 games (README.md here), which
// draws a scene of its own kind: a frame is turned into one (frame_scene.h),
// its pictures become the 2D layers and its texture memory goes to the
// graphics card as it is. The picture is the one the arcade board drew: the
// renderer's extra effects (shadows, haze, bloom, ray tracing) all need the
// game running from frame to frame, and are off.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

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
    // Pictures of a texture pack, kept in their slots (Material::replacement)
    void add_images(const std::vector<Image>& images) { r3d_.add_replacements(images); }
    uint32_t image_slots() const { return r3d_.texture_slots(); }   // how many it can keep

    // How wide the picture may get from now on (init's max_aspect)
    void set_max_aspect(float max_aspect) {
        max_aspect_ = max_aspect;
        r3d_.set_max_aspect(max_aspect);
    }
    // Where the picture is in a window of this size
    Layout layout(float win_w, float win_h) const;
    void record(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent) { r3d_.record(cmd, target, extent); }

private:
    R3DRenderer r3d_;
    R3DScene scene_;
    float max_aspect_ = 4.0f / 3.0f;
    // What the graphics card has now
    std::shared_ptr<const Picture> behind_, over_;
    std::shared_ptr<const Texels> texels_;
    bool layers_sent_ = false;
    std::vector<uint32_t> back_, front_, text_cells_, sky_coords_;
};

}   // namespace nico
