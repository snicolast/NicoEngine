# One renderer for the engine and the games

Each Model 3 game draws with its own copy of the same Vulkan renderer (`src/video`), and the engine with
another (`render/`, Sega Rally 2's of commit `1c39d9a`). They have grown apart. The aim: one renderer, the
engine's, that every game builds and draws with, and that names no game (docs/GAME_API.md, rule 1). The Lost
World goes first, as it went first with the game API.

## Where they differ (The Lost World and `render/`, 2026-11-29)

About 2,260 lines of `r3d_renderer.cpp` differ, 730 of `r3d.frag`, 400 of `compose.frag` and 400 of
`vk_presenter.cpp`.

What The Lost World's renderer has and `render/` has not:

| What | Where in the game | What the game gives it |
|---|---|---|
| MSAA, anisotropic filtering and supersampling changed while running (`set_msaa`, `set_aniso`, `set_supersample`, `apply_pending`) | `r3d_renderer.*` | the video menu |
| Texture uploads waiting for the next frame's commands, not the GPU idle (`Upload`, `record_pending_uploads`, `bind_pending_uploads`) | `r3d_renderer.*` | nothing |
| The last image composed again on a fast monitor (`record_repeat`, HALF FRAME RATE) | `r3d_renderer.*` | the frame rate setting |
| Rim light on the world's creatures, people and vehicles | `r3d.frag` | a switch |
| The night stages' spotlight as a modern torch | `r3d.frag`, `atmosphere.glsl`; its beam in the air over the backdrop too (`compose.frag`) | a switch; the beam over the backdrop as well |
| A procedural night sky behind a black backdrop | `r3d_renderer.*`, `atmosphere.glsl` | a switch |
| The back layers moving between game frames (`SkyMotion`, `set_sky_rows`, `set_back_shift` with the camera) | `sky_motion.*`, `compose.frag` | each back row's layer and scroll |
| Soft drifting clouds drawn in their own pass (`sky_fields.frag`) | `r3d_renderer.*` | the procedural skies |
| Light shafts from the sun (`rays.frag`) | `r3d_renderer.*` | a level |
| Diffusion behind the HUD and an exposure that adapts (`record_diffusion`, `record_exposure`) | `r3d_renderer.*`, `compose.frag` | bloom, HDR |

What `render/` has and The Lost World's renderer has not: global illumination and reflections (ray traced),
a picture in part of the window (`set_area`, the editor), the HUD to the corners and split screens, Sega
Rally 2's car probes and car light, the alpha pass for anti-aliasing (`alpha_taa.frag`), the menu's backdrop,
the pixel aspect and the GPU time report. And the cut it made from the game: it reads no game class
(`screen_2d.h` holds the few numbers it took from the tile generator and the packs; a pack's picture is a
`nico::Image`).

## The order

Part 1 is the engine's alone, a pull request each. With each new effect off, Sega Rally 2's and Star Wars
Trilogy's frames are drawn as before; with it on, The Lost World run with F5 looks as its own program does.

1. **The plumbing, nothing seen:** settings changed while running, uploads that wait for the next frame,
   the repeated image, dynamic resolution. *The settings and the uploads are done:* `set_msaa`, `set_aniso`
   and `set_supersample` take effect from the next picture (the Picture page's **Antialiasing**, **Texture
   filtering** and **Render scale**), and `upload_slot` no longer stops the graphics card for each
   picture: the copies go at the start of the next picture's commands, what they replace freed one picture
   later. The pictures between game frames (Motion Smooth) came next: each vertex of a frame says how far
   it went since the frame before (`Vertex::moved`), the viewer draws every refresh between the two by the
   time since the frame came (`Renderer::set_between`), and the picture behind goes along (step 4).
   *The repeated image is done:* **Max FPS** on the Picture page (Screen, 120, 90, 60) draws a picture
   anew every few refreshes while Motion Smooth runs, and the ones in between compose the last one again
   (`record_repeat`), the editor's windows and the sights drawn anew on it.
   Dynamic resolution went with step 2: it shrinks the 3D only where DLSS brings it back to full size.
2. **DLAA and DLSS**, as the games load them (the launcher's `dlss_bridge.dll`). Sega Rally 2 has them too.
   *Done:* `render/dlss.cpp`, `dlss_loader.cpp` and `dlss_bridge.h` are The Lost World's, as they are.
   Built with MSVC (`build_engine.bat`), CMake downloads NVIDIA's NGX SDK from NVIDIA's own repository
   into the build folder, each file checked against its SHA-256, and `nvngx_dlss.dll` goes next to
   `NicoEngine.exe`; none of it is kept in the repository (`-DNICO_DLSS=OFF` leaves it out). Built with
   another compiler the engine loads the game's `dlss_bridge.dll` from beside it instead. The Picture
   page's **Antialiasing** has DLAA and DLSS Quality, Balanced, Performance and Ultra Performance after
   MSAA's, and **DLSS model** (Auto, K, M, L): they change while the picture is drawn
   (`set_antialiasing`: NGX is started again in the new mode and the pipelines and targets made again).
   The presenter always asks for the extensions NGX needs, where the card has them. On a card without
   DLSS the choice goes back to MSAA 4x and the viewer says why.
   *Dynamic resolution is done,* as The Lost World has it (`set_gpu_budget`, `update_dynamic_scale`): with
   DLAA or DLSS on and a game playing, the viewer gives the renderer a budget, the time between two drawn
   pictures (the screen's refresh rate and **Max FPS**). When the graphics card's time for a picture nears
   it, the 3D is drawn smaller in the top-left corner of the targets, which keep their size, and DLSS brings
   that part back to the full picture; when the card is calm again the share grows back a step at a time.
   The share never goes below 70% each way, nor below half the picture (NGX refuses less). The alpha pass,
   the bloom and the ambient occlusion read only the drawn part. The F9 file says how much is drawn.
   `NICO_NO_DYNRES` turns it off and `NICO_DYNRES_SCALE=0.75` holds the share fixed, to look at it.
3. **The world's light:** rim light, the modern torch. *Done first, as they are seen at once with F5:*
   `fx_rim` and `fx_torch` on the Effects page.
4. **The sky:** the night sky, the back layers between frames, the drifting clouds. *The night sky is done:*
   `fx_night_sky` on the Effects page. *The back layers between frames are done:* the engine moves them
   on as The Lost World's own program does (`render/sky_motion.*`): each row by its speed, worked out from
   how the game scrolled it (`Frame::behind_scroll`), and with the camera's turn where the game says how
   many pixels its sky scrolls for a turn (`Frame::behind_turn`), the drawn skies and the game's own tile
   skies alike, in the three games. The picture behind goes on with the 3D only where its frames are
   those of the 3D frames shown between (`Frame::behind_moves`): the 2D of a game's frame was scrolled with
   the camera of the frame before. The drifting clouds' own pass
   (`sky_fields.frag`) only saves time: the engine works them out for each pixel, as the game's program did
   before it, and they look the same.
5. **Light shafts, diffusion and the adapting exposure.** *The diffusion and the exposure were already in the
   engine (Bloom, HDR lighting). The light shafts are done* (`fx_shafts`), with the sun in the drawn skies
   under Sun, which goes with the clouds by the scroll of their rows (`step_sky_sun`, from the skies'
   picture of each frame).
6. **The weather:** rain, the roof, lightning, the weather's light and fog, given by the game as values
   (no game's name), with what the sound needs back. *The renderer's side is done:* `render/r3d_rain.*`,
   `r3d_shelter.*`, `r3d_weather.h`, and the Effects page's **Weather** (the game's own, Sunny, Cloudy, Fog,
   Rain, Storm), **Rain** (off, light, heavy) and **Lightning**. A game marks its own rain's streaks with the
   hook `game::rain` (`Material::Rain`, `NICO_MAT_RAIN`): The Lost World's T-Rex forest. *The game's side
   is done too* (game API version 3): a game may ask for a weather (`NicoGame::weather`), shown where the
   Weather is left to the game, and hears what falls and strikes after each picture
   (`NicoGame::weather_heard`: `own_rain`, `strikes`, `last_strike`); The Lost World plays its rain loop
   and thunder with it (its Weather sound setting).
7. **The crosshairs** drawn by the renderer: the engine's light gun module gives the sights; the game's
   own program gives its own. *Done:* the Crosshair page's **Own picture** draws each player's own picture
   centred on the gun, as The Lost World does: `crosshair.png` (player 1, and player 2 without one of
   their own) and `crosshair_p2.png`, in the game's folder or beside `NicoEngine.exe`, its pixels those of
   a 1080-line screen. A picture dropped there while the game plays is taken within a second; without one
   the ring and cross are drawn.

Part 2: where a public game takes the renderer from. *Decided:* NicoEngine is public, and a game takes
`render/` from this repository at a commit it names.

Part 3: The Lost World deletes its own renderer (`r3d_renderer.*`, `r3d_raytrace.*`, `vk_presenter.*`,
`ui_overlay.*`, `dlss*`, `r3d_rain.*`, `r3d_shelter.*`, the shaders) and builds the shared one; its scene
builder, tile generator and packs stay the game's. The picture is compared with today's before it is merged:
a player sees no change.

## Part 3: what is in the way (read from both, 2026-12-02; nothing measured yet)

The game's own program (`src/runtime/app.cpp`, `src/ui/`) makes about 75 calls on its `R3DRenderer`, 22 on
its `VkPresenter`, and draws its menus through `UiOverlay`. Nearly all of them are in `render/` under the
same name. It will give the shared `R3DRenderer` its builder's scene as it does today, not a Nico Frame: the
smallest change. What does not match yet:

**The picture.** Effects both have, drawn differently:

| What | The Lost World | `render/` |
|---|---|---|
| Self-lit polygons (fire, lamps, drawn skies) | half again as bright unless their shade is fixed (`r3d.frag`) | as bright as the game says: `R3DRenderer::set_self_lit`, from its `look.h` (`SELF_LIT`, 1 where it has none) |
| The picture's contrast | as drawn | a little of a gentle S-curve where the game asks for it: `set_contrast`, from its `look.h` (`CONTRAST`; 0.22, Sega Rally 2's and Star Wars Trilogy's, where it has none). It was in `compose.frag` for every game: The Lost World's whole picture came out a few steps darker in the shade |
| HDR lighting | highlights roll off from 0.8, a bright scene closed down to 0.9 (`compose.frag`) | the game's: `set_hdr_tone`, from its `look.h` (`HDR_KNEE`, `HDR_LEAST`; 0.9 and 1 where it has none) |
| Bloom from the sky | all of the sky's bright part glows (`compose.frag`, glow mode) | the game's: `set_sky_glow`, from its `look.h` (`SKY_GLOW`; 0.2, around the sun, where it has none) |
| Sun shadows | three quarters of the sun cut, drawn 220 units ahead, in every scene with a sun; a 2048 map, an even 4x4 filter | the game's depth, reach and size of world that counts as indoors: `set_shadow_look`, from its `look.h` (`SHADOW_DEPTH`, `SHADOW_RANGE`, `SHADOW_INDOORS`; 1, 100 and 120 where it has none). The map (4096) and its filter stay this renderer's: finer edges, the same shadow |
| Ambient occlusion | a radius of 12 units; nothing high above the ground: the canopies are a flat ceiling (`ao_common.glsl`, `AO_LOW`, `AO_HIGH`); traced, twice the hidden share, and the dinosaurs among what the rays meet (one level with the scenery) | the game's radius, heights and traced strength: `set_occlusion_look`, from its `look.h` (`AO_RADIUS`, `AO_LOW`, `AO_HIGH`, `AO_TRACED`, `AO_ACTORS`; by the world's size, no height, 1.3 and the scenery alone where it has none: the models that move are a level of their own here, which the occlusion's rays skipped). The rays (20, probing first) and the smoothing stay this renderer's |
| Soft particles | every see-through polygon of the world fades where it nears what is behind it, the untextured ones and what lies flat on a surface too: decals, the patches of shade on the ground, leaves in layers come out thinner | the textured ones only, and not what lies along the surface behind it. Kept as this renderer has it (decided 2026-12-02): the game will look a little denser with the effect on, the one difference in the picture accepted as an improvement |
| Scenery that just came into the distance | fades in with the haze from the 2D layer behind it (`R3D_FADE_IN_SHIFT`, 8 bits) | the same for a scene that marks it: `R3D_APPEARS` and how much in the top 6 bits (`haze_appears`, `atmosphere.glsl`; the 3D pass has the 2D layer behind for it). The game's own builder marks it; no frame says so yet (a material trait) |
| A pack's pictures for the backdrops (`textures/sky`, 42 of them) | in the place of the game's skies and backdrops, at their own size | the same, through the frame (`DrawnSky::picture`; `model3/screen_pack` gives the game's finder the pack's `sky/` folder). They were missing: the arcade's own sky showed, coarse and in 15-bit colours |
| The drawn skies' clouds | kept in a panorama, a strip a frame (`sky_fields.frag`): time saved, the same picture | worked out for each pixel |
| Traced shadows and occlusion | its own `raytrace.glsl` | Sega Rally 2's, grown since (the culled faces, the cut-outs' levels) |
| The 3D image's alpha with DLAA and DLSS | through DLAA too, a second run | the game's choice: `set_alpha_through_dlaa`, from its `look.h` (`ALPHA_DLAA`; the plain filter over time, `alpha_taa.frag`, where it has none). The filter's edge is softer than DLAA's where DLSS enlarges the image: trees the fog had hidden against the fogged backdrop showed their outlines |
| What a moving model casts, traced | as the scenery: its cut-outs by their texture, nothing see-through, nothing above 35 units (a model not aligned with the scenery is one: a door hanging open, a barrier, as much as a dinosaur) | the game's: `set_actors_solid`, from its `look.h` (`ACTORS_SOLID`; where it has none they are solid whole, glass and cut-outs too, from any height: Sega Rally 2's cars) |
| The faces of the world turned away from the camera | cast no shadow and stop no ray: its renderer has only what faces the camera | they do (`R3DScene::backs`): a wall seen from behind shades what is beyond it. Kept so for the game too (decided 2026-12-02): its program hands them over when it builds `render/` |

**The graphics card and the start.** They were only The Lost World's, and are here too:

| What | Where |
|---|---|
| A Vulkan 1.2 driver with `VK_KHR_dynamic_rendering` (older cards whose drivers stopped at 1.2) | `VkPresenter::init`: `khr_dynamic_rendering()`, `api_version()`; the editor's library is told the card's own version |
| Each feature asked for only where the card has it, and said where it has not | `VkPresenter::init` (one `[vulkan]` line with the card, its version and what it is without); `descriptor_indexing()`, `anisotropy()`, `limits()` |
| As many texture pack slots as the card's limits leave | it was here already (`texture_slots`, by the update-after-bind limits where the card has them) |
| The compiled pipelines kept between runs | `set_pipeline_cache_file` before `init`, `save_pipeline_cache` after the start (and at `shutdown`). The file is the owner's: `NicoEngine-pipelines.bin` beside the engine's program, `save/pipeline_cache.bin` in the game's |
| The vertices in the card's own memory | `create_buffer(..., device_local)`, with a line that says where they went |
| FXAA where DLSS does not start | `set_fxaa_without_dlss` before `init`: off here (FXAA is a switch of the Effects page, and MSAA stays as chosen), on in the game's program |
| A line in the console for each Vulkan call that fails | buffers, images, shader modules, pipelines (each missing one by its name) |

None of it was run on a card that needs it: the engine was only built, and a card with Vulkan 1.3
takes the same path as before but for the vertices' memory and the pipelines' file.

**The fit.** What was brought, and what is left to the game's own program when it builds `render/`:

| What | The game's | Here |
|---|---|---|
| The guns' sights drawn by the renderer | `set_crosshair`, `set_crosshair_picture` | `set_sight`, `set_sight_picture`: the same ring and cross, or a player's picture, in the composition (the engine's editor still draws its own, over its windows too); `record_repeat` puts them where they are now |
| The window's class | its name | `VkPresenter::set_window_class` before `init` (`NicoEngine` otherwise; it was a game's name). The icon is the program's resource 1 in both; `raw_input` (two mice for two guns) came with the graphics card's part |
| The menu's picture, only the rows that changed | `UiOverlay::update_rows` | the same call: the rows alone are copied and uploaded once the image holds a picture |
| A program's debugging aids | `sky_motion()`, `back_black()`, `night_level()` | the same |
| A HUD's 3D at the sides of the screen (the ammunition), in a viewport that takes the whole screen | vertices marked for the left or the right edge, moved in the vertex shader | a viewport of their own with a `side`: a full-screen one with a side is drawn that far to it (it kept its place before; no frame gives one) |
| How wide a picture the HUD's ends go out to | a 21:9 one's edges | `set_sides_reach` (16:9 otherwise) |
| Pictures as BGRA words, any format Windows reads, and BMP files | `image_load_bgra`, `png_save_bgra`, `bmp_save` | the same, in `image_io` (the presenter's capture writes through `bmp_save`); a path's letters outside ASCII survive |

Left for the game's program to call another way (one line each):

- `set_sun`: a switch and `set_sun_strength` there, the strength alone here (0: off).
- `replacement_slots()` there is `texture_slots()` here.
- `set_back_shift`: in vblanks there, in frames here: the unit is that of the frame numbers `set_sky_rows`
  is fed with, so a program that feeds vblanks keeps them. `set_back_turn` with the game's scale, which
  its own renderer had built in.
- `RgbaImage` there is the frame's `nico::Image` here.
- `set_msaa` leaves DLSS for MSAA here (`set_antialiasing`), where the game's did nothing while DLAA ran.
- The vertex's flags: the game marks a HUD's vertices for the left or the right edge (`R3D_HUD_LEFT`,
  `R3D_HUD_RIGHT`) where `render/` has a viewport's `side`; `R3D_LAYERED` and `R3D_RAIN` are other bits,
  the game's own rain is marked (`R3D_GAME_RAIN`) where its renderer found it by itself, and its scenery
  fading into the haze has the top byte there, `R3D_APPEARS` and the top 6 bits here.
- The 2D HUD's halves (`set_hud_splits`: the top 32 rows parted at column 248), which its compose
  shader had built in.
- The game's calibration (`look.h`), setter by setter, and what `render/` has for another game off
  (`set_global_illumination`, `set_reflections`, `set_car_light`).
- The world's faces turned away from the camera (`R3DScene::backs`): the game's builder keeps them for
  the engine's adapter already; its own program hands them over too, so that they cast shadows.

## Part 3: the order

1. **A way to compare.** `NicoEngine snapshot.bin --shot FILE` saves the picture of a snapshot alone, with
   the settings `--set` gives (VIEWER.md); the game's `tools/compare_with_engine.py` draws the same
   snapshot with the game's own program and with the engine, effect by effect, and says how far apart
   the two pictures are. It needs the game's ROM: it is run on a player's own computer, and its pictures
   stay there.
2. **The picture's differences closed**, by that measure, each in a pull request of the engine's.
3. **The graphics card, the start and the fit** brought to `render/`, each neutral of any game.
4. **The game builds `render/`** from a commit of this repository, behind a switch of its build, so that
   both renderers can be compared in the game's own program.
5. **The game deletes its renderer.**
