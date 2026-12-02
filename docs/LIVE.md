# A game running in the engine

**F5** in the [viewer](VIEWER.md) runs the game itself, in the viewer's
window: the game's own program computes each frame, the adapter makes it into
a [Nico Frame](NICO_FRAME.md) and the engine's renderer draws it. Nothing of
the game's own renderer or window is used. **F5** again holds the game where
it is, and the frame it was held on is one you can fly around, pick models in
and look at exactly as a snapshot.

The three Model 3 games run. Sega Rally 2 came first and has the most: the
cabinet's game, played with the keyboard, a gamepad or a steering wheel, with
what its own program adds to the picture. Star Wars Trilogy and The Lost
World are first versions, the cabinet's game of each: the first played with
the keyboard, the mouse or a gamepad, the second with the mouse as a gun and
gamepads. [Star Wars Trilogy](#star-wars-trilogy) and [The Lost
World](#the-lost-world) have what is their own, and most of this page,
written for Sega Rally 2, holds for the three. See
[What it does not do yet](#what-it-does-not-do-yet).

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
which is not compiled): the game's side, `live_game.cpp`, starts the boards
and gives the game its controls, `live_host.cpp` beside it has the few things
the emulator asks of its window, and `model3/live_source.cpp`, the same for
every game, takes each frame the game sends to the Real3D board and makes it
into a Nico Frame. The viewer sees none of this: it asks for a `nico::Live`
(`frame/source.h`). The game's side is in the game's own repository when the
game keeps the game API (its `src/engine/`, and its `docs/NICOENGINE.md`: The
Lost World so far), or here, in `model3/games/<game>/`, until it does
([GAME_API.md](GAME_API.md)).

One viewer holds every game that can run, each one's emulator and program
whole. The C++ of each is compiled inside a namespace of that game, so two
games' files of the same name do not meet. Their C has no namespace (the
68000 and Z80 cores, the music board's MP3 decoder), and each game brings its
own copy (The Lost World's 68000 is not even set up as the others'): in the build of a game each of those names gets the game's id in
front (`model3/c_names.txt` lists them). Only one game runs in a run of the
viewer.

The gamepads are the engine's to read, once for every game (`input/`, with
SDL3, the same library the games use): a game is given them as they are, the
sticks, the triggers and the buttons by their place on the pad
(`frame/controls.h`), and its adapter says what each does in that game
(`model3/games/sr2/live_drive.h`, `model3/games/swt/live_lever.h`), or one of
the engine's control modules does, the same for every game played with it
(`modules/light_guns.h`, the light guns: The Lost World, whose table the
engine's host calls, `host/game_table.h`). The
mouse is given the same way: where it points over the game's own screen
(`nico::Live::pointer`), its buttons among the keys. The steering wheel is not the engine's
yet: it is read by the game's own code (its `src\runtime\wheel.cpp`,
compiled as it is, like the emulator), which the engine tells of the
joysticks that are plugged in.

Nothing of the game is copied into this repository, and the game's
repository is not changed. **The recompiled program is made from the ROM: it
stays in the game's folder on your PC and never belongs in this
repository**, nor does anything built from it.

## Building

