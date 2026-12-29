// Sega Rally 2 as the Model 3 adapter sees it: what its scene builder has
// that another game's has not, and the other way round. Each game the engine
// has an adapter for has a header of this name (model3/games/<game>/); the
// adapter's own code only knows the names in `game`.
//
// This is all of the adapter that is written for one game: the rest
// (model3/) is compiled as it is with each game's scene builder.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "nico_frame.h"
#include "r3d_dust.h"
#include "r3d_scene.h"
#include "sky_pack.h"
#include "texture_pack.h"

#include "race_hud.h"
#include "view_backs.h"

namespace game {

constexpr const char* NAME = "Sega Rally 2";
constexpr const char* ID = "sr2";                  // in file names
constexpr const char* REPO = "SegaRally2Native";   // its folder, where nothing says otherwise
constexpr const char* EXE = "SegaRally2.exe";      // the game's program, which its folder is known by

// The one-sided polygons the builder's back-face test left out are kept by
// the builder itself (R3DScene::backs): the adapter takes them from there
// (view_backs.h; `out` comes with its lists already as long as the scene's)
constexpr bool KEEPS_BACKS = true;

// How far its picture behind the 3D scrolls as the world's camera turns,
// in pixels per radian (Frame::behind_turn): not known
constexpr float BEHIND_TURN = 0;

// Its world viewport hangs from one node whose matrix is the camera; the
// scenery and the course objects below it are in the game's world numbers,
// those of its object table (seen in a report of a race in Desert): the
// frame's World view gets them (model3/game_space.h)
constexpr bool CAMERA_ROOT = true;
inline void kept_backs(const R3DScene& s, const std::vector<std::vector<R3DInstance>>& instances, ViewBacks& out) {
#ifdef NICO_MODEL3_DIRECT_BACKS
    out.keep_scene(s);
#else
    out.vertices = s.backs;
#endif
    for (size_t i = 0; i < s.viewports.size(); i++) out.viewports[i] = {s.viewports[i].back_first, s.viewports[i].back_count};
    for (size_t k = 0; k < instances.size(); k++)
        for (size_t n = 0; n < instances[k].size(); n++) out.models[k][n] = {instances[k][n].back[0], instances[k][n].back[1]};
}

// What the builder marks that not every game has: the cars drawn in a
// viewport of their own, what no shadow falls on, and the particles of its
// remade dust (r3d_dust.cpp: a puff, a stone or a drop, told apart by the
// vertex's texture word, which is the material's as it is)
inline uint32_t traits(uint32_t flags) {
    return ((flags & R3D_CAR) ? uint32_t(nico::Material::Bodywork) : 0u) |
           ((flags & R3D_NO_SHADOW) ? uint32_t(nico::Material::NoShadow) : 0u) |
           ((flags & R3D_DUST) ? uint32_t(nico::Material::Particle) : 0u);
}

// The game's shadow under each car: black, self-lit, see-through polygons
// with no texture, in the world (several shapes laid over each other). The
// builder's own rule for them (its r3d_scene.cpp, which hides them when its
// program traces the cars' shadows; here whoever draws the frame does)
inline bool drawn_shadow(const R3DVertex& x) {
    return (x.flags & (R3D_WORLD | R3D_LUMINOUS | R3D_TEXTURED)) == (R3D_WORLD | R3D_LUMINOUS) && (x.color & 0x00FFFFFFu) == 0 &&
           (x.color >> 24) < 255;
}

// It never rains in its stages
inline bool rain(const R3DVertex&) { return false; }

// The renderer's extras (render/extras.h) were made for this game: they are
// on where a player never said otherwise, as in the game's own program
constexpr bool EXTRAS = true;

// The builder as the adapter wants it for a frame by itself (a snapshot):
// the frame as the game's own program has it but for the dust. The remade
// dust lives from frame to frame, each puff raised by a wheel some frames
// before: a frame alone has the arcade's flat fans. A game that runs has it
// as its player wants it (live_game.h: live_before_build)
inline void setup_builder(R3DSceneBuilder&) {
    r3d_set_sr2_dust(false);
    // The builder sets things down onto the ground, which the arcade keeps a
    // little above it over a dark patch: the foot of the roadside boards,
    // the people, the cars (the player's and the rivals near it, in a
    // viewport of their own, their patch with them; the others in the
    // world). It does so for the shadows the renderer casts, which begin at
    // a thing's foot: a board 10 cm over the road has a strip of sun under
    // it, a car 25 cm over it flies. So it is left to: the picture is the
    // game's own program's, with the renderer's extras on or off.
    // (The adapter kept the scenery and the people where the arcade has them
    // while the builder measured the ground under some of them anew each
    // frame and a board on a bank went up and down; the builder now gives
    // the same answer every frame.) The builder reads a switch for each the
    // first time it builds a frame, for whoever wants the arcade's places:
    // SR2_SCENERY_AS_IS, SR2_ACTORS_AS_IS, SR2_CAR_AS_IS in the environment
}

// The side of a picture wider than the game's that a vertex goes out with,
// in a viewport that takes the whole screen: -1 the left, 1 the right, 0 it
// stays where it is. None does
inline int side(const R3DVertex&) { return 0; }

// A viewport the common rule (real3d_to_frame) would leave where the game drew
// it: 1 if it is part of the world all the same, 2 if it only turns with the
// camera (something infinitely far away), 0 for the common rule
inline int follows(const R3DViewport&) { return 0; }

// A viewport whose models the builder moves once it has culled their faces:
// how far at most, along `axis` (0: it does not). The cars in a viewport of
// their own are set down on the road (setup_builder), down the world's up by
// what the builder measures, 45 cm at most, and it does not say by how much
inline float set_down(const R3DScene& s, const R3DViewport& v, float axis[3]) {
    if (v.world || v.opaque_count < 3 || size_t(v.opaque_first) + v.opaque_count > s.vertices.size()) return 0;
    if (!(s.vertices[v.opaque_first].flags & R3D_CAR)) return 0;
    for (const R3DViewport& w : s.viewports)
        if (w.world) {
            for (int k = 0; k < 3; k++) axis[k] = -w.world_axes[3 + k];
            return 0.5f;
        }
    return 0;
}

// A picture wider than the game's. The builder is told how much wider (1: as
// wide): what the game draws over its whole screen (a fade, a flash) is made
// that wide, as the game's own window has it
inline void set_wide(R3DSceneBuilder& b, float by) { b.set_view_wide(by); }

// What of the screen goes out to its sides then: the race's HUD
// (race_hud.h). `over` is the picture the board draws over the 3D image, whole
inline void bands(const R3DScene& s, const nico::Picture* over, std::vector<nico::Band>& out) {
    out.clear();
    if (!over) return;
    // The rev counter's needle: a small viewport at the bottom left (16, 272, 96 x 96)
    const bool needle = std::any_of(s.viewports.begin(), s.viewports.end(), [](const R3DViewport& v) {
        return v.x < 40.0f && v.y >= 240.0f && v.w <= 128.0f && v.h <= 128.0f && v.opaque_count + v.trans_count > 0;
    });
    out = race_hud_bands(*over, needle);
}

// Between a stage's START!! card and the race the game shows, for a few
// frames, the race's HUD over leftovers (a black band and brown streaks
// across the whole screen) with no game world behind yet. Its own renderer
// shows nothing then (sr2_between_screens), and so does the frame: known, as
// there, by the HUD's labels up as sharp letters, so only with the pack's
// letters on. SR2_SHOW_BETWEEN: as the game draws it, to compare
inline bool nothing_to_show(const R3DScene& s, const std::vector<nico::Letter>& letters) {
    static const bool show = getenv("SR2_SHOW_BETWEEN") != nullptr;
    if (show || !race_hud_labels_sharp(letters)) return false;
    return std::none_of(s.viewports.begin(), s.viewports.end(), [](const R3DViewport& v) { return v.world; });
}

// The game's skies drawn anew by its own code (screen_pack.h): it has none
constexpr bool DRAWN_SKIES = false;
inline void setup_skies(SkyPack&, bool) {}

// The game's texture pack in `dir`, for a renderer that keeps `slots` pictures
inline void setup_pack(TexturePack& pack, const std::string& dir, uint32_t slots) {
    pack.init(dir, "", "");
    pack.set_max_slots(slots);
}

// The pack as a frame is made with it: its pictures in the place of the
// game's textures (`textures`), and with the sun's shadows cast by the
// renderer (`sun_shadows`) the road's textures with shadows painted in drawn
// as the plain one (FOREST's start: texture_pack.h). nullptr: nothing of it
inline TexturePack* pack_for(TexturePack& pack, bool textures, bool sun_shadows) {
    pack.set_use_files(textures);
    pack.set_unpaint_shadows(sun_shadows);
    return pack.active() ? &pack : nullptr;
}

}   // namespace game
