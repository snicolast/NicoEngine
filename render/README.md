# render/: the engine's renderer

`nico::Renderer` (`frame_renderer.h`) draws a Nico Frame in a window. Under it is the Vulkan renderer the Model 3
games were written with, taken out of a game for the first time.

## Where the code comes from

These files are Sega Rally 2 Native's (`src/video`, commit `1c39d9a`), by the same author as this repository.
They were published there under that repository's `LICENSE` (the MIT License with additional terms):

| Files | What they are |
|---|---|
| `r3d_renderer.*`, `r3d_raytrace.*`, `shaders/` | the 3D renderer, as it was |
| `vk_presenter.*` | the window and the Vulkan device |
| `ui_overlay.*` | a picture drawn over the window, over the menu's moving backdrop (the viewer no longer uses it) |
| `dlss.h`, `dlss_stub.cpp` | DLSS left out: the renderer keeps MSAA |
| `image_io.*` | PNG files through Windows |

They were copied as they are, so that what the engine draws is first of all what the game drew. Only this was
changed:

- `r3d_scene.h` is the scene's types alone, without the game's scene builder.
- `screen_2d.h` has the few numbers the renderer took from the game's tile generator and packs.
- `r3d_renderer.*` read those two, and `set_text_atlas` takes a picture, not the game's text pack.
- `image_io.h`: a pack's picture is the frame's `nico::Image`.
- `vk_presenter.cpp` names the application Nico Engine; `vk_presenter.h` tells its queue family and image count (the editor's ImGui needs them).
- `r3d_renderer.*`: `set_area` puts the picture in a part of the window (the editor's panels around it).
- `r3d_raytrace.cpp` leaves out the triangles shrunk to a point: a frame that is shown keeps what is not to
  be seen that way, and the rays have nothing to meet in them.
- `shaders/r3d.frag` draws a self-lit see-through sprite of the world (fire, an explosion) whole in the
  translucent pass, out of the ambient occlusion and the depth the soft particles fade against (Star Wars
  Trilogy's explosions came out grainy with them); one carried by a model that moves too (the halo of a
  vehicle's lamp).
- `shaders/water.glsl`: a sea the engine draws in a game's place (`frame/water.h`). It is drawn in the deferred
  opaque step, after what stands in it, so the foam round a hull can read the depth there.

Since then the names that were a game's are the engine's: the environment switches below, and the HUD that goes
to the corners of a wide window (`hud_to_corners`, `set_hud_over_picture`, `hud_between_screens`, where they were
`sr2_*`).

What is the engine's own is `frame_renderer.*` and `frame_scene.*`: a frame turned into the scene and the 2D layers
the renderer takes; and `extras.*`: the effects the renderer adds to a frame, as values, as a menu's settings and
as what the renderer is told.

## The 3D renderer's files

`R3DRenderer` (`r3d_renderer.h`) is one class whose code is in files by what it does, all compiled together
(`render.cmake` names them):

| File | What is in it |
| --- | --- |
| `r3d_renderer.cpp` | `record` (a picture, pass by pass), `record_repeat`, `shutdown`, the screen's layout |
| `r3d_pipelines.cpp` | start-up: buffers, images, `init`, descriptor sets and pipelines, with the shaders |
| `r3d_targets.cpp` | antialiasing (MSAA, DLAA, DLSS, changed while running) and the images drawn into |
| `r3d_uploads.cpp` | what a game hands over: 2D layers and their motion, text, packs, pictures, and their uploads |
| `r3d_atmosphere.cpp` | the camera's pose, the sun on drawn skies, weather and lightning, the atmosphere's uniform |
| `r3d_world.cpp` | the 3D passes: sky fields, the rays' structures, shadow map, the cars' probes, world, depth, see-through |
| `r3d_post.cpp` | after the 3D: DLAA/DLSS, the HUD's place, sights, bloom, shafts, diffusion, exposure, composition |
| `r3d_timing.cpp` | the graphics card's times and dynamic resolution |
| `r3d_renderer_internal.h` | what only these share: the push constants' and uniform's layouts, sizes, a pass's `Frame` |

## Pieces a renderer of a game's own can share

Code that needs neither `R3DRenderer` nor this renderer's window, so a game that still has its own renderer can
use it a piece at a time. `R3DRenderer` uses the same code. Star Wars Trilogy's program has taken them all since
phase 5 (`docs/SHARED_RENDERER.md`):

| File | What is in it |
| --- | --- |
| `vertex_upload.h` | whether a scene's vertices are already in the buffer, so the images between frames do not copy them again |
| `pipeline_build.h` | the start-up pipelines, made in up to four threads (`NICO_PIPELINE_THREADS=1`: one after another) |
| `dlss.h`, `dlss.cpp`, `dlss_loader.cpp`, `dlss_stub.cpp`, `dlss_bridge.h` | DLSS and DLAA: with NVIDIA's SDK, through `dlss_bridge.dll`, or left out |
| `dynamic_resolution.h` | how much of the DLSS input to draw, from the graphics card's time |
| `temporal_sampling.h` | the jitter's sequence for each DLSS mode, and the point between frames of the last image |
| `mapped_buffer.h` | buffers the CPU writes, and a vertex buffer that grows without losing the old one when memory runs out |
| `real3d_targets.h` | images and render targets, made as a whole set or given back and tried again |
| `texture_uploads.h` | pictures and their mip levels, sent in batches (64 MiB of staging at most) |
| `texture_rows.h` | the board's texture memory: only the rows that changed |

`compose.vert`, `bloom.frag`, `rays.frag` and `ui.frag` in `shaders/` can be shared too. The other shaders depend
on this renderer's own uniforms and vertex flags. A game that draws with `render/` whole (next section) needs none
of this list: it comes with it.

## A game's program that draws with it

`render.cmake` names the renderer's files and builds its shaders, for the engine and for a game's own exe, which
compiles them from the engine it pins: `include(${NICO_ENGINE_DIR}/render/render.cmake)`, then
`NICO_RENDER_SOURCES` in its sources, `NICO_RENDER_INCLUDE` and `NICO_RENDER_SHADER_OUT` in its include folders,
and `nico_render_shaders(shaders)` for the target that makes the shaders (with the variants the renderer wants,
such as `r3d_rt.frag.h`). A file the renderer gains or splits, or a new variant, is then taken by pinning a newer
engine, without changing the game's CMakeLists.txt. DLSS, volk and the Vulkan headers stay the game's to choose.

## Checking that a change leaves the picture as it was

`tools/picture_check.py` draws saved snapshots of the games with `NicoEngine.exe --shot`, once with the engine as it
was and once with the change, and compares the pictures pixel by pixel. Each picture is taken twice, so the
engine's own noise (the temporal effects, the rain) is measured and not taken for a change. It says, for each
picture, how much of it differs and whether that is more than the noise, and leaves a picture of where it differs.
The snapshots stay on the PC, inside each game's folder (they hold what was read from the ROM); the tool's own help
says how to list them and how a round goes.

## What it is not yet

- It is a Model 3 renderer. The shaders read the board's texture memory by the Real3D texture word
  (`shaders/r3d_texture.glsl`), and the screen is the Model 3's 496 x 384.
- It still has touches made for one game: Sega Rally 2's (the race HUD's corners, the cars' clear coat, the dust)
  and, since 10 December 2026, Star Wars Trilogy's (the Death Star's night side, space, the explosions, the light
  of what glows, Vader's black, Tatooine's sand, the trench fading into the dark). All of them are behind settings
  the engine leaves off or marks only that game's adapter gives.
- Star Wars Trilogy's program does not draw with it yet. Its picture and this renderer's, which its module already
  uses, are still to be compared.
- The effects that are not in the original picture (sun shadows, ray tracing, haze, bloom, ambient occlusion)
  are asked for through `nico::Extras` (`extras.h`), each by itself. Their strengths were Sega Rally 2's; a game
  gives its own in its `look.h`, as The Lost World and Star Wars Trilogy do.

## Shadow map quality

In the engine's Picture page, Quality > Shadow map offers High (4096 x 4096,
the default) and Performance (2048 x 2048). Performance saves 48 MiB of D32
depth data and may soften thin shadows. Both keep the same shadow casters.
This controls mapped sun shadows. Ray counts and traced shadows are unchanged.

A standalone game using this renderer can call `set_shadow_map_quality` with
`nico::ShadowMapQuality::High` or `nico::ShadowMapQuality::Performance` after
initialisation. The next full frame applies the last choice. If the new map
cannot be allocated, the renderer keeps the previous one. The getter reflects
that fallback after recording. For startup tests, set `NICO_SHADOW_MAP_SIZE=2048`
before launching. Any other value selects High. A saved Picture setting takes
precedence when the engine loads it. Standalone menus belong to their games.

## Switches

Debugging aids and ways to compare a change with what was there before, read from the environment once. They are
one table, `switches.cpp` (`nico::switches()`, `nico::env()`), each named `NICO_<what>` after what it does and
never after a game. The names they had in the games' renderers (`SR2_*`, `LW_*`) are still read for now, with a
line in the console that gives the new one.

| Switch | Was | What it does |
|---|---|---|
| `NICO_WINDOW_POS` | `SR2_WINDOW_POS` | x,y: the window there (-30000,0: out of sight, for test runs) |
| `NICO_BACKGROUND` | `LW_BACKGROUND` | set: the window opens behind the others and takes no keyboard |
| `NICO_FAKE_MONITOR` | `SR2_FAKE_MONITOR` | x,y,w,h: full screen goes to that rectangle as if it were a monitor |
| `NICO_DISPLAY_DRY_RUN` | `SR2_DISPLAY_DRYRUN` | set: full screen and display modes change nothing on the screen (tests) |
| `NICO_ALL_MODES` | `LW_ALL_MODES` | set: every display mode the monitor lists, before the usual shapes are picked |
| `NICO_NO_VSYNC` | `LW_NO_VSYNC` | set: no adaptive vsync and no mailbox, as when the driver forces vsync off |
| `NICO_RT_ANY_GPU` |  | 1: ray tracing on any graphics card that has it, integrated or weak ones too |
| `NICO_GPU_TIME` | `SR2_GPUTIME`, `LW_GPUTIME` | set: what each part of the frame takes on the GPU, in the console now and then |
| `NICO_GPU_LOG` | `SR2_GPULOG` | file: the same, every frame, written to that file |
| `NICO_SHADOW_MAP_SIZE` | | 2048: Performance at start-up, 4096: High (default) |
| `NICO_SHADOW_DEPTH` | `SR2_SHADOW_DEPTH` | number: how dark the sun's shadows are (1: as they are) |
| `NICO_SHADOW_RAYS` | `SR2_SHADOW_RAYS` | number: the rays toward the sun's disc each pixel (24) |
| `NICO_SHADOW_FOUR` | `SR2_SHADOW_FOUR` | set: every pixel its own four rim rays |
| `NICO_SHADOW_DISC_ALONE` | `SR2_SHADOW_DISC_ALONE` | set: the rays inside the disc every pixel's own, not shared by 2x2 pixels |
| `NICO_SHADOWMAP_BACKS` | `SR2_SHADOWMAP_BACKS` | 0: the shadow map without the faces the game culled |
| `NICO_RT_SPLIT` | `LW_RTSPLIT` | set: the picture traced on the left, shadow-mapped on the right |
| `NICO_RT_SEAL` | `SR2_RT_SEAL` | number: how far the traced shadows' triangles are widened (0: not at all, as before) |
| `NICO_RT_BACKS` | `SR2_RT_BACKS` | 0: the world's culled faces left out of the rays, as before |
| `NICO_WITH_WORLD_SHADOWS` | | 0: what a game draws with the world's camera in views of its own (people, ships) casts no sun shadow, as before |
| `NICO_RT_FAST_BUILD` | `SR2_RT_FAST_BUILD` | set: the ray structures built fast rather than traced fast, as before |
| `NICO_FLAT_SHADOWS` | `SR2_FLAT_SHADOWS` | set: flat figures cast shadows as before, to compare |
| `NICO_LOD_SHADOWS` | `SR2_LOD_SHADOWS` | 0: shadows not from the last level of detail, as before (they popped in) |
| `NICO_AO_ALL_RAYS` | `SR2_AO_ALL_RAYS` | set: the ambient occlusion without its probing rays first |
| `NICO_GI` | `SR2_GI` | strength,rays,reach: the bounced light (1,2,30) |
| `NICO_GI_TURN` | `SR2_GI_TURN` | set: with DLAA, the bounced light's rays turn every frame |
| `NICO_FOG_SUN` | `LW_FOGSUN` | x,y,z: the sun the fog is lit by, in view space |
| `NICO_MIST` | `LW_MIST` | upwards,banks: the mist's shape |
| `NICO_TONE` | `SR2_TONE` | two numbers: the tone curve |
| `NICO_CAR_FILL` | `SR2_CAR_FILL` | two numbers: the light the cars are filled with |
| `NICO_CAR_SHADOW` | `SR2_CAR_SHADOW` | 0: the cars' shadows from the probes alone, not pixel by pixel |
| `NICO_CAR_SHADE` | `SR2_CAR_SHADE` | three numbers: how much of the fill a car in the shade keeps |
| `NICO_CAR_SHADOWMAP` | `SR2_CAR_SHADOWMAP` | 1: the cars cast into the shadow map as well, to compare |
| `NICO_CAR_PROBE` | `SR2_CAR_PROBE` | two numbers: what the cars' light probes take |
| `NICO_CAR_PROBE_TAU` | `SR2_CAR_PROBE_TAU` | seconds: how fast the cars' light probes follow (0.1) |
| `NICO_SHOW_BETWEEN` | `SR2_SHOW_BETWEEN` | set: a HUD over what is left between two screens drawn as the game draws it, not black |
| `NICO_MENU_TIME` | `SR2_MENU_TIME` | seconds: the backdrop starts that far into its movement |
| `NICO_MENU_DUST` | `SR2_MENU_DUST` | 0 or 1: the backdrop's dust |
| `NICO_MENU_FPS` | `SR2_MENU_FPS` | number: the backdrop moves as at that many frames a second |
