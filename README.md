# NicoEngine
A 3D Engine

## Where it is

Early days. The first piece is the **capture viewer**: it opens a frame saved
by a game (F9 in Sega Rally 2 Native or Star Wars Trilogy Native) and lets you
fly around it, pick a model and see its textures. See
[docs/VIEWER.md](docs/VIEWER.md) for how to build and use it.

The engine has no renderer of its own yet. The viewer is built once for each
game, with that game's renderer read from its checkout on the same PC: nothing
of a game, and nothing taken from a ROM, is kept in this repository. The
viewer's code is the same for every game; what one game has and another has
not is in `viewer/games/<game>/`.
