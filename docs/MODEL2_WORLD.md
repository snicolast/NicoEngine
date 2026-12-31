# The Model 2 world kit

`model2/world/` knows a stage's scenery as one map. The board never decides
what is seen: a game sends, frame by frame, the scenery its own data lists for
that moment, and those lists were made by hand for a 4:3 screen. In a wider
picture the sides have holes, and things come and go at once. With all the
lists of a stage put together, what stands beside the 4:3 screen can be drawn
too, and every piece of scenery has one identity from the first frame to the
last.

It names no game and draws nothing. It began as Virtua Cop 2's own world map,
which was written to be taken over.

## What is in it

| File | What it is |
| --- | --- |
| `world.*` | `Builder` takes a game's lists and gives a `World`: each piece of scenery once, with its model, its place, its box and the lists that have it. |
| `view.*` | What to draw at a moment of the ride: the pieces the camera sees that the game's own list does not have, one dressing of each place. |
| `scenery.*` | The world and the display list ([`model2/scene`](MODEL2_SCENE.md)) together: which of the objects on screen are pieces of the world, and the camera they were placed with. |
| `seams.*`, `weld.*` | The cracks between two pieces whose corners are a few millimetres apart, closed once for the whole world. |

`model2/kit.cmake` gives the files as `NICO_MODEL2_WORLD_SOURCES`. They need
the scene's `mesh.cpp` and nothing of the board.

## What a game does

Where the lists are and how they are written is the game's, so its adapter
reads them:

1. For each list of a stage, `Builder::add(key, placement, box)` for each
   entry. The key is whatever the game cuts its stage by: a stretch of a rail
   shooter's ride, a section of a track. The placement is the game's number
   for the model, where it stands and how it is turned. The box is
   `box_of(mesh)`.
2. `Models::add(number, addresses)` for each entry of its table of models: what
   that number is to the board.
3. For each display list, the key the game is at. If the game's camera is
   known, that is the camera; if not, `find_camera` works it out from the list.
   `find_pieces` then says what each object is.

Three things to know:

- `find_camera` needs two pieces of the key's list on screen, and returns how
  many agree. A game that draws something else at that moment (a film between
  stages with models of its own) gives none, or a few by chance.
- A thing of the game's that stands exactly where the world has a piece of its
  model is that piece, even when the key's list does not have it: some things
  are scenery in one stretch and something to shoot in the next. `Piece::at(key)`
  tells them apart.
- `Prop` is for what is in no list and still stands where the game's data puts
  it. The kit only gives the record: which things those are is the game's.

## Checks

`tests/model2_world_test.cpp` (`model2_world`) has no ROM: made-up lists, 200
made-up stages seen by a camera that has to be found again among moved pieces,
twins and things that are none, and walls whose corners nearly meet.

With a real ROM, on 2026-12-31, on its owner's PC and with no window, Virtua
Cop 2:

- The world of every ride its tables give (36, some of them one ride twice;
  11,241 pieces) is the same as its own code makes: boxes, kinds, other
  dressings, order, and what is chosen for 6,528 cameras.
  The 394,231 corners of the pieces with a seam are the same to the bit.
- Its three stages ridden whole by their first route, 115 stretches and 61,634
  display lists with scenery: in every one the camera is found and so is every piece of the
  stretch's list, the farthest 0.0004 from its place (a unit is about a metre).
  The last stretch of one stage has a single piece, so there is no camera to
  find in it.

## Not in it yet

- What of a piece beside the 4:3 screen may show, and how it comes in and goes:
  that needs the renderer, and is in Virtua Cop 2's for now.
