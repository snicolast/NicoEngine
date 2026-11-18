// The Lost World as the Model 3 adapter sees it: what its scene builder has
// that another game's has not, and the other way round (see
// games/sr2/game_scene.h for what each name is).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "nico_frame.h"
#include "r3d_scene.h"
#include "texture_pack.h"

#include "view_backs.h"

namespace game {

constexpr const char* NAME = "The Lost World";
constexpr const char* ID = "lw";
constexpr const char* REPO = "LostWorldNative";
constexpr const char* EXE = "LostWorld.exe";

// This game's builder does not keep the polygons its back-face test leaves
// out: the adapter finds them itself, with a second build of the frame
// (view_backs.h)
constexpr bool KEEPS_BACKS = false;
inline void kept_backs(const R3DScene&, const std::vector<std::vector<R3DInstance>>&, ViewBacks&) {}

// What the builder marks that only this game has (scenery still dissolving
// into the distance) is its own renderer's to draw: the engine's has no such
// thing yet. Its rain is not the builder's at all
inline uint32_t traits(uint32_t) { return 0; }

// The builder as the adapter wants it: the frame as the arcade board drew it
inline void setup_builder(R3DSceneBuilder& b) {
    b.set_hud_edges(false);
    // (the black bars of the game's cinematics are polygons like any other,
    // and taking them out would move the models' places in the lists)
    b.set_remove_letterbox(false);
}

// The common rule is this game's
inline int follows(const R3DViewport&) { return 0; }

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

// The game's texture pack in `dir`, for a renderer that keeps `slots` pictures
inline void setup_pack(TexturePack& pack, const std::string& dir, uint32_t slots) {
    pack.init(dir, "");
    pack.set_max_slots(slots);
}

}   // namespace game
