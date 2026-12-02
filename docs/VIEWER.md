# The capture viewer

The viewer opens a snapshot of a game, one frame exactly as the game sent it
to the Real3D board, and lets you fly around it: a free camera, wire frame,
the faces the game's camera could not see, a click to pick a model and a list
of the textures that model uses.

It is one program, `NicoEngine.exe`, for every game it was built with:

| Game | Built with a checkout of |
|---|---|
| Sega Rally 2 | [SegaRally2Native](https://github.com/snicolast/SegaRally2Native) |
| Star Wars Trilogy | [StarWarsTrilogyNative](https://github.com/snicolast/StarWarsTrilogyNative) |
| The Lost World | [LostWorldNative](https://github.com/snicolast/LostWorldNative) |

It is the first piece of Nico Engine, and it is made of the engine's three
parts:

- An **adapter** (`model3/`) reads the snapshot and makes it into a
  [Nico Frame](NICO_FRAME.md), the engine's own form of a frame.
- The **tools** (`frame/`) work on that frame: the camera, the view modes and
  the selection. They are the same for any game, of any board.
- The engine's **renderer** (`render/`) draws the frame.

The viewer itself (`viewer/`) knows no game. The adapter is the only part
that does, and it does not read a game's frames all by itself yet: it is
compiled together with each game's own scene builder, tile generator and
texture pack, as they are in a checkout of that game. So that the games'
builders, which have the same names, fit in one program, each game's sources
are compiled inside a namespace of their own (`nico_wrap` in
`CMakeLists.txt`). What differs from one game to another (whether its scene
builder keeps the culled faces, which viewports are part of the world, how
its texture pack is set up) is in one small header per game, `game_scene.h`:
in the game's own `src/engine/` when it keeps the game API (The Lost World),
in `model3/games/<game>/` here until then. Nothing of a game's scene builder is
copied into this repository.

The viewer can also run a game and hold it on any frame: that is
[A game running in the engine](LIVE.md), and only then is a game's recompiled
code linked. And a model can be hidden or moved, in a snapshot and in the
game as it runs: [Changing what you see](MODS.md).

The renderer began as Sega Rally 2 Native's and has only that game's own
touches so far: see [What the picture is](#what-the-picture-is) below.

## Building

You need the game on the same PC, built once with its own `build.bat` (that
extracts `data\vrom.bin`, the models, from your ROM), and its tools (Visual
Studio 2022 with the C++ tools; the game's `install.bat` installs them). One
game is enough: the viewer is built with every game that is found.

    build_engine.bat D:\code\SegaRally2Native D:\code\StarWarsTrilogyNative D:\code\LostWorldNative

The folders can be given in any order (the script tells the games apart). A
game that is not given is looked for in the `SR2_DIR`, `SWT_DIR` or `LW_DIR` environment
variable, then next to this repository's folder (`..\SegaRally2Native`,
`..\StarWarsTrilogyNative`, `..\LostWorldNative`), then in every folder inside
`NICO_GAMES`, the folder the games are kept in, if that variable is set (once:
`setx NICO_GAMES D:\Games`), whatever the games' folders are called there. The first build takes a few minutes (the shader
compiler is built too), and a good while longer with a game the viewer can
run ([LIVE.md](LIVE.md)): that game's recompiled program is compiled too. The result is `NicoEngine.exe` in this folder. The
script notes where each game is in `viewer_game_sr2.txt` and
`viewer_game_swt.txt` and so on, for the viewer.

With the games in their usual folders next to this one, no folder has to be
given:

    build_engine.bat

By hand:

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DSR2_DIR=D:\code\SegaRally2Native -DSWT_DIR=D:\code\StarWarsTrilogyNative -DLW_DIR=D:\code\LostWorldNative
    cmake --build build

The libraries the renderer needs (glslang, volk, the Vulkan headers) are
still the first game's copies (`third_party`). SDL3, which reads the
gamepads, is the one that game names in its `third_party\deps.txt`: taken
from its `third_party\downloads` if the game's own build left it there,
downloaded once otherwise.

## Using it

1. In the game, press **F9** at the moment you want to look at. The frame is
   saved to the game's `out\snap\snap_<frame>.bin`.
2. Run `NicoEngine.exe`. It opens the newest snapshot of the games it knows
   where to find; a snapshot can also be dragged onto it or given as an
   argument, and **O** opens another, of any of the games.

A snapshot does not say which game it is from. The viewer tells by where the
file is: the game whose folder it is in (a snapshot is saved in its game's
`out\snap`). For a snapshot kept somewhere else, give the game's folder with
`--game`.

```
NicoEngine [snapshot.bin] [--play] [--game DIR] [--data DIR] [--textures DIR] [--mod FILE] [--msaa N]
           [--aspect A:B] [--log-models FILE [--log-ids ID,ID...]]
           [--shot FILE [--frames N] [--size WxH]] [--set ID=VALUE]...

  snapshot.bin    a snapshot saved by a game with F9. Without it: the newest
                  one of the games that are found, or a file dialog
  --play          run the game itself at once, as F5 does (the snapshot's
                  game; with no snapshot, the first game found that can run)
  --game DIR      the folder of the game the snapshot is from, for one kept
                  outside that game's own folder
  --data DIR      the folder with vrom.bin (default: the game's data)
  --textures DIR  the pack to look replacements up in (default: the game's textures)
  --mod FILE      the Mod laid over the frames and changed by the edits
                  (default: mods\<game>.txt beside the program; MODS.md)
  --msaa N        samples per pixel: 1, 2, 4 or 8 (default: the options' Antialiasing, 4)
  --aspect A:B    how wide the picture may get in a wide window: 16:9 (default),
                  21:9, 32:9, or 4:3 for the game's own screen. F7 goes round them
  --log-models FILE  while the game runs, where its models are, frame by frame,
                  written to FILE as text; --log-ids: only those models (LIVE.md)
  --shot FILE     the snapshot's picture alone, without the editor, saved to
                  FILE (.bmp) once --frames N pictures were drawn (60), and
                  the program ends; --size WxH: the window's inside, in pixels
  --set ID=VALUE  a setting for this run only, as the settings' file writes it
                  (fx_bloom=2). Any number of them
```

`--shot` is for scripts that compare pictures (a game's own program and the
engine drawing the same snapshot: SHARED_RENDERER.md). It asks nothing and no
message stops it: what goes wrong is said in the console, and the program
ends with 1 (2 for a `--set` that is no setting of the game's, or a value it
does not take). `--set` is taken over the settings kept in the file and is
never kept itself; a setting this computer cannot change (ray tracing without
a card for it) is said and left as it is.

The games are found where `build_engine.bat` noted them, in their usual
folders next to this one, or in the folder the viewer is run from.

The viewer works in the folder of the game whose snapshot is open: what it writes (screenshots, exported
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
| Ctrl + left click | let go of the selected model |
| F | go to the selected model |
| -, + | a narrower or a wider field of view than the game's |
| R | back to the game's camera and its field of view |
| 1, 2, 3 | textured, without textures, wire frame |
| F6 | the next of those three; while the game plays too (1, 2 and 3 are the game's keys then) |
| B | the faces the game's camera could not see, on or off |
| H | the HUD (the 2D layer in front and the 3D gauges), on or off |
| K | the 2D backdrop, on or off |
| V | one viewport at a time, then all of them again |
| L | the whole course: every model the frame's memory holds, near or far, at its nearest detail; again: with what the game turned off too; again: as the game draws it (not while the game goes) |
| J | where the game's own objects are (the Objects panel's), as dots over the picture: bright in the scene now, pale away; the one picked in the panel ringed and named, the one under the pointer named. A running game held, of a game whose world numbers the frame has (Sega Rally 2) |
| T | all of the game's pack, off or on (it starts on): its textures in the place of the game's, and the letters and the pictures it has for the 2D (texts, a HUD's dials and signs, the backdrops and skies of its `sky/` folder) drawn sharp |
| F1 | the options: a switch for each half of the pack, how wide the picture may get, **Motion Smooth** (while a game plays, the pictures between its frames drawn as things move, a frame behind it), its quality (**Antialiasing**: MSAA off to 8x, or NVIDIA's DLAA and DLSS Quality to Ultra Performance on an RTX card, with **DLSS model**; **Texture filtering**: anisotropic off to 16x, off being the board's look without mipmaps; **Render scale**: the 3D at 50 to 200% of the window's size, each changed while the picture is drawn; **Max FPS**: with Motion Smooth, pictures drawn a second at most, the screen's other refreshes showing the one before again), and a running game's sound and controls ([LIVE.md](LIVE.md)); kept in the game's `save\nico_engine\settings.ini`. With the game held it stays open beside the editor: the picture, its camera and the panels go on working, and the keys are the options' only while their window is in front (clicked); while the game plays it holds the game as before |
| X | save the selected model's textures to `out\viewer_textures` |
| Del | hide the selected model, or show it again ([MODS.md](MODS.md)) |
| Arrows, PgUp, PgDn | move the selected model |
| C | an edit is to the selected copy alone, or to every copy of the model (all of them are lit then) |
| Backspace | the selected model as the game has it |
| Ctrl+Backspace | the Mod emptied |
| Ctrl+Z, Ctrl+Y | undo, redo |
| M | the Mod (what was hidden and moved) off, and on |
| O | open another snapshot |
| F5 | run the game the snapshot is from, or hold it ([LIVE.md](LIVE.md)) |
| Tab | while the game plays: the card of its controls, on or off |
| F2 | the editor (menus, panels about the picture) on or off: off, the picture alone |
| F12 | screenshot (`out\viewer_<frame>_<n>.bmp`) |
| F9 | while the game plays: Motion Smooth's check, the game held ([LIVE.md](LIVE.md)) |
| F7 | how wide the picture may get: 4:3, 16:9, 21:9, 32:9 (the View menu says which) |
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

The Inspector shows, for the selected model, its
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
  models are whole from any side. Each is drawn once the camera is in front
  of it: from the game's own camera none is, and the picture is the game's
  (a card with a picture on one side and a plain back on the other shows its
  picture, as in the game, and its back from behind). In wire frame all of
  them are drawn, in grey. Sega Rally 2's scene builder keeps them
  itself. Star Wars Trilogy's and The Lost World's do not, so the viewer builds the frame a
  second time with every polygon two-sided and takes what the first build
  left out; a model the two builds do not agree on stays open at the back.
  Sega Rally 2's builder sets the cars down on the road after it has left
  their faces out, so those were left out with the car up to 25 cm higher
  than it is drawn: the adapter works out by how much from the faces
  themselves (`moved_along`, `frame/free_view.h`).
  Translucent faces that were left out are not kept in any of the games.
- **The HUD's 3D parts stay put.** The viewports the game draws over the
  picture (the gauges, the countdown) do not follow the free camera; H hides
  them. The world and the player's car do. In Star Wars Trilogy the
  viewports the game draws with the world's camera (the fighters, the speeder
  bikes) follow as the world does, and the star field turns with the camera
  but stays around it, as something infinitely far away.
- **Nothing moves.** One frame: no animation, no physics. (A model can be
  moved by hand, and stays moved in every frame: [MODS.md](MODS.md).)

## What the picture is

The engine's renderer draws the frame as the arcade board's rules say. What
it can add to that (the sun's shadows, haze, bloom, ambient occlusion, light
traced through the world on a graphics card that can) is the **Effects**
page of the options (**F1**), a switch for each: all on for Sega Rally 2, the
game they were made for, as in its own program, and all off for the other
two games, where they were never tried. They are drawn in a still as in the
game running, from the free camera too; in wire frame there are none.

It began as Sega Rally 2 Native's renderer, so a Sega Rally 2 snapshot looks
as it did in that game's own viewer. Star Wars Trilogy Native's renderer had
grown apart from it, and what it does of its own is not in the engine's yet.
A Star Wars Trilogy snapshot is whole and in its place, but without those
touches:

- lasers, engines and other self-lit surfaces are not made brighter (the
  game draws them 1.5 times as bright, 1.2 on its sand; the engine
  takes one figure from a game's `look.h`, `SELF_LIT`, and the game has no
  `look.h` yet);
- the Death Star has no lit and dark side of its own;
- Vader has no gloss, the desert no ripples, the lightsabres no glow;
- the trench does not fade into the dark.

The Lost World is drawn by the same renderer too. What its own renderer adds
to the arcade's picture (its rain and its weather) was never part of a
snapshot. Its skies are drawn anew in a snapshot as in the game that runs,
when its Sky setting says Procedural ([LIVE.md](LIVE.md#the-lost-world)); the scenery that its builder marks as still fading in from the
distance is drawn whole. The black bars of its cinematics are taken out, as
its own program does, and in a picture wider than 4:3 its scores and its
ammunition go out to the sides ([LIVE.md](LIVE.md#the-lost-world)).

Sega Rally 2 Native's scene builder sets the roadside boards, the people and
the cars down onto the ground: the arcade keeps them a little above it (a
board 10 cm, a car up to 25) over a dark patch, and a shadow cast from there
begins away from the thing's foot. The engine leaves the builder to it, as
the game's own program does, so the picture is that program's. Two things
follow in a frame looked at from elsewhere: the faces the game had left out
of a board, a person or a far car are where the arcade had them, a little
above the rest of it (the player's car and the rivals near it are whole);
and whoever wants the arcade's places sets `SR2_SCENERY_AS_IS`,
`SR2_ACTORS_AS_IS` and `SR2_CAR_AS_IS` in the environment, as for the game.

The dark patch under each car is the game's shadow for it. With the sun's
shadows traced (**Sun shadows** on and **Ray tracing** not off) every car
casts its own and the patches are left out; without, they are the cars'
shadow, as in the arcade.

Sega Rally 2's clouds of dust (**Dust** on the Effects page) are raised by
the wheels from one frame of the game to the next, so only the game running
has them ([LIVE.md](LIVE.md)): a snapshot shows the arcade's flat fans of
dust, as the game's own viewer does.

The same goes for what each game's scene builder marks for its own renderer
alone: Sega Rally 2's cars are known to the engine (as bodywork), Star Wars
Trilogy's explosions and sand are not.

## The whole course (L)

The game puts its scene in the Real3D's culling RAM as a tree of nodes, and
leaves out from the picture what is far from its camera (each node's level
of detail). **L** tells every node not to cull (`model3/whole_world.*`, on a
copy of the frame's memory): everything the memory holds is built, at its
nearest level of detail, to be looked at from anywhere with the free
camera. Pressed again, the nodes the game turned off (both discard bits)
are turned back on too: what it keeps in memory and does not draw. What the
game writes there only near its camera (Sega Rally 2's course objects:
spectators, signs, cones) is not in it.

## The editor

The editor (roadmap milestone 4) is drawn with Dear ImGui over the whole window
while the game is held or a snapshot is looked at; while the game goes, the
picture has the window to itself but for a card in its corner with the game's
controls and the engine's keys (Tab hides it; it takes no key and no click, all
are the game's). F2 turns the editor off: the picture alone. Without it (if
its panels could not be started) the options cannot be opened either, and
what it would say is in the console.

**Font** (the options' Editor page) is the typeface of the editor's
own letters: Inter, which the program keeps inside itself (the typeface of
many editors, Unity's among them), or Windows' own, Segoe UI. What is all as
wide (ids, numbers, the console) is Consolas with either.

**Text size** (the same page) is how tall they are: 16 pixels as the program
comes, 12 to 20; on a screen Windows scales (125%, 150%) they are scaled
with it. The window's size does not change them; dragged to with the mouse,
a size is taken when the button is let go.

**Text** (the same page) is how those letters are fitted to the screen's
pixels, which FreeType does (its hinting). Soft, as the program comes: not
fitted at all, the font's own shapes. Natural: in height only, the space
between them as the font has it. Sharp: both ways, the stems of the letters
on whole pixels, which sets them a little wider. All three change at once,
to compare them.

**Play in the editor** (the Game menu, and the options' Editor page; off as
the program comes) keeps the editor around a game that goes: the game plays in
the editor's picture, between the panels, and the button in the bar holds it.
The panels of a frame (Scene, Frame, Objects, Inspector) and the File, Edit
and View menus wait until the game is held; the console, the options and
Calibrate the effects go on working. The keyboard and the pads are the
game's as ever; the mouse's buttons are the game's only on the picture, so a
click on a panel or on the bar is no shot, and the arrow is hidden only
where the guns' sights are drawn.

- **The top bar**: the menus (File, Edit, View, Game, Window, Help; each item
  does what its key does, and names the key), what is in hand, the game's
  button (F5) in the middle, and at the right the Mod (a click turns it off and
  on, as M), undo, redo and the options (F1).
- **The picture** is drawn in the hole the panels leave, not under them, below
  its own thin bar: the tools and Center / Pivot, how it is drawn (as the game,
  no textures, wire frame) and what of it is shown (**Show**: culled faces,
  HUD, 2D backdrop, the HD pack, the whole course, the viewports, the game's
  objects; its label counts what is not as the game has it), and at the right
  the frame's polygons and models and the camera. Nothing covers the picture.
  What the mouse does is in the status line while nothing else is said there.
- **The gizmo** over the selected model, as in today's engines: **W** arrows
  to move it, **E** rings to rotate it, **R** handles to scale it (the square
  in the middle: all of it at once), **Q** none. The tools are also on the
  picture's bar. The handle under the pointer lights up; a drag is one change
  for Ctrl+Z, and Ctrl held while dragging goes in steps (a tenth of a metre,
  15 degrees, a tenth of the size). Moving is along the model's axes as the game
  has them; rotating and scaling are about its own axes as it is turned, so
  those handles turn with it. **Z** (or Center / Pivot next to the tools) says
  where the handles stand: in the middle of the model (**Center**, the box
  about its triangles: rotating and scaling go about that point, and the move
  makes up for it) or on its own origin, where the game places it (**Pivot**).
  Center is the first: a piece of scenery the game places by an origin far away
  still has its gizmo on it. In the editor W A S D Q E fly only with the right
  button held, and the game's camera is Home (R without the editor).
- **Scene** (left, above): the Entities the Mod keeps, a row each: its name,
  or its model's id; whether it is every copy of the model or one; what it
  changes (hidden, moved, rotated, scaled, or only named). A click selects it in
  the frame in hand (C is set to match), the right button renames it or puts it
  back as the game has it. **Add the selected model to the Scene** names a
  model without changing it. The field keeps names or ids with those letters.
- **Frame** (left, below): every model of the frame, by its viewport (the
  world's open), with its name when it has one in the Scene. A click selects
  one, as a click on it in the picture does, and one selected in the picture is
  gone to in the list. The field keeps only the ids with those hex digits in
  them. A hidden model is struck through.
- **Objects** (a tab beside the Frame): what the running game has placed in
  its world by itself, from a table of its own, as its memory has it in the
  frame held (`nico::Live::objects`). Sega Rally 2: its course objects
  (spectators, cameramen, flashes, cones, signs, tyre barriers...), from the
  table the race's set-up copies from the ROM (`0x497CCC`, the game's
  `docs/game_ram.md`), a row each: its kind (the game's name for it), the
  point of the track it goes with, where it is in the game's own numbers, and
  whether it is in the scene now (the game puts one there only near its
  camera). The field keeps the kinds with those letters; a click on a row
  picks the object, ringed and named over the picture (**J** shows them all
  there). Only a running game held has them: a snapshot keeps no main memory.
  Where they go in the picture: Sega Rally 2's world hangs from one node whose
  matrix is its camera, and below it the scenery and the objects are in the
  same numbers as the table, so the frame's world view knows the game's world
  numbers exactly (`nico::View::game_space`, `model3/game_space.h`).
- **Game > Write a report of this frame** (a running game, held): what the
  frame was made from, as text, to `reports\<game>_<frame>.txt` beside the
  program: the game's tables (Sega Rally 2: its round, its course objects
  word by word, the types they are of, and where its RAM holds what the
  nodes below the world's camera point to: `W` lines), the Real3D's scene graph
  (`model3/scene_report.h`: every viewport, every node with its words, its own
  transform and where it puts what is below it, every model drawn) and where
  the frame's models are (as `--log-models`). It holds numbers from the game's
  memory, so from its ROM: keep it to yourself.
- **Inspector** (right): the selected model as an Entity. Its name (typing one
  puts it in the Scene; Enter keeps it), its id, polygons and copies. **This
  copy** and **Every copy** are C's two choices. Then its Components:
  **Transform**, with **Position** (the move along the model's axes as the game
  has them, in metres), **Rotation** (degrees about its own axes: z first, then
  x, then y) and **Scale**, each dragged or typed (double click or Ctrl+click),
  one change for Ctrl+Z each time one is let go; **Reset** and **As the game has
  it** are Backspace. **Visible** is Del. **Model**: where it is in the frame,
  and its textures with their pictures (**Save them** is X). **Go to it** is F.
- **Console** (below): what the viewer said.
- **The status line** (bottom): what is going on, the last thing said, where
  the Mod is kept, the pads, the pictures a second.

On a screen Windows scales (125 %, 150 %), the window is drawn at the screen's
own pixels, its letters too, so nothing is stretched or blurred; it opens and
writes as large as the scale asks.

The panels can be moved, resized, closed (Window brings them back) and docked
elsewhere; where they are left is kept in `NicoEngine-editor.ini` beside the
program, and Window > Reset layout puts them back. A panel, or the options
(F1), dragged out of the window becomes a window of its own, which can go to
another monitor (Dear ImGui's multi-viewport); dragged back over the window it
docks or floats there again. The engine's keys (F1, F2, F5...) are read by the
main window: with one of those windows in front, click the main one first.
Every change goes to the
Mod and its file at once, as with the keys. While a field is typed in, the
keys are its own; a click or the wheel over a panel is not the picture's.

## Calibrating a game's effects

**Game > Calibrate the effects** sets how strong each of the renderer's
extras is for the game in hand when a player turns it on (`nico::Look`,
`frame/source.h`). Today that is **Sun**: 1 is the strongest (the sun +45%,
the ambient, all the light the shade has, −40%: made for Sega Rally 2's
desert), 0.4 keeps detail in the shade. A change shows on the picture at
once. **Save to the game** rewrites the game's `src/video/look.h`, a header
the game's own program compiles in (The Lost World does, its `app.cpp`) and
the engine too (`model3/game_look.h`): at their next build both have it, and
a player only turns Sun on or off, in the game's own menu. Commit `look.h`
with the game. A game without one gets the strongest.

**Self-lit** is in the same window and the same header (`SELF_LIT`), but it
is no effect: it is how bright the game's own program draws a self-lit
polygon that has no shade of its own (lamps, fire, signs, drawn skies and
backdrops), and it is always on. 1 draws them as coloured (Sega Rally 2's
way, and what a game without the value gets); The Lost World's own program
draws them 1.5 times as bright. The tools' own marks (a selection's tint and
lines, the gizmo) stay as coloured whatever it says.

**Contrast** (`CONTRAST`) is the same kind: how much of a gentle S-curve
about the mid-tones the world's picture takes under its HUD, always on. 0.22
is Sega Rally 2's and Star Wars Trilogy's (the shade a few steps darker, the
lights a few brighter), and what a game without the value gets; The Lost
World's own program has none, 0.

Three more are a game's own tuning of an effect, in the same window and
header: **HDR highlights from** (`HDR_KNEE`: where whites start to roll off;
0.9 here, 0.8 in The Lost World's own program), **HDR least exposure**
(`HDR_LEAST`: how far a bright scene is closed down; 1 never darker than
drawn, 0.9 in The Lost World's) and **Sky glow** (`SKY_GLOW`: how much of a
bright sky feeds the bloom away from the sun; 0.2 keeps the glow around the
sun and lets go of it as the whole sky gets bright, 1 is all of the sky's
bright part, as The Lost World's own program has it), and the sun shadows'
**Shadow depth** (`SHADOW_DEPTH`: how much of the sun's light a shadow cuts;
1 all of it, 0.75 in The Lost World's), **Shadow reach** (`SHADOW_RANGE`:
how far ahead of the camera they are drawn, in the world's units; 100 here,
220 in The Lost World's, whose map is spread thinner for it) and **Shadows
indoors under** (`SHADOW_INDOORS`: a world smaller than this, by its
farthest scenery, is taken to be indoors and gets none; 120 here, 0 in The
Lost World's, which draws them in every scene with a sun). The ambient
occlusion has **Occlusion radius** (`AO_RADIUS`: its reach in the world's
units; 0 leaves it to the size of the world, 6 at most and gentler in a
small one; 12 in The Lost World's), **Occlusion up to** (`AO_LOW`,
`AO_HIGH`: the heights above the ground between which it fades out; 0 at no
height; 25 and 35 in The Lost World's, whose canopies are a flat ceiling)
**Occlusion traced** (`AO_TRACED`: with ray tracing, how much the rays
that meet something darken; 1.3 here, 2 in The Lost World's) and
**Occlusion traced from the moving models** (`AO_ACTORS`: those rays also
meet the models that move, so a creature shades its own belly and legs and
the ground under it, as it does without ray tracing; off here, where the
cars have their own probes and the spectators are flat; on in The Lost
World's, whose own program traces its dinosaurs with the scenery).
**Moving models solid to the sun's rays** (`ACTORS_SOLID`: with ray
tracing, the models that move stop the sun whole, the clear texels of their
cut-outs and their glass too, from any height: a car's decals and windows;
on here. Off in The Lost World's, where a door hanging open or a barrier is
such a model as much as a dinosaur: they cast as the scenery does, cut-outs
by their texture, nothing see-through, nothing high above the ground).
**Outlines against the picture behind through DLAA** (`ALPHA_DLAA`: with
DLAA or DLSS, the alpha of the 3D image, where the picture behind shows
through, goes through DLAA too, a second run of it, as The Lost World's own
program does; off here, where a plain filter over time does it for a
fraction of the cost. The two do not draw an edge alike, least where DLSS
enlarges the image, and the difference is a dark and a light pixel along the
outline of anything the colour of what is behind it: The Lost World's
trees in the fog of the T-Rex's forest. On in The Lost World's). A
`look.h` written before a value existed gets the engine's.
