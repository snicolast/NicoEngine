# The game API

Nico Engine knows no game. Each game it runs says what it needs through one
API, and the engine gives the same to every game. This file is that API,
version 30: what a game gives, which game gives it today, and how each piece
moves from the engine into the games. The header is
[`api/nico_game_api.h`](../api/nico_game_api.h).

Version 1 was a draft nothing called: a game's side in C++ against the
engine's own classes. From version 2 the engine's host
([`host/game_table.h`](../host/game_table.h)) calls a game's table
(`nico_game_entry`): its life, its controls, its settings and its switches,
in plain C, and it runs the control modules the game is played with. From
version 6 the frames cross in plain C too, so that a game can be a module
the engine loads (the design doc "Juegos como módulos", agreed with Sergi
on 2026-12-04); what the board's adapter reads around each frame stays its
C++, compiled into the game's module with it. The Lost World and Star Wars
Trilogy are modules of their own (versions 6 and 7, their `src/engine/`); a
game not audited yet keeps its side in the engine's `model3/games/<game>/`,
through the C++ of version 1. Agreed
with Sergi on 2026-11-27 (the design doc "API de Nico Engine para los
juegos").

## Rules

1. **A game stays a game by itself.** Keeping the API changes nothing in how
   it plays, adds no dependency on the engine, and never breaks its own build.
2. **A game publishes its side in `docs/NICOENGINE.md`:** which pieces it
   gives, where they are, the API version it keeps, and what must not be
   deleted although the game itself does not use it.
3. **A game's side for the engine lives in the game**, in a folder of its own
   (`src/engine/`). What is in `model3/games/<game>/` today moves there. Its
   `nico_game.cmake` says what the engine compiles of the game (the API
   version it keeps, its id, its files), so the engine's `CMakeLists.txt`
   lists none of them.
4. **One name per piece.** A piece has the same functions, flags and values in
   every game, whatever each does inside.
5. **The API is versioned here.** A change is a pull request in this
   repository that raises `NICO_GAME_API_VERSION`; the engine warns at
   configure time when a game keeps an older one.
6. **The API is a module boundary.** Only plain C crosses it, so a game can be
   a module (a DLL) that NicoLauncher builds on the player's PC, from the
   recomp and the player's own ROM, and that the engine loads. Nothing made
   from a ROM is ever distributed.
7. **The engine names no game.** No `SR2_`, `SWT_` or `LW_` switch, no effect
   called after a game: a game asks for generic pieces (a particle kind, a
   control module, a setting) and the engine has them for every game.

## The pieces

**game** = the game gives it as the API asks · **engine** = the engine writes
it for the game today · **–** = not for that game.

| # | Piece | What the engine asks | SR2 | SWT | LW |
| --- | --- | --- | --- | --- | --- |
| 1 | Identity | `NicoGameInfo` | engine | game | game |
| 2 | Scene | `R3DSceneBuilder` with `build`, `set_vrom`, `instances()` and `R3DViewport::build_index` | game | game | game |
| 3 | Frame state | `R3DFrameState`, `LWS1` snapshots | game | game | game |
| 4 | Material traits | `NICO_MAT_*` on the game's surfaces | engine | game (its builder's `R3D_*`, read by the engine) | game (its builder's `R3D_*`, read by the engine) |
| 5 | Culled faces | the faces the game leaves out, to see from another camera | game | – | – |
| 6 | Wide screen and HUD | `NicoSide` marks on the HUD, bands, a wider view | engine | game (C++: a wider view) | game (C++; its builder's `R3D_HUD_*`) |
| 7 | Packs and skies | the game reads art packs in the common format from `NicoHost::pack_dir` | game | – | game |
| 8 | Life | `start`, `hold`, `shown`, `stop` | engine | game | game |
| 9 | Runtime hooks | inside the game; the engine and the game's window are two hosts of its runtime | engine (4 stand-ins) | game (9 stand-ins, its `live_host.cpp`) | game (14 stand-ins, its `live_host.cpp`) |
| 10 | Controls | `NICO_MODULE_*`: the engine's pad, wheel, gun and lever modules, run by the host; `NicoControls`, `NicoGunNeeds`; the guns' force feedback, `NicoGunOutputs` (version 4); the lever's `NicoLeverNeeds` (version 7) | engine + the game's wheel | game, with the engine's lever module (`modules/lever.h`, version 7) | game, with the engine's gun module (`modules/light_guns.h`); no force feedback given yet |
| 11 | Settings | `NicoSetting`, set by id; the engine's own a game starts otherwise, `NicoSettingStart` (version 15) | engine | game | game |
| 12 | Recompiled program | `build/gen` with `files.cmake` and `fns.h`, `ppc_rt.h`; made by the engine's Model 3 tools from the game's `tools/model3_game.py` ([MODEL3_TOOLS.md](MODEL3_TOOLS.md)), for a game that uses them. For Model 2, the tools ([MODEL2_TOOLS.md](MODEL2_TOOLS.md)), the board that runs what they make ([MODEL2_BOARD.md](MODEL2_BOARD.md)), the scene and its motion ([MODEL2_SCENE.md](MODEL2_SCENE.md)) and the world ([MODEL2_WORLD.md](MODEL2_WORLD.md)) are there, the adapter that puts such a game in the engine is not yet | game | game | game |
| 13 | Weather | `NicoGame::weather` (`NicoWeather`) and `weather_heard` (`NicoWeatherHeard`), from version 3 | – | – | game (hears it) |

**game (C++)**: the game gives it from its `src/engine/`, through the engine's
own classes (the Model 3 adapter's `game_scene.h` and its moments around a
build, `live_game.h`); the plain C of the header has no part for a board yet.

Two pieces are Sega Rally 2's alone today and join the API when a second game
needs them: the world's objects (`Live::objects`) and the light before a build
(`live_before_build`, FOREST).

## Decisions

- **Art packs** leave the games' repositories, which keep only code. A game
  keeps the pack reader, in a format common to all; the art goes in versioned
  packs with a manifest, hosted apart (GitHub Releases in a `NicoArt`
  repository), which NicoLauncher downloads and checks and the engine reads.
  A game plays whole without any pack.
- **The renderer** becomes one, shared by the engine and the games. First the
  engine's `render/` becomes game-neutral (rule 7); then, in each game's audit,
  the game swaps its `src/video` renderer for it, once it has what only the
  games have today (DLSS, Motion Smooth, the video menus).
- **Controls** are the engine's modules, used as components: the wheel (Sega
  Rally 2's `wheel.cpp`), the light guns (The Lost World's, now
  `modules/light_guns.h`), the lever
  (`live_lever`) move into them, for any port that needs them.
- **The engine is open**: NicoLauncher builds it from source, with the recomp.

## What version 30 adds: the sky as a model of the world

- **`NICO_SURFACE_SKY`** (`nico::Material::Surface::Sky`): a surface of the
  game's sky, where it draws it as a dome around the eye and not as a 2D layer.
  The renderer's sun and shadows are for things: on a dome of a few big panels
  they made each one brighter or darker than the next by the way it faces. A
  surface so marked takes neither, casts no shadow and is no thing for a ray to
  meet; with them on it is drawn little brighter than it is painted. In
  `game_scene.h`: `sky_model(const R3DScene&)`, the model it is
  (`frame/sky_model.h`).

## What version 29 adds: the sea drawn anew, and a place with air of its own

- **HD water** (`fx_water`, `NICO_TOUCH_WATER`, `NICO_EXTRAS_WATER` starts it
  on; `NICO_SURFACE_WATER`): a game's flat sea, and the see-through tiles of
  waves it lays over it, which overlap and flicker, taken out and one surface
  in their place: a mesh about the eye that rises and falls with the waves, lit
  by the renderer (the sky and, with ray tracing, the scenery mirrored in it,
  the sun's glitter, foam). Listed, as version 10's, only for a game that asks
  for it. A Model 3 game on the engine's adapter need not draw any of it: its
  `game_scene.h` may have `water(const R3DScene&)`, a `nico::WaterRule`
  (`frame/water.h`) that says which of its textures is the sea's, which model
  its flat part is, and its colours.
- **A place with air of its own** (`NICO_CLEAR_AIR` in
  `NicoFrameView::space`; `nico::Frame::clear_air`): no distance haze of the
  renderer's in that frame, whatever the player has on, for a place the game
  already fogs. In `game_scene.h`: `clear_air(const nico::Frame&)`.

## What version 28 adds: the guns' recoil under the cabinet's names

- **The names a configuration made for the emulator hears**
  (`NicoGame::gun_outputs_recoil`, each player's): the engine sends a game's
  recoil with DemulShooter's names (version 4), and for a game that
  DemulShooter never had, the configurations that Hook Of The Reaper comes
  with are made for Supermodel, which names the outputs of the cabinet's
  board. In L.A. Machineguns those are `LampView2` and `LampView3`, the motor
  in each player's gun: without them its guns did not kick. They go on and
  off with `P1_CtmRecoil` and `P2_CtmRecoil`, which are sent as before.
  `NULL`, or a game of an older version: none.

## What version 27 adds: a lower plane that is a thing by itself

- **What the game put over a place of the world, where it belongs**
  (`NicoFrameView::over_lower_once`, `over_lower_across`): the lower plane of
  version 25 goes on, mirrored, to the sides of a wide picture, which is right
  for static and wrong for a thing by itself, as the points of an enemy just
  brought down: near the 4:3 area's side they would be seen twice. With
  `over_lower_once` nothing of it goes on. And a game keeps such a thing
  within its own screen, so it stops at the 4:3 area's side while the enemy is
  farther out: `over_lower_across` is how many pixels to the right (below 0:
  to the left) the renderer draws it from there. Both 0, or a game of an older
  version: as in version 25. A Model 3 game says them in its `game_scene.h`
  (`lower_once`).

## What version 26 adds: a game by the screen's refreshes

- **Sync to monitor** (`NicoGame::by_refresh`, `refreshed`): a game of about
  57.5 frames a second on a monitor set to about as many refreshes, one frame
  for each, as an emulator synced to the screen does. By its own clock a frame
  is shown twice, or never, every so often, which without Motion Smooth is
  seen as a small stutter. The engine's Picture page (Display in a game's own
  program) has the switch, off by default, only for a game that gives both.
  While it is on Motion Smooth is not drawn, whatever its own switch says.

  `by_refresh` has the rate as measured, and 0 for the game's own clock;
  `refreshed` begins one frame. The engine says them only while the pictures
  really are one a refresh and within 1 % of the game's rate
  (`frame/monitor_sync.h`): on any other screen, with a graphics card that
  does not keep up, in a menu or in the background, the game goes by its own
  clock and at its own speed. A Model 3 game has both from the kit, and puts
  them in its table as they are: `model3::board_by_refresh` and
  `model3::board_refreshed` (`model3/board/board.h`).

  A game's own program that shows itself uses the same two pieces:
  `nico::MonitorSync` at each picture, and the board's two calls with what it
  answers. With Motion Smooth off it also takes its frames in turn
  (`MonitorSync::turn`), not the newest at once.

## What version 25 adds: the two planes of the picture over the views

- **A HUD that goes out over a picture that stays**
  (`NicoFrameView::over_upper`, `over_lower`): `over` is still all of what the
  board draws over the views. Where that is a HUD whose ends go out to the
  sides (`bands`) over something that is not of the HUD, as the static that
  covers a player's half of the screen when they are hit, a game gives the two
  apart as well. The bands move the upper one; the lower one stays whole under
  it and goes on, mirrored, to the sides of a wide picture. A Model 3 game has
  it from the kit: its `game_scene.h` says when it wants them
  (`split_planes`), and they are the tile generator's upper and lower pairs of
  layers. NULL, or a game of an older version: `over` alone, as before.

## What version 24 adds: the main menu from a game half way

- **Back to where the game was before it began** (`NicoGame::go_home`): MAIN
  MENU was chosen in the pause menu of the game's own program. The main menu
  is up at once, and behind it the game goes back, unseen and unheard, to
  what its cabinet shows between games, as if the one that went had never
  begun; `in_game` is 0 once it is there, and the next PLAY (`begin_game`)
  waits for that. A Model 3 game has it from the kit: `HomeState`
  (`model3/board/game_state.h`) keeps the whole program as it is when PLAY is
  chosen, and puts it back at its main loop's next wait for the vblank.

A game of an older version, one that gives none, one that answers 0, and one
that is not there after five seconds: the program ends and starts again at its
main menu, as before. The change between the PC edition and the arcade
original always does.

## Version 23 adds an optional scenery catalogue

A game may append a NicoInstanceView to a frame. A zero world means the
catalogue is absent. A version 23 host still zero-initialises the view
before calling older modules. A version 23 module requires a compatible host.

Inside a live stream, (world, id) names one placement. Discard handles when
the world changes or the stream ends. They do not identify saved data.
A mesh may be drawn at several placements. Neither its address nor the
display-list key identifies one copy. The columns of transform map the
local model into the anchored world. Apply display to get the position
in the current view's tracked world, including atmosphere compensation.

A model_index of NICO_NO_INDEX retains the placement without attaching it to
a draw. The other entries index this frame's original models. An observed
gap followed by a match can set NICO_INSTANCE_RETURNED. This alone does
not tell whether a game culled, removed or moved the model. The host copies
the table before requesting another frame. It may ignore the table while
continuing to draw the original frame.

### Inspect a live placement

A Model 3 game on the kit's live adapter sends its placements when it asks
for them with `b.prefer_placements()` in `game::setup_builder`. Without that,
set `NICO_R3D_INSTANCES=1` before starting. `0` turns them off in any game.
Press F8 in a debug player or use Inspect geometry in the editor. Click a model
or filter the list by instance number or hexadecimal mesh address. Del hides
one placement and R restores all. Ctrl+click clears the selection. The keys
that change only how the picture is looked at are the editor's: H the HUD, K
the 2D backdrop, 1, 2, 3 and F6 the shading, B the faces left out; and in the
editor F takes the camera to the selection, Alt+left drag orbits about it, + and
- change the lens and Home goes back to the game's camera. Shift+F8
alternates between following the placement while playing and holding the
current frame. F8 closes the panel, clears the overrides and gives back the way
the picture was looked at. An untracked
model can only be selected and hidden for the current hold. Nothing is saved
to a Mod.

- In scene means the game submitted a model. It may be occluded. Retained
  means the placement has no current draw. A retained object can still
  have a last observed mesh.
- With resident meshes (`NICO_R3D_RESIDENT`, below), GPU compares the last
  observed triangle links with the uploaded prefix of that exact mesh bank. A full match is Resident.
  Unobserved meshes have no GPU status. The GPU filter lists fully linked
  current instances only.
- In a held frame, expand Mesh and drag to rotate the wireframe. Double-click
  to reset it. The Retained with mesh filter lists absent copies that can be
  inspected. The preview always uses the last verified geometry.
- Uncertain means the placement has no current draw and an untracked copy of
  the same model stands within 10 cm of where it was last seen, or its place
  could not be compared. The Uncertain sites filter lists them.
- In a held frame of the editor, with resident meshes and no Mod on, Go to
  object takes the free camera to the selected model. Go to last site takes it
  to where an absent one was last seen, unless that site is uncertain. It does
  not bring the object back. Game view returns to the game's camera.
- `NICO_R3D_RECOVER_PLACEMENTS=1` tries again when the camera's turn could not
  be measured, because the axes the world tracker keeps are only near the exact
  ones. It needs a strict majority of the models, and at least eight different
  ones that agree. Off when unset. It changes which placements are followed,
  never what is drawn.
- `NICO_R3D_PLACEMENT_VIEWS=1` lets the placement tracker follow copies
  between the World view and WithWorld views in the same layer. The editor
  turns it on by itself, and `0` turns it off there. A game's own program
  leaves it off (0.04 to 0.05 ms of CPU a scene where it was measured). Set it
  before starting the program. The World camera supplies the axes and
  eye for the whole group. The inspector keeps the actual view and model slot
  for picking. When the placement index is over half full, a confirmed copy
  seen only in WithWorld is retained for up to as many frames as observations,
  capped at the usual 240. As soon as the copy is matched in World, the full
  retention applies even under pressure. This option is independent
  of turn recovery. Enable placements to use it. An actor
  that stands still for eight frames counts as a copy too. Shadow history
  (below) still keeps only what it first saw drawn in the World view.
- With sun shadows enabled, `NICO_R3D_SHADOW_HISTORY=measure` checks which
  retained triangles qualify. Value `1` also submits them. No game asks for
  it: a retained caster can outlive the model it came from. The panel names the
  last recorded frame and the passes that consumed history. The picture may
  already be on the next frame. The counts describe eligibility for that
  pass and cannot tell whether a particular pixel was shaded.

What a renderer has to give for a click on its picture to find the model, for
Model 3 and Model 2 alike, is in [VIEWPORT_PICKING.md](VIEWPORT_PICKING.md).

### Scenery geometry in the host

`frame/scenery.h` joins placements to the resident bank from the original
frame, before camera changes, edits or sorting. NicoEngine follows live
frames from the start. A debug player collects only while inspecting.
An object already absent when inspection starts needs to return once.

The object key is (world, id). Each copy has its own transform. The exact
view matrix exists only for a submitted copy. The world matrix composes
the stable anchor with the frame's display transform, so it can be used
for bounds and inspection between draws. It is an estimate. The game
remains authoritative for drawing, visibility, materials and shadows.

The mesh references the bank's immutable corners. It records observed
polygons, including back faces supplied by the game. Repeated passes
and flipped normals share the same geometry. GPU status counts submitted
triangles, while the preview counts each triangle once. Literal triangles,
mixed poses and incomplete links rule out a mesh for that observation.
A missing newer observation, an expired placement, a rewind, a different
world or a replaced bank invalidates the corresponding geometry.

### Experimental rigid input (Model 3)

Set `NICO_R3D_RIGID=1` before starting a matching player and game library
to try the mixed vertex shader. It requires resident meshes and placements.
It is off by default. A version 23 library without the new flag keeps
the original input. `NICO_R3D_RESIDENT=check` still verifies the complete
compute output and bypasses the experimental input.

The builder joins a placement to its mesh after MeshStream, before
publication. `NICO_INSTANCE_RIGID` applies to that entry in that frame
alone. Every submitted triangle of the model must refer to one valid
mesh pose. Only its exact view matrices and the original motion links
are used for drawing. A skipped presentation cannot detach a later draw.
An absent entry never generates a draw. The host's inspection catalogue
and the anchor transform have no part in the decision.

The packet follows the original triangle order through every pass.
`direct_triangles` in the mesh profile includes repeats and shadow copies.
The vertex shader reads those triangles directly from the bank and packet.
It reads the remaining vertices from the compute output. A device-local
copy of the packet (up to 16 MiB) keeps repeated images independent of
the staging slots. Scenes without usable links, modified views without
a mesh and devices without the optional pipelines keep the original path.

#### CPU vertices still in use

The experiment retains the full CPU stream. Before omitting it, account
for the following readers and writers.

- Model 3 builds current positions, tracks world geometry and ground in
  `scene/r3d_world.cpp`, and matches previous corners in `motion/vertex_motion.h`.
  Games can also read the result (`live_after_build`).
- `view_backs.cpp`, `real3d_frame.cpp`, `model_shadows.h`, `ground_snap.h` and
  `steady_casters.h` handle hidden faces, baked shadows, HUD offsets, actor
  contact with the ground and what casts the sun's shadow. Edited triangles can require literal input.
- The frame API and `FrameReader` still transport the vertices.
  `frame_scene.cpp` converts materials, reorders passes and copies backs.
  `resident_draw.h` reads materials, collapsed faces, literal motion and
  fallback vertices even when most of the model is eligible.
- `r3d_raytrace.cpp` gathers geometry, interpolated positions and cutouts.
  Sun maps draw on the GPU but still require caster ranges and backs.
  Optional `shadow_history.h` reads CPU triangles separately. Car probes,
  blob shadows, rain streaks and shelter use scene data when enabled.
- `free_view.cpp` uses positions for camera changes and mouse picking.
  Mods, gizmos and held inspector frames need editable geometry. The
  editor's additional position snapshot in `take_live_frame` is editor-only.

## Version 22 adds optional mesh data

A game can append a NicoMeshView to a frame. A module built with the v22
header requires a host that accepts version 22. A version 22 host still
zero-initialises the view before calling an older module. A zero mesh serial
selects the ordinary vertex stream.

A serial names one append-only array of local corners. Its published prefix
stays immutable. A reader copies only the new tail, even if it skipped a
frame. Poses and triangle references belong to a single frame. Original
vertices and material indices remain available for tools, ray tracing and
fallback. The reader owns its copy after the module returns the next view.

The Model 3 path uses the engine's scene kit and mesh replay. A game asks
for it with `b.prefer_resident_meshes()` in `game::setup_builder`, and the
renderer uses the meshes of any frame that brings them.
`NICO_R3D_RESIDENT=1` turns it on in a game that does not ask, `0` turns it
off on both sides, and `check` reads back the expanded buffer after the
existing presentation fence. A mismatch disables the path. None of them
enables a game's own mesh decoder. Games with an independent builder
continue to send the original vertex stream.

During play, a player's program builds the renderer's scene straight from
the frame when nothing moved its camera or changed the frame. It draws the
same triangles as the usual path. `NICO_R3D_DIRECT_SCENE=0` always takes
the usual path, and `check` compares both.

## What version 21 adds: the size of a world, and a sun for a painted one

All in `NicoLook` (`src/video/look.h`, and the editor's Calibrate the effects):

- **The world's units in a metre** (`metre`; `METRE`): the renderer's own
  distances (how far the sun's rays go, how high above the ground a caster may
  stand, how soft a particle's edge is, how far the bounced light reaches, what
  jump of the camera is a cut) were those of worlds of a unit to the metre.
  The most `shadow_range`, `ao_radius` and the like may be goes with it.
- **Sun shadows on painted surfaces** (`painted_shadow`; `PAINTED_SHADOW`):
  they fell only on what the game lights by its sun. A game that shaded most
  of its world by itself (`NICO_MAT_OWN_SHADE`) says how much of the light a
  shadow takes there; what faces away from the sun is in its own shade.
- **Shadows by daylight alone** (`shadow_daylight`; `SHADOW_DAYLIGHT`): none
  where the game's ambient light is under this, a place under a roof that
  would be in the shade whole.
- **A sun that stays** (`sun_held`, `sun_round`, `sun_height`;
  `SUN_HELD_X`...): a game that holds its sun to the camera gives that light,
  and where the sun stands in the world in its place while the sun's shadows
  or its bounced light are on. Its other lights stay as they are, and so does
  this one with those effects off.

- **More extras a game may start with** (`NicoGame::extras`):
  `NICO_EXTRAS_BLOOM` (Medium), `NICO_EXTRAS_SHADOWS`, `NICO_EXTRAS_OCCLUSION`,
  `NICO_EXTRAS_SUN` and `NICO_EXTRAS_HDR` (HDR lighting), each alone, beside `NICO_EXTRAS_HAZE`.

A game that says it has places without daylight has the shadows it draws by
itself (`NICO_MAT_DRAWN_SHADOW`) left out only where the sun's are cast. In one
that holds its sun, what casts beside the world (its people, in a view of
their own) is under the same sun as the world.

A game of an older version, or without them, as before.

## What version 20 adds: PLAY begins a game

- **A game begun from the main menu** (`NicoGame::begin_game`): PLAY was
  chosen in the game's own program. The game puts in by itself what its
  cabinet asks for (a coin, START), unseen, unheard and as fast as it can
  (`shown` is 0 from before the call returns), until its player's first
  choice; the program says LOADING meanwhile. One that is going already is
  just shown.
- **Whether a game goes** (`NicoGame::in_game`): from that first choice until
  its game over has been seen. When it ends, the program's main menu comes
  back over it, and PLAY begins another in the same run.

Both end `NicoGame` and are of the PC edition: the arcade original starts, and
goes back after a game, at what its cabinet shows between games. The engine's
editor asks for neither. A game of an older version, or one that gives none,
is shown by PLAY as it is.

## What version 19 adds: how a game's 2D starts

- **The 2D filter a player starts with** (`NicoLook::smooth_2d`; `SMOOTH_2D`
  in `src/video/look.h`): the screen's own letters, HUD and pictures with
  their edges redrawn smooth (xBR), or, false, in the square pixels the board
  drew. The player changes it in the options (2D filter, `fx_filter_2d`), and
  the arcade original always starts with the pixels. A game of an older
  version starts smoothed, as before.

## What version 18 adds: a haze that stays low

- **How much the far haze keeps to the horizon** (`NicoLook::haze_low`;
  `HAZE_LOW` in `src/video/look.h`): for a game whose sky is part of its world
  and stands no farther than its farthest scenery, which would be hazed whole.
  Only what is past half of the farthest scenery's distance is told by its
  height. 0, and a game of an older version, as before.

## What version 17 adds: how it is played, and the distance haze's calibration

- **Which of its experiences a game is played as** (`NicoGame::experience`,
  `NICO_EXPERIENCE_PC`, `NICO_EXPERIENCE_ARCADE`): the game's own program
  tells it before `start`, and again when the player changes it. A game may
  go past what only a cabinet shows (its maker's logo) in the PC edition. The
  engine's editor plays the PC edition; a game takes the arcade's until told.
- **The distance haze as calibrated for the game** (`NicoLook`: `haze_most`,
  `haze_start`, `haze_reach`, `haze_sky`, `haze_backdrop`; `src/video/look.h`):
  how much of it the farthest scenery takes, from where and how soon, how
  much of its colour is the picture's behind the world, and how much of it
  that picture takes by the horizon. A game that gives none has it as before.

`experience` ends `NicoGame`: a game of an older version is told nothing.

## What version 16 adds: scenery that comes into the distance

- **Scenery that has just appeared** (`NICO_MAT_APPEARS_MASK` in a material's
  flags; `nico::Material::appears`): how much of it is still dissolved into
  what is behind it, 15 (wholly) falling to 0. With Distance haze on
  (`fx_haze`) the renderer draws it so, out of the picture behind the world,
  instead of letting it pop up as the game does. With it off nothing changes.
  The board's adapter reads it from a game made with the Model 3 scene kit,
  which knows what has come into the distance (`docs/MODEL3_SCENE.md`); a
  game with a builder of its own declares `fade_in_of(const R3DVertex&)`, 0
  to 1, beside its vertices.

The bits are ones no material of an older version sets.

## What version 15 adds: the engine's settings as a game starts them

- **A start of its own for the engine's settings** (`NicoGame::setting_starts`,
  `setting_start_count`, `NicoSettingStart`): the settings of the modules'
  pages (the gun module's, the lever's, a pad's vibration) start for this
  game at the values it gives, until the player changes them. The menu's
  arrow puts that value back, and what the settings' file keeps still wins.
  A game whose cabinet draws big sights of its own starts with the engine's
  crosshair Off: `{"sight", 0}`. An id that is no such setting, or a value it
  does not take, is left out; a game's own settings keep their `initial`.

The new members end `NicoGame`: a game of an older version has the engine's
own first values.

## What version 14 adds: surface relief, and more of a game's calibration

- **Surface relief** (Surface relief, `fx_relief`, `NICO_TOUCH_RELIEF`): the
  textures' light and dark read as height, so the light and the shadows
  pick out the grain of stone, bark, sheet metal and skin, near the camera
  (`NicoLook::relief_reach`, in the world's units). On a texture pack's
  picture it is left out: such a picture has detail of its own.
- **The occlusion by the size of the world** (`NicoLook::ao_share`,
  `ao_most`): with no radius of its own, a game's ambient occlusion reaches
  that share of the farthest scenery, at most so many units (1% and 6 as
  before).
- **Traced occlusion no wider than on screen** (`NicoLook::ao_traced_cap`):
  with ray tracing, its rays reach no farther than the picture's own
  occlusion does, for a game of small worlds.
- **The views beside the world** (`NicoLook::ao_with_world`): false, what a
  game draws with the world's camera in a view of its own (its soldiers and
  walkers) goes in after the ambient occlusion, which darkened it too much,
  and keeps the sun's shadows.
- **The saturation a player starts with** (`NicoLook::saturation`).

Not in the API: the sun's stronger light (Sun) is no longer laid over a
world in space, which has the films' look of its own. The new members end
`NicoLook`: a game of an older version has the engine's own for them.

## What version 13 adds: an open sky, gaps filled, the extras a game starts with

- **An open sky** (`NicoFrameView::open_sky`, `open_sky_colours`;
  `nico::Frame::OpenSky`): a game that leaves its world's sky dome out says
  so, with the sky's colour at the top, at the horizon and the haze below the
  horizon. The renderer draws a sky with drifting clouds there, where nothing
  of the world was drawn, inside the 4:3 picture and in the bands beside it.
  The board's adapter reads it from a game whose `game_scene.h` has
  `open_sky(const R3DScene&, nico::Frame::OpenSky&)`. No switch: it is drawn
  whenever a frame says so, since the game left its own sky out.
- **Gaps filled** (Fill gaps, `fx_fill_gaps`, `NICO_TOUCH_FILL_GAPS`): thin
  cracks between the pieces the scenery is built of, where the sky or the
  back shows through as flickering lines, take the colour of what is around
  them. Off by default, listed only for a game that asks for it.
- **The extras a game starts with** (`NicoGame::extras`, `NICO_EXTRAS_*`):
  `NICO_EXTRAS_ALL` the extras of before (any nonzero value from a game of
  an older version means it); `NICO_EXTRAS_NIGHT_SKY` and
  `NICO_EXTRAS_SHAFTS` start the night sky behind dark worlds and the sun's
  shafts on too, where a player never said. `NICO_EXTRAS_FIXED_CLOUDS`
  keeps the procedural clouds fixed to the horizon. The game still controls
  the panorama's scroll. `NICO_EXTRAS_HAZE` starts the distance haze on, for
  a game that starts with no other extra. `NICO_EXTRAS_RAY_TRACING` (the
  sun's shadows and the occlusion traced, on a card that can),
  `NICO_EXTRAS_SOFT` (soft particles), `NICO_EXTRAS_RIM` (rim light),
  `NICO_EXTRAS_SHARPEN` and `NICO_EXTRAS_EXPLOSIONS` start each of those on, for a game that wants most of
  them and not the global illumination, which costs the most. Hosts without
  these flags ignore them.

`open_sky` ends `NicoFrameView`: a game of an older version leaves none.

## What version 12 adds: a HUD's ends lower, and any bands

- **A band's right end lower** (`NicoFrameView::band_right_down`,
  `nico::Frame::band_right_down`): how many rows lower each band's right
  end goes as it goes out to the right (a shield gauge under a dialogue box:
  the box out to the left, the gauge out to the right and lower). A band's
  left end and its middle are by its own rows, its right end by the rows it
  goes to. NULL: none goes lower.
- **Any bands**: the composition took three kinds of band alone (a top one,
  one under it, a bottom one in two halves); bands that are not those were
  left where they were. They now go out as they are (`R3DScene::hud_bands`,
  up to 8), so a game may say the bands its HUD has whatever they are.
- **3D that goes lower with its side**: a game whose `game_scene.h` has
  `side_rows(const R3DVertex&)` says how many rows lower a vertex that goes
  out to a side goes (its shield's ring, with the gauge).

## What version 11 adds: what glows, glossy black and sand

- **The light of what glows** (`NicoFrameView::glows`, `glow_count`;
  `nico::Frame::glows`): up to `NICO_MAX_GLOWS` segments of light in the
  world view's space (a blade, a bolt; a point for a fireball), each with its
  colour, the distance where its light has fallen to half and how strong.
  Under Light from glows (`fx_glow_light`, `NICO_TOUCH_GLOW_LIGHT`) they
  light what is near them, wrapped a little round it, with a glint on what
  shines. The board's adapter reads them from the scene's `glows` where the
  game's builder has them.
- **Glossy black** (`NICO_SURFACE_GLOSSY_BLACK`, `_HARD`): black armour and
  helmets shine, a highlight of the key light and the room reflected at
  grazing angles, on their dark texels only (Glossy black,
  `fx_glossy_black`, `NICO_TOUCH_GLOSSY_BLACK`). `_HARD` is shinier and
  sharper.
- **Sand** (`NICO_SURFACE_SAND`): wind ripples and fine grain in the
  texture's space, the dunes' slow change of colour, less of a self-lit
  polygon's glare (Sand ripples, `fx_sand`, `NICO_TOUCH_SAND`).

A game whose marks need more than a vertex's flags (which pages of its
textures are a helmet) may give its `game_scene.h` a `traits(const
R3DVertex&)` in place of `traits(uint32_t flags)`; the adapter takes
whichever it has. The three switches are off by default and listed only for
a game that asks for them. `glows` ends `NicoFrameView`: a game of an older
version leaves none.

## What version 10 adds: explosions

The first of a game's drawings the engine draws in its place, while the
player has it on:

- **A particle's kind** (in a `NICO_MAT_PARTICLE` material's surface bits,
  a `NicoParticle`; `nico::Material::ParticleKind`). 0, or any material of an
  older version, is dust, as before. `NICO_PARTICLE_FIRE` is an explosion's:
  the texture word says which part of it (bits 0-1: the fireball, a spark, a
  puff of smoke, a piece of hull) and a seed (bits 8-23); the vertex's shade
  how old it is (0 to 1), the material's specular the fireball's radius, a
  spark's brightness, a puff's size or a piece's heat. The renderer draws
  each part: a billowing fireball, white hot, then orange, red and soot
  breaking up into wisps; streaks of sparks; ragged smoke; pieces of hull lit
  by the sun, red hot at first.
- **What the player has on** (`NicoHost::touches_on`, read only of a host
  of version 10 or more): which of the touches the game asks for
  (`NicoGame::touches`) are on now. A game that swaps its own drawing for
  the renderer's (its explosion sprites for these particles) does so only
  while its touch is on, so with the switch off the player sees the game's
  own.

HD explosions (`fx_explosions`, `NICO_TOUCH_EXPLOSIONS`) is off by default
and listed, as version 8's, only for a game that asks for it;
`NICO_EXTRAS_EXPLOSIONS` starts it on.

A Model 3 game on the engine's adapter need not draw any of it: its
`game_scene.h` may have `blasts(const R3DScene&)`, a `nico::BlastRule`
(`frame/blasts.h`) that says which of its textures are pages of an explosion's,
a hit's, a puff of smoke's or an ember's flip-book, and how far on each is. The
engine takes those pictures out of the frame and puts its own in their place, of
the same age and size: the fire, sparks, burning pieces and torn metal, smoke
lit by the world's sun, and the light of the fire on what is near it. The
texture word's bit 2 marks these particles for the renderer, and bit 3 a
fireball that follows another in a chain (little of a flash).

## What version 9 adds: space

A world in space and a game's star field, said once a frame and drawn as
the engine draws them (`NicoFrameView::space`, `starfield`,
`starfield_axes`; `nico::Frame::in_space`, `starfield`, `starfield_axes`):

- **A world in space** (`NICO_SPACE_WORLD`): no ground and no haze, so
  every thing casts the sun's shadows, and a ship shadows only what is near
  it, not a planet far behind. Always, as it is how the scene is.
- **The game's star field**: the view that is it (its index + 1) and its
  axes in view space. Under Space backdrop (`fx_space_backdrop`,
  `NICO_TOUCH_SPACE_BACKDROP`) the renderer draws its own space in that
  view's place (stars of many brightnesses and colours, the Milky Way and a
  few faint nebulae) turning with it.
- **The films' look in space**: under Space film look (`fx_space_look`,
  `NICO_TOUCH_SPACE_LOOK`) a world in space gets weathered grey hulls, the
  full glow of the dark, and the films' grade (lights streaking sideways,
  cool shadows and warm highlights, a darker edge, a little grain).

