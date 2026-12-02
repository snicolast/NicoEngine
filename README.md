<p align="center">
  <img src="docs/img/logo.png" alt="NicoEngine" width="220">
</p>

<h1 align="center">NicoEngine</h1>

## What it is

The engine behind snicolast's recompilations of Sega's Model 3 arcade games:
[Sega Rally 2 Native](https://github.com/snicolast/SegaRally2Native),
[Star Wars Trilogy Native](https://github.com/snicolast/StarWarsTrilogyNative) and
[Lost World Native](https://github.com/snicolast/LostWorldNative). Two things
in one: a Vulkan **renderer** for all of them, and an **editor** that opens a
game's world, runs the game inside it and changes what is seen.

## Why

Each recompilation began with a renderer of its own, so every fix and every
effect had to be written once per game. Here it is written once, and every
game gets it.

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

It reaches players through the games, not by itself.
[NicoLauncher](https://github.com/snicolast/NicoLauncher-Hub) builds each game
on the player's PC, and a game that draws with this renderer takes it from
here. Lost World Native is the first to move onto it.

## No support

This is work in progress and changes all the time. There are no instructions
for building or using it, and no official support for anyone who downloads
it. To play, install the games with NicoLauncher.

An unofficial fan project, not affiliated with SEGA. Licence: MIT with
additional terms (no compiled builds, no game data): see [LICENSE](LICENSE).
