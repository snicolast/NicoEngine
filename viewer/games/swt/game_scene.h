// Star Wars Trilogy as the viewer sees it: what its scene builder has that
// another game's has not, and the other way round (see games/sr2/game_scene.h
// for what each name is).
#pragma once
#include <cstdint>
#include <vector>

#include "r3d_explosions.h"
#include "r3d_scene.h"

namespace game {

constexpr const char* NAME = "Star Wars Trilogy";
constexpr const char* ID = "swt";
constexpr const char* EXE = "NicoViewer-SWT";
constexpr const char* REPO = "StarWarsTrilogyNative";

// This game's builder does not keep the polygons its back-face test leaves
// out: a model is shown as the game's camera saw it, open at the back
constexpr bool HAS_BACKS = false;
inline std::vector<R3DVertex>& backs(R3DScene&) {
    static std::vector<R3DVertex> none;
    return none;
}
inline const std::vector<R3DVertex>& backs(const R3DScene&) {
    static const std::vector<R3DVertex> none;
    return none;
}
inline uint32_t back_first(const R3DViewport&) { return 0; }
inline uint32_t back_count(const R3DViewport&) { return 0; }
inline void clear_backs(R3DViewport&) {}
inline const uint32_t* instance_backs(const R3DInstance&) {
    static const uint32_t none[2] = {0, 0};
    return none;
}

// This game's renderer draws a self-lit polygon half as bright again
// (r3d.frag: lasers, engines), so the viewer's own colours are given darker
// by as much: the selected model's tint burned out to plain yellow, the same
// as its outline
constexpr float LUMINOUS_GAIN = 1.5f;

// The builder as the viewer wants it: the frame as the arcade board drew it
inline void setup_builder(R3DSceneBuilder& b) {
    b.set_hud_edges(false);
    // The game draws one world through several viewports (the planets in one,
    // the fighters in another): the builder says which ones (shares_world),
    // and which one is the star field
    b.set_share_world(true);
    b.set_procedural_sky(false);
    r3d_set_swt_explosions(false);   // (the remade explosions live from frame to frame: the game's own are drawn)
}

// The viewports drawn with the world's camera are part of the world; the
// star field is infinitely far away, so it turns with the camera and stays
// around it
inline int follows(const R3DViewport& v) {
    if (v.stars) return 2;
    if (v.shares_world) return 1;
    return 0;
}

}   // namespace game
