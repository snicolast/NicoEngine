# Nico Frame

Nico Frame is one frame of a game as the engine holds it, whatever board the
game ran on. It is the line between the two halves of the engine:

    a game's board  ->  adapter  ->  Nico Frame  ->  tools, editor, renderer

An **adapter** knows one board and fills a frame from what that board drew.
Everything after it reads the frame and knows nothing of the board. There is
one adapter today, the Model 3's (`viewer/real3d_frame.h`), used by Sega
Rally 2 and Star Wars Trilogy; a Model 2 game needs another adapter and
nothing else.

The types are in `frame/nico_frame.h`, and `frame/` compiles with no game at
all (`tests/frame_test.cpp` runs it by itself).

## What a frame holds

A frame is a list of triangles, grouped twice over.

| | |
|---|---|
| **View** | One of the pictures the board drew one over the other, each with its own lens and place on the screen: the world, the player's car, each gauge of the HUD. Its **role** says what a camera that leaves the game's does with it: `World`, `WithWorld` (moves with the world), `Backdrop` (infinitely far away: it turns, never nearer or farther) or `Overlay` (stays where the game drew it). |
| **Model** | A thing placed in a view: a run of that view's triangles, what it is (`id`), which copy (`key`), where it is and how it is turned. |
| **Material** | The texture of a surface and how it is lit: textured, cut out, see-through, mirrored, self-lit, shaded by the game, shiny. Every vertex names one. |
| **Vertex** | Position, normal, texture coordinates, colour, its material and its `source`. |

Each view has three lists: the opaque triangles, the translucent ones, and
the **culled** ones, the faces turned away from the game's camera that the
game left out. A frame keeps those so that a camera that looks from elsewhere
does not find every model open at the back.

Every position is in the view space of the game's camera for that frame: the
eye at the origin, looking down -Z, +X to the right and +Y up.

## The tools

`frame/free_view.h` is what the capture viewer does with a frame, for any
game: the free camera (`seen_from` moves a copy of the frame the other way),
what is drawn and how (`to_show`: the culled faces, the wire frame, the
selected model in its own colour, as materials of the tools' own), and what a
click picks (`pick_at`).

## What it does not hold yet

This is the first version. It holds what the tools use, not all that a
renderer needs: fog, the highlight's strength, a view's ambient light and the
marks each game puts on its vertices are not in it.

The engine has no renderer yet, so what is to be drawn goes back to the
game's own (`real3d_to_scene`). Each vertex remembers the one it was made
from (`Vertex::source`), and the adapter takes the rest from there: a frame
that nothing has touched comes back exactly as the scene it was made from
(the per-game tests check it). When the renderer is taken out of the games
and draws a frame directly, what it needs moves into the frame and the way
back goes away.
