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
| C | what an edit is to: the selected copy alone, or every copy of the model |
| Backspace | the selected model as the game has it again |
| Ctrl+Backspace | the Mod emptied: everything as the game has it (Ctrl+Z brings it back) |
| Ctrl+Z, Ctrl+Y | undo, and do again |
| M | the Mod off, and on: the frame as the game made it, to compare |

A model of the HUD (a gauge) moves across the screen with the arrows, and
nearer or farther with PgUp and PgDn.

**F5** and the game goes on with the change. **M** works while the game runs
too.

While the frame is looked at (a snapshot, a game that is held), a hidden
model leaves a trace: its edges, in thin red lines. Click them to select it,
and **Del** shows it again. In the game as it runs there is nothing of it.

The top bar says how many edits the Mod has and the Inspector, for the
selected model, what it does to it.

## One copy, or every copy of the model

A game places the same model many times: a roadside sign, a pair of
spectators. An edit is to **the copy you selected alone**, or, after **C**,
to **every copy of the model**: hide a sign that way and every sign of that
kind is hidden, here and at every other place the game puts one, as a change
to a mesh shows in every instance of it. Each copy is moved along its own
axes, so two copies turned different ways move different ways. A copy can
have both: it is hidden if either hides it, and moved by the two. The panel
says how many copies the frame in hand has and which of the two **C** is at.

What is lit says it too. With an edit to the copy alone, only the selected
copy is lit. With an edit to every copy, all the copies in the frame are:
the one you clicked as before, the others in a paler colour and with a
thinner outline. So what a change is about to touch is seen before it is
made.

**How one copy is told.** A frame names a model by what it is (on the Model
3, the address of its polygons), which is the same in every frame. It has no
name that lasts for one copy: the game sends each frame anew, and where its
camera is in the world is not known well enough to go by where a copy is. So
the Mod keeps, for the copy, where up to a dozen of the models around it are
from it, along the world's axes. In each frame, the copy of the model that
has models at most of those places (three in five, and more than any other
copy) is the one. It is found from any camera, and with some of what was
around it not in the frame.

**When it cannot be.** Where the copies of a model stand all alike, a row of
posts with nothing else near, one cannot be told from another, and neither
can a copy with next to nothing around it. The viewer says so and changes
nothing: press **C** and edit every copy. What is not in the world (a gauge,
the car in a view of its own) has no copies to tell apart, and its edit is
to the model. And a copy told by things that move (the cars on the grid
beside it) is lost when they leave: the edit then does nothing until they
are back, which they are not.

## Where it is kept

In `mods\<game>.txt` beside `NicoEngine.exe` (`mods\sr2.txt`), written at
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

An edit to one copy alone is a block: `one` and the model's id, a line `by`
for each place a model is from the copy (along the world's x, up and z), and
then what is done to it. A Mod with such a block says `nico mod 2`:

    nico mod 2
    game sr2
    one 0x1A2B3C
    by 1.5 0 -2.25
    by -3 0.125 4
    by 6 0 0.5
    hide
    move 0.5 0 -2

An edit can also turn and scale the model, about its own origin, and give it
a name (an Entity of the editor's Scene). A Mod with any of these says
`nico mod 3`:

    nico mod 3
    game sr2
    move 0x1A2B3C 0.5 0 -2
    turn 0x1A2B3C 0 45 0
    scale 0x1A2B3C 1 2 1
    name 0x1A2B3C Gate on the left
    one 0x2B3C4D
    by 1.5 0 -2.25
    by -3 0.125 4
    by 6 0 0.5
    turn 0 90 0
    name The sign by the bridge

`turn` is in degrees about the model's own x, y and z axes, z first, then x,
then y (as Unity has it); `scale` is along those axes, more than 0. Both are
done before the move, and leave the model's axes as the game has them: `move`
is along those still. A name is the rest of the line (no `#` in it). A Mod
with none of these is written as before, so an older engine still reads it.

There is nothing of a game in it, so unlike a snapshot it can be shared. It
is yours, not the repository's: `mods/` is not committed.

A file the viewer cannot make sense of is left as it is, and no model can be
edited until it is put right or deleted: the viewer says which line.

## How it works

`frame/mod.h`: a `Mod` is a list of edits, and `apply` lays it over a
[Nico Frame](NICO_FRAME.md). It knows no game and no board, and is tested by
itself (`tests/frame_test.cpp`). The viewer lays it over each frame after the
free camera has taken it and before the frame is drawn or picked from.

`around` picks what names a copy: among the nearest places other models are
at, the ones the fewest other copies of the model have too, and as many of
them as leave no other copy near to being taken for it. `apply` finds each
such copy in a frame before it moves anything, from where the frame's models
are along `View::world_axes`.

A hidden model keeps its place in the frame. For a renderer its triangles
are shrunk to points; for the viewer it is only marked (`Model::hidden`), and
what the viewer shows leaves it out or draws its trace (`to_show`,
`Options::traces`). A turned or scaled one has its vertices turned and scaled
about its origin along its axes, and its normals with them (by the scale's
inverse, so they stay square to the faces, their length kept). A moved one has its vertices moved, and remembers by how much
(`Model::moved`): the faces the game's camera could not see (**B**) were left
out by the game as seen from where the model was, and are shown from where it
is now.

## What it does not do yet

- **The model at another level of detail.** The Model 3 draws some models
  from other polygons when they are far away. Those are another model to a
  frame: hidden near, such a model would be back in the distance. (What
  tells a copy does not mind: it goes by where models are, not which.)
- **A stretch of scenery the game uses twice**, each thing in it placed the
  same: a copy edited in one is edited in the other, and in neither while
  both are in the frame.
- **Models the game keeps in polygon RAM** (the Inspector says so) are at an
  address the game can use for something else later: a change to one may
  land on another model in another stage.
- **Nothing but the picture.** The game does not know: a car still hits a
  barrier that was hidden or moved away.
- **Turning, sizing, another texture, a model of your own.**
