// Sega Rally 2 as the viewer sees it: what its scene builder has that
// another game's has not, and the other way round. Each game the viewer is
// built for has a header of this name (viewer/games/<game>/); the viewer's
// own code only knows the names in `game`.
//
// This one and game_window.h are all of the viewer that is written for one
// game: the rest is compiled as it is against each game's renderer.
#pragma once
#include <cstdint>
#include <vector>

#include "r3d_dust.h"
#include "r3d_scene.h"

namespace game {

constexpr const char* NAME = "Sega Rally 2";
constexpr const char* ID = "sr2";                  // in file names
constexpr const char* EXE = "NicoViewer-SR2";
constexpr const char* REPO = "SegaRally2Native";   // its folder, where nothing says otherwise

// The one-sided polygons the builder's back-face test left out are kept
// (R3DScene::backs), so a model can be shown whole from any side
constexpr bool HAS_BACKS = true;
inline std::vector<R3DVertex>& backs(R3DScene& s) { return s.backs; }
inline const std::vector<R3DVertex>& backs(const R3DScene& s) { return s.backs; }
inline uint32_t back_first(const R3DViewport& v) { return v.back_first; }
inline uint32_t back_count(const R3DViewport& v) { return v.back_count; }
inline void clear_backs(R3DViewport& v) { v.back_first = v.back_count = 0; }
inline const uint32_t* instance_backs(const R3DInstance& in) { return in.back; }   // first, end in the viewport's list

// How much brighter than its colour the renderer draws a self-lit polygon
// (R3D_LUMINOUS without R3D_FIXED_SHADE): as it is, here
constexpr float LUMINOUS_GAIN = 1.0f;

// The builder as the viewer wants it: the frame as the arcade board drew it
inline void setup_builder(R3DSceneBuilder&) {
    r3d_set_sr2_dust(false);   // (the remade dust lives from frame to frame: the game's own is drawn)
}

// A viewport the common rule (view_follows) would leave where the game drew
// it: 1 if it is part of the world all the same, 2 if it only turns with the
// camera (something infinitely far away), 0 for the common rule
inline int follows(const R3DViewport&) { return 0; }

}   // namespace game
