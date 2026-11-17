# A game running in the engine

**F5** in the [viewer](VIEWER.md) runs the game itself, in the viewer's
window: the game's own program computes each frame, the adapter makes it into
a [Nico Frame](NICO_FRAME.md) and the engine's renderer draws it. Nothing of
the game's own renderer or window is used. **F5** again holds the game where
it is, and the frame it was held on is one you can fly around, pick models in
and look at exactly as a snapshot.

So far this is Sega Rally 2 alone, and it is a first version: the cabinet's
game with a keyboard. See [What it does not do yet](#what-it-does-not-do-yet).

## What is run

A game of the Nico suite is two things: an emulator of the arcade board
around the game's program (the sound boards, the cabinet's memory, the
controls, the Real3D board's memory), and the game's program itself,
recompiled from the ROM into C++ by the game's own build. The engine compiles
both as they are in the checkout of the game:

- the emulator, from the game's `src\runtime` and `src\audio` (and the Z80
  and 68000 cores in its `third_party`), inside the game's namespace, as the
  adapter already does with the scene builder;
- the recompiled program, from the game's `build\gen`, the folder the game's
  own build made from your ROM.

The engine stands where the game's window does (its `src\runtime\app.cpp`,
which is not compiled): `model3/games/sr2/live_game.cpp` starts the boards
and gives the game its keys, and `model3/live_source.cpp` takes each frame
the game sends to the Real3D board and makes it into a Nico Frame. The viewer
sees none of this: it asks for a `nico::Live` (`frame/source.h`).

Nothing of the game is copied into this repository, and the game's
repository is not changed. **The recompiled program is made from the ROM: it
stays in the game's folder on your PC and never belongs in this
repository**, nor does anything built from it.

## Building

`build_viewer.bat`, as for the viewer. The game has to have been built in its
own folder with its own `build.bat` (that is what leaves the recompiled
program in `build\gen` and the ROM's files in `data`). If it was, the viewer
is built able to run it; if it was not, the viewer is built as before, and
CMake says so:

    -- Game sr2 running in the engine: with the program of D:/Emus/SegaRally2Native/build/gen (... files)
    -- Game sr2 running in the engine: not built (the game itself was never built in ...)

The first build with the game compiles the whole recompiled program again,
for the engine: that takes as long as it takes in the game's own first build.
Later builds only compile what changed.

Two CMake options:

| | |
|---|---|
| `NICO_LIVE` (on) | Off: the viewer only opens snapshots, and nothing of a game's emulator or program is compiled. |
| `NICO_LIVE_STANDIN` (off) | On: an empty program stands where the recompiled one goes, so that everything else compiles, links and is tested where there is no ROM (the automatic check on GitHub). Such a viewer can start no game, and says so. |

## Using it

Run `NicoViewer.exe` and press **F5**, with a Sega Rally 2 snapshot open, or
start it with `--play` (no snapshot is needed then).

The game goes through the cabinet's power-on tests first, unseen and at full
speed: the window shows nothing new for a few seconds, then the SEGA logo.

| While the game runs | |
|---|---|
| 5, 1 | a coin, START (6 and 2: the second pair) |
| Arrows | steer, accelerate, brake |
| A, Z | shift up, down |
| V | VIEW CHANGE |
| Space | hand brake |
| F2, F3 | the cabinet's TEST and SERVICE buttons |
| F5 or Esc | hold the game |
| M | the Mod off, and on ([MODS.md](MODS.md)) |
| Tab, F11, F12 | the side panel, full screen, screenshot |

Held, the frame is the viewer's: every key and the mouse work as they do on a
snapshot (the camera, 1 2 3, B, H, V, a click to select, X), and **F5** goes
on with the game from where it was. What was chosen while it was held stays
on when it goes on: the game can be played in wire frame, or with its HUD
off. So does what was changed: a model hidden or moved while the game was
held is hidden or moved as the game goes on ([MODS.md](MODS.md)). A snapshot can be opened meanwhile (**O**, of the same game); **F5** goes
back to the game.

The game keeps the cabinet's memory (the operator's settings and the records)
in `save\nico_engine\eeprom.bin` inside the game's folder, a file of the
engine's own: the saves of the game's own program are not read or written.

A game cannot be ended and started again in the same run: close the viewer.

### Where the models are, frame by frame

To look at what the game does with something else than the eye (which way a
driver's head is turned in each of the frames after a cut), the viewer can
write where the game's models are in every frame it takes, as text:

    NicoViewer --play --log-models heads.txt --log-ids 0x1A2B3C,0x4D5E6F

`--log-ids` keeps it to those models. The ids here are made up: a model's
id is in the side panel when it is selected, or run a few seconds without
`--log-ids` and find the model by its polygons. Without `--log-ids` every
model of every frame is written, which is soon a large file. The file is written as the game runs, is whole once the
game is held (**F5**) or the viewer closed, and begins anew at each run.

    F 4965
    V 1 world 1 0 0 0 1 0 0 0 1
    M 1 0x1A2B3C 0x0000002A 51 -0.33 1.02 -6.5 1 0 0 0 1 0 0 0 1

`F`: the game's number for the frame. `V`: a view, its number, what it is
(world, with-world, backdrop, overlay) and the world's x, up and z axes. `M`:
a model, its view, its id, which copy the game says it is (not the same from
one frame to the next), its polygons, where it is, and its x, y and z axes.
Places and axes are in the space of the game's camera in that frame, so what
means something is where one model is from another along the other's axes.
They are the game's own, before any Mod. A frame the game made while the
viewer was still drawing the one before is not in the file: the numbers say.

The file holds numbers of the game as it runs, nothing of the ROM's models
or pictures. `frame/model_log.h`.

## What it does not do yet

- **One game.** Star Wars Trilogy and The Lost World are not run yet.
- **Keyboard only.** No pad, no wheel, no force feedback, and the keys are
  fixed.
- **None of what the game's own program adds for the PC**: its menus and
  saved settings, widescreen, the smooth 60 Hz and faster picture (the
  cabinet's game makes 57.5 frames a second, and each is shown as it comes),
  the records and achievements.
- **The picture is a snapshot's**: the arcade board's rules and none of the
  renderer's extras (shadows, reflections, bloom), the 2D layers as the
  cabinet made them.
- **It is not tuned.** All of texture memory is sent to the renderer again
  whenever the game writes to it.

## Tests

`live_test_<game>` (CTest's `live_<game>`) checks the step from the
emulator's shared state to Nico Frames without running a game: it puts a
frame in the Real3D board's memory and the 2D layers' by hand and asks for
frames. Where the recompiled program is there, it is linked with it; on
GitHub, with the stand-in.