Both switches are off by default and listed, as version 8's, only for a game
that asks for them in `NicoGame::touches`.

The board's adapter reads them from the game's builder where it has them:
the world viewport's `space`, a viewport's `stars`, the scene's
`star_axes`. They end `NicoFrameView`: a game of an older version leaves
them 0, no space.

## What version 8 adds: surfaces drawn anew

A game's own renderer often drew a few of its surfaces its own way: what the
surface is stays the game's, how it is drawn is the engine's. Version 8 gives
the first two of those rules, each under a switch of its own on the Effects
page (off by default):

- **A surface's rule** (`NICO_MAT_SURFACE_MASK` in a material's flags, a
  `NicoSurface`; `nico::Material::Surface`). `NICO_SURFACE_NIGHT_LIGHTS` is
  a world seen from space: lit on the side the sun faces, dark on the other
  with specks of light in the darker parts of its texture, and a thin rim of
  light at its edge (Night side lights, `fx_night_lights`). A game marks
  such a surface in its `traits()`; the bits are ones no material of an
  older version sets.
- **The dark ahead** (`NicoFrameView::dark_far`, `nico::Frame::dark_far`):
  the distance at which the world's scenery has faded to black, for a place
  that should end in the dark (a long corridor built a stretch at a time,
  its new stretch appearing at the far end; Fade into the dark,
  `fx_dark_ahead`). The renderer eases it in and out. The board's adapter reads it from the world viewport's
  `depth_fade` when the game's builder has one.

