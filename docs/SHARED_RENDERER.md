# One renderer for the engine and the games

Each Model 3 game was born with its own copy of the same Vulkan renderer (`src/video`), and the engine with
another (`render/`, Sega Rally 2's of commit `1c39d9a`). They grew apart. The aim: one renderer, the
engine's, that every game builds and draws with, and that names no game (docs/GAME_API.md, rule 1). The Lost
World went first, as it went first with the game API.

Where each game's own program stands (22 December 2026; inside the engine every game is drawn by `render/`):

| Game | Its program draws with |
|---|---|
| The Lost World | `render/` alone, since 3 December 2026 (parts 1 to 3 below) |
| Star Wars Trilogy | its own renderer, with ten steps of shared code ([phase 5](#star-wars-trilogy-piece-by-piece-phase-5)) |
| Sega Rally 2 | its own renderer |
| L.A. Machineguns | no program of its own yet: a module drawn by `render/` from its first day |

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
   DLSS the choice goes back to MSAA 4x (a game's own program: to FXAA) and the viewer says why.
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
   own program gives its own. *Done:* the Crosshair page's **Custom** style draws each player's own picture
   centred on the gun, as The Lost World does: `crosshair.png` (player 1, and player 2 without one of
   their own) and `crosshair_p2.png`, in the game's folder or beside `NicoEngine.exe`, its pixels those of
   a 1080-line screen. A picture dropped there while the game plays is taken within a second; without one
   the ring and cross are drawn.

Part 2: where a public game takes the renderer from. *Decided:* NicoEngine is public, and a game takes
`render/` from this repository at a commit it names.

Part 3: The Lost World deletes its own renderer (`r3d_renderer.*`, `r3d_raytrace.*`, `vk_presenter.*`,
`ui_overlay.*`, `dlss*`, `r3d_rain.*`, `r3d_shelter.*`, the shaders) and builds the shared one; its scene
builder, tile generator and packs stay the game's. The picture is compared with today's before it is merged:
a player sees no change. The game names the commit of this repository it builds (`third_party/deps.txt`
there, an archive checked against its SHA-256 like its other downloads), and a build of this engine with
the game in it compiles the game's scene builder against `render/`'s own `image_io` (the game has none
then) with `NICO_IN_ENGINE` defined, which every game source wrapped for the engine sees: the game keeps
under it the form of its scene that its adapter reads. *Done (2026-12-03):* The Lost World draws with
`render/` alone, at this repository's commit `1448579` (LostWorldNative's pull request 245, its
`tools/pin_engine.py` moves it to another), and `.github/games.lock` builds the engine with that game.
Since 2026-12-05 the engine no longer compiles it in: the game builds its own module, `nico_lw.dll`, which the
engine opens with its folder (`docs/GAME_API.md`, "A game's module, and its project").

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
| Ambient occlusion | a radius of 12 units; nothing high above the ground: the canopies are a flat ceiling (`ao_common.glsl`, `AO_LOW`, `AO_HIGH`); traced, twice the hidden share, and the dinosaurs among what the rays meet (one level with the scenery) | the game's radius, heights and traced strength: `set_occlusion_look`, from its `look.h` (`AO_RADIUS`, `AO_LOW`, `AO_HIGH`, `AO_TRACED`, `AO_ACTORS`; by the world's size, no height, 1.3 and the scenery alone where it has none: the models that move are a level of their own here, which the occlusion's rays skipped). How many rays: the next row. The smoothing stays this renderer's |
| How many rays, traced | the occlusion 6 per pixel; the sun 4 per pixel over its disc, each stopped by the first leaf it meets | the game's: `set_ray_counts`, from its `look.h` (`AO_RAYS`, `SHADOW_RAYS`; where it has none, 20 for the occlusion, half of them first and the rest only where one of those meets something, and 24 over the sun's disc where a shadow's edge is soft, a quarter of them in each pixel of a block of 2x2, through the foliage by how much its texture lets through: Sega Rally 2's and Star Wars Trilogy's, where 4 and 6 left the shade grainy). Taken as they were, in a jungle, where nearly every ray meets something and nearly all the shade is half-light, they cost The Lost World a good part of its graphics card (LostWorldNative issue 249: on an RTX 5070 Ti at 2560x1440, the occlusion 1.0 to 1.5 ms an image against 0.3 to 0.47, the 3D pass 2.0 to 2.5 against 1.6 to 2.0). `NICO_AO_RAYS` and `NICO_SHADOW_RAYS` stand in for the game's counts, to compare. Where the motion vectors are drawn (DLAA, DLSS) the occlusion's rays are gathered over time (`ao_history.frag`; 2026-12-03, the idea of Unreal Engine's traced occlusion and its denoiser): each image traces a fifth of the game's count (3 at least), a different part of the spread in each image and in each pixel of a block of 2x2, the spread itself as it is (turned now and then, for more of its directions over time, The Lost World's thin fences flickered where their history started again); each texel averages its rays with those of the texels around on the same surface, over a wider patch where its history is short (traced alone, a few rays each, the edges of The Lost World's leaves flickered), and keeps up to 16 images, found again by the motion vectors, left where its distance from the camera changed (a surface just uncovered; where the four texels around the place it was in all differ, the nearest of the twelve beyond them that has its distance: the jitter moves a leaf's edge from texel to texel) and kept near the new average. `NICO_AO_OVER_TIME=0` traces them all in every image, as before; `NICO_AO_IMAGE_RAYS` and `NICO_AO_IMAGES` change how many rays an image traces and how many images a texel keeps; `NICO_AO_SHOW_HISTORY=1` shows how many images each texel holds in place of the occlusion (dark where it is short) |
| The opaque surfaces, drawn | each shaded as it comes, its colour and depth together | their depth first (`opaque_prepass_`, `r3d.frag`'s `DEPTH_PREPASS`: what decides whether a fragment is kept, no more), then their colour where that depth is their own (`opaque_shaded_`): each pixel shaded once, its nearest surface (2026-12-03, as Unreal Engine's depth pre-pass). Drawn the other way, in The Lost World's jungle every leaf traced its rays to the sun and most were then drawn over: the sun's shadows took 0.63 ms of the 1.55 its 3D pass took (RTX 5070 Ti, 2490x1401). `NICO_DEPTH_PREPASS=0` draws them as before, to compare |
| Effects in the camera's face (an explosion: dozens of see-through sprites, each over the whole picture) | every sprite in every pass, thrown away pixel by pixel in those it has nothing in, its texture read each time; its texture read two times or more at each pixel however near it is | not drawn at all in the passes that would keep none of it (`r3d.vert`'s `never_drawn`: the see-through surfaces' depth, and the opaque surfaces for the world's own effects): the same picture. No more than eight texture taps to a texel (`r3d.frag`'s `sample_texture`): one where a pixel is under an eighth of a texel, near the eye and up close at 4K, where the taps all read the same four texels (2026-12-30). The original look (no mipmaps) reads its texture once, as before |
| Soft particles | every see-through polygon of the world fades where it nears what is behind it, the untextured ones and what lies flat on a surface too: decals, the patches of shade on the ground, leaves in layers come out thinner | the textured ones only, and not what lies along the surface behind it. Kept as this renderer has it (decided 2026-12-02): the game will look a little denser with the effect on, the one difference in the picture accepted as an improvement |
| Scenery that just came into the distance | fades in with the haze from the 2D layer behind it (`R3D_FADE_IN_SHIFT`, 8 bits) | the same for a scene that marks it: `R3D_APPEARS` and how much in the top 6 bits (`haze_appears`, `atmosphere.glsl`; the 3D pass has the 2D layer behind for it). The game's own builder marks it, or a frame does (`Material::appears`, 15 steps: the Model 3 scene kit's, API 16) |
| A pack's pictures for the backdrops (`textures/sky`, 42 of them) | in the place of the game's skies and backdrops, at their own size | the same, through the frame (`DrawnSky::picture`; `model3/screen_pack` gives the game's finder the pack's `sky/` folder). They were missing: the arcade's own sky showed, coarse and in 15-bit colours |
| The drawn skies' clouds | kept in a panorama, a strip a frame (`sky_fields.frag`): time saved, the same picture | the same panorama (`sky_fields.frag`, `record_sky_fields`), drawn only while a drawn sky shows. They were worked out for each pixel of the sky until the game was about to leave its own renderer: with its procedural sky on, as it is from the start, every player would have paid for it |
| Traced shadows and occlusion | its own `raytrace.glsl` | Sega Rally 2's, grown since (the culled faces, the cut-outs' levels) |
| The 3D image's alpha with DLAA and DLSS | through DLAA too, a second run | the game's choice: `set_alpha_through_dlaa`, from its `look.h` (`ALPHA_DLAA`; the plain filter over time, `alpha_taa.frag`, where it has none). The filter's edge is softer than DLAA's where DLSS enlarges the image: trees the fog had hidden against the fogged backdrop showed their outlines |
| What a moving model casts, traced | as the scenery: its cut-outs by their texture, nothing see-through, nothing above 35 units (a model not aligned with the scenery is one: a door hanging open, a barrier, as much as a dinosaur) | the game's: `set_actors_solid`, from its `look.h` (`ACTORS_SOLID`; where it has none they are solid whole, glass and cut-outs too, from any height: Sega Rally 2's cars) |
| The night's torches (the hardware's one spotlight, player 1's in a frame and player 2's in the next; a player not in the game leaves theirs at the middle of the screen) | as the game sets it, each torch flickering | the game's choice: `set_lamp_turns`, from its `look.h` (`LAMP_TURNS`; as the game sets it where it has none): both kept apart and drawn in every picture, without the one left in the middle (`lamp_turns.h`). In The Lost World's last fight the T-Rex's head, in the middle of the screen, stayed lit and flickering with no one aiming at it |
| The faces of the world turned away from the camera | cast no shadow and stop no ray: its renderer has only what faces the camera | they do (`R3DScene::backs`): a wall seen from behind shades what is beyond it. Kept so for the game too (decided 2026-12-02): its program hands them over when it builds `render/` |

