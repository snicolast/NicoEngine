// A Nico Frame (frame/nico_frame.h) as the renderer takes it: its triangles
// as a scene (r3d_scene.h), its two pictures as the renderer's 2D layers.
// Nothing here needs a window or a graphics card: tests/render_test.cpp runs
// it by itself.
#pragma once
#include <cstdint>
#include <vector>

#include "nico_frame.h"
#include "r3d_scene.h"
#include "screen_2d.h"

namespace nico {

// `frame` as a scene: a viewport for each view, in their order, and every
// vertex where it is in the frame, so the views' ranges are the viewports'.
// The culled faces are not drawn: a tool that wants them shown puts them
// among the opaque ones (nico::to_show). A still picture: nothing is in
// between two frames
void frame_to_scene(const Frame& frame, R3DScene& out);

// The frame's bands (Frame::bands) as the renderer's shader takes them
// (compose.frag): the columns where three bands of rows it knows part, 0
// where one does not. Rows 0 to 127 part at splits[0] and splits[1], their
// left and right ends; rows 128 to 199 at splits[0] too; rows 264 to 383 at
// splits[2], into a left and a right half. false: the frame has no bands, or
// has them some other way, which the shader cannot do yet: nothing goes out
// to the sides then, the views neither (frame_to_scene)
bool bands_to_splits(const Frame& frame, int splits[3]);

// The picture behind the views as the renderer's back layer: BACK_W x
// SCREEN_H, the screen in its middle. A picture that is narrower goes on to
// both sides as the Model 3's tile layers do: they come round every 512
// pixels (its edge, where it has nothing for that either). Without a picture
// (or one of another height): all `empty`
void fit_behind(const Picture* picture, uint32_t empty, std::vector<uint32_t>& out);

// The picture over the views as the renderer's front layer: SCREEN_W x
// SCREEN_H, the middle of a wider one. Without a picture: nothing over them
void fit_over(const Picture* picture, std::vector<uint32_t>& out);

}   // namespace nico
