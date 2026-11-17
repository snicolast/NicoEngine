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

#include "view_backs.h"

namespace game {

constexpr const char* NAME = "Sega Rally 2";
constexpr const char* ID = "sr2";                  // in file names
constexpr const char* EXE = "NicoViewer-SR2";
constexpr const char* REPO = "SegaRally2Native";   // its folder, where nothing says otherwise

// The one-sided polygons the builder's back-face test left out are kept by
// the builder itself (R3DScene::backs): the viewer takes them from there
// (view_backs.h; `out` comes with its lists already as long as the scene's)
constexpr bool KEEPS_BACKS = true;
inline void kept_backs(const R3DScene& s, const std::vector<std::vector<R3DInstance>>& instances, ViewBacks& out) {
    out.vertices = s.backs;
    for (size_t i = 0; i < s.viewports.size(); i++) out.viewports[i] = {s.viewports[i].back_first, s.viewports[i].back_count};
    for (size_t k = 0; k < instances.size(); k++)
        for (size_t n = 0; n < instances[k].size(); n++) out.models[k][n] = {instances[k][n].back[0], instances[k][n].back[1]};
}
// A scene handed to the renderer has none of its own
inline void clear_backs(R3DScene& s) {
    s.backs.clear();
    for (R3DViewport& v : s.viewports) v.back_first = v.back_count = 0;
}

// How much brighter than its colour the renderer draws a self-lit polygon
// (R3D_LUMINOUS without R3D_FIXED_SHADE): as it is, here
constexpr float LUMINOUS_GAIN = 1.0f;

// The builder as the viewer wants it: the frame as the arcade board drew it
inline void setup_builder(R3DSceneBuilder&) {
    r3d_set_sr2_dust(false);   // (the remade dust lives from frame to frame: the game's own is drawn)
}

// A viewport the common rule (real3d_to_frame) would leave where the game drew
// it: 1 if it is part of the world all the same, 2 if it only turns with the
// camera (something infinitely far away), 0 for the common rule
inline int follows(const R3DViewport&) { return 0; }

}   // namespace game
