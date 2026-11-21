// The scene graph of a frame's Real3D memory (docs/real3d_spec.md 2 to 4 of
// the games), as text: for whoever finds out how a game lays out its world,
// with something else than the eye. Every viewport's words, then each
// culling node under it once, as deep as it is, with its words, its own
// matrix and where it puts what is below it (in the view's space, as the
// scene builder has it: x right, y up, the camera looking down -z), and the
// models it draws. Nothing is culled and nothing is left out by distance:
// every child of a level-of-detail table, every model of a list. A node the
// game turned off (word 0, bits 8 and 9) is named and not gone into.
//
//   VP 0x800000 w 00000000 00800100 ...     (its words 0 to 0x25)
//   N 3 0x805010 0x805000 w 0000000A ... own T 1 2 3 at 4.5 -1 -20 axes ...
//   D 3 0x805010 model 0x01A2B3C at 4.5 -1 -20 axes 1 0 0 0 1 0 0 0 1
//
// N: a node, how deep (the viewport's first one is 1), its address, the
// node it was reached from (0: a viewport's), its ten words, its own
// transform (T: a translation, M: a matrix's twelve numbers as the memory
// has them, -: none) and where its space is then: its origin and its x, y
// and z axes in the view's space. D: a model drawn there (the address of
// its polygons, as Model::id), with that place.
#pragma once
#include <string>

#include "r3d_state.h"   // the game's this is compiled with

// The text, at most `most` nodes (a loop in a memory not set up yet ends)
std::string scene_report(const R3DFrameState& state, size_t most = 60000);
