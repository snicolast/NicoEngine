# The Model 2 scene kit

`model2/scene/` says what a Model 2 game has on screen. A game leaves a list
of commands in the board's buffer RAM each frame: matrices, lights, windows
and "draw this model". The board's geometry processor turns it at once into
placed and lit polygons for its rasterizer, and the models are gone. The kit
reads the same list and keeps them: each model once, and where it stands, its
light and its lens every time it is drawn. That is what a renderer of today
draws from, and what the engine needs to tell one thing from another.

A stage's scenery as one map, and which of these instances are pieces of it,
is [`model2/world`](MODEL2_WORLD.md).

It names no game, and nothing in it draws the 3D: the engine's renderer for
these games comes later. It began as Virtua Cop 2's own scene code, with what
was that game's own left out.

## What is in it

| File | What it is |
| --- | --- |
| `draw_list.h` | The records: `Instance` (a model with its matrix, light, lens, window and sort settings), `Loose` (polygons a game sends already placed, with no model), and the `Setup`, `Window` and `RasterRam` they share. |
| `display_list.*` | Reads a game's list into a `DrawList`. What a command sets stays for the next lists, as on the board, so every list the board would start has to be read. |
| `mesh.*` | A model as the polygon ROM has it, or the board's RAM: corners, normals and each polygon's settings. The ROM's are read once (`MeshCache`). |
| `board_scene.*` | The two above on the board of [`model2/board`](MODEL2_BOARD.md): `load` takes `textures.bin` and `polygons.bin` of the game's data, `vblank` reads the list when the board starts one. |
| `board_words.*` | What the board would make of an instance: the words its geometry processor gives the rasterizer. For checking, and for whoever wants the board's own polygons. |
| `tile_planes.*` | The 2D: Sega's System 24 tile chip, four planes in two pairs, as one picture behind the 3D and one in front of it. |

Two things a game says for itself. `TilePlanes::back_pair_behind` keeps the
back pair of planes behind the 3D whatever its tiles say; the board as MAME
has it brings the tiles with priority of all four to the front. **Virtua Cop
2** asks for it. And `Instance::scale` and `Instance::tag` are a port's own:
the kit never sets them.

`model2/kit.cmake` gives the files as `NICO_MODEL2_SCENE_SOURCES`, and their
folder in `NICO_MODEL2_INCLUDE`.

## The board's own picture

`model2/reference/board_video.*` is MAME's geometry engine and rasterizer for
this board without its framework, and `board_picture.*` puts its 3D between
the kit's 2D planes: the whole picture on the CPU, with no window and nothing
of a PC edition. It is slow and it is not for playing: it says what the
picture should be.

`board_check` built with `NICO_MODEL2_PICTURES` and
`NICO_MODEL2_PICTURE_SOURCES` has three options more:

```
board_check --image data/program.bin --board 2a --steps 1500000000 \
            --scene --pictures out 300 100 --back-pair-behind
```

`--scene` checks every display list as below; `--pictures FOLDER FIRST EVERY`
writes the frame `FIRST` and each `EVERY` after it as `frame_000300.bmp`.

A game's data needs `tgp_tables.bin`, the board's own tables, which `romtool.py`
takes from the ROM set. Without it the program runs and the 2D is right, but
every matrix comes out 0 and there is no 3D; the board says so when it starts.

## Checks

`reference/scene_check.*` compares, for each display list, what the kit read
with what MAME's geometry engine did:

- each instance's words for the rasterizer, worked out from its model, matrix,
  light and lens, are the ones the board gave it, bit for bit;
- the whole `DrawList`, given to a second rasterizer in place of the display
  list, leaves the same polygons in the same order of depth.

So what is in the `DrawList` is all the board had.

Without a ROM, `tests/model2_scene_test.cpp` (`model2_scene`) does that with
400 lists of random commands, goes through 6,000 that are only noise (the
buffer may hold anything while a game starts), reads what each command sets
one by one, draws the 2D planes in each of the chip's modes and a whole
picture from the board's RAMs. `model2_program` runs `board_check` with these
options.

With real ROMs, on 2026-12-31, on their owner's PC and with no window:

| | Frames | Lists | Different | Pictures |
| --- | --- | --- | --- | --- |
| Virtua Cop 2, a game with coins and shots | 27,609 | 27,609 | none | 739 of them, one in 37 frames: the same, pixel by pixel, as its own renderer for tests |
| Virtua Cop, two games, one and two players | 23,008 each | 11,527 each: its 3D goes at half the rate | none | its first ones: stages, their textures and its 2D |

## Not in it yet

- A renderer: the surfaces of these games in the engine's `render/`.
- The engine's side of a Model 2 game (an adapter as `model3/`'s).
