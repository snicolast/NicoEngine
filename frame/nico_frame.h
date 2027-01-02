// Nico Frame: one frame of a game as the engine holds it, whatever board the
// game ran on. An adapter fills it from what its board drew (the Model 3's
// Real3D today: model3/real3d_frame.h); the tools read and change it (the
// free camera, picking, the wire frame: free_view.h; the edits of a Mod:
// mod.h), the renderer draws it
// (render/frame_renderer.h), and none of them knows the game. This directory
// compiles without any game.
//
// A frame is a list of triangles, grouped twice over:
//   views    the pictures the board drew one over the other, each with a lens,
//            a light and a place on the screen of its own (the world, the
//            player's car, each gauge of the HUD)
//   models   the things placed in a view, each a run of that view's triangles
// and every vertex names its material: the texture and how the surface is lit.
// Around them, what the board drew that is not triangles: a picture behind
// the views and one over them, and what a pack draws sharp in the place of
// parts of those (letters, placed pictures).
//
// Space: every position is in the view space of the game's camera for that
// frame: the eye at the origin, looking down -Z, +X to the right, +Y up. The
// unit is the game's own (a metre, in the games so far).
//
// A frame holds all that is drawn of it: nothing has to be asked of the game
// again. Two things in it are still the board's own, as the Model 3 keeps
// them, because the renderer reads them that way for now: the texture memory
// (Frame::texels) and the word that says where a material's texture is in it
// (Material::texture).
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace nico {

constexpr uint32_t NO_INDEX = 0xFFFFFFFFu;

// Some vertices in a row of Frame::vertices, three to a triangle
struct Range {
    uint32_t first = 0, count = 0;
    uint32_t end() const { return first + count; }
    bool has(uint32_t i) const { return i >= first && i - first < count; }
};

struct Material {
    enum : uint32_t {
        Textured = 1 << 0,
        Cutout = 1 << 1,       // the texture's transparent texels are holes
        SeeThrough = 1 << 2,   // the texture's alpha blends with what is behind
        MirrorU = 1 << 3,      // the texture repeats mirrored, across...
        MirrorV = 1 << 4,      // ...and down
        SelfLit = 1 << 5,      // no light changes it (lamps, lasers, the sky)
        OwnShade = 1 << 6,     // shaded by values the game gives (Vertex::shade), not by the view's light
        Shiny = 1 << 7,        // has a highlight (specular, shininess)
        // A tool's own: drawn in the vertex's colour exactly as written,
        // whatever the renderer does to the rest (lines, the selected model)
        Mark = 1 << 8,
        SmoothU = 1 << 9,      // the texture's edge is blended with its other side, across...
        SmoothV = 1 << 10,     // ...and down
        Negative = 1 << 11,    // the texture's colours are inverted
        Bright = 1 << 12,      // the vertex colours are 16 times as bright as written (Real3D: the translator map)
        // Laid on another surface (a decal: a painted mark, a shadow on the
        // ground) and lying on it, or nearly: a renderer draws it in front of
        // what it lies on, so the two do not fight for the same depth
        // (Real3D: the polygon's "layered" bit)
        Layered = 1 << 13,
        // What the surface is part of, where the adapter knows: a renderer
        // may treat each its own way
        InWorld = 1 << 16,     // the game world: its weather is on it, the world's lamp lights it
        Bodywork = 1 << 17,    // a vehicle drawn in a view of its own (the player's car)
        Actor = 1 << 18,       // something of the world that moves its own way (the other cars, people)
        NoShadow = 1 << 19,    // no shadow falls on it
        // A dark patch the game draws on the ground in the place of
        // something's shadow (the arcade's cars over theirs): a renderer
        // that casts that shadow itself leaves the patch out
        DrawnShadow = 1 << 20,
        // A flat shape the game turns to its camera and a renderer draws by
        // a rule of its own (a puff of dust, a stone in flight): two
        // triangles, (0, 1, 2) and (0, 2, 3) of its four corners, part of no
        // model. Its `texture` and `specular` are not a texture's nor a
        // highlight's: they are the adapter's words about it for the
        // renderer (Sega Rally 2's dust: what kind it is and its size), and
        // Vertex::shade how old it is, 0 to 1. A camera elsewhere finds it
        // turned to itself (seen_from)
        Particle = 1 << 21,
        // It casts no shadow of its own: light, not a thing (Star Wars
        // Trilogy's laser bolts, blades, engines and fire)
        CastsNoShadow = 1 << 22,
        // The game's own rain (a few streaks drawn where it rains: The Lost
        // World's T-Rex forest). A renderer with rain of its own lets it fall
        // there in their place, slanted as they are, and hides them
        Rain = 1 << 23,
        // Bits 24 to 27: the renderer's own rule for drawing the surface,
        // beside its traits (Surface; 0: none)
        SurfaceShift = 24,
        SurfaceBits = 15u << SurfaceShift,
        // Bits 28 to 31: scenery that has just come into the distance, and
        // how much it is still dissolved into what is behind it (15: wholly,
        // falling to 0). A renderer draws it so with its distance haze on
        AppearsShift = 28,
        AppearsBits = 15u << AppearsShift,
    };
    // `much`: 0 to 1
    static constexpr uint32_t appearing(float much) { return uint32_t((much < 0 ? 0 : much > 1 ? 1 : much) * 15 + 0.5f) << AppearsShift; }
    // The renderer's own rules for drawing a surface. A game marks a surface
    // with one (its adapter, with Material::with); the renderer draws each
    // the same way for every game
    enum class Surface : uint32_t {
        None = 0,
        // A world seen from space: a sunlit half, a night half nearly black
        // with a thin lit limb, specks of warm light in the darker texels of
        // the night half (its cities, its trenches)
        NightLights = 1,
        // Black that shines (armour, a helmet): on its dark texels a highlight
        // of the key light and the room reflected at grazing angles; Hard:
        // shinier and sharper
        GlossyBlack = 2,
        GlossyBlackHard = 3,
        // A desert's sand: wind ripples and fine grain, the dunes' slow change
        // of colour, less of a self-lit polygon's glare
        Sand = 4,
        // A local structure that casts a complete sun shadow even when
        // the ground under the camera is lower than the ground under it.
        UnclippedCaster = 5,
        // (6 is the renderer's own: a drawn shadow)
        // It casts no sun shadow, as what stands high over the ground casts
        // none, however low it is. Solid for all else: the ambient occlusion
        // and what is reflected (CastsNoShadow: light, which is in neither)
        Overhead = 7,
        // The sea drawn anew (water.h): the sky and the scenery mirrored in
        // it, the sun's glitter, foam. Its `uv` is its place along the world's
        // x and z in metres, its `shade` the seconds its waves are at, its
        // `color` the water's own; its material's `texture` the colours of
        // the sky it mirrors, by the horizon and (in the upper half) overhead,
        // 5, 6 and 5 bits of red, green and blue, and its `specular` the
        // seconds since the frame before
        Water = 8,
        // The sky itself, where a game draws it as a model around the eye (a
        // dome of a few big panels): far air and no thing. No sun and no
        // shadow falls on it, which would set each panel apart from the next
        // by the way it faces, and it casts none. With the renderer's sun or
        // shadows on it is drawn little brighter than it is painted, whatever
        // light the game gives it; without them as the game's board does
        Sky = 9,
    };
    static constexpr uint32_t with(Surface s) { return uint32_t(s) << SurfaceShift; }
    // What kind of particle a Particle is, in the same bits (0: dust, as
    // before there were kinds). Fire: an explosion's parts (NicoParticle)
    enum class ParticleKind : uint32_t { Dust = 0, Smoke = 2, Fire = 3 };
    static constexpr uint32_t with(ParticleKind k) { return uint32_t(k) << SurfaceShift; }
    ParticleKind particle_kind() const { return ParticleKind((flags & SurfaceBits) >> SurfaceShift); }
    uint32_t flags = 0;
    uint32_t texture = 0;       // the adapter's name for it (Real3D: the polygon's texture word); only with Textured
    uint32_t replacement = 0;   // the texture pack's picture drawn in its place (Image::slot), 0: none
    float fog = 0;              // how much of its view's fog it takes (0: none, 1: all of it; a board may give more)
    float specular = 0;         // how strong its highlight is
    uint8_t shininess = 0;      // how small: 0 the widest to 3

    bool is(uint32_t flag) const { return (flags & flag) != 0; }
    uint32_t appears() const { return (flags & AppearsBits) >> AppearsShift; }   // 0 to 15
    Surface surface() const { return Surface((flags & SurfaceBits) >> SurfaceShift); }
    bool operator==(const Material& o) const {
        return flags == o.flags && texture == o.texture && replacement == o.replacement && fog == o.fog && specular == o.specular &&
               shininess == o.shininess;
    }
};

struct Vertex {
    float pos[3] = {0, 0, 0};
    float normal[3] = {0, 0, 1};   // not always of unit length (a scaled model's are scaled)
    float uv[2] = {0, 0};          // 0..1 over the texture
    uint32_t color = 0;            // RGBA, 8 bits each, red in the low byte
    uint32_t material = 0;         // index in Frame::materials
    float shade = 0;               // the game's own shading of it (Material::OwnShade), or its highlight's (Shiny)
    // The number its adapter gave it (the Model 3's: its place in the frame
    // as it was made), which stays through the copies the tools make: what a
    // vertex of a frame that is shown was. NO_INDEX: made by a tool
    uint32_t source = NO_INDEX;
    // How far it went since the frame before, in this frame's view space: a
    // renderer draws pictures between the two frames from it (Motion Smooth),
    // the vertex at pos - moved, then on to pos. 0: it stood still, or nobody
    // knows (what a tool makes). Whatever moves a vertex moves this the same
    // way, but for where it goes (a turn turns it, a step leaves it)
    float moved[3] = {0, 0, 0};
};

// The colour things take with distance
struct Fog {
    float color[3] = {0, 0, 0};
    float density = 0;   // for each unit of distance (0 with `start` 0: no fog)
    float start = 0;     // how much there is already at the eye
    float ambient = 0;   // how bright the colour is by itself
    // Also laid over what is behind the view (the picture behind: a sky that
    // is no part of the 3D), this much of it; `behind_fade` and the lamp's
    // light on the fog only decide whether it is
    float behind = 0, behind_fade = 0;
};

// A lamp that goes with the eye: more light in an ellipse around a point of
// the picture, like a torch (the night stages)
struct Lamp {
    float color[3] = {0, 0, 0};
    // Its middle and its radii as slopes of the view (x / -z, y / -z), so it
    // keeps its place in the scene when the picture is wider
    float centre[2] = {0, 0}, radius[2] = {1, 1};
    float start = 0, extent = 0;      // where along the view its light begins, and how far it reaches
    float fog_color[3] = {0, 0, 0};   // what it adds to the fog it shines through...
    float fog_strength = 0;           // ...and how much
};

struct View {
    // What a camera that leaves the game's does with the view
    enum class Role : uint8_t {
        World,       // the game world
        WithWorld,   // drawn apart but in the world's space (a car in a view of its own): moves with it
        Backdrop,    // infinitely far away (a star field): turns with the camera, never nearer or farther
        Overlay,     // over the picture (the HUD): stays where the game drew it
    };
    Role role = Role::Overlay;
    int layer = 0;                  // later layers cover earlier ones whatever their depth; a frame's views are in this order
    float x = 0, y = 0, w = 0, h = 0;   // its rectangle on the screen (Frame::screen_w x screen_h, origin top left)
    // Its lens. A point (x, y, z) of the view lands at
    //   ((lens[0] x + lens[2] z) / -z, (lens[1] y + lens[3] z) / -z)
    // of its rectangle, taken from -1 to 1, y growing downwards (so lens[1] is
    // negative): lens[0] and lens[1] are one over the tangents of half the
    // angle it shows, lens[2] and lens[3] how far off centre it is
    float lens[4] = {1, -1, 0, 0};
    float light[3] = {0, 0, 0};       // the direction of its one light (the sun)...
    float light_strength = 0;         // ...how strong it is, 0 to 1...
    float ambient = 0;                // ...and the light that is on everything
    Fog fog;
    Lamp lamp;
    // The world's x, y (up) and z axes and where the eye is along them, as far
    // as the adapter knows them: a World view's (all zero where it does not)
    float world_axes[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    float eye[3] = {0, 0, 0};
    // The game's own world numbers, as its tables have them (Sega Rally 2's
    // course objects: Source's WorldObject::place), in this view's space: a
    // point p of them is at game_origin + p[0] x axis + p[1] y axis + p[2] z
    // axis (game_axes, three in a row). Exact, from the game's camera, where
    // the adapter knows it (`game_space`): a view of the world's at most
    bool game_space = false;
    float game_origin[3] = {0, 0, 0};
    float game_axes[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    float ground = 0;   // the height of the ground around the eye, along the world's up
    float reach = 0;    // how far away the farthest of the world is (0: not known)
    Range opaque, translucent;
    // The one-sided triangles facing away from the game's camera, which the
    // game left out: never drawn as they are, a tool that looks from
    // elsewhere adds them (opaque ones only)
    Range culled;
    // Where the camera the game drew the view from is, in the view's own
    // space: the origin, until a tool looks from elsewhere (seen_from). It
    // tells which of the culled triangles the camera of now is in front of
    float game_eye[3] = {0, 0, 0};
    uint32_t source = NO_INDEX;   // the adapter's own number for it

    bool follows() const { return role != Role::Overlay; }   // a camera that moves takes it along
};

struct Model {
    uint32_t view = 0;           // index in Frame::views
    uint32_t id = 0;             // what it is: the same for every copy of it (Real3D: the address of its polygons)
    uint32_t key = 0;            // which copy: the adapter's name for this one placed here
    uint32_t polygons = 0;       // as the game counts them, before they were cut into triangles
    float origin[3] = {0, 0, 0};                   // where it is...
    float axes[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};   // ...and how it is turned: its x, y and z axes
    Range opaque, translucent, culled;             // its part of its view's lists
    // How far a tool has moved it from where the game drew it (a Mod: mod.h).
    // Its culled faces were left out by the game as seen from where it was
    float moved[3] = {0, 0, 0};
    // A tool has hidden it and left its triangles where they were, for
    // whoever shows the frame to leave out or to draw as a trace of it
    // (to_show, Options::traces). A frame given to a renderer as it is has
    // none: there a hidden model's triangles are shrunk to points
    bool hidden = false;
};

// A picture: rows from the top, a pixel 0xAARRGGBB (alpha 0: nothing there)
struct Picture {
    uint32_t w = 0, h = 0;
    std::vector<uint32_t> pixels;
};

// How the board scrolled the picture behind the views (Model 3: its tile
// layers), row by row, for Motion Smooth to move it on between frames as the
// 3D goes: on each row of the screen the layer that shows most of it (-1:
// none), and where that layer's own picture is at the screen's left edge
// (x, 0 to 1023; y, 0 to 511). Its pictures are scrolled in whole pixels
struct Scroll {
    uint64_t number = 0;          // the game's frame (vblank) the picture behind is of
    std::vector<int32_t> rows;    // layer, x, y of each row, as tall as the screen
};

// A sky that is drawn anew in the place of the game's own picture of it: a
// gradient with soft clouds that drift, sharp at any size, in the colours of
// the picture it stands for (The Lost World's skies, as its own program
// draws them: its "procedural sky"). The game's picture is 512 pixels a side
// and goes round the camera; another may continue it upwards
struct DrawnSky {
    static constexpr int SIDE = 512, BANDS = 32;   // (a band: 16 rows of the picture)
    // The colours of the clear sky and of the lit clouds in each band, from
    // the top (0xAARRGGBB)
    uint32_t clear[BANDS] = {}, lit[BANDS] = {};
    bool upper = false;   // the one above the one with the horizon
    // The game's own picture of it (an Image::Screen), whose dark bottom
    // rows are kept: the trees along the horizon. 0: none
    uint32_t image = 0;
    // Not drawn anew: `image` is a picture made to stand for the game's (a
    // pack's, sharper: 512 pixels a side or any multiple), shown as it is
    // at the same points; `clear` and `lit` say nothing. Until the picture
    // is to hand the picture behind shows, which has it as coarse as the game's
    bool picture = false;
    bool operator==(const DrawnSky&) const = default;
};

// Where the picture behind the views shows drawn skies, and the pictures a
// pack has for the game's backdrops (DrawnSky::picture). That picture has
// them too, as flat as the game's own and with the clouds still: whoever
// draws the frame without knowing of these shows that
struct Skies {
    static constexpr int MOST = 8;
    std::vector<DrawnSky> skies;   // MOST at most
    // For each pixel of the picture behind (w by h, as that one): 0, or the
    // point of a sky that shows there: x | y << 9 in its picture, which sky
    // (from 1) << 18, and << 22 which of the two `fade`s it takes
    uint32_t w = 0, h = 0;
    std::vector<uint32_t> at;
    // What the board adds to the colours of each of its two pairs of layers
    // (-1 to 1: a fade); the picture behind has it in already
    float fade[2][3] = {};

    static uint32_t point(uint32_t x, uint32_t y, uint32_t sky, uint32_t pair) { return (x & 511) | (y & 511) << 9 | (sky + 1) << 18 | (pair & 1) << 22; }
    static uint32_t x_of(uint32_t p) { return p & 511; }
    static uint32_t y_of(uint32_t p) { return (p >> 9) & 511; }
    static int sky_of(uint32_t p) { return int((p >> 18) & 15) - 1; }   // -1: none
    static uint32_t pair_of(uint32_t p) { return (p >> 22) & 1; }
};

// A board's texture memory as the board keeps it (Model 3: 2048 x 2048 texels
// of 16 bits; a material's texture word says which of them and how to read them)
struct Texels {
    uint32_t w = 0, h = 0;
    std::vector<uint16_t> data;
};

// A picture of a pack, for the renderer to keep, and what it is for
struct Image {
    enum class Use : uint8_t {
        Texture,   // a material's texture: Material::replacement is its `slot`
        Screen,    // a part of the screen: Placed::image is its `slot` (any number: the renderer keeps what it can)
        Letters,   // the sheet the screen's sharp letters are drawn from (Letter::glyph); one at a time, the last given
    };
    uint32_t slot = 0;
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;   // rows from the top, 4 bytes a pixel
    Use use = Use::Texture;
};

// A letter of the screen drawn sharp. Where the board's picture over the
// views has a letter the game's pack has a drawing of, the adapter leaves
// that cell of the picture empty and names the letter here: the renderer
// draws it from the pack's sheet (Image::Letters) as sharp as the window is,
// in the colours the game gives it
struct Letter {
    static constexpr int SIDE = 8;   // of a letter's cell, in the screen's pixels
    uint16_t x = 0, y = 0;           // its cell's top left corner on the screen
    uint16_t glyph = 0;              // which drawing of the sheet
    // 0xAARRGGBB: the letter's colour at the top of its cell and at the
    // bottom, and its outline's or shadow's (alpha 0: it has none)
    uint32_t top = 0, bottom = 0, edge = 0;
    bool operator==(const Letter&) const = default;
};

// A picture of a pack in the place of a part of the screen: a dial, a sign,
// a title. The adapter leaves out of the board's picture what the new one
// stands for; what the game changes on top of it (a needle's digits, a route
// drawn so far) stays in the board's picture, over it
struct Placed {
    float x = 0, y = 0, w = 0, h = 0;   // its rectangle on the screen
    uint32_t image = 0;                 // the Image::Screen of that `slot`
    bool behind = false;                // under the views, over the picture `behind`; else over the views, under `over`
    // Not empty: drawn in some cells of its rectangle only (squares of
    // Letter::SIDE pixels, row by row, 1 where it is drawn): the lit part of
    // a bar graph, over the picture of it unlit
    std::vector<uint8_t> only;
    // With `only`, per cell (may be empty: all 0). blocks: 0 the whole cell,
    // else the 2x2-pixel blocks of it that are drawn (bit y * 4 + x), for a
    // cell caught between the bar's two states. numbered: 1 where the cell is
    // drawn by `segments` instead: the image (Image::Screen, the size of this
    // one) numbering each pixel's segment of the bar in the order they light
    // (red 1..255, 0 none), drawn where its number is up to `lit_to`
    std::vector<uint16_t> blocks;
    std::vector<uint8_t> numbered;
    uint32_t segments = 0;
    uint8_t lit_to = 0;
    bool operator==(const Placed&) const = default;
};

// A band of the screen whose ends belong to the screen's sides: a race's
// times at the top left and its position at the top right, the time left
// between them. In a picture wider than the game's the ends go out with the
// sides (Layout::side_x: free_view.h), what the picture `over` has there and
// the views that are in them; what is between `left` and `right` stays in
// the middle. Which bands, if any, is the game's to say: its adapter does
struct Band {
    float y0 = 0, y1 = 0;        // the screen's rows from y0 up to y1
    float left = 0, right = 0;   // columns: what is before `left` goes with the left side (0: nothing does),
                                 // what is from `right` on with the right one (the screen's width: nothing)
    bool operator==(const Band&) const = default;
};

// How far the sides go out in a picture `picture_w` wide, in the pixels of a
// screen screen_w by screen_h: to the picture's edges, and no further than
// those of a 16:9 picture (in a wider one a HUD's ends would be out of sight)
inline float sides_out(float screen_w, float screen_h, float picture_w) {
    const float to_edge = (picture_w - screen_w) / 2, widest = (screen_h * 16.0f / 9.0f - screen_w) / 2;
    return to_edge < 0 ? 0 : to_edge < widest ? to_edge : widest;
}

struct MeshFrame;
struct FrameInstances;

struct Frame {
    uint64_t number = 0;                // the game's count of frames
    uint64_t number_before = 0;         // the frame its vertices moved from (Vertex::moved): the one built before it; 0: not said
    double ready = 0;                   // when its source had it ready: seconds on std::chrono::steady_clock; 0: not said (Motion Smooth's clock)
    float screen_w = 0, screen_h = 0;   // the picture the views are placed in (Model 3: 496 x 384)
    size_t polygons = 0;                // drawn, as the game counts them
    std::vector<Vertex> vertices;
    std::vector<Material> materials;
    std::vector<View> views;     // in the order they are drawn
    std::vector<Model> models;   // view by view, in the order they were drawn
    // What the board drew that is not triangles (Model 3: its tile layers):
    // `behind` the views and `over` them, as tall as the screen. `over` is as
    // wide as the screen; `behind` may be wider, the screen in its middle,
    // for a picture wider than the game's. Shared, not copied, by the frames
    // made from this one. Either may be missing
    std::shared_ptr<const Picture> behind, over;
    // What `over` is made of, where a frame's `bands` are of the upper of its
    // two planes alone (a HUD) and the lower one shows too (the static over a
    // player's half of the screen as they are hit): each plane by itself, as
    // large as `over`, which is the upper one over the lower. The bands' ends
    // then go out over a lower plane that stays whole, and goes on to the
    // sides. Both or neither; whoever draws no bands needs only `over`
    std::shared_ptr<const Picture> over_upper, over_lower;
    // What the lower plane has is a thing by itself (the points of an enemy
    // just brought down): nothing of it goes on to the sides. And how far to
    // the right (below 0: to the left) it goes, in the screen's pixels, where
    // the game kept it within its own screen and it belongs beyond its sides
    bool over_lower_once = false;
    float over_lower_across = 0;
    std::shared_ptr<const Skies> skies;     // what of `behind` is a sky drawn anew; nullptr: nothing
    // Motion Smooth: the scrolling backdrop, the span of the 3D step in
    // vblanks and the pixels per radian of camera turn (0: unknown).
    // A positive span starts at the sampled backdrop. A negative span
    // ends there. Zero keeps unpaired backgrounds still.
    std::shared_ptr<const Scroll> behind_scroll;
    float behind_moves = 0, behind_turn = 0;
    static float back_shift(float moves, float t) { return moves < 0 ? (1 - t) * moves : t * moves; }
    std::shared_ptr<const Texels> texels;   // what the materials' textures are read from
    std::vector<Band> bands;                // no row is in two of them
    // How many rows lower the right end of each band goes as it goes out (as
    // many as `bands`, or none: none does). A shield gauge at the bottom right
    // under a dialogue box at the bottom left: both out, the gauge lower. Its
    // left end and its middle are by the band's own rows, its right end by
    // the rows it goes to
    std::vector<float> band_right_down;
    // What a pack draws sharp in the place of parts of those pictures, where
    // the adapter was asked for it. From the back: `behind`, the placed
    // pictures that are behind, the views, the other placed pictures in
    // their order, `over`, the letters
    std::vector<Letter> letters;   // no two in a cell
    std::vector<Placed> placed;
    // What the board adds now to the colours of what it draws over the views
    // (below 0 towards black, above towards white, 1 all the way: a fade).
    // `over` and the letters' colours come with it; the placed pictures that
    // are not behind take it when they are drawn
    float fade = 0;
    // How far ahead of the world's camera its scenery has faded into the
    // dark, in the world view's units (0: it does not): scenery the game adds
    // a stretch at a time at its far end (a trench) comes out of the dark
    // there instead of popping up
    float dark_far = 0;
    // The world is in space: no ground under it, no haze, every thing casts
    // the sun's shadows
    bool in_space = false;
    // No distance haze of the renderer's in this frame: the place has air of
    // its own (a bay the game already fogs), whatever the player has on
    bool clear_air = false;
    // The view that is the game's star field (its index + 1; 0: none), and
    // its x, y, z axes in view space: a renderer may draw a sky of its own
    // in its place, turning with them
    uint32_t starfield = 0;
    float starfield_axes[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    // The lights given off by what glows in the world (a blade, a bolt, a
    // fireball), the nearest first: a segment from a to b in the world
    // view's space (a == b: a point) lighting what is near it, falling to
    // half at `radius` from its nearest point. MAX_GLOWS at most
    struct Glow {
        float a[3] = {}, b[3] = {};
        float color[3] = {};
        float radius = 0, strength = 0;
        bool operator==(const Glow&) const = default;
    };
    static constexpr size_t MAX_GLOWS = 8;
    std::vector<Glow> glows;
    // The game left its world's sky dome out, for a sky with drifting clouds
    // drawn in its place: its colour at the top, at the horizon, and the haze
    // over the ground below the horizon (RGB, 0 to 1)
    struct OpenSky {
        bool on = false;
        float top[3] = {}, horizon[3] = {}, haze[3] = {};
        bool operator==(const OpenSky&) const = default;
    };
    OpenSky open_sky;

    const Material& material(const Vertex& v) const {
        static const Material none;
        return v.material < materials.size() ? materials[v.material] : none;
    }
    bool particle(const Vertex& v) const { return material(v).is(Material::Particle); }
    // A view that takes the whole width of the screen. A picture wider than
    // the game's shows more to its sides; the others keep their place
    bool full_width(const View& v) const { return v.x <= 0.5f && v.w >= screen_w - 0.5f; }
    // The side a view goes out with in a wider picture: -1 the left, 1 the
    // right, 0 neither. A view that is wholly in an end of the band its
    // middle row is in (a rev counter's needle, drawn under its 2D dial)
    int side_of(const View& v) const {
        if (full_width(v)) return 0;
        const float row = v.y + v.h / 2;
        for (const Band& b : bands) {
            if (row < b.y0 || row >= b.y1) continue;
            if (v.x + v.w <= b.left) return -1;
            if (v.x >= b.right) return 1;
            return 0;
        }
        return 0;
    }
    // A view that is a vehicle's alone (Material::Bodywork): known by the
    // first thing it draws
    bool vehicle(const View& v) const {
        if (!v.opaque.count || v.opaque.first >= vertices.size()) return false;
        const uint32_t m = vertices[v.opaque.first].material;
        return m < materials.size() && materials[m].is(Material::Bodywork);
    }
    std::shared_ptr<const MeshFrame> mesh;  // optional, for the original vertices only
    std::shared_ptr<const FrameInstances> instances;  // optional world placements, in source coordinates
    void clear() { *this = Frame{}; }
};

}   // namespace nico
