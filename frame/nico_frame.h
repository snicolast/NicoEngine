// Nico Frame: one frame of a game as the engine holds it, whatever board the
// game ran on. An adapter fills it from what its board drew (the Model 3's
// Real3D today: viewer/real3d_frame.h); the tools read and change it (the
// free camera, picking, the wire frame: free_view.h) and know nothing of the
// board. This directory compiles without any game.
//
// A frame is a list of triangles, grouped twice over:
//   views    the pictures the board drew one over the other, each with a lens
//            and a place on the screen of its own (the world, the player's
//            car, each gauge of the HUD)
//   models   the things placed in a view, each a run of that view's triangles
// and every vertex names its material: the texture and how the surface is lit.
//
// Space: every position is in the view space of the game's camera for that
// frame: the eye at the origin, looking down -Z, +X to the right, +Y up. The
// unit is the game's own (a metre, in the games so far).
//
// First version: it holds what the tools use, not yet all a renderer needs
// (fog, specular, the lights of a view). Until the engine draws by itself the
// adapter keeps those and gets them back through Vertex::source.
#pragma once
#include <cstddef>
#include <cstdint>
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
        OwnShade = 1 << 6,     // shaded by values the game gives, not by the view's light
        Shiny = 1 << 7,        // has a highlight
        // A tool's own: drawn in the vertex's colour exactly as written,
        // whatever the renderer does to the rest (lines, the selected model)
        Mark = 1 << 8,
    };
    uint32_t flags = 0;
    uint32_t texture = 0;   // the adapter's name for it (Real3D: the polygon's texture word); only with Textured

    bool is(uint32_t flag) const { return (flags & flag) != 0; }
    bool operator==(const Material& o) const { return flags == o.flags && texture == o.texture; }
};

struct Vertex {
    float pos[3] = {0, 0, 0};
    float normal[3] = {0, 0, 1};   // not always of unit length (a scaled model's are scaled)
    float uv[2] = {0, 0};          // 0..1 over the texture
    uint32_t color = 0;            // RGBA, 8 bits each, red in the low byte
    uint32_t material = 0;         // index in Frame::materials
    // The adapter's own number for the vertex this one was made from, which
    // lets it find again what the frame does not hold. NO_INDEX: made by a tool
    uint32_t source = NO_INDEX;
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
    float light[3] = {0, 0, 0};                          // the direction of its one light (the sun)
    // The world's x, y (up) and z axes and where the eye is along them, as far
    // as the adapter knows them: a World view's (all zero where it does not)
    float world_axes[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    float eye[3] = {0, 0, 0};
    Range opaque, translucent;
    // The one-sided triangles facing away from the game's camera, which the
    // game left out: never drawn as they are, a tool that looks from
    // elsewhere adds them (opaque ones only)
    Range culled;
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
};

struct Frame {
    uint64_t number = 0;                // the game's count of frames
    float screen_w = 0, screen_h = 0;   // the picture the views are placed in (Model 3: 496 x 384)
    size_t polygons = 0;                // drawn, as the game counts them
    std::vector<Vertex> vertices;
    std::vector<Material> materials;
    std::vector<View> views;     // in the order they are drawn
    std::vector<Model> models;   // view by view, in the order they were drawn

    const Material& material(const Vertex& v) const {
        static const Material none;
        return v.material < materials.size() ? materials[v.material] : none;
    }
    // A view that takes the whole width of the screen. A picture wider than
    // the game's shows more to its sides; the others keep their place
    bool full_width(const View& v) const { return v.x <= 0.5f && v.w >= screen_w - 0.5f; }
    void clear() { *this = Frame{}; }
};

}   // namespace nico
