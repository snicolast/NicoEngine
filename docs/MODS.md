# Changing what you see: a Mod

A **Mod** is what you changed of a game, kept apart from the game. The game
goes on making its frames as it always did; the engine lays the Mod over each
one before it is drawn. So a change made on one frame is there in every
other: in a snapshot, in the frame a game is held on, and in the game as it
runs.

This is the first step of it, in the [viewer](VIEWER.md): a model can be
**hidden** or **moved**. See [What it does not do yet](#what-it-does-not-do-yet).

## Using it

Open a snapshot, or run a game and hold it (**F5**, [LIVE.md](LIVE.md)), and
click a model. Then:

| | |
|---|---|
| Del | hide the selected model, or show it again |
| Arrows, held | move it: left and right, away and nearer, as the camera looks at it, over the ground |
| PgUp, PgDn, held | up and down |
| Shift, Ctrl | faster (x4), slower (x0.25) |
| Backspace | the selected model as the game has it again |
| Ctrl+Z, Ctrl+Y | undo, and do again |
| M | the Mod off, and on: the frame as the game made it, to compare |

A model of the HUD (a gauge) moves across the screen with the arrows, and
nearer or farther with PgUp and PgDn.

**F5** and the game goes on with the change. **M** works while the game runs
too.

While the frame is looked at (a snapshot, a game that is held), a hidden
model leaves a trace: its edges, in thin red lines. Click them to select it,
and **Del** shows it again. In the game as it runs there is nothing of it.

The side panel says how many models the Mod changes and, for the selected
one, what it does to it.

## Every copy of the model

A change is to the model, not to one copy of it: hide a roadside sign and
every sign of that kind is hidden, here and at every other place the game
puts one, as a change to a mesh shows in every instance of it. Each copy is
moved along its own axes, so two copies turned different ways move different
ways.

That is because a frame names a model by what it is (on the Model 3, the
address of its polygons), which is the same in every frame, and has no name
that lasts for one copy of it: the game sends each frame anew. The panel says
how many copies the frame in hand has.

## Where it is kept

In `mods\<game>.txt` beside `NicoViewer.exe` (`mods\sr2.txt`), written at
every change: there is nothing to save. `--mod FILE` uses another file. It is
read when the viewer takes up a game, and laid over every frame of that game
from then on.

It is a few lines of text, and can be written by hand:

    nico mod 1
    game sr2
    hide 0x1A2B3C
    move 0x1A2B3C 0.5 0 -2

`hide` and `move` name a model by its id (the panel shows it, and the console
when a model is clicked). `move` is along the model's own x, y and z axes, in
the game's unit (a metre). `#` starts a comment.

There is nothing of a game in it, so unlike a snapshot it can be shared. It
is yours, not the repository's: `mods/` is not committed.

A file the viewer cannot make sense of is left as it is, and no model can be
edited until it is put right or deleted: the viewer says which line.

## How it works

`frame/mod.h`: a `Mod` is a list of edits, and `apply` lays it over a
[Nico Frame](NICO_FRAME.md). It knows no game and no board, and is tested by
itself (`tests/frame_test.cpp`). The viewer lays it over each frame after the
free camera has taken it and before the frame is drawn or picked from.

A hidden model keeps its place in the frame. For a renderer its triangles
are shrunk to points; for the viewer it is only marked (`Model::hidden`), and
what the viewer shows leaves it out or draws its trace (`to_show`,
`Options::traces`). A moved one has its vertices moved, and remembers by how much
(`Model::moved`): the faces the game's camera could not see (**B**) were left
out by the game as seen from where the model was, and are shown from where it
is now.

## What it does not do yet

- **One copy alone.** See above.
- **The model at another level of detail.** The Model 3 draws some models
  from other polygons when they are far away. Those are another model to a
  frame: hidden near, such a model would be back in the distance.
- **Models the game keeps in polygon RAM** (the panel says so) are at an
  address the game can use for something else later: a change to one may
  land on another model in another stage.
- **Nothing but the picture.** The game does not know: a car still hits a
  barrier that was hidden or moved away.
- **Turning, sizing, another texture, a model of your own.**