`dark_far` ends `NicoFrameView`: the engine clears the view before a game
fills it, so a game of an older version leaves it 0, no dark.

A game says which of these it asks for in `NicoGame::touches`
(`NICO_TOUCH_NIGHT_LIGHTS`, `NICO_TOUCH_DARK_AHEAD`; read only of a game of
version 8 or more). The Effects page lists their switches for such a game
alone, at its end under the heading For this game: someone who opens the
engine with another game, or none, never sees a switch that would do nothing
there.

## What version 7 adds: the lever

The engine's lever module ([`modules/lever.h`](../modules/lever.h),
`NICO_MODULE_LEVER`) is what the keyboard, the mouse and a gamepad do to a
cabinet's flight lever, its buttons and the cabinet's coin, START, TEST and
SERVICE, the same for every game played with one. It was Star Wars
Trilogy's own code in the engine (`model3/games/swt/live_lever.h`), as that
game's window reads its lever; the host runs it now, as it runs the light
guns, and shows its pages (Keyboard, Mouse, Pad) with the pad's Vibration.

A game played with it says so in `NicoGame::modules` and gives
`NicoGame::lever_needs` (`NicoLeverNeeds`, read only of a game whose
`api_version` is 7 or more): how wide its view is now and how far the
lever's travel takes its sight there (the mouse holds the lever where the
sight meets the pointer), the shape of its screen (a pad's sticks move the
sight as many pixels up as across), and its buttons' names, at most three.
It gets where the lever is held (`NicoControls::lever`, -1..1), its buttons
(`lever_buttons`, bit n its button n) and a pad's coin and START pressed
just now (`lever_coin`, `lever_start`), which a game holds for a moment as
it does a credit. These three members end `NicoControls`: a game of an
older version reads the struct up to `keys_held`, as before. A pad's first
two buttons give a jolt each as they are pressed; what the lever feels
besides, the game asks of `NicoHost::rumble` with player 0: the pad that
flies shakes.

