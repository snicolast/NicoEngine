// The Model 3 adapter: a frame of the Real3D, as a game's scene builder leaves
// it (R3DScene), turned into a Nico Frame (frame/nico_frame.h), and a Nico
// Frame turned back into a scene for the game's renderer to draw.
//
// Compiled once for each game, as the rest of the viewer: the scene's types
// are the game's own. What a game does its own way comes from `game`
// (games/<game>/game_scene.h).
//
// The way back is there because the engine has no renderer yet. A frame does
// not hold all that the game's renderer wants of a vertex (its fog, its
// highlight, the game's own marks), so the scene the frame was made from is
// given again: each vertex finds the one it came from (nico::Vertex::source)
// and takes from the frame only what the frame holds. A frame nothing has
// touched comes back as the scene it was.
#pragma once
#include <vector>

#include "game_scene.h"
#include "nico_frame.h"
#include "view_backs.h"

// `scene` with its culled faces `backs` (view_find_backs) and the builder's
// record of the models it drew (R3DSceneBuilder::instances()).
// Frame::vertices is the scene's vertices followed by the culled ones, so a
// vertex's `source` is its own index; a view's is its viewport's.
// The views' roles: the game world's viewport, the full-screen ones of its
// priority (Sega Rally 2 gives the player's car one of its own) and whatever
// else the game says is part of the world (game::follows) go with a camera
// that moves; the rest is drawn over the picture (the HUD's 3D gauges, the
// countdown). With no world viewport (menus) every one goes with the camera
void real3d_to_frame(const R3DScene& scene, const ViewBacks& backs, const std::vector<std::vector<R3DInstance>>& instances,
                     nico::Frame& out);

// `frame` as the game's renderer draws it: the opaque and the translucent
// triangles of each view (the culled ones are not drawn: a tool that wants
// them shown puts them among the opaque ones, as nico::to_show does).
// `scene` and `backs`: what real3d_to_frame made the frame from, or made the
// frame it comes from
void real3d_to_scene(const nico::Frame& frame, const R3DScene& scene, const ViewBacks& backs, R3DScene& out);
