// Where a game's own world numbers are in a frame's views (nico::View::game_space),
// for a game whose world viewport hangs from one node whose matrix is its
// camera (game_scene.h, CAMERA_ROOT): below it, the scenery and what the game
// places by itself have their matrices in the game's world numbers, those its
// tables have (Sega Rally 2: its course objects, 0x497CCC, the same numbers
// as their nodes'). The view's space of that world is then that node's
// matrix after the Real3D's turn to the builder's (docs/real3d_spec.md 4.2).
#pragma once
#include <cstdint>
#include <vector>

#include "nico_frame.h"
#include "r3d_scene.h"   // the game's this is compiled with
#include "r3d_state.h"

// The space below the first node of the viewport at `viewport` (its address
// in culling RAM): its origin and x, y, z axes in the view's space. false:
// that node has no matrix, or there is none
bool camera_root(const R3DFrameState& state, uint32_t viewport, float origin[3], float axes[9]);

// The nodes right below that first node (its child, a node or a list of
// them, and each one's siblings): what the game hangs in its world, the
// scenery and the objects it places by itself. Empty where camera_root is false
std::vector<uint32_t> below_camera_root(const R3DFrameState& state, uint32_t viewport);

// Each view of `out` in the world's space (World, WithWorld; made from
// `scene`, built from `state`) given its game space, for a game whose camera
// is its world's root (else nothing)
void frame_game_space(const R3DFrameState& state, const R3DScene& scene, nico::Frame& out);