The settings keep the ids they had as Star Wars Trilogy's code
(`key_fire`, `pad_second_2`, `mouse_aim`...), so what a player set then is
still theirs.

## What version 6 adds: a game's frames

A game is to be a module (a DLL) that the engine loads when the game's
folder is opened as a project, with the board's adapter compiled into it
from the engine the game keeps. So its frames cross the API too, in plain C:

- **A frame** crosses as a view of the adapter's Nico Frame
  (`NicoFrameView`): a pointer and a count for each of its lists
  (`NicoVertex`, `NicoMaterial`, `NicoView`, `NicoModel`, `NicoBand`,
  `NicoLetter`, `NicoPlaced`), and the parts a frame shares with the ones
  made after it (the pictures behind and over the views, `NicoPicture`; the
  drawn skies, `NicoSkies`; the scroll of the picture behind, `NicoScroll`;
  the texture memory, `NicoTexels`), each named by a `serial`. A part given
  again with the same serial is the same as before, and the engine keeps the
  copy it made of it, so frames made one after the other share it on the
  engine's side as they did on the game's. What a view points to is the
  module's until its next call of the same kind: the engine copies what it
  keeps and frees nothing of it. The structs of numbers are laid out as the
  engine's own (`frame/frame_view.cpp` checks the place of every member), so
  a list of them is copied whole.
