# Nico Frame

Nico Frame is one frame of a game as the engine holds it, whatever board the
game ran on. It is the line between the two halves of the engine:

    a game's board  ->  adapter  ->  Nico Frame  ->  tools, editor, renderer

An **adapter** knows one board and fills a frame from what that board drew.
Everything after it reads the frame and knows nothing of the board. There is
one adapter today, the Model 3's (`model3/`), used by Sega Rally 2, Star Wars
Trilogy and The Lost World; a Model 2 game needs another adapter.

The types are in `frame/nico_frame.h`, and `frame/` compiles with no game at
all (`tests/frame_test.cpp` runs it by itself). The renderer that draws a
frame is in `render/` (`nico::Renderer`, `frame_renderer.h`), and knows no
game either (`tests/render_test.cpp`).

## What a frame holds

A frame is a list of triangles, grouped twice over.

| | |
|---|---|
| **View** | One of the pictures the board drew one over the other, each with its own lens and place on the screen: the world, the player's car, each gauge of the HUD. Its **role** says what a camera that leaves the game's does with it: `World`, `WithWorld` (moves with the world), `Backdrop` (infinitely far away: it turns, never nearer or farther) or `Overlay` (stays where the game drew it). A view has its own light (direction, strength, ambient), its fog and its lamp (a spotlight: headlights). |
| **Model** | A thing placed in a view: a run of that view's triangles, what it is (`id`), which copy (`key`), where it is and how it is turned, and how far a tool has moved it (`moved`). |
| **Material** | The texture of a surface and how it is lit: textured, cut out, see-through, mirrored, self-lit, shaded by the game, shiny (and how much), how much fog it takes, and what it is part of where the adapter knows (the world, a car's bodywork, an actor). Every vertex names one. |
| **Vertex** | Position, normal, texture coordinates, colour, the game's own shade, its material, its `source` and how far it `moved` since the frame before. |
| **Pictures** | What the board drew that is not triangles: one picture **behind** the views and one **over** them (the Model 3's tile layers: backdrops, text, the 2D of a HUD). |
| **Letters, placed pictures** | What a game's pack draws sharp in the place of parts of those two pictures, where the frame was asked for with the pack. A **letter** is a cell of the screen where the picture over the views had a letter the pack has a drawing of: the cell is left empty in the picture, and the frame names the drawing (its place in the pack's sheet of letters) and the colours the game gives it, for the renderer to draw as sharp as the window is. A **placed picture** is a picture of the pack over a rectangle of the screen (a dial, a sign, a title), behind the views or over them; what the game changes on top of it stays in the board's picture. `fade` is what the board adds to the colours of its 2D at that moment, which the placed pictures take too. |
| **Bands** | What of the screen belongs to its sides: a band of rows whose left end and right end go out with the sides in a picture wider than the game's, what is between them staying in the middle (a race's times at the top left, its position at the top right). What the picture over the views has in an end goes out, and so do the views that are in it. Which bands, if any, is the game's rule, told by its adapter. |
| **Drawn skies** | Where the picture behind the views shows a sky that is drawn anew in the place of the game's own picture of it: a gradient with soft clouds that drift, sharp at any size (The Lost World's skies, as its own program draws them). For each pixel of the picture behind, which sky and which point of its 512 x 512 picture; for each sky, the colours of the clear sky and of the lit clouds in each of 32 bands of rows, whether it is the one above the one with the horizon, and the game's own picture of it (an image the renderer keeps), whose dark bottom rows are the trees along the horizon. The picture behind has the same skies already, as flat as the game's and with the clouds still, for whoever draws the frame without these. Which layers are skies is the game's own code's to find, told by its adapter. A sky can also be a picture made to stand for the game's backdrop, shown as it is and not drawn anew (`picture`: a pack's, in its `sky/` folder, 512 pixels a side or any multiple): the same points, no colours; the picture behind has it too, as coarse as the game's, and that shows until the renderer has the picture. |
| **Scroll behind** | How the picture behind scrolled, row by row: the layer that shows most of each row and where its picture is at the screen's left edge, for a renderer to move it on between frames. `behind_moves` is how many of the game's vblanks the picture behind goes on by while the 3D goes from the frame before to this one (0: it stays as it is), and `behind_turn` how many pixels the game's sky scrolls for a radian of the camera's turn (0: the game does not tie it to the camera). |
| **Texels** | The board's texture memory as it was in that frame. |

Each view has three lists: the opaque triangles, the translucent ones, and
the **culled** ones, the faces turned away from the game's camera that the
game left out. A frame keeps those so that a camera that looks from elsewhere
does not find every model open at the back. A view also says where the
game's camera is (`game_eye`: the origin, until a tool moves the camera), so
that a tool can tell which of them the camera of now is in front of.

Every position is in the view space of the game's camera for that frame: the
eye at the origin, looking down -Z, +X to the right and +Y up.

## The tools

