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

The first code that is the engine's alone is `frame/`: **Nico Frame**, one
frame of a game as the engine holds it whatever board the game ran on, and the
tools that work on it (the free camera, picking, the view modes). An adapter
per board fills it; the viewer already works on it for both games. See
[docs/NICO_FRAME.md](docs/NICO_FRAME.md).
