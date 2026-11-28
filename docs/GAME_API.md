# The game API

Nico Engine knows no game. Each game it runs says what it needs through one
API, and the engine gives the same to every game. This file is that API,
version 1: what a game gives, which game gives it today, and how each piece
moves from the engine into the games. The header is
[`api/nico_game_api.h`](../api/nico_game_api.h).

Version 1 is a draft: nothing in the engine calls the header yet. A game's
side is written in C++ against the engine's own classes, in the game's own
`src/engine/` (The Lost World, the pilot, since 2026-11-27) or, for a game
not audited yet, by the engine in `model3/games/<game>/`. Agreed with Sergi
on 2026-11-27 (the design doc "API de Nico Engine para los juegos").

## Rules

1. **A game stays a game by itself.** Keeping the API changes nothing in how
   it plays, adds no dependency on the engine, and never breaks its own build.
2. **A game publishes its side in `docs/NICOENGINE.md`:** which pieces it
   gives, where they are, the API version it keeps, and what must not be
   deleted although the game itself does not use it.
3. **A game's side for the engine lives in the game**, in a folder of its own
   (`src/engine/`). What is in `model3/games/<game>/` today moves there. Its
   `nico_game.cmake` says what the engine compiles of the game (the API
   version it keeps, its id, its files), so the engine's `CMakeLists.txt`
   lists none of them.
4. **One name per piece.** A piece has the same functions, flags and values in
   every game, whatever each does inside.
5. **The API is versioned here.** A change is a pull request in this
   repository that raises `NICO_GAME_API_VERSION`; the engine warns at
   configure time when a game keeps an older one.
6. **The API is a module boundary.** Only plain C crosses it, so a game can be
   a module (a DLL) that NicoLauncher builds on the player's PC, from the
   recomp and the player's own ROM, and that the engine loads. Nothing made
   from a ROM is ever distributed.
7. **The engine names no game.** No `SR2_`, `SWT_` or `LW_` switch, no effect
   called after a game: a game asks for generic pieces (a particle kind, a
   control module, a setting) and the engine has them for every game.

## The pieces

**game** = the game gives it as the API asks · **engine** = the engine writes
it for the game today · **–** = not for that game.

| # | Piece | What the engine asks | SR2 | SWT | LW |
| --- | --- | --- | --- | --- | --- |
| 1 | Identity | `NicoGameInfo` | engine | engine | game (C++) |
| 2 | Scene | `R3DSceneBuilder` with `build`, `set_vrom`, `instances()` and `R3DViewport::build_index` | game | game | game |
| 3 | Frame state | `R3DFrameState`, `LWS1` snapshots | game | game | game |
| 4 | Material traits | `NICO_MAT_*` on the game's surfaces | engine | engine | game (its builder's `R3D_*`, read by the engine) |
| 5 | Culled faces | the faces the game leaves out, to see from another camera | game | – | – |
| 6 | Wide screen and HUD | `NicoSide` marks on the HUD, bands, a wider view | engine | engine | game (C++; its builder's `R3D_HUD_*`) |
| 7 | Packs and skies | the game reads art packs in the common format from `NicoHost::pack_dir` | game | – | game |
| 8 | Life | `start`, `hold`, `shown`, `stop` | engine | engine | game (C++) |
| 9 | Runtime hooks | inside the game; the engine and the game's window are two hosts of its runtime | engine (4 stand-ins) | engine (2) | game (14 stand-ins, its `live_host.cpp`) |
| 10 | Controls | `NICO_MODULE_*`: the engine's pad, wheel, gun and lever modules | engine + the game's wheel | engine | the engine's gun module (`modules/light_guns.h`) |
| 11 | Settings | `NicoSetting`, set by id | engine | engine | game (C++) |
| 12 | Recompiled program | `build/gen` with `files.cmake` and `fns.h`, `ppc_rt.h` | game | game | game |

**game (C++)**: the game gives it from its `src/engine/`, through the engine's
own classes (`nico::Live`'s calls, the Model 3 adapter's `game_scene.h`);
the plain C of the header comes when the engine's host calls it.

Two pieces are Sega Rally 2's alone today and join the API when a second game
needs them: the world's objects (`Live::objects`) and the light before a build
(`live_before_build`, FOREST).

## Decisions

- **Art packs** leave the games' repositories, which keep only code. A game
  keeps the pack reader, in a format common to all; the art goes in versioned
  packs with a manifest, hosted apart (GitHub Releases in a `NicoArt`
  repository), which NicoLauncher downloads and checks and the engine reads.
  A game plays whole without any pack.
- **The renderer** becomes one, shared by the engine and the games. First the
  engine's `render/` becomes game-neutral (rule 7); then, in each game's audit,
  the game swaps its `src/video` renderer for it, once it has what only the
  games have today (DLSS, Motion Smooth, the video menus).
- **Controls** are the engine's modules, used as components: the wheel (Sega
  Rally 2's `wheel.cpp`), the light guns (The Lost World's, now
  `modules/light_guns.h`), the lever
  (`live_lever`) move into them, for any port that needs them.
- **The engine is open**: NicoLauncher builds it from source, with the recomp.

## What The Lost World's audit found (for version 2)

The pilot moved The Lost World's side into the game (its `src/engine/`,
`docs/NICOENGINE.md`) and its light guns into an engine module. What the C
header cannot say yet, to settle before the engine's host calls it:

- **Settings** (`NicoSetting`): no kind for a key or a pad's button, no
  hint, no first value, no fixed row. The gun module's rows need all four;
  a game's own (sound, sky, vibration) need the hint and the first value.
- **A cabinet's buttons** (`NicoControls`): coin and START for each player,
  TEST and SERVICE. A gun also says whether it aimed anew this frame
  (`aims`) and whether its player asks to join a game in progress.
- **What a gun module needs from the game**: who is in a game, and what
  there is to shoot at (boxes over the screen) for a pad's aim assist; the
  game's rumble for a player that is hit goes through `NicoHost::rumble`.
- **Sights**: the engine draws the guns' sights over the picture (a game's
  own crosshair is its window's, which the engine does not have). The gun
  module says where they are and how they look (`nico::Sight`, its
  Crosshair page: off, four looks, a size); a game hands them on with
  `live_sights` (`nico::Live::sights`). Version 2's table needs it too, and
  a picture of a game's or a mod's own for a sight, chosen in the editor
  where the module is put on a game.
- **The board's moments**: before each build, how wide the picture is and
  its light; after it, the built scene (The Lost World tells its stage
  select screen from it). They stay the Model 3 adapter's, in C++, until a
  board-level part of the header has them.
- **Debugging switches**: the game's `LW_*` read by the files the engine
  compiles keep working; the table (`NicoSwitch`) is not given yet. The
  engine's own `render/` reads only `NICO_*` switches, one table of them
  (`render/switches.cpp`, listed in `render/README.md`); their old `SR2_*`
  and `LW_*` names are still read for now, with a line in the console.

## Order

1. This file and the header (version 1).
2. One audit per game against the API, in its own thread: **The Lost World
   first** (the pilot), then Star Wars Trilogy, then Sega Rally 2. Each
   delivers the game's `src/engine/` and `docs/NICOENGINE.md`, in the game's
   repository.
3. The engine takes each game's side as it comes, and deletes its
   `model3/games/<game>/`.
4. With the three: one host for every game, no `model3/game_packs.h`, no
   stand-ins, and CI that pins the games' versions.