**The graphics card and the start.** They were only The Lost World's, and are here too:

| What | Where |
|---|---|
| A Vulkan 1.2 driver with `VK_KHR_dynamic_rendering` (older cards whose drivers stopped at 1.2) | `VkPresenter::init`: `khr_dynamic_rendering()`, `api_version()`; the editor's library is told the card's own version |
| Each feature asked for only where the card has it, and said where it has not | `VkPresenter::init` (one `[vulkan]` line with the card, its version and what it is without); `descriptor_indexing()`, `anisotropy()`, `limits()` |
| As many texture pack slots as the card's limits leave | it was here already (`texture_slots`, by the update-after-bind limits where the card has them) |
| The compiled pipelines kept between runs | `set_pipeline_cache_file` before `init`, `save_pipeline_cache` after the start (and at `shutdown`). The file is the owner's: `NicoEngine-pipelines.bin` beside the engine's program, `save/pipeline_cache.bin` in the game's |
| The window while the program starts and compiles its pipelines | Nothing to call. `init` opens the window dark and shows the engine's mark (`wait_picture.*`, `logo.png` kept inside the program as `logo_png.cpp`); `R3DRenderer::init` adds "Compiling shaders" and a bar when the pipelines' file is not for this run's shaders (`VkPresenter::pipelines_kept`: their number is kept beside the file, `<file>.for`). It stays until the owner's first `frame`. Anything else of the owner's that takes long can say so with `show_wait(line, done)`. A game's build adds `wait_picture.cpp` and `logo_png.cpp` |
| A window that keeps its size (decided 2026-12-03: a game's picture has no use for a window stretched to any shape) | Nothing to call. `VkPresenter` opens it with no borders to drag and no maximise; its size is the game's RESOLUTION (`set_mode`), or full screen. `set_resizable(true)` is for a tool that wants room: the engine's editor, while its panels show. Back to fixed, a maximised window goes back to the size it had |
| A white border for light guns with a camera (asked by a Sinden player, 2026-12-05: its own border program cannot draw over a full-screen game, and the window no longer stretches to make room for it) | `set_gun_border(of_height)`, each picture: four bands of white copied onto the finished image, over everything the owner drew, menus too, in a window, borderless or full screen. The engine's light gun module keeps the players' choice (`gun_border`, Off to 5% of the height); the engine draws it while a game fills its window |

## A scene of a game's own about the camera (2026-12-10)

A game whose own program draws a scene the arcade never had (a cockpit about the camera, with images of its
own) gives `render/` its builder's scene as The Lost World does, and finds there what such a scene needs:

| What | Where |
|---|---|
| Its own images (the cockpit's panels and screens) | the texture pack's slots: `add_replacements`, and each vertex's `replace`. Trilinear and anisotropic, repeating, mirrored in the shader as the game's textures are |
| Things fixed about the camera that shade one another (the canopy's frame over the dashboard) | `R3DScene::casters`: their shadow casters, triangles placed in the world viewport's view space by `casters_m` (and `casters_was`, the frame before), in a structure of the ray tracer's own built once (`R3DRayTracer::set_fixed`, `RT_FIXED`). Their polygons are `R3D_NO_SHADOW` without `R3D_WORLD`: with the traced sun shadows, the sun through those casters (`r3d.frag`, `fixed_shadow`); with the traced occlusion, the dark between their panels (`fixed_open`) |
| How bright it is meant to look | `R3DScene::exposure_average`: the HDR exposure takes it in place of the picture's own (0: the picture's own) |
| Its explosions | the particles of fire the explosions drawn anew are (`R3D_PARTICLE_FIRE`, game API version 10), laid out by the game's builder |

## Star Wars Trilogy, piece by piece (phase 5)

The Lost World changed renderer in one go, once both pictures had been compared. Star Wars Trilogy's program
(`StarWarsTrilogy.exe`) started from the other end: since 19 December 2026 it keeps its renderer and replaces
its infrastructure with the engine's, one piece in each step.

| Step | What is shared | Engine | SWT | Measured or checked |
|---|---|---|---|---|
| 5A | `vertex_upload.h`: a scene's vertices kept for every image drawn from it | #231 | #216 | about 52 % fewer bytes copied; CPU per image 0.437 to 0.207 ms (Yavin), 0.063 to 0.030 (Hoth), 0.068 to 0.031 (Endor) |
| 5B | `pipeline_build.h`: 12 start-up pipelines in up to four threads | there already | #217 | 7.4 to 4.2 ms with the game's cache; 105.1 to 43.1 without it (49.8 in one thread, so the threads are only part of it) |
| 5C | `compose.vert`, `bloom.frag`, `rays.frag`, `ui.frag` | there already | #218 | the same SPIR-V |
| 5D | DLSS and DLAA | #232 | #219 | no timing |
| 5E | `dynamic_resolution.h` | #233 | #220 | 250,000 controller steps equal |
| 5F | `temporal_sampling.h` | #234 | #221 | 600,000 steps equal |
| 5G | `mapped_buffer.h` | #235 | #225 | growth that survives a failed allocation |
| 5H | `real3d_targets.h` | #236 | #226 | recovers from 264 simulated failures |
| 5I | `texture_uploads.h` | #237 | #227 | eight start-up pictures 5.13 to 2.98 ms, four of 512 x 512 3.75 to 3.04, the two large ones a tie (21.95) |
| 5J | `texture_rows.h` | #238 | #228 | see below |

Each step drew the same picture as the one before, pixel by pixel, in Yavin, Hoth and Endor (60 to 160 RGB pairs
a step, with MSAA, and from 5D on DLAA, DLSS and the fallback without its library). Each timing covers its own
piece on an RTX 5070 Ti. None is a frame rate, and they are not to be added up or chained with the scene
builder's figures (`docs/MODEL3_SCENE.md`).

5J serves the modules most. They hand the engine whole snapshots of the board's 8 MiB of texture memory, and it
used to upload each one entire. Over 75 seconds of recorded updates for each module:

| Module | Copied before, MiB | Copied after, MiB | Less |
|---|---:|---:|---:|
| L.A. Machineguns | 7,520 | 313.91 | 95.8 % |
| Star Wars Trilogy | 3,488 | 291.69 | 91.6 % |
| The Lost World | 1,384 | 83.25 | 94.0 % |

The median upload went from 0.77 to about 0.37 ms. The modules get it from the engine that opens them, whatever
engine they pin. A game's own program already knew which rows had been written, so no gain is claimed there.

**What is still Star Wars Trilogy's own.** What decides the picture: the world's, the ambient occlusion's and the
composition's shaders, the ray tracing, the atmosphere, the 2D layers, and the window with its Vulkan device. Of
the 7,981 lines its program would drop to be where The Lost World is, 888 are gone (11 %).

**What is left.** `render/` has had what that renderer drew its own way since 10 December (#178 to #182, #185,
#187, #188), and `nico_swt.dll` is drawn with it. So what is left is to compare the program's picture with the
engine's, close what differs, and have the program build `render/` as The Lost World's does (part 3 above).
