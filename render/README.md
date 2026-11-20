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
| `ui_overlay.*` | a picture drawn over the window (the viewer's panel) |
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
  Trilogy's explosions came out grainy with them).

What is the engine's own is `frame_renderer.*` and `frame_scene.*`: a frame turned into the scene and the 2D layers
the renderer takes; and `extras.*`: the effects the renderer adds to a frame, as values, as a menu's settings and
as what the renderer is told.

## What it is not yet

- It is a Model 3 renderer. The shaders read the board's texture memory by the Real3D texture word
  (`shaders/r3d_texture.glsl`), and the screen is the Model 3's 496 x 384.
- It still has Sega Rally 2's own touches (the race HUD's corners, the cars' clear coat, the dust), all behind
  settings the engine leaves off or marks only that game's adapter gives.
- Star Wars Trilogy's own touches are not in it: its renderer had grown apart from this one (brighter lasers
  and engines, the Death Star's lit and dark sides, the gloss on Vader, the desert's ripples, the lightsabres'
  glow, the trench fading into the dark). Its frames are drawn as the arcade board's rules say, without them.
- The effects that are not in the original picture (sun shadows, ray tracing, haze, bloom, ambient occlusion)
  are asked for through `nico::Extras` (`extras.h`), each by itself, at the strengths Sega Rally 2's own
  program gives them. They were made for that game and never tried on the other two.
