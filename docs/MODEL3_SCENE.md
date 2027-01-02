# The Model 3 scene kit

`model3/scene/` turns what a Model 3 game's board publishes (the Real3D's
memory of each closed frame, its texture RAM and the 2D layers' memory, see
[MODEL3_BOARD.md](MODEL3_BOARD.md)) into the scene the engine's Model 3
adapter reads (`model3/real3d_frame.cpp`), and draws the 2D layers. Until now
every game brought its own builder in its `src/video`; a game that starts on
the kit brings none.

It names no game. It began as The Lost World's builder, the one that already
drew with the engine's renderer alone, with what was that game's own left
out or made a choice its side for the engine asks for.

## What is in it

| File | What it is |
| --- | --- |
| `r3d_scene.*` | The builder: walks the Real3D scene graph of a frame (viewports, nodes, matrices, models from polygon RAM or VROM), gives vertices in view space grouped by viewport and pass (opaque, see-through, the faces its back-face test leaves out), pairs each model with its place in the frame before (for Motion Smooth) and marks what the adapter reads (a model's instance, its path in the graph). |
| `adapter_scene.h` | The scene it fills: the vertex, the viewport, the models drawn (`R3DInstance`) and the `R3D_*` marks. |
| `r3d_world.*` | Which viewport shows the world, where its camera is, and how far into the distance scenery that has just appeared has faded in. |
| `r3d_screen.*` | Two choices a game may ask for: its cinematics' black bars taken out (`set_remove_letterbox`) and a counter drawn in 3D at a side of the 4:3 screen marked to go out to that side of a wide picture (`set_hud_edges`). Both off until the game's side asks. |
| `tilegen.*` | The 2D layers (the tile generator): four planes over and under the 3D, their palette, scroll and priorities, as pictures. |
| `sky_pack.*`, `sky_procedural.*` | Skies: the tile layers behind the 3D found and kept as whole pictures, and skies drawn anew with soft clouds (the same as the renderer's `shaders/sky_procedural.glsl`). |
| `texture_pack.*`, `text_hd.*`, `pack2d.*` | A game's art packs: textures, sharp letters and 2D pictures in the place of the game's own, found by the hash of what they stand for. |
| `r3d_state.h`, `runtime.h` | The board's memory and the names the adapter reads it by (`g_r3d_latest`, `g_video_vram`, ...), the board kit's own. |

## What a game gives it

A game's side for the engine (`src/engine/`, [GAME_API.md](GAME_API.md))
names `scene` in `NICO_GAME_KIT` beside `board` and `sound`:

    set(NICO_GAME_KIT board sound scene)

and its `game_scene.h` says what it wants of the builder (`setup_builder`:
the cinematics' bars, the HUD's sides, the back faces kept for the
adapter's traced shadows) and what is its own in the picture (its rain, its
bands at the sides of a wide picture, its skies). Files of its own besides
(`NICO_GAME_ADAPTER_SOURCES`) are still taken from its `src/video`, and its
`src/engine` comes before the kit on the include path, so a game may put a
`look.h` there.

A game whose HUD goes out to the sides (`bands`) over something of the lower
pair of tile layers that is not to part with it gives its `game_scene.h` a
`split_planes(const nico::Picture&)` that says when: the frame then has the
two planes apart (`nico::Frame::over_upper`, `over_lower`), its `bands` are
asked of the upper one, and the lower one stays whole and goes on to the
sides. **LAM** asks for it: static covers a player's half of the screen as
they are hit, under the HUD. Where the lower plane has a thing the game put
over a place of the world, a `lower_once(const nico::Picture&, float& across)`
beside it says so, and how many pixels farther to the right it goes than where
the game's 4:3 screen kept it (`nico::Frame::over_lower_once`): **LAM**'s
points of an enemy brought down.

A game that draws its people and vehicles in viewports of their own, over the
world and with its camera, says which those are in `setup_builder`
(`builder.set_beside_world`): what they hold is marked as the world's, so it
casts the sun's shadows, takes them, and is lit by the sun the world has. Its
effects stay out. **LAM** asks for it (`holds_people`).

A game that draws some shadows as solid black polygons of its models, no
different one by one from a dark window, gives its `game_scene.h` a
`model_shadow(const R3DVertex&)` that says which could be one. The adapter
then marks as drawn shadows (`NICO_MAT_DRAWN_SHADOW`) those that are the whole
of their model, or that lie flat at the foot of a thing that stands over them
(`model3/model_shadows.h`). **LAM** has it, for its bikes and cars.

A game may leave its people and cars a little over the ground, which its own
black patches hid and a cast shadow shows. One that defines
`ground_snap(const R3DScene&)` in its `game_scene.h` has them set down: it
gives the world's units in a metre while it wants it so, 0 otherwise (LAM:
with the sun's shadows on, never in the arcade's picture). What touches goes
down together, by the gap to the highest ground under it, up to 45 cm; from
there to 1.2 m less and less, and past that it flies, until it has landed. A
machine whose lowest point is a turning blade is left where it is
(`frame/ground_snap.h`). The game's own hit tests do not move

The renderer casts no sun shadow from what begins over 35 m above the ground
round the camera (a canopy or a cloud would put the whole picture in the
dark), and that ground is an estimate: under a camera that flies over a city
it goes up and down with the roofs, and the shadows of towers came and went. A
game that defines `steady_casters(const R3DScene&)` in its `game_scene.h` has
each thing told once, when it is first seen, whether it casts one, and it
keeps that (`frame/steady_casters.h`). It gives a `nico::CasterRule`: the
world's units in a metre (0: off), the height, and, if it has one, the model
of a roof the player comes to, whose own things cast their shadows on it.
**LAM** asks for it with the sun's shadows on. `NICO_STEADY_CASTERS=0`, set
before starting, goes by the height alone, to compare

An arcade board draws a blast as a flip-book, a picture or a ball of polygons
that shows its next page every frame. A game that defines
`blasts(const R3DScene&)` in its `game_scene.h` has its explosions, hits and
smoke drawn anew by the renderer (`frame/blasts.h`): it gives a
`nico::BlastRule`, a function that says of a texture whether it is one of those
pages, of what (fire, a hit, smoke, embers) and which (no function: off), how
many frames it stays and whether other things are drawn with it too, the
world's units in a metre, and its frames a second. The
game's pictures shrink to points and the new ones go in a view of their own,
lit as the world. Each then goes on by its own clock to the end of its book,
although the board leaves a page out or drops it to make room: list every page,
or the game's picture shows in its place for a frame. A game asks for the switch with `NICO_TOUCH_EXPLOSIONS` and
has it start on with `NICO_EXTRAS_EXPLOSIONS`. **LAM** has it in its PC
edition, never in the arcade's picture

A board's sea is a flat picture with small see-through tiles of waves over it,
which cross one another and flicker. A game that defines `water(const
R3DScene&)` in its `game_scene.h` has it drawn anew (`frame/water.h`,
`render/shaders/water.glsl`): it gives a `nico::WaterRule`, the picture all of
its sea has (none: off), the model of the flat part, which says where the sea
is and how high, the world's units in a metre, its frames a second and its
colours. The game's sea shrinks to points and one mesh about the camera goes in
its place, with waves that rise and fall, the sky and, with ray tracing, the
scenery mirrored in it, the sun's glitter and foam. What the game leaves on its
sea goes on those waves: list the pictures of its foam in `lies` and those of
its spray and wakes in `rises`. A game asks for the switch with
`NICO_TOUCH_WATER` and has it start on with `NICO_EXTRAS_WATER`. **LAM** has it
in its PC edition, in the one stage over a bay

A place that has air of its own says so with `clear_air(const nico::Frame&)`:
where it answers true the engine's distance haze is off, whatever the player
has on. **LAM** does so over that bay, where the game's own fog is thick already

A game that draws its sky as a model of its world, a dome around the camera,
says which with `sky_model(const R3DScene&)` (0: none): the engine's sun and
shadows leave it alone (`frame/sky_model.h`). **LAM** has one over that bay, of
312 triangles; its other stages' skies are 2D layers

## Motion Smooth

The scene kit uses `model3/motion/vertex_motion.h` automatically. A game with
its own builder can add `motion` to `NICO_GAME_KIT` for the DLL and use
`NICO_KIT_MOTION_INCLUDE` (also in `NICO_KIT_INCLUDE`) from `model3/kit.cmake`
for its standalone build. Both can then include `vertex_motion.h`. The custom
builder still decides which models qualify and when the camera is tracked.

Keep one `model3_motion::VertexMotion` per builder. Call `rigid.begin_frame`
on every build, including empty scenes. After pairing repeated instances,
call `rigid.observe` for rigid VROM scenery using a key made from the
viewport, node path and complete LOD table. Check `rigid_basis` before
normalising the axes. Builders that only need rigid transforms can still
use `RigidMotion` directly.

Call one of the following once per build, before reordering the vertices.
Both take the scene, instances grouped by viewport, keys and a predicate
that identifies scenery. Exclude actors and independently moving effects.
The high 32 bits of each key are the instance id.

* `link_vertices` accepts separate visible and back key lists.
* `link_polygons` accepts one list, visible keys followed by back keys.
  The low three bits number consecutive corners starting at zero. It
  indexes the first corner and checks the complete key of each match.
  It swaps the key buffer with last frame's, so clear it before reuse.

Both fill `prev` and return the visible and total counts of moved vertices.
The history includes back faces, rejects excessive turns and allows twice
the normal travel only for tracked scenery two ticks apart.

### Triangle index for vertex history (phase 3A)

Games using the scene kit can call `b.prefer_triangle_index()` in
`game::setup_builder`. A custom builder can call the same method on its
`VertexMotion` at construction. This selects the smaller index for
`link_vertices` in that builder only. Other builders keep the per-vertex
index. The separate `link_polygons` path is unchanged.

Set `NICO_R3D_MOTION_TRIANGLES` before starting the game or host to override
the choice. Use `0` for the original index or `1` for triangles. An unset
or empty variable leaves the choice to the game. Other values select the
original index. Each builder reads the variable once at construction.
Rebuild the game module with this header to pick up the change.

The three low bits of a corner key run from 0 to 2 for the first triangle
and 3 to 5 for the second triangle of a quad. Each triple needs one entry.
A repeated face keeps the first occurrence of each triple across visible
and back faces. If the stream includes an incomplete or reordered triple,
the builder indexes every corner for that frame. The next frame reads
whichever format was actually written. `indexed_triangles()` reports
whether the last build stored a compact index.

For an A/B run, keep mesh replay and upload reuse fixed and alternate
`0` and `1` with a fresh `NICO_R3D_PROFILE` prefix for each run. Leave
`NICO_R3D_PROFILE_VERTICES` unset. Compare `link_vertices_ns` and total
`build_ns` on matching game frames. Verify hashes of current and previous
positions and back faces with the same inputs, including skipped frames.

## Compact world tracking (phase 3B)

The scene kit keeps the original world tracker by default. A game can call
`builder.prefer_compact_world()` in `setup_builder` before the first tracked
frame. Repeating setup preserves the history. Once tracking starts, the
choice is fixed, even across empty frames and camera cuts.

Each tracker reads `NICO_R3D_WORLD_COMPACT` once at construction. Unset or
empty uses the game's preference. Set it to `0` for the original tracker
or `1` for compact history. Other nonempty values use the original tracker.
Rebuild the module to pick up a new preference. Games with their own world
tracker need a separate integration.

The compact tables keep placements and recent scenery in reusable rows.
The model occurrence counters also identify scenery on the next frame.
Matching by instance key still takes precedence on ties. The ground pass
collects squared distances from the same opaque triangles used previously.
The selected 95th percentile is converted back to distance before the
existing clamp and smoothing.

The places where each model stood in the last two seconds are kept by
coordinate (`model3_world::PlaceList`) and gone through four at a time. A tile
of the ground that a game draws eighty times over, each frame somewhere else,
leaves ten thousand of them, and they used to be compared with one another:
70 ms in a frame of LAM. Now only what the newest frame drew is.

Compare `world_track_ns` and `build_ns` on the same frames with a fresh profile
prefix per run. Keep the triangle index, mesh replay and upload policy fixed.
Check camera position, world axes, ground, draw distance and fade flags as
well as Motion Smooth positions, including across cuts and skipped frames.

## Pairing repeated models (phase 3C)

The kit and custom builders can use `model3/motion/copy_pairing.h`. Keep
one `model3_motion::CopyPairing<R3DInstance>` per builder. Call
`pair(viewport_instances, keys, back_keys, r3d_mix_key)` once each build,
including empty builds, before rigid tracking and vertex linking. It
updates the instance ids and both key streams in place. Each instance
supplies its key, path and three-component origin.

Builders with extra history fields can use
`model3_motion::CopyMatcher<Instance, Previous>` directly. Keep the matcher
and a `model3_motion::CopyRemap` per builder. Call
`match_paths(viewports, previous, remap, mix)` on every build. It reads
`key`, `path` and `origin` from both types, clears the map and assigns
new keys to the current instances. Apply any game-specific recovery to
the instances and map before calling `model3_motion::remap_copy_runs`
once per vertex key stream when the map is nonempty. Map original keys
straight to their final values. Save the corrected instances for the
next frame, clearing history on an empty build.

The scene kit keeps reference storage and per-corner lookup by default.
Games can call `builder.prefer_fast_copy_pairing()` in `setup_builder`.
Custom builders can call `copies_.prefer_fast()` on their pairing object.
The fast path reuses the candidate buffer, keeps assignments in bounded
arrays and looks up each consecutive run of an instance id once.

Each builder reads `NICO_R3D_PAIR_COPIES` once at construction. An unset
or empty value uses the game's preference. Set it to `1` for fast pairing
or `0` for the reference. Other nonempty values select the reference.
Repeating setup preserves the override and pairing history. Both paths
pair copies. `fast_copy_pairing()` reports the effective choice.

Both paths consider the same pairs in the same order, halve the distance
for a matching id and sort by distance alone. A group larger than 64 in
either frame keeps its original ids. The low 32 bits of every visible
and hidden corner key are preserved. Compare `pair_copies_ns` and
`build_ns` on matching frames with triangle indexing, world tracking
and upload reuse held fixed.

## Direct output and triangle linking (phase 3D)

The kit keeps both optimizations off until a game calls
`b.prefer_direct_emit()` or `b.prefer_batch_triangles()` in
`game::setup_builder`. A custom builder can opt in on its own
`BuilderOption` and `VertexMotion`. Each setting is independent.

Each builder reads both variables once at construction. Unset or empty
uses the game's default. Set either to `0` for the reference path or
`1` for the optimization. Other nonempty values select the reference.
Repeating setup leaves launch overrides and motion history intact.

* `NICO_R3D_DIRECT_EMIT=1` lets the walker append opaque and kept back
  vertices and their keys directly to the scene buffers for each viewport.
  Translucent faces are still staged until the opaque range is complete.
  Adjust instance ranges back to viewport-local offsets before tracking.
  The previous frame's counts plus one eighth are a reservation hint for
  fresh output buffers, never a limit.
* `NICO_R3D_LINK_TRIPLES=1` processes complete triangles together when
  both frames have a triangle index and the visible list ends on a
  triangle boundary. Each corner still has its own scenery classification,
  travel limit and movement count. Turns, duplicate keys and transitions
  between visible and hidden faces follow the same rules as before.
  Position history uses a second reusable array (12 bytes per corner at
  the retained capacity) so the next frame can be recorded in the same
  pass. Missing history, irregular frames, split triangles and the original
  per-vertex index use the existing loop. Polygon linking is unchanged.
* `NICO_R3D_FAST_LINKS=1` turns on fast triangle linking (phase 4D,
  #225 and #226). It skips the key lookup for fully rigid scenery and writes
  each previous position once. Mixed triangles still use the exact key
  for non-scenery corners. All corners still populate the next history.
  Use this only if the scenery predicate is pure and reads current data
  independently of `prev`. The option is read at builder construction.
  A game can call `b.prefer_fast_links()` in `game::setup_builder` or
  `VertexMotion::prefer_fast_links()` in a custom builder. The choice
  applies only to that builder. The engine default remains off; SWT, TLW
  and LAM all ask for it (see "Where the games stand"). Set
  `NICO_R3D_FAST_LINKS=0` to force the original linker or clear the
  variable to follow the game's choice. Fast linking has no effect
  without triangle indexing and batch linking.
  A scene of 60,000 corners or more is linked in three parts beside each
  other, so the scenery predicate is called from more than one thread.
* `NICO_R3D_FACE_PAGES=1` looks for the previous faces by groups (phase 6H).
  One search covers 16 consecutive faces of an instance in one pass, and
  the next faces of the group are read from it. The first use of a repeated
  key still wins. A frame with fewer than four triangles for each group, or
  with keys out of order, is indexed as before. It needs the triangle index.
  A game asks for it with `b.prefer_face_pages()` (or
  `VertexMotion::prefer_face_pages()`), and `0` turns it off again. LAM
  asks for it.

For timing, compare `walk_ns`, `link_vertices_ns` and `build_ns` on the
same frames with mesh, tracker, copy pairing and upload settings fixed.
Compare vertex bytes including previous positions and hidden faces.
Rebuild the module or standalone game with the new headers.

Direct output lends the walker the scene's own vectors
(`model3_mesh::ViewportPass`, `viewport_pass.h`): `begin` swaps the
staging vectors with the scene's and `finish` swaps them back, so no copy
is made. With the switch off, `finish` appends the staged range as before.
Only the first viewport then starts at zero, so `localize_ranges` moves
each instance's ranges back to the start of its viewport before world
tracking and motion read them. `model3::BuilderOption`
(`builder_option.h`) is the shared rule for these launch switches: it
reads the variable once, `1` turns it on, any other nonempty value turns
it off, and `prefer_enabled()` only changes a builder that was left to
the game.

### Where the games stand (22 December 2026)

SWT pins 2064332 (#238); TLW and LAM pin 81b7d37 (#229). Nothing in the
scene builder changed between the two. All three use every phase by
default, fast triangle linking included. Each one can be turned off on its own with
its `NICO_R3D_*` switch.

- **TLW**: both `LostWorld.exe` and `nico_lw.dll` (TLW #324, update 53).
  TLW's own builder turns the triangle index, fast copy pairing, direct
  output, triangle linking and fast links (TLW #323) on in its constructor.
  Its compact world tracker is TLW's own (TLW #313).
- **LAM**: `nico_lam.dll` asks for all of them in `game::setup_builder`
  (LAM #21 and #23), after mesh replay. LAM is still in development. Since
  phase 6 it also asks for the faces by groups, for resident meshes and for
  its placements (`docs/GAME_API.md`).
- **SWT**: both `StarWarsTrilogy.exe` and `nico_swt.dll` (SWT #213,
  update 45; engine #238 since SWT #228, update 46). SWT keeps its own scene builder and camera tracking: mesh
  replay, the triangle index, compact world history (its own tracker on the
  kit's `FrameTable`), fast copy pairing (followed by its own recovery of
  Hoth scenery that changes viewport), direct output, triangle linking and
  fast links (SWT #209). Its timings are measured apart (see "Star Wars
  Trilogy, measured apart" and "Phase 4" below).
- A kit game that asks for nothing keeps every reference path.

Set `NICO_R3D_DIRECT_EMIT=0` or `NICO_R3D_LINK_TRIPLES=0` before starting
the game or host to turn one off. The other stays on.

### Results

Windowed at 120 Hz with Motion Smooth on, three scenes, the reference
paths (3C) against both optimizations (3D). Mean CPU scene build time:

| Scene | Pairs | 3C, ms | 3D, ms | Reduction | p95, ms | GPU per image, ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| LAM, Los Angeles (3D frames 5172 to 6172) | 1,995 | 7.751 | 6.163 | 20.49 % | 11.711 to 9.313 | 1.214 to 1.212 |
| TLW Stage 1 forest (26441 to 27441) | 1,001 | 4.089 | 3.081 | 24.67 % | 4.383 to 3.340 | 1.501 to 1.499 |
| TLW Stage 4 boss, polygon RAM (11408 to 12408) | 1,001 | 1.837 | 1.420 | 22.68 % | 2.931 to 2.236 | 1.427 to 1.427 |

![Phase 3D, CPU scene build time against 3C](img/real3d_phase3d.svg)

Pairs are scenes built in both modes (LAM ran two rounds in opposite
orders, TLW one pair per scene). The p95 also fell in all three scenes.
Mean GPU time per image changed by less than 0.2 %. These are CPU scene build times, not frame rates: with vsync the
game already runs at the monitor's rate. Engine tests: 37/37. TLW: 25/25.

The paired headless run in #220 (same inputs for both builders, order
alternated, 1,001 frames per window) gave 7.79 to 5.34 ms for LAM
(-31.47 %), 3.68 to 2.72 ms in the forest (-25.97 %) and 1.59 to 1.17 ms
in Stage 4 (-26.46 %). Current positions, previous positions and back
faces matched on all 42,299 frames, and the world traces byte for byte.
A seeded test compared per-vertex, indexed and batched linking on 30,000
synthetic scenes (2,978,571 corners) without a mismatch.

## Real3D optimization results (phases 1 to 3D)

Where each phase acts in a build, in the builder's order (the
`NICO_R3D_PROFILE` column of each stage, see phase 2B below):

```
Real3D memory of a closed frame
  │
  ▼
walk_ns ─────────── scene graph walk, models decoded and placed
  │                   phase 1   mesh replay (NICO_R3D_MESH)
  │                   phase 3D  direct output (NICO_R3D_DIRECT_EMIT)
  ▼
world_track_ns ──── world viewport, camera, ground, draw distance
  │                   phase 3B  compact history (NICO_R3D_WORLD_COMPACT)
  ▼
viewport_sort, letterbox, hud, texture_pack
  │
  ▼
pair_copies_ns ──── repeated models keep their ids
  │                   phase 3C  fast pairing (NICO_R3D_PAIR_COPIES)
  ▼
rigid_ns ────────── rigid scenery across detail changes
  ▼
link_vertices_ns ── previous position of every vertex (Motion Smooth)
  │                   phase 3A  triangle index (NICO_R3D_MOTION_TRIANGLES)
  │                   phase 3D  triangle linking (NICO_R3D_LINK_TRIPLES)
  ▼
R3DScene ──▶ renderer: one vertex upload per scene serial
                      phase 2A  upload reuse (NICO_R3D_REUSE_UPLOADS; 5A in SWT's .exe)
```

This is the kit's order. TLW's own builder pairs copies and links
vertices right after world tracking and letterbox removal, then places
its HUD, sorts and marks texture replacements, because its standalone
HUD splits viewports.

Phases 1.5 and 2B added the measurements (`NICO_R3D_PROFILE`) and change
nothing in a build. Phase 2A saves CPU copies in the renderer, not build
time. In 2B, before 3A, vertex linking was 48.33 % of LAM's windowed build
time, 44.03 % of the forest's and 36.81 % of Stage 4's, world tracking
16.24 %, 14.76 % and 14.48 %, and copy pairing 8.66 %, 8.44 % and 6.57 %.

Each phase was measured on the same three scenes with its own before and
after runs. Absolute times from different sessions do not line up
(other binaries, a live LAM run, and phase 3B mostly at 60 Hz), so the
cumulative figure is an **estimate**: it multiplies each phase's own
ratio and never adds the percentages. No single run measured the first
and the last state under the same conditions. Ratios come from the
original data at full precision (phase 1 from every frame of its runs,
3A and 3B from the four-decimal means of their reports, 3C and 3D from
`timings.csv`, rows `group=all`, `sample=matched`, `metric=build`); the
tables round ms to three decimals and percentages to two.

| Phase | Measured as | LAM, ms | TLW forest, ms | TLW Stage 4, ms |
| --- | --- | ---: | ---: | ---: |
| 1, mesh replay (#207, #208) | headless, 3 runs | 11.374 to 10.035 (-11.77 %) | 6.085 to 5.414 (-11.03 %) | 2.332 to 2.043 (-12.39 %) |
| 3A, triangle index (#213, #214) | windowed 120 Hz, 3 pairs | 9.453 to 7.689 (-18.66 %) | 5.544 to 4.600 (-17.03 %) | 2.135 to 1.992 (-6.70 %) |
| 3B, compact world (#216, #217) | windowed, 3 pairs (mostly 60 Hz) | 9.090 to 8.333 (-8.33 %) | 4.711 to 4.567 (-3.06 %) | 2.028 to 2.003 (-1.23 %) |
| 3C, fast copy pairing (#218, #219) | windowed 120 Hz, 3 pairs | 7.230 to 6.896 (-4.62 %) | 4.444 to 4.229 (-4.85 %) | 1.915 to 1.845 (-3.70 %) |
| 3D, direct output and triangle linking (#220, #221) | windowed 120 Hz, 2 pairs (LAM) or 1 | 7.751 to 6.163 (-20.49 %) | 4.089 to 3.081 (-24.67 %) | 1.837 to 1.420 (-22.68 %) |
| **Estimate since phase 1, chained** | | **×0.4989, -50.11 %** | **×0.5129, -48.71 %** | **×0.6012, -39.88 %** |
| **Estimate since 3A, windowed only** | | **×0.5654, -43.46 %** | **×0.5765, -42.35 %** | **×0.6863, -31.37 %** |

![Estimated cumulative Real3D CPU scene build time index](img/real3d_cumulative.svg)

By this estimate, a build that took 100 before phase 1 now takes about
50 in LAM, 51 in the forest and 60 in Stage 4: about twice as fast in
LAM and the forest. Summing the percentages would claim 63.88 %,
60.64 % and 46.69 %, which is wrong.

The p95 of the build time fell in every windowed phase (ms, before to
after):

| Phase | LAM | TLW forest | TLW Stage 4 |
| --- | ---: | ---: | ---: |
| 3A | 12.333 to 9.601 | 6.206 to 4.922 | 3.730 to 3.159 |
| 3B | 12.858 to 12.034 | 5.587 to 5.421 | 3.168 to 3.095 |
| 3C | 9.063 to 8.585 | 4.797 to 4.597 | 3.023 to 2.892 |
| 3D | 11.711 to 9.313 | 4.383 to 3.340 | 2.931 to 2.236 |
Phase 1 was measured headless and the rest windowed. The isolated pairing step fell by 58.12 %
(forest), 60.06 % (Stage 4) and 40.47 % (LAM) in the headless checks of TLW #314 and
LAM #18. In phase 3B, windowed `world_track_ns` fell by 41.20 % (LAM), 22.97 %
(forest) and 23.49 % (Stage 4). Every phase
kept the same current positions, previous positions and back faces as the
one before it.

### Star Wars Trilogy, measured apart

SWT left the six optimizations on by default on 17 December 2026:
direct output in SWT #203, then the other five in SWT #204 (update 43,
engine 681041b). Its own builder times itself with `SWT_FRAMELOG`, not the
kit's `NICO_R3D_PROFILE`, in the Yavin trench, not in the three scenes
above. These figures are **not** part of the cumulative estimate above
and must not be chained with it until SWT has equivalent baseline runs.
SWT's two PRs were measured in different runs, so they are not chained
with each other either.

| SWT PR | Measured as | Step | Before, ms | After, ms | Change |
| --- | --- | --- | ---: | ---: | ---: |
| #203, direct output | 1 A/B, 600 matched trench frames | scene preparation | 7.40 | 6.75 | -8.78 % |
| #204, last benchmark | 2 alternating runs per build at 120 Hz, 1,200 matched frames; the reference already had direct output, compact world and fast copy pairing | model preparation | 3.18 | 2.85 | -10.38 % |
| | | copy pairing | 1.97 | 2.17 | +10.05 % |
| | | full preparation | 6.72 | 6.63 | -1.43 % |
| #204, back faces kept (as the module does) | separate diagnostic test | Yavin builder | 7.33 | 7.73 | +5.37 % |

The reference build of #204's last benchmark already had direct output,
compact world history and fast copy pairing on. The -1.43 % is the
difference between those two builds, not the combined gain of the five
optimizations #204 turns on. Model preparation fell and copy pairing rose;
triangle linking is the main suspect for the rise, but no cause has been
shown yet. With back faces kept, as `nico_swt.dll` does, the diagnostic
builder was 5.37 % slower. Times are rounded to two decimals; the
percentages come from the original unrounded logs. These are local CPU
times, not frame rates.

Checks in #204: all 26 CTest cases passed in seven configurations (the
defaults, the reference paths, mixed modes and invalid overrides) with
MSVC Release; 18,856 frame builds across Yavin, Echo Base, Endor and the
second space stage, with and without back faces, showed no difference in
visible or hidden vertices, previous positions, motion counts or world
data against the PR's earlier head; another 4,376 Echo Base builds with
`NICO_R3D_MESH=check` found no mismatch; the 25 Hoth replay images
matched byte for byte; CI passed on Windows, macOS and Linux. Upload
reuse (`NICO_R3D_REUSE_UPLOADS`) stayed off then; SWT's `.exe` turns it on
by default since phase 5A (SWT #216).

### Phase 4 and the end of the Motion Smooth block (17 to 19 December 2026)

The Motion Smooth optimization block closed on 19 December 2026. Phase 4
added measurements (4B: SWT's scene profile and per-image GPU and
presentation timings, SWT #206 and #207), fast triangle linking (4D: #225,
#226) and a cheaper travel limit per vertex (#229:
`RigidMotion::travel_limit` takes the depth's magnitude with a sign check,
which lets MSVC drop two calls from the matched-corner loop). SWT also
trimmed its own widescreen fills (4F, SWT #210).

These figures come from CPU replays of recorded states, a different method
from phases 1 to 3D, so they are **not** chained into the estimate above.
Three things are kept apart:

**1. Scene builder** (CPU per scene; percentages as each PR computed them
from unrounded data):

| Change | What is timed | Scene | Before, ms | After, ms | Change |
| --- | --- | --- | ---: | ---: | ---: |
| #225, fast links | `link_vertices` only, median of 4 alternating passes | SWT Yavin / Hoth / Endor | | | -11.7 / -5.7 / -4.8 % |
| | | TLW forest / boss | | | -4.5 / -3.5 % |
| | | LAM Los Angeles | | | -2.3 % |
| TLW #323, fast links by default | full builder, mean of 4 medians | TLW forest | 2.350 | 2.314 | -1.53 % |
| | | TLW boss | 0.990 | 0.974 | -1.64 % |
| #229 through each game's pin | full builder, mean of 4 medians | SWT Yavin (SWT #213) | 5.909 | 5.787 | -2.06 % |
| | | SWT Hoth | 0.962 | 0.921 | -4.20 % |
| | | SWT Endor | 0.944 | 0.904 | -4.23 % |
| | | TLW forest (TLW #324) | 2.832 | 2.611 | -7.83 % |
| | | TLW boss | 1.150 | 1.077 | -6.35 % |
| | | LAM Los Angeles (LAM #23, with fast links) | 4.565 | 4.291 | -6.00 % |

SWT's 4F saved 20.7 % to 60.7 % of `r3d_widen_screen_fills` alone,
depending on stage and aspect, with byte-identical buffers on 4,701 states.

**2. Overall performance.** No frame rate gain is claimed for this block.
TLW #321 releases surplus prepared frames after a queue spike: after a
fast-forward to the boss, median resident memory went from 767.1 to
636.4 MiB (18 to 6 pool entries), presents per second stayed at about 118,
and preparation p95 rose from 6.7 to 7.9 ms (one run each). The renderer's
optional Performance shadow map (#227, 2048 x 2048; High stays the
default) lowered median GPU time per image from 3.00 to 2.47 ms in one TLW
boss run with ray tracing off. That is the renderer, not the builder.

**3. Full renderer integration.** TLW (`.exe` and module) and the SWT and
LAM modules draw with `render/`; `StarWarsTrilogy.exe` and SR2's `.exe`
still have their own renderer. TLW marks the Stage 1 gatehouse panels as
`Material::Surface::UnclippedCaster` (#228, TLW #322) so their sun shadow no
longer pops as the jeep climbs.

Validation: the six reference runs at 120 Hz (SWT Yavin, Hoth and Endor;
TLW forest and boss; LAM Los Angeles) kept geometry, previous positions and
movement counts; visual parity in 294 RGB comparisons (60 SWT, 234 TLW,
74 of them at the gatehouse with shadows); every scene state reached the
renderer (1,567 in SWT, 2,002 in TLW). SWT 29/29 and TLW 26/26 tests.

**What came next.** Phase 5 started on 19 December: SWT's `.exe` shares the
renderer's infrastructure piece by piece, and the modules upload only the
texture rows that change. It is renderer work, outside the builder figures
above: see [SHARED_RENDERER.md](SHARED_RENDERER.md#star-wars-trilogy-piece-by-piece-phase-5).
Still to do: the homogeneous benchmark battery for SWT, TLW and LAM, general
renderer optimization and the use of modern hardware.

## Local Real3D meshes (phase 1)

The kit builder can now keep a VROM model in local space across frames.
This is an opt-in CPU path. The renderer still receives the same expanded
vertices, pass ranges and motion history. The game API, shaders and Vulkan
buffers are unchanged. A game using the kit's `scene` gets this code when
rebuilt against this revision. A game with its own builder needs separate
integration, even if it already shares `motion`.

Games opt in individually. In `game::setup_builder(R3DSceneBuilder& b)`
in the game's `game_scene.h`, use this line for normal, silent replay:

```cpp
b.set_mesh_default(model3_mesh::Mode::Replay);
```

A custom builder can initialise its options with
`model3_mesh::environment_options(model3_mesh::Mode::Replay)`. Use
`options.mode` for decoding and call `draws.report(cache)` at the end of
the frame if `options.diagnostics` is true. The kit reads the environment
at construction and when setting the game default. Tests can still use
`set_mesh_mode` to force a mode regardless of the environment.

Set `NICO_R3D_MESH` before starting the host to override a game's default.

| Value | Behaviour |
| --- | --- |
| Unset or empty | Use the game default. Games without an opt-in still read directly. Normal replay keeps counters in memory and stays silent. |
| `off` or an unknown value | Read the model directly each time. No mesh or draw list is populated. |
| `check` | Keep drawing from the live read. Compare each cached polygon header, all four local corners, the polygon count and the end address with that read. A mismatch marks the draw as uncached and reports the first model and viewport for that frame on stderr. |
| `replay` | Read local polygons from the cache on the CPU, then apply the current instance state and use the existing passes. Other models still use the live read. |

Explicit `check` and `replay` runs report on stderr every 120 frames with
draws and on mismatches.
Mesh count and hits are totals since the last VROM binding. Draw, RAM,
fallback, checked and mismatch counts are per frame. In `check` look for
nonzero checked counts, increasing hits and zero mismatches. Compare the
same sequence with `off` and `replay` for the final picture. The checker
compares local data and cannot detect a bug common to both decodes.

### Lifetime and placement

- `r3d_mesh.h` and `r3d_mesh.cpp` keep a cache per builder. Call `set_vrom`
  whenever the immutable byte source changes, including a reload at the
  same pointer. This invalidates all mesh IDs. Bind once per run.
- Only complete, self-contained VROM lists qualify. Polygon RAM can change
  each frame. A list starting with shared corners can depend on the previous
  model. Both take the direct path. Cached polygons include discarded ones
  to preserve motion keys and the last corners inherited by the next model.
  The cache stops admitting entries at 65,536 addresses or 64 MiB of
  polygon storage. A miss beyond either limit takes the direct path.
- `r3d_draw_list.h` keeps one draw per recorded instance until the next
  build. A draw carries the full placement matrix, scale, texture offsets
  and page, colour-table address and alpha. Its mesh ID indexes
  `builder.meshes()` or is `model3_mesh::no_mesh` for a direct draw.
  Resolve the final motion key through
  `builder.instances()[draw.viewport][draw.instance]` after pairing.
  Viewports use build order, before sorting by priority. Mesh IDs are
  local resource handles and have no persistent entity meaning.

### Testing

`ctest -R '^model3_mesh$' --output-on-failure` exercises the builder on
synthetic memory without a ROM or graphics driver. It compares final vertex
streams (including previous positions and kept backs), checks reordered
copies, viewport priority, both passes, palette updates, shared corners,
RAM, mirrored VROM and rebinding. The stale-data test deliberately changes
VROM without rebinding and expects two mismatches on that frame.

## What comes next

Validate with a live kit game and a custom builder, then measure VROM
coverage and the cost of replay. Geometry residency on the GPU, dynamic
RAM invalidation and editor entities are later steps.

## Measuring the scene and renderer (phase 1.5)

Set `NICO_R3D_PROFILE` to a **file prefix** before starting a Release build.
Use an existing writable directory and a different prefix for each game and
run. The writer replaces the two CSV files for that prefix. With the variable
unset or empty there are no profiling files, clock reads for these metrics,
or run analysis. This switch does not change the mesh mode.

For example, in CMD in the game directory:

```bat
set "NICO_R3D_PROFILE=D:\runs\forest"
set "NICO_R3D_MESH="
LostWorld.exe
```

For a module, start the updated engine host with the updated module in the
same environment. The scene writer lives in the game module and the image
writer in the host. A headless scene benchmark only needs the first file.
Each file contains a header and integer samples. After a normal exit, from
the engine checkout, run for example:

```bat
python tools/model3/profile_report.py D:\runs\forest.scene.csv D:\runs\forest.render.csv --warmup 300
```

Use `--first` and `--last` for inclusive **3D frame** numbers. Warmup then
skips rows independently in each file. For an exact shared range with
Motion Smooth use the frame limits alone. Keep resolution, camera, motion,
weather, shadows and ray tracing fixed. Compare with an unprofiled run too.
Profiling adds clock reads, analysis and file I/O. These timings cannot
establish a change to the player's FPS.

### Scene rows

One row per build. `mode` is 0 for direct, 1 for check and 2 for replay.
`instances` counts the original model records, including those without visible
vertices. In direct mode there is no draw list, so cache and run metrics are
unavailable (zero). `ram` counts polygon RAM in all modes. `fallback` is
uncached VROM. `cache_meshes` and `cache_hits` are cumulative since binding.

- `cached`, `unique_meshes` and `repeated` count references with valid cache
  IDs, distinct IDs this frame, and their difference. A hit from an earlier
  frame alone does not indicate reuse within this frame.
- `opaque_candidates` counts cached records with opaque vertices and no
  translucent vertices. A run needs at least two adjacent candidates with
  the same mesh, viewport, page, texture offsets, colour table and alpha.
  Any other record breaks the run. `runs` counts such sequences, `grouped`
  counts all instances in them, and `longest` is zero when there is none.
  These are candidates before HUD splitting, per-face visibility, renderer
  materials and pass selection. Never interpret them as saved Vulkan draws.
- `build_ns` covers the builder before CSV analysis. It includes `walk_ns`
  (scene graph traversal), which includes `models_ns` (model processing
  including lookup, decoding, transformation and emission). Do not add them.
  For a separate detailed run set `NICO_R3D_PROFILE_VERTICES=1` to time
  each polygon's vertex loop, including positions, normals, UVs and copying
  attributes. `vertex_blocks` counts timed loops and `vertex_ns` sums them.
  This adds two clock reads per polygon and biases the timing of short loops.

### Timing the work after the scene walk (phase 2B)

The normal scene profile includes the following CPU intervals. Each stage
ends at a single clock reading. Builders can run the stages in different
orders. A skipped stage contributes zero. These intervals include timer
overhead, so very short stages can be close to the clock resolution.

| Column | Work |
| --- | --- |
| `world_track_ns` | Track world geometry and camera pose |
| `viewport_sort_ns` | Stable priority sort of viewports |
| `letterbox_ns` | Strip cinematic bars |
| `hud_ns` | Anchor the HUD, including viewport splits where applicable |
| `texture_pack_ns` | Resolve replacement slots for triangles |
| `pair_copies_ns` | Match repeated model instances and update their keys |
| `rigid_ns` | Begin rigid tracking and observe LOD instances |
| `link_vertices_ns` | Link previous positions for visible and back vertices, including the index and history |
| `post_other_ns` | Time from the last mark to the end of the build |

For each build, the nine intervals plus `walk_ns` must sum to `build_ns`.
The report checks every selected row and ranks the intervals by their
share of total build time. It also reads older CSVs without the breakdown.
Compare the means and p95 of individual stages. Percentiles of different
stages can come from different frames and do not add up.

A custom builder that only calls `walked()` and `finish()` attributes the
entire remainder to `post_other_ns`. Rebuild that game with the stage marks
in its own builder. Use the normal profiler without detailed vertex timing
for these comparisons. Keep headless and windowed measurements separate.

### Renderer rows

One row per full Vulkan recording. Multiple images can share a game `frame`
and scene `serial`. Keep their timings separate from builder samples.
The previous image is resolved on the next recording or at shutdown,
without a new GPU wait. `gpu_valid=0` means unavailable. GPU times reuse
the renderer's existing timestamps. `gpu_world_ns` excludes AO.
`gpu_uploads_ns` includes sky fields. `gpu_ns` runs through composition.

- `draws` counts the renderer's own vkCmdDraw calls, split by pass from
  `sky` to `compose`. Excludes external DLSS work, the editor UI and
  acceleration structure commands. Composition-only repeats contribute
  `repeat_draws` and `repeat_ns` separately to the preceding full image.
- `vertex_bytes`, `back_bytes` and `rain_bytes` are vertex data written
  to mapped buffers. `rt_bytes` covers ray tracing geometry and instance
  writes during preparation, including refits. Excludes resource allocation,
  textures and 2D layers. These are payload sizes, not measured bus traffic.
- `record_ns` times CPU command recording after target sizing and previous
  GPU results, excluding presentation and pacing. `upload_ns` is its upload
  section including texture and layer commands. The report converts ns to ms.

Start with a busy scene in LAM, the forest in TLW and a section of TLW
Stage 4 with polygon RAM. Check one image against a Vulkan capture when
available. Compare opaque pass counts with the number of candidates.
The current renderer can already draw an entire viewport's opaque range
in one call per pass. A per-model path could increase that count.

## Reusing the scene vertex buffer between images (phase 2A)

Set `NICO_R3D_REUSE_UPLOADS=1` before launch to test the renderer with
Motion Smooth. Any other value or an unset variable keeps the original
copies. This works independently of mesh replay and profiling.

The renderer writes the expanded scene vertices and shadow backs once
per scene serial. Interpolated images can read that same range. A new
`set_scene` always starts a new serial, even for a repeated frame number.
Keep the supplied scene immutable until the next call. An empty scene,
a buffer allocation or a change of range sizes invalidates reuse.
Generated rain still gets fresh vertices after the scene. An image that
edits the game's rain colours forces a full copy, as does the next clean
image. Ray tracing, 2D uploads, draw order and interpolation stay separate.

Compare alternating runs of the same build with the switch unset and set.
Use a different `NICO_R3D_PROFILE` prefix each time. In the render CSV,
`vertex_bytes` and `back_bytes` count actual writes. On a hit both are
zero and `reused_bytes` counts the bytes skipped. The report computes the
share skipped over these three columns alone. `vertex_copy_ns` measures
the CPU decision and any copies of these two ranges inside `upload_ns`.
A hit still includes timer overhead.

Check per-pass draws and captured output at matching scene and interpolation
positions. Compare mean and p95 for vertex copy, upload, recording and GPU
time. Include rain transitions, shadow backs, ray tracing and Motion Smooth
off. The scene CSV alone cannot detect stale data in the mapped buffer.

### Which program turns it on (22 December 2026)

The switch belongs to the program that owns the renderer. A module never
sets it.

- **TLW**: `LostWorld.exe` sets it to 1 at startup when it is unset
  (TLW #307). `NICO_R3D_REUSE_UPLOADS=0` restores a copy on every image.
  In the forest (3D frames 26441 to 27441) and Stage 4 polygon RAM
  (11408 to 12408) ranges, alternating runs skipped about 52% of the
  vertex and back-face bytes and halved `vertex_copy_ns`, with Motion
  Smooth on or off. GPU times stayed within noise. CPU copies only, no
  frame rate target.
- **SWT**: `StarWarsTrilogy.exe` keeps its own renderer, which uses the
  same rule (`render/vertex_upload.h`) and has it on by default since
  phase 5A (SWT #216). `NICO_R3D_REUSE_UPLOADS=0` restores the copies.
  About 52% of the vertex bytes are skipped in Yavin, Hoth and Endor.
  `nico_swt.dll` follows its host (SWT #196).
- **LAM**: `nico_lam.dll` follows its host and keeps silent mesh replay
  (LAM #13). Leave the switch unset for baseline measurements. The
  LAM mission range skipped about 54% of those bytes when it was forced
  on.
- **NicoEngine.exe** leaves it off unless it is started with
  `NICO_R3D_REUSE_UPLOADS=1`.