- **The pack's pictures** (`NicoImage`), **the game's calibration of the
  extras** (`NicoLook`) and **what it places in its world by itself**
  (`NicoWorldObject`).
- **Its snapshots** (`NicoSource`): a table for each source, with the calls
  of `nico::Source`.
- **Its frames while it runs** (`NicoLiveFrames`): the calls of `nico::Live`
  that are about frames. The engine starts, holds and stops the game through
  `NicoGame`, and tells this table when it has started it (`started`) and
  before it stops it (`stop`). A setting of the game's is changed between
  `pause` on and off, while no frame is made, and `again` has the frame in
  hand made again with it.
  A standalone Model 3 game can opt in with `nico_player(<target> SMOOTH_DELIVERY ...)`
  when its executable and module are built together. With Motion Smooth on
  during play, `ahead` receives `NICO_AHEAD_SMOOTH` and the worker can keep
  one additional scene. It must link the last scene taken to the newest,
  and be at most 25 ms old. Refreshing the 2D layers does not extend that
  deadline. Otherwise the newest scene wins. The default and the editor
  still use 0 (on demand) or 1 (prepare ahead).
  `PRESENT_QUEUE 3` and `REFRESH_CLOCK`, in the same call, have that program
  keep pace with the screen while Motion Smooth runs: at most three pictures
  wait for it, limited before the controls are read, and the motion goes on
  by whole refreshes, evened out, instead of by the time between two wake-ups
  (`viewer/refresh_clock.h`). They need a card that can wait for a present
  (`VK_KHR_present_wait`); without it the program runs as before.
  `TWO_IN_FLIGHT` adds that the next picture is recorded while the graphics
  card still draws the one before, only while the program keeps that pace.
  `NICO_R3D_QUEUE` (2, 3, or 0 for off), `NICO_R3D_REFRESH_CLOCK` (1 or 0) and
  `NICO_R3D_IN_FLIGHT` (2 or 1), set before a start, win over what the game asks
  for. NicoEngine.exe uses none of them.