`frame/free_view.h` is what the capture viewer does with a frame, for any
game: the free camera (`seen_from` moves a copy of the frame the other way),
what is drawn and how (`to_show`: the culled faces, the wire frame, the
selected model in its own colour, as materials of the tools' own), and what a
click picks (`pick_at`).

`frame/mod.h` is a Mod: the edits someone made to a game's models (one
hidden, one moved; every copy of a model or one alone, told by what stands
around it), laid over each frame (`apply`) so that they are there in every
frame of the game.

`frame/model_log.h` writes where a frame's models are as text, a line a
model.

A tool that changes how a frame looks does it in the frame: the wire frame is
triangles of a material of the tools' own (`Material::Mark`: drawn in the
vertex's colour exactly as written), and a view mode without textures is the
same materials without their textures. The renderer needs no modes.

## From a game to a frame

`frame/source.h` is how a program gets frames without knowing a game:

| | |
|---|---|
| `nico::Source` | Something that gives frames: it loads a game's data, opens a snapshot and fills a `Frame` from it, as often as asked (with or without the game's pack: its textures, and its letters and pictures for the 2D). |
| `nico::Game` | A game an adapter was built for: its name, the program that tells its folder, and how to make its `Source`. |

The Model 3 adapter's source is `model3/snapshot_source.cpp`. It is compiled
once for each game, with that game's own scene builder, and the build writes
the list of games (`nico_games()`), which is all the viewer sees of them.

A frame reaches the engine across the game API (version 6,
`api/nico_game_api.h`), so that a game can be a module the engine loads:
the adapter gives a view of each frame it made (`NicoFrameView`, a pointer
and a count for each list, laid out as the engine's own) through the tables
of a source (`NicoSource`) and of a running game's frames
(`NicoLiveFrames`), and the engine makes a `Frame` of its own of each view
(`frame/frame_view.h`, `frame/frame_tables.h`). The pictures and the texture
memory a frame shares with the ones after it cross once: each is named by a
serial, and the engine keeps its copy while the serial stays, so its frames
share them as the game's did.

## A frame is whole

A frame holds all that is drawn of it: nothing has to be asked of the game
again, and the renderer is given a frame and draws it (`Renderer::show`). A
pack's pictures are handed over once, apart from the frames
(`Renderer::add_images`), each with what it is for (`Image::Use`): a texture,
which a material names by number (`Material::replacement`); a picture for
the screen, which a placed picture names (`Placed::image`); the sheet the
letters are drawn from. The screen's pictures can be any number: the
renderer keeps all it is given and has on the graphics card the ones the
frames are using.

Two things in it are still the board's own, as the Model 3 keeps them,
because the renderer reads them that way for now: the texture memory
(`Frame::texels`) and the word that says where a material's texture is in it
(`Material::texture`). A Model 2 adapter will need them to become the
engine's own: textures as pictures, a material naming one.

Each vertex remembers the one it was made from (`Vertex::source`). Nothing
needs it to draw any more; it is how a tool, or a test, follows a vertex
through a copy of the frame.

Each vertex also says how far it went since the frame before (`Vertex::moved`,
in this frame's view space; the Model 3 adapter takes it from the game's scene
builder, which pairs each vertex with its place in the frame before). The
renderer draws the pictures between two frames from it (**Motion Smooth**):
the vertex at `pos - moved`, then on to `pos`. Whatever moves a vertex moves
it the same way, but for where it goes: a Mod's step leaves it, a turn or a
scale turns or scales it, a model hidden as a point keeps none. A camera other
than the game's (the free camera) sets it to nothing, as it is the game
camera's view of the motion; a tool's own vertices (lines, marks) have none.

The marks a game's scene builder puts on its vertices for its own renderer
alone reach a frame only where the engine has a word for them: Sega Rally 2's
cars are `Material::Bodywork`, and the dark patch it draws under each car
for its shadow is `Material::DrawnShadow`, which a renderer that casts that
shadow itself leaves out (where the game draws its people and ships in views
of their own, only in a picture that has the sun's shadows); the puffs, stones and drops of its remade dust are
`Material::Particle`, flat shapes turned to the game's camera that belong to
no model, in a view of their own after the world's (the material's `texture`
and `specular` are then the builder's words about the particle, not a
texture's: a renderer that knows them draws it, and a camera elsewhere finds
it turned to itself); The Lost World's own rain, a few dozen streaks in its
T-Rex forest, is `Material::Rain` (the hook `game::rain`), which a renderer
with rain of its own fades out where its drops fall; Star Wars Trilogy's
explosions and sand have none yet. The board's decals, the polygons with
Real3D's "layered" bit (a shadow or a mark lying on the ground), are
`Material::Layered`: a renderer draws them a little in front of what they lie
on (the engine's moves their depth 0.2% nearer, as Supermodel does), so the
two do not fight for the pixel. The Lost World's builder marks them so far.
