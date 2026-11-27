# NicoEngine
A 3D Engine

## Where it is

Early days. What there is to run is the **capture viewer**, `NicoViewer.exe`:
it opens a frame saved by a game (F9 in Sega Rally 2 Native, Star Wars
Trilogy Native or Lost World Native) and lets you fly around it, pick a model
and see its textures. One program opens the snapshots of the three games. See
[docs/VIEWER.md](docs/VIEWER.md) for how to build and use it.

The viewer can also **run a game**, drawn by the engine: F5 starts Sega
Rally 2, Star Wars Trilogy or The Lost World in its window, and F5 again
holds it on a frame to fly around. A first version, played with the
keyboard, a gamepad, a steering wheel or the mouse: see [docs/LIVE.md](docs/LIVE.md).

And what is seen can be **changed**: a model hidden or moved in a frame stays
so in every frame, and the game goes on with it. The change is a Mod, a small
file of your own: see [docs/MODS.md](docs/MODS.md).

What is here:

| | |
|---|---|
| `frame/` | **Nico Frame**: one frame of a game as the engine holds it, whatever board the game ran on, and the tools that work on it (the free camera, picking, the view modes, a Mod's edits). No game is compiled into it. See [docs/NICO_FRAME.md](docs/NICO_FRAME.md). |
| `render/` | The engine's **renderer**: it draws a Nico Frame. It began as Sega Rally 2 Native's renderer; [render/README.md](render/README.md) says what came from where and what it cannot do yet. |
| `model3/` | The **Model 3 adapter**: a game's snapshot, or the frames of a game that is running, made into Nico Frames. |
| `viewer/` | The capture viewer. It knows no game: it asks an adapter for frames and gives them to the renderer. |
| `api/` | The **game API**: what a game gives the engine, as plain C, so the engine names no game. Version 1 is a draft; see [docs/GAME_API.md](docs/GAME_API.md). |

The adapter does not read a game's frames all by itself yet. It is compiled
together with each game's own scene builder, tile generator and texture pack,
read from a checkout of that game on the same PC; what one game has and
another has not is in `model3/games/<game>/`. A game that runs in the engine
is compiled the same way, from that checkout: its emulator and the program
its own build recompiled from your ROM. Nothing of a game is copied here, and
nothing taken or made from a ROM is kept in this repository.

That is changing: each game's side moves into the game itself, through the
game API ([docs/GAME_API.md](docs/GAME_API.md)).

Licence: MIT with additional terms (no compiled builds, no game data): see
[LICENSE](LICENSE).
