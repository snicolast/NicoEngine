<p align="center">
  <img src="docs/img/logo.png" alt="NicoEngine" width="220">
</p>

<h1 align="center">NicoEngine</h1>

The engine behind snicolast's recompilations of Sega's Model 3 arcade games:
[Sega Rally 2 Native](https://github.com/snicolast/SegaRally2Native),
[Star Wars Trilogy Native](https://github.com/snicolast/StarWarsTrilogyNative) and
[Lost World Native](https://github.com/snicolast/LostWorldNative). It is two
things: the Vulkan **renderer** the games draw with (widescreen, ray-traced
shadows, DLAA and DLSS, HD text), and an **editor** that opens a game's
frames, runs the games in its window and changes what is seen.

To play you neither download nor build this repository.
[NicoLauncher](https://github.com/snicolast/NicoLauncher-Hub) builds each game
on your PC, from the game's source and your own ROM, and the build of a game
that draws with this renderer fetches it from here, at the commit that game
fixes. Lost World Native is the first to move onto it
([docs/SHARED_RENDERER.md](docs/SHARED_RENDERER.md)); the other two still draw
with a renderer of their own.

An unofficial fan project, not affiliated with SEGA. Nothing of a game is
here: no ROM, nothing taken or made from one, and no compiled builds.

## Where it is

What there is to run is `NicoEngine.exe`: the engine's **editor**, which is
also its viewer and the host of the games it runs. It opens a frame saved by a game (F9 in Sega Rally 2 Native, Star Wars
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
| `viewer/` | `NicoEngine.exe`: the editor (Dear ImGui), the viewer and the host of a running game. It knows no game: it asks an adapter for frames and gives them to the renderer. |
| `input/` | The **devices**: gamepads and steering wheels through SDL3, the same for every game. |
| `modules/` | The **control modules** a game is played with (`NICO_MODULE_*` in the API), the same for every game: the light guns so far. |
| `tests/` | The tests, one program each: Nico Frame's and the renderer's need no game; each game's adapter is tested with that game's checkout. |
| `third_party/` | What the engine keeps of others' code, unchanged: Dear ImGui (its letters are drawn by FreeType, which the build downloads) and the typeface Inter. |
| `api/` | The **game API**: what a game gives the engine, as plain C, so the engine names no game. Version 2; see [docs/GAME_API.md](docs/GAME_API.md). |
| `host/` | The engine's **host of a game's table** (`nico::GameTable`): calls what a game gives through the API and runs the control modules it is played with. |

The adapter does not read a game's frames all by itself yet. It is compiled
together with each game's own scene builder, tile generator and texture pack,
read from a checkout of that game on the same PC; what one game has and
another has not is the game's side: in the game's own `src/engine/` when it
keeps the game API (The Lost World), in `model3/games/<game>/` until then. A game that runs in the engine
is compiled the same way, from that checkout: its emulator and the program
its own build recompiled from your ROM. Nothing of a game is copied here, and
nothing taken or made from a ROM is kept in this repository.

That is changing: each game's side moves into the game itself, through the
game API ([docs/GAME_API.md](docs/GAME_API.md)).

The continuous integration (`.github/workflows/clang-windows.yml`) builds
everything with each game at the commit written in
[`.github/games.lock`](.github/games.lock), so a change in a game never breaks
the engine's checks by surprise: moving to a newer commit of a game is a pull
request that changes that file. Once a week, and when asked, it builds against
the head of each game instead, to tell early what a game's newer commits would
break.

Licence: MIT with additional terms (no compiled builds, no game data): see
[LICENSE](LICENSE).
