// Star Wars Trilogy's renderer and texture packs as the viewer drives them
// (see game_scene.h). Needs Vulkan and Windows: not for the tests
#pragma once
#include <string>

#include "r3d_renderer.h"
#include "texture_pack.h"

#include "free_view.h"

namespace game {

// Where the 3D view is in a window of this size (this game's pixels are square)
inline nico::Layout layout(float win_w, float win_h, float max_aspect) {
    ScreenLayout s = compute_layout(win_w, win_h, max_aspect);
    return {s.view_w, s.scale, 1.0f, s.ox, s.oy, s.game_x0};
}

// The picture as the arcade board drew it: none of the game's extra effects,
// which follow the game's camera from frame to frame
inline void setup_renderer(R3DRenderer& r, float max_aspect) {
    r.set_max_aspect(max_aspect);
    r.set_smooth_2d(true);
    // (set_swt_hud: this game rather than the one its renderer came from; with
    // the two below off the HUD's 3D parts stay where the game drew them)
    r.set_swt_hud(true);
    r.set_hud_edges(false);
    r.set_hud_band(false);
    r.set_distance_haze(0);
    r.set_bloom(0);
    r.set_picture(1, 1);
    r.set_ambient_occlusion(0);
    r.set_sun(false);
    r.set_night_sky(false);
    r.set_shadows(0);
    r.set_ray_tracing(0);
    r.set_light_shafts(0);
    r.set_soft_particles(false);
    r.set_hdr(false);
    r.set_relief(false);
    r.set_sharpen(0);
    r.set_interpolation(1.0f);
    r.set_back_shift(0.0f);
}

inline void setup_pack(TexturePack& pack, const std::string& dir, const R3DRenderer& r) {
    pack.init(dir, "");
    pack.set_slot_limit(r.replacement_slots());
}

}   // namespace game
