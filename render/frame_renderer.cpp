#include "frame_renderer.h"

#include "frame_scene.h"
#include "screen_2d.h"

namespace nico {

namespace {
constexpr uint32_t NOTHING_BEHIND = 0xFF23272Du;   // where a frame has no picture behind its views (opaque)
constexpr uint32_t TEXTURE_SIDE = 2048;            // the texture memory the shaders read: the Model 3's
}

bool Renderer::init(VkPresenter& presenter, int msaa, float max_aspect) {
    if (!r3d_.init(presenter, 1.0f, msaa, 8)) return false;
    max_aspect_ = max_aspect;
    r3d_.set_max_aspect(max_aspect);
    r3d_.set_pixel_aspect(1.0f);
    r3d_.set_smooth_2d(true);
    // (the ends of a frame's bands go out to the sides: show)
    r3d_.set_hud_edges(true);
    r3d_.set_hud_band(false);
    r3d_.set_distance_haze(0);
    r3d_.set_bloom(0);
    r3d_.set_picture(1, 1);
    r3d_.set_ambient_occlusion(0);
    r3d_.set_sun(false);
    r3d_.set_shadows(0);
    r3d_.set_ray_tracing(0);
    r3d_.set_soft_particles(false);
    r3d_.set_hdr(false);
    r3d_.set_reflections(false);
    r3d_.set_global_illumination(0);
    r3d_.set_sharpen(0);
    r3d_.set_interpolation(1.0f);
    r3d_.set_back_shift(0.0f);
    // (the high-resolution text and the sky pictures of a pack: none)
    text_cells_.assign(size_t(TEXT_ROW_TEXELS) * TEXT_ROWS, 0u);
    sky_coords_.assign(size_t(SKY_COORDS_W) * SKY_COORDS_H, 0u);
    return true;
}

void Renderer::shutdown() { r3d_.shutdown(); }

void Renderer::show(const Frame& frame) {
    frame_to_scene(frame, scene_);
    r3d_.set_scene(&scene_);
    int splits[3];
    r3d_.set_hud_band(bands_to_splits(frame, splits));
    r3d_.set_sr2_hud_splits(splits);
    if (frame.texels != texels_) {
        texels_ = frame.texels;
        if (texels_ && texels_->w == TEXTURE_SIDE && texels_->h == TEXTURE_SIDE &&
            texels_->data.size() == size_t(TEXTURE_SIDE) * TEXTURE_SIDE)
            r3d_.upload_texture_rows(texels_->data, 0, int(TEXTURE_SIDE));
    }
    if (!layers_sent_ || frame.behind != behind_ || frame.over != over_) {
        behind_ = frame.behind, over_ = frame.over;
        fit_behind(behind_.get(), NOTHING_BEHIND, back_);
        fit_over(over_.get(), front_);
        r3d_.set_text_cells(text_cells_.data());
        r3d_.set_sky_coords(sky_coords_.data());
        r3d_.set_layers(back_.data(), front_.data());
        layers_sent_ = true;
    }
}

Layout Renderer::layout(float win_w, float win_h) const {
    ScreenLayout s = compute_layout(win_w, win_h, max_aspect_, 1.0f);
    return {s.view_w, s.scale, s.px_aspect, s.ox, s.oy, s.game_x0, s.hud_x};
}

}   // namespace nico
