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
| The night stages' spotlight as a modern torch | `r3d.frag`, `atmosphere.glsl` | a switch |
| A procedural night sky behind a black backdrop | `r3d_renderer.*`, `atmosphere.glsl` | a switch |
| The back layers moving between game frames (`SkyMotion`, `set_sky_rows`, `set_back_shift` with the camera) | `sky_motion.*`, `compose.frag` | each back row's layer and scroll |
| Soft drifting clouds drawn in their own pass (`sky_fields.frag`) | `r3d_renderer.*` | the procedural skies |
| Light shafts from the sun (`rays.frag`) | `r3d_renderer.*` | a level |
| Diffusion behind the HUD and an exposure that adapts (`record_diffusion`, `record_exposure`) | `r3d_renderer.*`, `compose.frag` | bloom, HDR |
| Weather: rain, a roof over the camera, lightning, the weather's light and fog (`r3d_rain.*`, `r3d_shelter.*`, `r3d_weather.h`) | `src/video`, `atmosphere.glsl` | the weather asked for; the renderer tells the sound how much rain falls and when lightning strikes |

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
   hook `game::rain` (`Material::Rain`, `NICO_MAT_RAIN`): The Lost World's T-Rex forest. Still owed: the
   weather given by the game itself (its own Weather setting) and the sound told back (`own_rain`,
   `strikes`, through `nico::Live`).
7. **The crosshairs** drawn by the renderer: the engine's light gun module gives the sights; the game's
   own program gives its own. *Done:* the Crosshair page's **Own picture** draws each player's own picture
   centred on the gun, as The Lost World does: `crosshair.png` (player 1, and player 2 without one of
   their own) and `crosshair_p2.png`, in the game's folder or beside `NicoEngine.exe`, its pixels those of
   a 1080-line screen. A picture dropped there while the game plays is taken within a second; without one
   the ring and cross are drawn.

Part 2: where a public game takes the renderer from (it is not decided: a public repository of the renderer
alone, NicoEngine made public, or a copy in each game).

Part 3: The Lost World deletes its own renderer (`r3d_renderer.*`, `r3d_raytrace.*`, `vk_presenter.*`,
`ui_overlay.*`, `dlss*`, `r3d_rain.*`, `r3d_shelter.*`, the shaders) and builds the shared one; its scene
builder, tile generator and packs stay the game's. The picture is compared with today's before it is merged:
a player sees no change.
