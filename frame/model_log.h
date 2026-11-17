// Where a frame's models are, as text: a line a model, for looking at what
// a game does from frame to frame with something else than the eye (which
// way a driver's head is turned in each of the forty frames after a cut).
// The frame as its adapter made it: the numbers are the game's own.
//
//   F 4965
//   V 1 world 1 0 0 0 1 0 0 0 1
//   M 1 0x7138C1 0x0000002A 51 -0.33 1.02 -6.5 1 0 0 0 1 0 0 0 1
//
// F: the frame's number (Frame::number). V: a view with a model that
// follows, its index in the frame, what it is to a camera that moves (world,
// with-world, backdrop, overlay) and the world's x, up and z axes as the
// adapter knows them (View::world_axes). M: a model, its view, what it is
// (Model::id), which copy (Model::key: on the Model 3 not the same from one
// frame to the next), how many polygons, where it is (Model::origin) and its
// x, y and z axes (Model::axes). Places and axes are in the space of the
// game's camera in that frame: where one model is from another, along the
// other's axes, is what means something.
//
// Like the rest of this directory it knows no game.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "nico_frame.h"

namespace nico {

// The lines that tell what the others are, for the top of a file ("#" lines)
std::string model_log_head();
// A frame's lines. `ids`: only the models that are one of these (Model::id);
// none: every model of the frame
std::string model_log(const Frame& frame, const std::vector<uint32_t>& ids);

// "0x7138C1,0x632436" (or in decimal) as ids. false: something in it is not a number
bool model_log_ids(const std::string& text, std::vector<uint32_t>& ids);

}   // namespace nico
