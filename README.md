<p align="center">
  <img src="docs/img/logo.png" alt="NicoEngine" width="220">
</p>

<h1 align="center">NicoEngine</h1>

## What it is

The engine being built for snicolast's recompilations of Sega's Model 3
arcade games:
[Sega Rally 2 Native](https://github.com/snicolast/SegaRally2Native),
[Star Wars Trilogy Native](https://github.com/snicolast/StarWarsTrilogyNative) and
[Lost World Native](https://github.com/snicolast/LostWorldNative), with
L.A. Machineguns in development as the first one born on it. Two things
in one: a Vulkan **renderer** meant to be the one all of them draw with, and
an **editor** that opens a game's world, runs the game inside it and changes
what is seen.

<p align="center">
  <img src="docs/img/editor.jpg" alt="The editor with a moment of The Lost World open">
  <br>
  <sub>The editor with a moment of The Lost World (© SEGA) open: the frame's models, the Scene kept in a
  Mod, the inspector and the console.</sub>
</p>

## Why

Each recompilation has a renderer of its own, so every fix and every effect
has to be written once per game. As the games move onto the engine, it is
written once and every game gets it.

## Where it stands

The games do not all use it yet:

- **Lost World Native (TLW)** is the first to migrate: it already draws with
  this renderer, and no longer has one of its own.
- **Star Wars Trilogy Native (SWT)** is on its way: its module draws with
  this renderer inside the editor. Its own program keeps a renderer of its
  own, which since 19 December 2026 shares this one's code piece by piece
  (phase 5).
- **L.A. Machineguns (LAM)**, in development, has only ever drawn with this
  renderer.
- **Sega Rally 2 Native** still draws with its own and follows later.

The Real3D scene builder of the Model 3 kit has been optimized in phases
since 13 December 2026 (phases 1 to 3D). By an estimate that chains each
phase's own measurements, its CPU build time is now about half of what it
was in L.A. Machineguns (-50.11 %) and in The Lost World's Stage 1 forest
(-48.71 %), and 39.88 % lower in its Stage 4 boss fight, with the same
picture. Star Wars Trilogy uses the same six optimizations by default
since its update 43 (17 December 2026), with its own builder; its timings
are measured apart and are not part of that estimate.
The Motion Smooth optimization block closed on 19 December 2026: SWT, TLW
and LAM pin 81b7d37 (#229) and also use fast triangle linking by default
(phase 4, measured apart too).
Phase 5, the renderer itself, started that same day. In ten steps (5A to 5J,
19 to 22 December) SWT's program took its vertex reuse, pipeline creation,
four shaders, DLSS and DLAA, dynamic resolution, temporal sampling, buffers,
render targets and texture uploads from here, with the same picture. SWT now
pins 2064332 (#238); TLW and LAM stay on 81b7d37. What is shared and what is
left is in [docs/SHARED_RENDERER.md](docs/SHARED_RENDERER.md#star-wars-trilogy-piece-by-piece-phase-5).
The builder's measurements, the switches and where each phase acts are in
[docs/MODEL3_SCENE.md](docs/MODEL3_SCENE.md#real3d-optimization-results-phases-1-to-3d).

The editor is a development tool for now. Players meet the engine only
through a game that has migrated:
[NicoLauncher](https://github.com/snicolast/NicoLauncher-Hub) builds each game
on the player's PC, and such a game takes the renderer from here.

## What it stands for

The games stay what they are: the original programs, recompiled on each
player's PC from their own ROM. The engine is what is new around them: how
they are drawn, and the tools to look inside them and change them. Nothing of
a game is in this repository: no ROM, nothing taken or made from one, and no
compiled builds.

## The idea

One engine under every game, and an editor over it: a game's world read from
the player's own ROM as models, textures and levels that can be seen, moved
and replaced, with each change kept as an edit over that ROM, to go back into
the game or to be shared as a mod.

## No support

This is work in progress and changes all the time. There are no instructions
for building or using it, and no official support for anyone who downloads
it. To play, install the games with NicoLauncher.

An unofficial fan project, not affiliated with SEGA. Licence: MIT with
additional terms (no compiled builds, no game data): see [LICENSE](LICENSE).
