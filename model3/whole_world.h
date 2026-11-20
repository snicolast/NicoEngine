// The whole of what a frame's Real3D memory holds, and not only what the game
// draws from where its camera is: every node of the scene graph (spec 3)
// told not to cull (word 1, bit 1), so the builder goes down to every model
// at any distance, at its nearest level of detail. A course whose scenery is
// all in culling RAM comes out whole, to be looked at from anywhere; what the
// game writes there only near its camera (a course's objects) does not.
//
// `discarded`: the nodes the game turned off (word 0, bits 8 and 9) are
// turned back on too, with what is below them: what the game keeps in
// memory and does not draw (unused parts of a course).
#pragma once
#include <cstddef>
#include <memory>

#include "r3d_state.h"   // the game's this is compiled with

struct WholeWorld {
    size_t nodes = 0;       // culling nodes reached
    size_t models = 0;      // model pointers reached (a model's copies each)
    size_t discarded = 0;   // nodes the game had turned off (turned on with `discarded`)
};

// The frame's memory so changed (its pages shared but for those written),
// and what was reached in `stats`
std::shared_ptr<const R3DFrameState> whole_world(const std::shared_ptr<const R3DFrameState>& state, bool discarded, WholeWorld* stats = nullptr);
