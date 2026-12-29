// A Nico Frame (frame/nico_frame.h) as the renderer takes it: its triangles
// as a scene (r3d_scene.h), its two pictures as the renderer's 2D layers,
// its letters and placed pictures as the cells the shader reads.
// Nothing here needs a window or a graphics card: tests/render_test.cpp runs
// it by itself.
#pragma once
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "nico_frame.h"
#include "r3d_scene.h"
#include "screen_2d.h"
#include "source.h"

namespace nico {

// `frame` as a scene: a viewport for each view, in their order, and every
// vertex where it is in the frame, so the views' ranges are the viewports'.
// The culled faces are not drawn: a tool that wants them shown puts them
// among the opaque ones (nico::to_show). Those of a view that is a vehicle's
// alone (Material::Bodywork) are given beside the scene (R3DScene::backs),
// for the rays the renderer traces: its body is closed to them. So are the
// world view's, for the world's shadows (the far side of a hill casts one).
// drawn_shadows false: the patches a game draws in the place of a shadow
// (Material::DrawnShadow) are in the scene with nothing of them to see, for a
// renderer that casts those shadows itself. In a frame whose people and ships
// cast beside the world (R3DViewport::casts) they are marked instead
// (R3D_SURFACE_DRAWN_SHADOW), and the renderer leaves them out where it has
// the sun's shadows, traced or not.
// So they are in every frame of a game that has no sun in some of its places
// (some_without_sun, Look::shadow_daylight): only the renderer knows in which.
// A still picture: nothing is in between two frames
void frame_to_scene(const Frame& frame, R3DScene& out, bool drawn_shadows = true, bool some_without_sun = false);

// Normal play with the original camera, with or without resident meshes.
// Returns false before touching out if the frame needs the general viewer path.
struct Options;
bool play_to_scene(const Frame& base, const Options& options, R3DScene& out, bool drawn_shadows, bool some_without_sun);
bool same_play_geometry(const R3DScene& a, const R3DScene& b);

// The sun of a game that holds it to the camera (Look::sun_held) put where
// it stands in the world (on), or back as the game gives it: the world's
// views, and those with its camera, whose light is that one. The sun's
// shadows need one that stays: turning with the camera they would sweep the
// ground. What casts beside the world (R3DViewport::casts) goes under the
// world's. Whether a light changed
bool stand_sun(R3DScene& scene, const Look& look, bool on);

// The frame's bands (Frame::bands) as the renderer's shader takes them
// (compose.frag): three bands of rows, and the columns where each parts, 0
// where one does not. The rows from the top down to rows[0] part at
// splits[0] and splits[1], their left and right ends; those from there down
// to rows[1] at splits[0] too, their left end alone; those from rows[2] to
// the bottom at splits[2], into a left and a right half. (Sega Rally 2's
// race: rows 128, 200 and 264. The Lost World's scores: 32, 32, and no bottom
// band, rows[2] the screen's height.) false: the frame has no bands, or
// has them some other way, which the shader cannot do yet: nothing goes out
// to the sides then, the views neither (frame_to_scene)
bool bands_to_splits(const Frame& frame, int splits[3], int rows[3]);
// The frame's bands as they are, for those the three bands above cannot be
// (R3DScene::hud_bands, compose.frag): R3DScene::MAX_HUD_BANDS at most, each
// in the screen and with its ends in order. false: none, or one that is not
bool hud_bands(const Frame& frame, std::vector<R3DScene::HudBand>& out);

// The picture behind the views as the renderer's back layer: BACK_W x
// SCREEN_H, the screen in its middle. A picture that is narrower goes on to
// both sides as the Model 3's tile layers do: they come round every 512
// pixels (its edge, where it has nothing for that either). Without a picture
// (or one of another height): all `empty`
void fit_behind(const Picture* picture, uint32_t empty, std::vector<uint32_t>& out);

// The frame's drawn skies (Frame::skies) as the renderer's sky coordinates
// (compose.frag: sky_layer), SKY_COORDS_W x SKY_COORDS_H: for each pixel of
// the back layer the point of the sky it shows, and in the row after the
// screen's the fades and each sky's colours. The k-th sky's own picture is
// looked for in slot SKY_FIRST_SLOT + k: has_picture(k) says whether the
// card has it there (the trees along the horizon are read from it; a sky
// that is a pack's picture, DrawnSky::picture, shows only then). Skies
// narrower than the back layer go on to both sides as the picture behind
// does (fit_behind). Without skies, or with more of them than there are
// slots, or of another height: all 0, and the back layer shows as it is
void fit_skies(const Skies* skies, const std::function<bool(int)>& has_picture, std::vector<uint32_t>& out);

// The picture over the views as the renderer's front layer: SCREEN_W x
// SCREEN_H, the middle of a wider one. Without a picture: nothing over them
void fit_over(const Picture* picture, std::vector<uint32_t>& out);

// Which of the renderer's picture slots (1 to `slots`) each screen picture a
// frame places is in. There are fewer slots than a pack has pictures: one
// that is placed takes a free slot, or the slot of the picture that has gone
// unplaced the longest
class ScreenSlots {
public:
    explicit ScreenSlots(uint32_t slots = PLACED_SLOTS) : owner_(size_t(slots) + 1, 0u), used_(size_t(slots) + 1, 0u) {}
    // The pictures a frame places (Placed::image, any number of times each).
    // `fresh`: those that are in a slot from now on, picture and slot: what
    // has to be sent to the graphics card. A frame that places more
    // pictures than there are slots goes without the last ones
    void place(const std::vector<uint32_t>& images, std::vector<std::pair<uint32_t, uint32_t>>& fresh);
    // The slot a picture is in (0: none)
    uint32_t slot_of(uint32_t image) const;
    // A picture is another from now on: it is sent again when next placed
    void forget(uint32_t image);

private:
    std::vector<uint32_t> owner_;   // the picture in each slot (0: none); slot 0 is not one
    std::vector<uint64_t> used_;    // the last call of place() that placed it
    uint64_t now_ = 0;
};

// The frame's letters and placed pictures as the renderer's shader takes
// them (screen_2d.h: TEXT_ROWS rows of TEXT_ROW_TEXELS). slot_of: the slot
// each placed picture's image is in (0: not drawn). What the shader cannot
// do is left out: a letter that is not on a cell of the screen's 8 x 8 grid
// (a second one in a cell too), a picture whose rectangle is not on it, the
// pictures after the 123rd, and one drawn in some cells only where a letter
// is (the letter is)
void sharp_to_cells(const Frame& frame, const std::function<uint32_t(uint32_t)>& slot_of, std::vector<uint32_t>& cells);

}   // namespace nico
