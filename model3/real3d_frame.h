// The Model 3 adapter: a frame of the Real3D, as a game's scene builder leaves
// it (R3DScene), turned into a Nico Frame (frame/nico_frame.h).
//
// Compiled once for each game, inside that game's namespace (CMakeLists.txt):
// the scene's types are the game's own. What a game does its own way comes
// from `game` (games/<game>/game_scene.h).
//
// The frame holds all the engine's renderer draws of the scene. What only the
// game's own renderer knew is left behind: the marks no other game has (Star
// Wars Trilogy's Death Star, its sand, Vader; Sega Rally 2's remade dust).
#pragma once
#include <vector>

#include "game_scene.h"
#include "nico_frame.h"
#include "screen_pack.h"
#include "view_backs.h"

// `scene` with its culled faces `backs` (view_find_backs) and the builder's
// record of the models it drew (R3DSceneBuilder::instances()).
// Frame::vertices is the scene's vertices followed by the culled ones, so a
// vertex's `source` is its own index; a view's is its viewport's.
// The views' roles: the game world's viewport, the full-screen ones of its
// priority (Sega Rally 2 gives the player's car one of its own) and whatever
// else the game says is part of the world (game::follows) go with a camera
// that moves; the rest is drawn over the picture (the HUD's 3D gauges, the
// countdown). With no world viewport (menus) every one goes with the camera.
// The frame's pictures and texture memory are not the scene's: they stay as they are
// `wide`: how much wider than the game's screen the picture is. What the
// game says goes out with a side of it (game::side: The Lost World's
// ammunition, 3D in a view that takes the whole screen) is moved across by as
// much as the sides go out (nico::sides_out), the frame's vertices themselves
void real3d_to_frame(const R3DScene& scene, const ViewBacks& backs, const std::vector<std::vector<R3DInstance>>& instances,
                     nico::Frame& out, float wide = 1, std::vector<uint8_t>* changed = nullptr);

// The game's explosions and smoke drawn anew (frame/blasts.h), for a game
// that asks for it while its player has it on (blasts_wanted): its own
// pictures of them taken out of a frame just made (`changed`: as above), and
// the new ones put at its end, once nothing more goes by the place of its
// vertices. The live game's frames only, each in its turn
bool blasts_wanted(const R3DScene& scene);
void take_blasts(const R3DScene& scene, nico::Frame& out, std::vector<uint8_t>& changed);
void give_blasts(nico::Frame& out);

// The game's sea drawn anew (frame/water.h), in the same two steps. `whole`:
// for a camera that leaves the game's
bool water_wanted(const R3DScene& scene);
void take_water(const R3DScene& scene, nico::Frame& out, std::vector<uint8_t>& changed);
void give_water(nico::Frame& out, float wide, bool whole);

// The frame's 2D, once it has its triangles: the pictures behind and over
// them and what the pack draws sharp in their place (screen_pack.h), and
// what of the screen goes out to its sides in a picture wider than the
// game's (Frame::bands), the game's rule (game::bands). A frame the game
// draws that is better not shown (game::nothing_to_show) is left black, with
// nothing in it. scene: nullptr while the game has drawn no 3D yet
void screen_to_frame(const R3DScene* scene, const Layers& layers, nico::Frame& out);