- Three members at the end of `NicoGame`, read only from a game whose
  `NicoGameInfo::api_version` is 6 or more: `new_source` and
  `new_live_frames`, which give those tables, and `extras` (the renderer's
  extras are on where a player never said: they were made for that game).

The Model 3 adapter gives its frames through these tables alone already
(`model3/model3_tables.h`: `model3_new_source`, `model3_new_live_frames`),
for the three games compiled into the engine, and the engine reads them with
`frame/frame_tables.h` (`table_source`, `TableFrames`) and
`host/hosted_live.h`, which joins a game's table to its frames. So the
boundary is tried before any module is loaded. No game keeps version 6 yet:
The Lost World gives the three new members of `NicoGame` first, as the pilot.

### A game's module, and its project

A game's module is a library of its own (`nico_<id>.dll`) that exports one
name, `nico_game_entry`, and is of version 6 or later: the engine loads it
with [`host/game_module.h`](../host/game_module.h), which refuses, with the
reason, a library that is no game's, a game of an older version ("build the
game again") or of a newer one ("update the engine"), and a table that gives
no `new_source`. It speaks to it through the tables alone; a module whose
game was started stays loaded until the engine ends, since a game's threads
may outlive its stop. Closing a project whose game was started stops the game
(the engine asks first): what it keeps is written, its thread stays parked, and
it is not started again until the engine is.

A project is a game's folder, one open at a time. The game says where its
module is in a file of the engine's at the top of its folder,
`nicoengine.toml` (not in its `hub.toml`: NicoLauncher reads that one, and
a key it does not know is an error there):

```toml
module = "build/nico_lw.dll"
```

