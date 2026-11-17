# The capture viewer

The viewer opens a snapshot of a game, one frame exactly as the game sent it
to the Real3D board, and lets you fly around it: a free camera, wire frame,
the faces the game's camera could not see, a click to pick a model and a list
of the textures that model uses.

| Game | Viewer | Built with a checkout of |
|---|---|---|
| Sega Rally 2 | `NicoViewer-SR2.exe` | [SegaRally2Native](https://github.com/snicolast/SegaRally2Native) |
| Star Wars Trilogy | `NicoViewer-SWT.exe` | [StarWarsTrilogyNative](https://github.com/snicolast/StarWarsTrilogyNative) |

It is the first piece of Nico Engine. The engine has no renderer of its own
yet: each viewer draws with its game's scene builder and Vulkan renderer,
compiled as they are from a checkout of that game. That is why there is one
program per game for now: the two renderers are different copies of the same
code and cannot be in one program. Nothing of a game is copied into this
repository, and none of its recompiled code is linked.

Between the game's scene builder and its renderer the frame is a
[Nico Frame](NICO_FRAME.md), the engine's own form of a frame: the camera, the
view modes and the selection work on that (`frame/`) and are the same for any
game, of any board.

The viewer's own sources are in `viewer/` and are the same for every game.
What differs from one game to another (whether its scene builder keeps the
culled faces, how its renderer is told to draw the original picture, which
viewports are part of the world) is in two small headers per game,
`viewer/games/<game>/`.

## Building

You need the game on the same PC, built once with its own `build.bat` (that
extracts `data\vrom.bin`, the models, from your ROM), and its tools (Visual
Studio 2022 with the C++ tools; the game's `install.bat` installs them). One
game is enough: the viewer is built for each game that is found.

    build_viewer.bat D:\code\SegaRally2Native D:\code\StarWarsTrilogyNative

The folders can be given in any order (the script tells the games apart). A
game that is not given is looked for in the `SR2_DIR` or `SWT_DIR` environment
variable, then next to this repository's folder (`..\SegaRally2Native`,
`..\StarWarsTrilogyNative`). The first build takes a few minutes (the shader
compiler is built too). The script notes where each game is in
`viewer_game_sr2.txt` and `viewer_game_swt.txt`, for its viewer.

By hand:

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DSR2_DIR=D:\code\SegaRally2Native -DSWT_DIR=D:\code\StarWarsTrilogyNative
    cmake --build build

## Using it

1. In the game, press **F9** at the moment you want to look at. The frame is
   saved to the game's `out\snap\snap_<frame>.bin`.
2. Run that game's viewer. It opens the newest snapshot in the game's
   `out\snap`; a snapshot can also be dragged onto it or given as an argument.

A snapshot does not say which game it is from, and only makes sense with that
game's models: open each one with its own game's viewer.

```
NicoViewer-SR2 [snapshot.bin] [--game DIR] [--data DIR] [--textures DIR] [--msaa N]
NicoViewer-SWT [snapshot.bin] [--game DIR] [--data DIR] [--textures DIR] [--msaa N]

  snapshot.bin    a snapshot saved by the game with F9. Without it: the newest
                  one in the game's out\snap, or a file dialog
  --game DIR      the game's folder (default: the one build_viewer.bat found,
                  or the game's usual folder next to this program's)
  --data DIR      the folder with vrom.bin (default: the game's data)
  --textures DIR  the texture pack to look replacements up in (default: the game's textures)
  --msaa N        samples per pixel: 1, 2, 4 or 8 (default 4)
```

The viewer works in the game's folder: what it writes (screenshots, exported
textures) goes to the game's `out\`. Snapshots, screenshots and textures hold
data of the ROM: they are for your own use, are not to be shared, and never
belong in this repository.

## Keys

| | |
|---|---|
| Alt + left button, dragged | orbit about what is in front of the camera |
| Alt + middle button, dragged | slide the view sideways and up or down |
| Alt + right button, dragged | nearer (to the right or down) or farther |
| Mouse wheel | forward, back |
| Right button, held | look around |
| W A S D | fly |
| Q, E | down, up |
| Shift, Ctrl | fly faster (x4), slower (x0.25) |
| Mouse wheel with the right button held | flying speed |
| Left click | select the model under the pointer |
| F | go to the selected model |
| -, + | a narrower or a wider field of view than the game's |
| R | back to the game's camera and its field of view |
| 1, 2, 3 | textured, without textures, wire frame |
| B | the faces the game's camera could not see, on or off |
| H | the HUD (the 2D layer in front and the 3D gauges), on or off |
| K | the 2D backdrop, on or off |
| V | one viewport at a time, then all of them again |
| T | the texture pack, on or off |
| X | save the selected model's textures to `out\viewer_textures` |
| O | open another snapshot |
| Tab | the side panel, on or off |
| F12 | screenshot (`out\viewer_<frame>_<n>.bmp`) |
| F11 | full screen |
| Esc | let go of the selection; with nothing selected, close |

The camera works the way Maya's does (Alt and the three buttons) and the way
a game's free camera does (the right button and W A S D), whichever comes to
hand. An orbit turns about the selected model once **F** has put the camera on
it, and otherwise about whatever is in the middle of the picture.

The game films some shots (its attract sequence, for one) from far away
through a long lens, a few degrees wide. Flown with, such a lens shows next to no
perspective, so the first move away from the game's camera swaps it for a
normal one (55 degrees from top to bottom) and brings the camera forward to
where what was in the middle of the picture looks as large as it did. A lens
of 35 degrees or more is left as the game has it. **-** and **+** change it
by hand, and **R** goes back to the game's camera and lens.

The side panel shows the snapshot, the camera and, for the selected model, its
address (and whether it is in the ROM or in polygon RAM), its size, its
viewport and its textures. Each texture is listed under the name a texture pack gives it
(`textures\<name>.png`), which is also the name **X** saves it under, so a
saved texture can be edited and dropped into a pack as it is.

## What a snapshot does and does not hold

A snapshot is what the game drew in one frame, not the whole track or stage:

- **The scene ends where the game stopped sending it.** The game only puts in
  the scene graph what is near the camera, so flying far ahead reaches the
  edge of the world, and the horizon is a backdrop that does not move. A sky
  the game draws as a dome around its own camera stays where that camera was.
- **The faces behind.** The game's back-face test leaves out about half of
  every closed model. The viewer has the opaque ones and shows them (B), so
  models are whole from any side. Sega Rally 2's scene builder keeps them
  itself. Star Wars Trilogy's does not, so the viewer builds the frame a
  second time with every polygon two-sided and takes what the first build
  left out; a model the two builds do not agree on stays open at the back.
  Translucent faces that were left out are not kept in either game.
- **The HUD's 3D parts stay put.** The viewports the game draws over the
  picture (the gauges, the countdown) do not follow the free camera; H hides
  them. The world and the player's car do. In Star Wars Trilogy the
  viewports the game draws with the world's camera (the fighters, the speeder
  bikes) follow as the world does, and the star field turns with the camera
  but stays around it, as something infinitely far away.
- **The picture is the original's.** None of the game's extra effects
  (shadows, reflections, bloom, ray tracing) are on: several of them follow the
  game's camera from one frame to the next and have no meaning in a still.
- **Nothing moves.** One frame: no animation, no physics.
