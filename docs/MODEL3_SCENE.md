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