When that file is there the engine opens the game from it; when it is not, a
game compiled into the engine is opened as before, and a folder that names a
module but has none built says so. `tests/test_game.c` is such a module,
made up in plain C for the engine's tests.

A Model 3 game builds its module with its own build, from the engine it
pins (as it takes the renderer): its `CMakeLists.txt` includes the engine's
[`cmake/nico_game_module.cmake`](../cmake/nico_game_module.cmake) and calls
`nico_model3_module(<id>)`, which compiles its side (`src/engine/`, the same
lists of its `nico_game.cmake`), its scene builder and emulator as the
engine runs them, the engine's Model 3 adapter and the API's frames into
`nico_<id>.dll`. Its table gives its frames with the adapter's
`model3_new_source` and `model3_new_live_frames` (`model3/model3_tables.h`).
Its recompiled program can be the same objects as its own program's, so
that it is compiled once. Nothing in the module is put in a namespace or
renamed: one game is in it.

### The game's own program

A game with no window of its own can have a program too: the engine without
its editor. Its `CMakeLists.txt` includes
[`cmake/nico_player.cmake`](../cmake/nico_player.cmake), from the same pinned
engine, and calls

```cmake
nico_player(<target> NAME "<its name>" RC <its resources> TITLE "<the game's title>" YEAR <its year> CREDIT "<a line about its makers>"
            WITHOUT <settings> NOT_YET <settings>)
```

which makes `<target>.exe` in the game's folder. It opens the game of the
folder it is in, by its `nicoengine.toml`, full screen and at once, and ends
with it. Around the game it has a frontend, the same for every game: a
splash, a main menu (PLAY, OPTIONS, QUIT) with the game starting unseen behind
it, the options over the whole window, and a pause menu (Esc, a player's MENU
button, a pad's START once its player is in the game (`gun_needs`'
`playing`), or its two sticks). It has none of the editor: no panels,
projects, snapshots or Mod, and none of their keys. Built with
`-DNICO_PLAYER_DEBUG=ON` it also has the engine's own options (F1), the card
of the keys (Tab), T and F7: for who develops the game, never for its players.

The options are on the pages the Nico games' players know (Experience, Display,
Graphics, Audio, Controls, Guns: `viewer/player_pages.h`), in the order and by
the names of The Lost World's. Each player's keys, the cabinet's own and Gun
test are pages opened from rows of Guns. `WITHOUT`, optional, names the
settings that do nothing in this game (`fx_car_probes`, where no car is marked
as bodywork): they are not listed. `NOT_YET`, optional, names those the game
does not have yet but will: they are listed greyed out, and the panel at the
right says why.

Display has the program's screen, for every game (`viewer/screen_options.h`):
Mode (a window of a fixed size, borderless, or full screen with the monitor in
another mode), Resolution (the monitor's own; the desktop's in borderless),
Vsync (off, on, adaptive), Max FPS (in whole refreshes with Vsync, by a timer
without it) and Background FPS (30 pictures a second at most behind another
window). F11 and Alt+Enter change Mode too. They are kept in
`save/settings.ini` and the window opens so the next time. `--size` sets them
aside for that run, and so do `NICO_BACKGROUND` and `NICO_WINDOW_POS`, whose
window is never held to 30. A program that measures the pictures of a window
that is not in front asks for `--set background_fps=0`.

A game of two light guns has the Controls and Guns pages of The Lost World,
row by row, and nothing else: the crosshair On or Off, its style (the engine's
own or a picture) and a row for each player that opens a PNG, copied beside
the game as `crosshair.png` and `crosshair_p2.png`; Gun outputs and White
border under Guns. What those pages leave out (the mouse as a gun, reload at
the edge, the crosshair's size, the pads' buttons, the DLSS model) keeps its
value in `save/settings.ini` and its row in the engine's own options.

Anti-aliasing starts as FXAA in a game's own program, which every graphics card
can afford (MSAA 4x in NicoEngine.exe, and none in the arcade original).

What does nothing as the other settings are (Ambient occlusion while Ray
tracing draws it, Global illumination without Ray tracing) is greyed, there and
in the engine's own options, and says why beside the list: `viewer/idle.h`, by
the settings' ids, so every game has it. Its value stays as it was.