`build_engine.bat`, as for the viewer. The game has to have been built in its
own folder with its own `build.bat` (that is what leaves the recompiled
program in `build\gen` and the ROM's files in `data`). If it was, the viewer
is built able to run it; if it was not, the viewer is built as before, and
CMake says so:

    -- Game sr2 running in the engine: with the program of D:/Games/SegaRally2Native/build/gen (... files)
    -- Game swt running in the engine: not built (the game itself was never built in ...)

Each game by itself: the viewer runs the ones that were built in their
folders and opens the snapshots of the others.

The first build with the game compiles the whole recompiled program again,
for the engine: that takes as long as it takes in the game's own first build.
Later builds only compile what changed.

Two CMake options:

| | |
|---|---|
| `NICO_LIVE` (on) | Off: the viewer only opens snapshots, and nothing of a game's emulator or program is compiled. |
| `NICO_LIVE_STANDIN` (off) | On: an empty program stands where the recompiled one goes, so that everything else compiles, links and is tested where there is no ROM (the automatic check on GitHub). Such a viewer can start no game, and says so. |

## Using it

Run `NicoEngine.exe` and press **F5**, with a snapshot of the game open, or
start it with `--play` (no snapshot is needed then). What follows is Sega
Rally 2; the controls and options of [Star Wars Trilogy](#star-wars-trilogy)
and of [The Lost World](#the-lost-world) are further down.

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
| Pad: left stick | steer |
| Pad: RT, LT (or A, B) | accelerate, brake |
| Pad: RB, LB | shift up, down |
| Pad: Y, X | VIEW CHANGE, hand brake |
| Pad: BACK, START | a coin, START |
| F5 or Esc | hold the game |
| F1 (pad: both sticks pressed) | the options: the pack, the sound, the keys, a pad's buttons and its vibration |
| M | the Mod off, and on ([MODS.md](MODS.md)) |
| T | all of the game's pack on, and off: HD textures, sharp texts and HUD (the card in the corner says which; the options have a switch for each) |
| F7 | how wide the picture may get: 4:3, 16:9, 21:9, 32:9 (the card in the corner says which) |
| Tab, F11, F12 | the card of the controls in the corner, full screen, screenshot |
| F9 | Motion Smooth's check: the game held, a report of its last two frames and of the last pictures' clock (`out\smooth_<frame>.txt`), and three pictures between the two frames (`_0`, `_50`, `_100.bmp`) |

Those are the keys and the buttons as they start: the options give each
control another (below).

Held, the frame is the viewer's: every key and the mouse work as they do on a
snapshot (the camera, 1 2 3, B, H, V, a click to select, X), and **F5** goes
on with the game from where it was. What was chosen while it was held stays
on when it goes on: the game can be played in wire frame, or with its HUD
off. So does what was changed: a model hidden or moved while the game was
held is hidden or moved as the game goes on ([MODS.md](MODS.md)). A snapshot can be opened meanwhile (**O**, of the same game); **F5** goes
back to the game.

### A picture wider than the cabinet's

In a window wider than 4:3 the game is shown wider, as its own program shows
it: more of the world to both sides, no more up and down. The window opens at
16:9; **F7** goes round how wide the picture may get (4:3, the cabinet's own
screen; 16:9; 21:9; 32:9), and `--aspect` sets it from the start.

- **The race's HUD goes to the corners.** The times and the position on top,
  the rev counter with its needle, the speed and the car's name below, each
  goes out with its side of the screen; the time left and the co-driver's
  arrow stay in the middle. No further than a 16:9 picture's edges: on a
  wider one they stay there. The other screens (the selects, a stage's intro,
  the results) keep the cabinet's 4:3 in the middle.
- **What the game draws over its whole screen is as wide as the picture**: a
  fade or a flash covers the sides too.
- The black bars of the game's cinematics are taken out, as they are in a
  snapshot.

Which parts of the HUD go where is Sega Rally 2's own rule, the one its own
program has (`model3/games/sr2/race_hud.h`); that a part of the screen can
belong to a side is the engine's, for any game (a frame's bands:
[NICO_FRAME.md](NICO_FRAME.md)): The Lost World's scores go out by a rule of
its own. The game itself still draws for a 4:3
screen, here as in its own program: far to the sides a piece of scenery may
appear a moment late.

### Texts and HUD in high resolution

The game's pack is on when the viewer starts, as in the game's own program.
**T** turns all of it off (the picture is the arcade's then) and on again,
while the game runs or held; the options (**F1**) have a switch for its
textures and one for its texts and HUD. What was chosen is kept for the next
run. With the pack on, besides its textures:

- **The texts are drawn sharp.** The letters and digits the pack has drawings
  of (the game's `textures\text`: menus, captions, the times, the speed) are
  drawn from them at the window's own resolution, in the colours the game
  gives them at that moment.
- **The HUD's pictures are the pack's.** The rev counter's dial, the gear
  box, the countdown and the co-driver's signs (the game's `textures\2d`)
  are shown in the place of the cabinet's, and what the game changes on top
  of one stays on top.
- The few frames between a stage's START!! card and the race, where the
  cabinet shows the race's HUD over leftovers of the card, are left black, as
  the game's own program leaves them.

The game's own code finds the letters and the pictures on the screen, as in
its own program (`model3/screen_pack.h`); a frame then says them the engine's
way, a letter in a cell and a picture over a rectangle
([NICO_FRAME.md](NICO_FRAME.md)), and the engine's renderer draws them for any
game. The game's own program shows at most 27 of the pack's HUD pictures in
a run, the first ones it meets; here there is no such limit: the graphics
card has the ones in use, whichever they are.

Not yet: the pictures a pack has for the backdrops (the game's
`textures\sky`; Sega Rally 2's pack has none).

### Gamepads and steering wheels

A pad can be plugged in at any moment. The first one drives; BACK and START
work on any of them. The buttons are named as on an Xbox pad and go by their
place, so they are the same on a PlayStation or a Nintendo one. The pad that
drives vibrates with what the cabinet's wheel would feel (the game's force
feedback), and so do the triggers of a pad that has motors in them. The
keyboard goes on working beside the pad: the stronger steering of the two
counts, and the pedal pressed the most.

A steering wheel works as it does in the game, because the game's own code
reads it, with the settings the game keeps for it: `save\wheel.ini` in the
game's folder (which axis steers, the pedals, the buttons, the shifter, the
rotation, the force feedback and its strength). A wheel set up in the game
(its OPTIONS, WHEEL SETUP) is set up here; the engine has no screen for that
yet, so a wheel that needs setting up is set up in the game, or by hand in
that file. As in the game, the file is written with its defaults the first
time a wheel is plugged in.

At SELECT CAR each press of an arrow goes one car on, as in the game, and
so does each press of a pad's cross or a push of its stick past half way;
the cars are where the game puts them (eight with the hidden pair). At NAME
ENTRY the same go one letter on. A pad's stick steers straight, as in the
game: the wheel's angle follows the stick's past a dead zone of 4%.

### The options

**F1**, or both sticks of a pad pressed, opens the options over the game,
which stands still under them, its sound too; **Esc** or **F1** closes them
and the game goes on. They also open over a held frame and over a snapshot.
The arrows choose and change, **Q** and **E** turn the pages, **Backspace**
gives the chosen one the value it starts with. A pad does the same: its
cross or left stick, A to change, B to go back, X for the first value, LB
and RB for the pages.

| Page | What it has |
| --- | --- |
| Picture | under **Display**, how wide the picture may get (F7's widths), Motion Smooth and Max FPS; under **Quality**, Antialiasing, DLSS model, Texture filtering and Render scale; under **HD pack**, **HD textures** (the pack's pictures in the place of the game's textures: in Sega Rally 2, the cars' liveries) and **HD HUD and texts** |
| Effects | what the renderer adds to the arcade's picture, each by itself, as the game's own program has them: **Distance haze**, **Bloom** (off, low, medium, high), **Ambient occlusion**, **Sun** (as strong as the game is calibrated: Game > Calibrate the effects, compiled from the game's `src/video/look.h`; in a drawn sky it also draws the sun, a small disc with a warm halo that goes with the clouds), **Sun shadows**, **Ray tracing** (off, shadows, shadows and occlusion: how **Sun shadows** and **Ambient occlusion** are drawn, traced through the world instead; each still needs its own switch on), **Soft particles**, **Rim light** (an edge of light on creatures, people and vehicles), **Modern torch** (the night's spotlight shaded, soft, glowing in the air), **Night sky** (faint moonlit clouds on a deep blue where a dark scene leaves the backdrop black), **Light shafts** (sunlight streaming out between trees and silhouettes when the sun is in or near the picture; the four The Lost World's, off until turned on), **Weather** (the game's own light, or Sunny, Cloudy, Fog, Rain, Storm over it, outdoors in daylight only), **Rain** (off, light, heavy: a dense fall of drops where the game rains, The Lost World's T-Rex forest, or the weather asks; the world gets wet, with puddles and ripples), **Lightning** (flashes and bolts in a storm, the game's own rain and a dark grey fog), **HDR lighting**, **RT reflections**, **Global illumination**, **Colour saturation**, **Gamma**, **FXAA**, **Sharpen**; and, of the game's own, its **Dust** (enhanced: clouds that hang over the road and stones thrown up by the wheels, as its own program starts with; or original: the arcade's flat fans behind the wheels) and its **Object distance** (how far ahead the spectators, cameramen and signs appear: 100 to 250 m, 250 as its own program starts; the cabinet's 100) |
| Game | **Forest**: the fifth course in practice, the stage the ROM has but no select reaches, as the game's own program adds it (on); its card has the game's own picture; **Hidden cars**: the Toyota Celica and the Lancia Delta in SELECT CAR, eight in the arcade's V (on); **Telemetry** (off) and its **format**: DiRT Rally's packet (UDP port 20777) or the OGS-TS stream, as the game's own program sends them |
| Sound | how loud the sound and the music are, 0 to 10: 5 is the cabinet's |
| Keyboard | the key of each control: steer left and right, accelerate, brake, shift up and down, VIEW CHANGE, hand brake, coin, START |
| Pad | its vibration (off, low, medium, high: what the game's own program works out from the player's car, the ground under each wheel, slides, hits and landings) and how much of it the motors in the triggers get; what steers (the left stick, the right one, the cross); the button or trigger of each control, the pedals on two each |
| Editor | what is the editor's own and no game's: **Play in the editor**, its **Font** and its **Text** ([VIEWER.md](VIEWER.md)) |
| Wheel | **WHEEL SETUP** (step by step: the wheel and its rotation, the pedals, the paddles, an H shifter, which way the forces push), the axis or button of each control with what it reads now, the force feedback's gain, centring spring and direction, the rotation and the dead zone |

The options are a window of the editor's over the picture: the pages down
its left, each setting a row with its name and its control (a switch,
choices side by side, one of many with an arrow each way, a slider, the key
or button it has), under the page's headings where it has them. What a
setting is about is said in the strip under the rows, for the one the
pointer is on or else the chosen one. The keys and the pads drive it, and so
does the mouse: a click on a page, a switch, a choice, on one of many (which
lists them all under it), on the arrow before a control that is not as it
was at first (which puts it back), or on a control's key to give it another.

A key or a button is given by choosing the control, **Enter** (A on a pad),
and then pressing the one wanted: a key for the keyboard's page, a button or
a trigger for the pad's. One that another control had leaves that control
with none, and the menu says so. The keys that are always the same (6 and 2,
F2, F3) and the viewer's own (F1, F5, F6, Esc, Tab, F7, F11, F12, M, T) can be
given to nothing. **Esc** stops the waiting, which also ends by itself after
five seconds.

The effects are on from the first, as in the game's own program, but for
**FXAA**: the game gives it to a card without DLSS in the place of MSAA, and
the engine draws with MSAA, DLAA or DLSS (**Antialiasing** on the Picture page, or `--msaa`).
With it off, FXAA takes its place, far cheaper on an older card. A switch changes the picture under
the menu at once, which is the way to see what each one does. **Ray
tracing**, **RT reflections** and **Global illumination** need a graphics
card that traces rays fast enough (NVIDIA RTX 30, AMD RX 7000 or newer, Intel
Arc; `NICO_RT_ANY_GPU=1` offers them on any card whose driver traces rays):
on another they are listed as off and cannot be changed, and the sun's
shadows come from a shadow map. With the shadows traced, the dark patch the
game draws under each car is left out: the car casts its own. With the sun's
shadows on, the textures Sega Rally 2 has with a shadow painted in (FOREST's
road) are drawn as the plain one, so the shadow does not come twice. On
FOREST, as the game runs, its builder is told what the renderer adds to the
light (the **Sun** and **Sun shadows** switches): it lights FOREST's world with
more ambient light, as the other courses have, leaves out the dark band the
game paints across the road under the start's arch while the sun casts its
shadows, and keeps the car's shadow patch above the road. A snapshot of
FOREST is drawn as the game lit it: it holds nothing that says which course
it is. **Dust** is
the game's own doing, not the renderer's: enhanced, the game's builder takes
the arcade's fans of dust out and raises clouds in their place, frame after
frame, so switched in the middle of a race the clouds begin anew behind the
wheels.

Everything set there is written at once to `save\nico_engine\settings.ini`
in the game's folder, a line for each setting, and read when the viewer
starts with that game: the game's own program and its `settings.ini` know
nothing of it. `--aspect` wins over the width the file has.

The wheel's page is the game's own: its rows are the ones the game's program
has under OPTIONS, WHEEL, read and set by the game's own code and kept in the
game's `save\wheel.ini`, so a wheel set up here is set up in the game and the
other way round. **Enter** on a control opens a window that waits for that
control to be moved or pressed on any wheel, pedal set or shifter plugged in
(ten seconds, **Esc** stops it); **Delete** leaves it with none; **Left** and
**Right** change a setting. The wheel itself drives the menu too: its hat
chooses, two of its buttons accept and go back (`menu_accept` and `menu_back`
in `wheel.ini`), the paddles turn the pages.

For the engine a game's options are a list its adapter gives
(`nico::Live::settings`, `frame/settings.h`): the menu, its file and the
listening for a key are written once for every game, with no window in them
(`nico::Menu`), and the viewer only draws it. A page a game keeps by itself,
as the wheel's, is rows and a window the adapter gives each time it is asked
(`nico::Live::pages`, `rows`, `prompt`) and requests it takes (`ask`): the
menu knows nothing of wheels. Sega Rally 2's is in
`model3/games/sr2/live_wheel.h`.

The game keeps the cabinet's memory (the operator's settings and the records)
in `save\nico_engine\eeprom.bin` inside the game's folder, a file of the
engine's own: the saves of the game's own program are not read or written.

A game cannot be ended and started again in the same run: close the viewer.

### Star Wars Trilogy

The cabinet's game from its SEGA logo: a coin, START, and the mission select
with the lever. The cabinet has one flight lever with two triggers and an
EVENT button; here the lever is held by the mouse, a pad or the arrows.

| While the game runs | |
|---|---|
| 5, 1 | a coin, START (6 and 2: the second pair) |
| Mouse | the game's sight goes where the mouse points |
| Left, right, middle button | the trigger, the second trigger, the EVENT button |
| Arrows | the lever all the way over, while held |
| Space, Ctrl, E | the trigger, the second trigger, the EVENT button |
| F2, F3 | the cabinet's TEST and SERVICE buttons |
| Pad: the sticks | move the sight, which stays where it is left |
| Pad: a stick pressed | the sight back to the middle |
| Pad: RT or A, LT or B | the trigger, the second trigger |
| Pad: X | the EVENT button |
| Pad: BACK, START | a coin, START |

The viewer's own keys (F5, F6, Esc, F1, T, F7, Tab, F11, F12, M) are the same as
for Sega Rally 2.

The mouse, the pad and the arrows all hold the one lever. Whichever of the
mouse and the pad moved last aims, and the arrows over either while they are
held. The mouse does not move the lever as a hand would: the lever is held
where the game's sight comes to be under the pointer, as in the game's own
program, so a light gun seen as a mouse shoots where it points. The game's
sight trails the lever a little, as on the cabinet.

A pad's sticks move the sight as fast as they are pushed, faster after a
moment all the way over, and it stays where it is left; the options can make
them the lever itself instead, which goes back to the middle when they are
let go. The pad that flies vibrates with what the cabinet's lever would feel
and with each shot.

In a window wider than 4:3 the game is told how wide the picture is, as its
own window tells it: it keeps what the wider view shows, and the lever takes
the sight to the sides of it. The HUD stays in the 4:3 middle.

| Page of the options | What it has |
| --- | --- |
| Picture, Effects | as for every game. The effects were made for Sega Rally 2 and are off here until turned on: none was tried on this game |
| Sound | how loud the sound and the music are, 0 to 10: 5 is the cabinet's |
| Keyboard | the key of each control: the lever's four ways, the trigger, the second trigger, the EVENT button, coin, START |
| Mouse | **Mouse aim**: off, the mouse and its buttons are not read |
| Pad | its vibration and how much of it the motors in the triggers get (a kick in the right one on each shot, the left one on a reload); **Sticks** (sight, or lever); **Stick speed**, 1 to 10; the button or trigger of each control, the two triggers on two each |

What the game keeps is in `save\nico_engine` inside Star Wars Trilogy's own
folder: `settings.ini` and the cabinet's `eeprom.bin`.

### The Lost World

The cabinet's game from its SEGA logo: a coin, START, and the course select
with the gun. The cabinet has two light guns; here the mouse is player 1's
and a gamepad is a gun too.

| While the game runs | |
|---|---|
| 5, 1 | a coin, START (6 and 2: player 2's) |
| Mouse | player 1's gun: it points where the mouse does |
| Left, right button | fire, reload |
| F2, F3 | the cabinet's TEST and SERVICE buttons |
| Pad: the sticks | move the gun's sight, which stays where it is left |
| Pad: a stick pressed | the sight back to the middle |
| Pad: RT, RB or A | fire |
| Pad: LT, LB or X | reload |
| Pad: START | join the game: a credit and START |
| Pad: BACK | a coin |

The viewer's own keys (F5, F6, Esc, F1, T, F7, Tab, F11, F12, M) are the same as
for Sega Rally 2.

A shot outside the picture, or on its very edge, reloads, as a light gun
pointed away from the cabinet's screen does: so does the right button
anywhere. The game draws its own X where each gun points.

The first pad plugged in is player 1's, and shares that gun with the mouse:
whichever of the two moved last aims, and the buttons of both fire. Every
other pad is player 2's. A pad's START gets a player who is not in the game
into it, with the credit that takes (a coin and then START, as the game's
own program gives them); pressed by the first pad it also takes the gun from
the mouse. Over a dinosaur a pad's sight slows down,
follows it as it moves and is drawn gently to its middle (the aim assist, as
in the game's own program; the mouse has none). A pad shakes with each shot
and each reload, and the pads of a player who loses a life with a longer
jolt.

In a window wider than 4:3 the guns cover the whole picture, its sides too:
the game is told how far beyond its own screen they reach, as its own window
tells it, and aims there. The HUD goes out to the sides, as in the game's own
program: the scores across the top, each half to its side, while those rows
are a HUD (nearly nothing in their middle: not over a picture, nor with a
boss's name plate up between them), and the ammunition, which is 3D drawn at
a side of the screen. No further than a 16:9 picture's edges. What is lower
on the screen (the lives, the credits, the messages) stays in the 4:3
middle, as there. The black bars of the game's cinematics are taken out, as
its own program does by itself: they are as wide as the cabinet's screen and
no wider.

| Page of the options | What it has |
| --- | --- |
| Picture, Effects | as for every game. The effects were made for Sega Rally 2 and are off here until turned on: none was tried on this game. And on Effects, **Sky**: Procedural (as it starts), or Original |
| Sound | how loud the game is, 0 to 10: 5 is the cabinet's |
| Keyboard | the keys of the coin and of START |
| Mouse | **Mouse gun**: off, the mouse and its buttons are not read |
| Pad | its vibration; **Stick speed**, 1 to 10; **Aim assist** (off, low, medium, high); the buttons and triggers that fire and the ones that reload, three of each; the coin's and the one that joins the game |

**Sky: Procedural** is the game's own program's setting of that name: the
skies of the stages are drawn anew, a gradient with soft clouds that drift,
as sharp as the window is, in the colours of the cabinet's own picture of
each, whose trees along the horizon are kept. The game's own code finds
which of the cabinet's backdrops are skies (pictures that go round the
camera) and takes the colours from them; the renderer draws the clouds. With
Original the cabinet's own pictures are shown. A snapshot always has those.

What the game keeps is in `save\nico_engine` inside The Lost World's own
folder: `settings.ini` and the cabinet's `eeprom.bin`.

### Where the models are, frame by frame

To look at what the game does with something else than the eye (which way a
driver's head is turned in each of the frames after a cut), the viewer can
write where the game's models are in every frame it takes, as text:

    NicoEngine --play --log-models heads.txt --log-ids 0x1A2B3C,0x4D5E6F

`--log-ids` keeps it to those models. The ids here are made up: a model's
id is in the Inspector when it is selected, or run a few seconds without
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

- **The Lost World was never run where it was written**, as Star Wars
  Trilogy below: it compiles, links and its tests pass, and the game itself
  is first started on another PC. Besides what is said for Sega Rally 2:
  - Player 2 needs a gamepad: the second mouse (or light gun) the game's own
    program reads as player 2's gun is not read here.
  - No gyroscope: a pad's sticks and buttons only.
  - The crosshairs the game's own program draws over the picture (its own
    and the ones from a file) are not drawn: the game's X is.
  - What its own program adds to the cabinet's game is left out: the survival
    mode, the boss mode, the shuffled encounters, the weather with its rain
    and thunder, the subtitles' choice, the records. An arena reached here
    unlocks nothing there.
  - What only its own renderer draws is not drawn: its rain, and scenery
    dissolving into the distance.
  - Its procedural skies have no sun in them and no night sky over the
    dark stages, as its own program draws; and the clouds are worked out
    for every pixel of the sky in every picture, where its own program
    keeps them drawn in a panorama: it costs more of the graphics card.
- **Star Wars Trilogy was never run where it was written.** No ROM and no
  graphics card there: the whole viewer compiles and links with the game's
  emulator in it, and the tests check the way from the emulator's shared
  state to a frame and what the controls do, but the game itself was first
  started on another PC. Besides what is said for Sega Rally 2:
  - The game's own program finds its sight in each frame and corrects the
    lever so that the sight ends right under the pointer. Here the lever is
    held by the rule alone (its whole travel takes the sight over five sixths
    of the view), so the sight may be some pixels off the pointer.
  - No aim assist, no gyroscope, no flight stick as the lever itself: a pad's
    sticks and buttons only.
  - The remade explosions of its own program are not drawn: the arcade's are.
  - The HUD does not go out to the corners of a wider picture.
  - Its own program's mission select and menus are left out, as Sega Rally
    2's: the cabinet's own attract and mission select are what there is.
- **The wheel's page is plain.** The game's own menu draws the wheel and
  the pedals moving; here each control has a bar of what it reads.
- **The cabinet's own settings** (difficulty, the speed's unit, free play)
  are not in the options: they are in the cabinet's TEST menu (**F2**).
- **Not tried with a real wheel.** The pads' side is tried with a pad SDL
  makes up and the wheel's with a wheel SDL makes up, which has no motor: the
  force feedback and its test in WHEEL SETUP are the game's code, not run here.
- **None of the rest of what the game's own program adds for the PC**: its
  menus and saved settings, the records and achievements. The smooth 60 Hz
  and faster picture is the engine's own **Motion Smooth** (the options'
  Picture page, on from the first): the cabinet's game makes 57.5 frames a
  second, and the pictures between them are drawn as things move, a frame
  behind the game, by a clock of their own that runs at the game's rate
  (`viewer/smooth_pace.h`): a frame is taken when the pictures have got to the
  one before, so none is shown twice whenever the screen's refresh happens to
  see it; after a picture that took long the clock catches up with the game at the next frame (else every picture after went from a frame many frames back, and the picture doubled). Each frame says when it was ready (`Frame::ready`), and the clock is nudged at every frame taken to keep them ready about halfway between taken at the last moment (a picture held when the next is a little late) and put aside for a newer before they are taken (a frame skipped): half a frame less half a picture, a few ms. The culled faces move with the rest (Sega Rally 2's and The Lost World's builders keep them; for Star Wars Trilogy the second build that finds
  them keeps its builder from frame to frame), as they cast the world's
  shadows, and new 2D layers alone do not build the 3D again. While the game plays its frames are made ahead on a thread of their own (`model3/live_source.cpp`, as the game's own program does on its preparation thread), the 2D layers beside the 3D: making one of The Lost World's took 21 ms on the thread that draws, which held the pictures to some 35 a second. Held, each is made when asked for, as before. The picture behind (drawn skies and the game's own
  tile skies) goes on between frames with the 3D, row by row by how the game scrolls it and with the camera's turn (`render/sky_motion.*`): the 2D of a vblank is the one the game wrote with the camera of the 3D frame before, so it moves on only between two 3D frames whose own 2D it is (`Frame::behind_moves`).
  **F9** checks it on the frame in hand: the report says how many of its
  vertices are drawn from a place where no vertex of the frame before was
  (by model: those are the ones drawn from the wrong place between frames),
  and the pictures at 0, 50 and 100% between the two frames show it. It also has the
  last images' time on the GPU pass by pass, and each picture's time in the viewer,
  waiting for the GPU, recording and presenting.
- **The effects were not seen on a graphics card when they were written.**
  They are the game's own renderer's, told what the game's own program tells
  it. DLAA and DLSS are the Picture page's **Antialiasing** choices, as in
  the games (MSAA by default).
- **The remade dust was not seen on a graphics card either.** Its particles
  are made by the game's own code and drawn by the game's own shader, and the
  tests check that each reaches the renderer as the game's own program gives
  it. They are raised from one frame of the game to the next, so only a game
  that runs has them: a snapshot shows the arcade's fans. The game turns
  each to its camera; from the free camera each is turned again to face it,
  but they stay in the order the game drew them in (the farthest from its
  camera first).
- **It is not tuned.** All of texture memory is sent to the renderer again
  whenever the game writes to it.

## Tests

`input_test` plugs in a gamepad that SDL makes up and reads it back through
the engine's devices, button by button, and checks what a game's own code is
told of the joysticks. `sr2_drive_test` checks what the keyboard, a pad and a
wheel do to Sega Rally 2's cabinet, with no device and no game, and the same
once the controls were given other keys and buttons; `swt_lever_test` does
so for Star Wars Trilogy's lever with the keyboard, the mouse and a pad:
where the lever is held for the sight to be under the pointer, how fast a
stick moves the sight, which of the mouse and the pad aims; `light_guns_test`
for the light gun module's two guns (The Lost World's): the mouse as player 1's, a shot outside the
picture, whose gun each pad is, the aim assist over targets made up by hand.
`settings_test` checks
the options by themselves: what a value may be, the file, and the menu key by
key and with a pad made up by hand, and the pages a game keeps by itself.
`sr2_wheel_test` plugs in a wheel that SDL makes up and goes through Sega
Rally 2's wheel page with the game's own wheel code: what the drive and a
menu read of it, a control set by moving it, the settings, WHEEL SETUP's
first steps, and the engine's menu driven by the wheel's own hat and buttons.
`sr2_hud_test` checks which parts of its race HUD go out to the corners of a
wider picture, on pictures made up by hand. The pack's letters and pictures
are tried in `adapter_test_<game>` (a tile memory made up by hand, with a
pack of one letter and one picture written for it, through the game's own
code) and in `render_test` (a frame's letters and pictures as the renderer's
shader takes them, and which of them the graphics card keeps).

`live_test_<game>` (CTest's `live_<game>`) checks the step from the
emulator's shared state to Nico Frames without running a game: it puts a
frame in the Real3D board's memory and the 2D layers' by hand and asks for
frames. It also checks what a game is told on the way: where the mouse
points, how wide the picture is before a frame is built, and what the
builder made of it after. Where the recompiled program is there, it is linked with it; on
GitHub, with the stand-in.
