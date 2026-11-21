// Star Wars Trilogy as the Model 3 adapter sees it: what its scene builder
// has that another game's has not, and the other way round (see
// games/sr2/game_scene.h for what each name is).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "nico_frame.h"
#include "r3d_explosions.h"
#include "r3d_scene.h"
#include "sky_pack.h"
#include "r3d_screen.h"
#include "texture_pack.h"

#include "view_backs.h"

namespace game {

constexpr const char* NAME = "Star Wars Trilogy";
constexpr const char* ID = "swt";
constexpr const char* REPO = "StarWarsTrilogyNative";
constexpr const char* EXE = "StarWarsTrilogy.exe";

// This game's builder does not keep the polygons its back-face test leaves
// out: the adapter finds them itself, with a second build of the frame
// (view_backs.h)
constexpr bool KEEPS_BACKS = false;

// Whether its world viewport hangs from a node whose matrix is the camera
// (model3/game_space.h): not known
constexpr bool CAMERA_ROOT = false;
inline void kept_backs(const R3DScene&, const std::vector<std::vector<R3DInstance>>&, ViewBacks&) {}

// What the builder marks that not every game has: what no shadow falls on.
// What only this game has is its own renderer's to draw (the Death Star's
// surface, the sand, Vader): the engine's has no such thing yet
inline uint32_t traits(uint32_t flags) { return (flags & R3D_NO_SHADOW) ? uint32_t(nico::Material::NoShadow) : 0u; }

// The builder as the adapter wants it: the frame as the arcade board drew it
inline void setup_builder(R3DSceneBuilder& b) {
    b.set_hud_edges(false);
    // The game draws one world through several viewports (the planets in one,
    // the fighters in another): the builder says which ones (shares_world),
    // and which one is the star field
    b.set_share_world(true);
    b.set_procedural_sky(false);
    r3d_set_swt_explosions(false);   // (the remade explosions live from frame to frame: the game's own are drawn)
    // A frame by itself: nothing is known of what the game was at. The game
    // that runs says it before each of its frames (live_game.h)
    r3d_set_swt_duel(false);
    r3d_set_swt_stage(-1);
}

// The side of a picture wider than the game's that a vertex goes out with,
// in a viewport that takes the whole screen: -1 the left, 1 the right, 0 it
// stays where it is. None does (the builder marks the HUD's 3D for it, and
// set_hud_edges is off: nothing of this game's screen goes out yet)
inline int side(const R3DVertex&) { return 0; }

// The viewports drawn with the world's camera are part of the world; the
// star field is infinitely far away, so it turns with the camera and stays
// around it
inline int follows(const R3DViewport& v) {
    if (v.stars) return 2;
    if (v.shares_world) return 1;
    return 0;
}

// Nothing the game draws is known to be a shadow's patch
inline bool drawn_shadow(const R3DVertex&) { return false; }

// The renderer's extras (render/extras.h) were made for another game and
// never tried on this one: off until a player turns them on
constexpr bool EXTRAS = false;

// (no viewport's models are moved once their faces are culled)
inline float set_down(const R3DScene&, const R3DViewport&, float[3]) { return 0; }

// A picture wider than the game's: nothing is made wider, and nothing of the
// screen goes out to its sides yet (games/sr2/game_scene.h has what these are)
inline void set_wide(R3DSceneBuilder&, float) {}
inline void bands(const R3DScene&, const nico::Picture*, std::vector<nico::Band>& out) { out.clear(); }

// A frame the game draws that is better not shown, told by its sharp letters: none
inline bool nothing_to_show(const R3DScene&, const std::vector<nico::Letter>&) { return false; }

// The game's skies drawn anew by its own code (screen_pack.h): it has none
constexpr bool DRAWN_SKIES = false;
inline void setup_skies(SkyPack&, bool) {}

// The game's texture pack in `dir`, for a renderer that keeps `slots` pictures
inline void setup_pack(TexturePack& pack, const std::string& dir, uint32_t slots) {
    pack.init(dir, "");
    pack.set_slot_limit(slots);
}

// The pack as a frame is made with it: its pictures in the place of the
// game's textures (`textures`). It has no shadows painted into its textures.
// nullptr: nothing of it
inline TexturePack* pack_for(TexturePack& pack, bool textures, bool) { return textures && pack.active() ? &pack : nullptr; }

}   // namespace game