The first page, Experience, is how the game is played (`viewer/experience.h`):
the PC edition, as above, or the arcade original, with no splash and no main
menu (the game from its attract; Esc still pauses), in 4:3 and with nothing
added to the picture. It changes at once, the game going on, and the pause then
asks whether to start again in it. The arcade original's pause has two entries
of its own: RESTORE ORIGINAL (its picture as it first is) and BACK TO PC
EDITION. It starts on a dark screen, with no LOADING. Each keeps its own
picture (`arcade_<id>` in `save/settings.ini` is the arcade original's); the
sound, the controls and the guns are the same for both. The extras a game
starts with (`NicoGame::extras`) are the PC edition's.

The game gives the frontend its title, its credit line and what it has of
these files in its `res/menu/`, all optional:

| File | What it is |
|---|---|
| `background.png` or `.jpg` | the picture behind the menus |
| `backdrop.ini` | what moves in that picture. Without it, it only breathes and drifts a little |
| `background_front.png` | what of it is in front, white on black, in the same proportions (half its size is enough) |
| `background_flow.png` | what of it the `flow` line below may move, the same way. Without it, all of that line's ellipse |
| `logo.png` | the game's logo (without one, its title in letters) |
| `splash.mp4`, `splash.png` | the splash, and its picture where Windows cannot play the video |
| `maker.png` | who made the program, at the foot of the main menu |
| `music.mp3` | the main menu's music, played round and round. Without it, `data/menu_music.wav`: a tune of the game's own that its build may take from the player's ROM (`cmake/nico_menu_song.cmake`, Model 3 games) |
| `theme.ini` | the menus' colours and ribbon, so that a game's menus are its own |

`theme.ini` has a line for each thing it changes (`name = value`; `#` before a
remark); what it leaves out stays as The Lost World's gold and amber:

| Name | What it is |
|---|---|
| `ribbon` | `glow` (what is chosen lies on a glow) or `bar` (on a solid leaning bar in a thin outline) |
| `lean` | how far the titles lean to the right, 0 to 0.4 of their height |
| `ribbon_colour`, `ribbon_line` | the ribbon's colour and its bright edge or outline |
| `title_top`, `title_bottom`, `title_edge` | the titles' letters from top to foot, and their outline |
| `chosen_top`, `chosen_bottom`, `entry_top`, `entry_bottom`, `entry_edge` | the entries' letters, the chosen one's and the rest's |
| `text`, `text_dim`, `text_faint`, `value`, `heading`, `about` | the options' letters |
| `accent`, `accent_lit`, `trough`, `line`, `panel` | the options' ribbon, bars, lines and side panel |
| `pointer`, `hint`, `tagline`, `foot` | the arrow, the line below an entry, the lines below the logo, the small print |

A colour is six hexadecimal digits (`D80A0A`). A value that is not one is ignored.

`backdrop.ini` brings the picture behind the menus to life, drawn over it by
one shader (`render/shaders/living_picture.frag`). Places (`x y`) are fractions
of the picture from its top left; sizes are fractions of its height; times are
seconds. Each line is optional and has all its numbers:

| Line | What it does |
|---|---|
| `zoom = x y breath drift` | the picture grows and shrinks by `breath` about a place that stays, and drifts |
| `float = height seconds tilt x y` | what is in front goes up and down over the rest and tilts (radians) about a place |
| `parallax = size follow` | what is in front and what is behind go opposite ways by `size` (0.05 at most), by themselves or, as `follow` goes from 0 to 1, with the pointer |
| `fire = x y half-width half-height strength` | that part burns: it swells, boils, flares up and lights what is around it |
| `embers = strength` | sparks thrown by the fire, behind and before what is in front |
| `haze = strength colour` | haze rolling over what is dark and behind |
| `flow = x y half-width half-height from-x from-y strength seconds` | that part flows away from a point: traffic, water, clouds. `background_flow.png` keeps it off what is beside |
| `glow = x y radius colour strength seconds` | a glow with rays behind what is in front, beating |
| `glint = seconds` | a glint crosses what is in front that often |
| `lamp = x y radius colour strength seconds starts` | a lamp that flashes, up to 8 of them; `starts`: where in its beat, 0 to 1. 0 seconds: it stays lit |

The fire, the flow, the glow and the haze never touch what is in front, which
`background_front.png` tells. A line that is not understood is named in the
program's output and ignored.

MAIN MENU in the pause menu is the main menu at once, for a game that can go
back to where it was before it began (`go_home`). A game is started once in a
run of the program, so for one that cannot the program ends and starts again
at its main menu. What it keeps is in the game's
`save/`: `settings.ini`, `controls.ini`, the cabinet's memory and
`pipeline_cache.bin`. The same game opened in NicoEngine.exe keeps its own in
`save/nico_engine/`, so neither changes the other's.

Both programs are the same files (`cmake/nico_viewer.cmake` lists them);
`viewer/program.h` holds what differs. No game's sources are needed to make
a game's program, Sega Rally 2's included.

## What version 5 adds: how a pad's buttons are named

The engine names and draws a pad's buttons as on an Xbox pad (A, B, LB, RT)
or as on a PlayStation pad (cross, circle, L1, R2): as the players chose on
the Editor page (Button prompts; Menus in a game's own program), or, left on Auto, as the pad in their hands
has them (SDL tells a DualShock's or a DualSense's by the cross on its bottom
button). Its menus' help shows the pad's buttons, drawn (`res/pad`), once a
pad drives them, and every setting or line that names one follows the style.

`NicoHost::pad_style` (`NicoPadStyle`), read only of a host whose
`api_version` is 5 or more, tells a game that writes or draws a pad's
buttons the style to name them in now, from any thread. The buttons are
still positions: `NicoPadState`'s bit 0 is A on the one and the cross on the
other.

## What version 4 adds: the light guns' force feedback

The programs that fire a light gun's recoil and rumble (a GUN4IR's, an
OpenFIRE's, a Sinden's), Hook Of The Reaper and QMamehook, listen to MAME's
network outputs. The engine's `modules/light_gun_outputs.h` speaks them for
any game played with the light guns, as Virtua Cop 2's and The Lost World's
own windows do (their `game_outputs.h`, which it unites): the recoil at each
bullet, a jolt at each life lost, the lives, the bullets and the START
lamps, with DemulShooter's names. The players turn it on with Gun outputs,
on the page Gun test; the host opens its server on 127.0.0.1:8000 while the
game runs.

- Two members at the end of `NicoGame`, read only from a game whose
  `NicoGameInfo::api_version` is 4 or more: `gun_outputs_game`, the name the
  programs know the game by (its ROM set's, as MAME's and Supermodel's;
  `NULL`: it gives none), and `gun_outputs_have`, what it shows beyond the
  lives, the hits and the lamps (`NICO_OUTPUTS_SHOTS`: the bullets it counts,
  which the recoil follows; `NICO_OUTPUTS_AMMO`: the bullets in each gun,
  whose fall the recoil follows when it counts none; `NICO_OUTPUTS_CREDITS`).
- `NicoHost::gun_outputs`, which the game calls at each of its frames, on
  its own thread, with what it shows of its players (`NicoGunOutputs`), and
  whether a game state was put back since the last one (no shot or hit is
  read from the jump). The pulses are timed in those frames, as in the
  games' own windows.

The Lost World and L.A. Machineguns give it.

## What version 3 adds: the weather

The renderer lays a weather over a game's light outdoors (the Effects page's
Weather, Rain and Lightning). Two members at the end of `NicoGame`, read
only from a game whose `NicoGameInfo::api_version` is 3 or more (a table of
version 2 ends before them), either one `NULL` where the game has none:

- `weather`: the kind of weather the game asks for now (`NicoWeather`, the
  renderer's presets: sunny, cloudy, fog, rain, storm; `NICO_WEATHER_OWN`:
  its own light). Shown where the player leaves the Effects page's Weather
  to the game.
- `weather_heard`: after each picture, what of the renderer's weather the
  game hears (`NicoWeatherHeard`): how much of its rain falls, the
  lightning strikes begun so far and the last one's id, for the game's own
  rain and thunder.

The Lost World hears it (its PC edition's rain loop and thunder, its
setting Weather sound); it asks for no weather, as its cabinet's game has
none.

## What version 2 closed (The Lost World's audit)

The pilot moved The Lost World's side into the game (its `src/engine/`,
`docs/NICOENGINE.md`) and its light guns into an engine module, and found
what version 1's header could not say. Version 2 has it:

- **Settings** (`NicoSetting`): the kinds `NICO_SETTING_KEY` and
  `NICO_SETTING_PAD_INPUT`, and `initial`, `fixed`, `hint`, `unit`.
- **A cabinet's buttons** (`NicoCabinet` in `NicoControls`): coin and START
  for each player, TEST and SERVICE. A gun (`NicoGunState`) says whether it
  aimed anew this frame (`aims`) and whether its player asks to join a game
  in progress (`join`).
- **What a gun module needs from the game** (`NicoGame::gun_needs`,
  `NicoGunNeeds`): who is in a game, how far beyond its screen the guns
  reach, and the boxes there are to shoot at, for a pad's aim assist. The
  game's rumble for a player that is hit goes through `NicoHost::rumble`,
  which shakes that player's pads as strongly as the players set it.
- **The modules are the host's**: it runs the gun module, owns its pages and
  a pad's vibration, gives each shot's and reload's rumble, and draws the
  sights (`nico::Sight`) over the picture: a game no longer hands them on.
  Still to come: a picture of a game's or a mod's own for a sight, chosen in
  the editor where the module is put on a game.

Still open:

- **The board's moments**: before each build, how wide the picture is and
  its light; after it, the built scene (The Lost World tells its stage
  select screen from it). They stay the Model 3 adapter's, in C++: from
  version 6 the adapter is compiled into the game's module with them, and
  only its frames cross.
- **Debugging switches**: the game's `LW_*` read by the files the engine
  compiles keep working; the host lists and sets a table's `NicoSwitch`es,
  but The Lost World gives none yet and nothing shows them. The
  engine's own `render/` reads only `NICO_*` switches, one table of them
  (`render/switches.cpp`, listed in `render/README.md`); their old `SR2_*`
  and `LW_*` names are still read for now, with a line in the console.

## Order

1. This file and the header (version 1).
2. One audit per game against the API, in its own thread: **The Lost World
   first** (the pilot), then Star Wars Trilogy, then Sega Rally 2. Each
   delivers the game's `src/engine/` and `docs/NICOENGINE.md`, in the game's
   repository.
3. The engine takes each game's side as it comes, and deletes its
   `model3/games/<game>/`.
4. With the three: one host for every game, no `model3/game_packs.h`, no
   stand-ins, and CI that pins the games' versions.
