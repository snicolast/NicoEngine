// A frame looked at from a camera of one's own: the free camera, what is
// drawn of the frame and how (the wire frame, the selected model), and what a
// click picks. All of it on a Nico Frame (nico_frame.h), so it is the same for
// every game and needs no window: tests/frame_test.cpp runs it by itself.
//
// A frame is drawn as it is, from the game's camera: a renderer has no camera
// to move. To look from somewhere else the frame is moved the other way
// (seen_from) and that copy is drawn. The view modes work the same way: the
// wire frame is thin quads along the edges, added to the copy (to_show).
#pragma once
#include <cstdint>

#include "nico_frame.h"

namespace nico {

// Where the picture is in a window. A window wider than the game's screen
// shows more of the views that take its whole width (Frame::full_width)
struct Layout {
    float view_w = 496;      // width of the picture in the screen's pixels (Frame::screen_w: as wide as the game's)
    float scale = 1;         // window pixels per pixel of the screen
    float px_aspect = 1;     // how much wider than tall a pixel of the screen is shown
    float ox = 0, oy = 0;    // window position of the picture
    float game_x0 = 0;       // where the game's own screen starts inside the picture, in the screen's pixels
    // How far the ends of the frame's bands (Frame::bands) go out to the
    // sides, in the screen's pixels: to the picture's edges at most (sides_out)
    float side_x = 0;
};

// The free camera, in the frame's space: at the origin and unturned it is the
// game's own camera
struct Camera {
    float pos[3] = {0, 0, 0};
    float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};   // its right, up and back axes
    // How much wider than the game's its view is: the tangent of its half
    // angle over the game's (2: twice as much of the scene at any distance)
    float lens = 1;

    void reset() { *this = Camera{}; }
    bool moved() const;
    // Radians: yaw about `up` (the world's, so the horizon stays level), pitch about its own right axis
    void turn(const float* up, float yaw, float pitch);
    // Along its own right and forward axes, and along `up`
    void move(const float* up, float right, float rise, float forward);
    // Maya's tumble: `turn`, about the point `distance` in front of it, which stays in the middle of the view
    void orbit(const float* up, float yaw, float pitch, float distance);
    // Maya's track: along its own right and up axes
    void track(float right, float rise);
    void to_view(const float* point, float* out) const;   // a point of the frame as this camera sees it
    void rotate(const float* dir, float* out) const;      // a direction
};

// The world's up axis in the frame's space ((0, 1, 0) without a World view)
void world_up(const Frame& frame, float up[3]);

// The view a camera's own numbers are told from (its angle, the size of a
// pixel): the world's, or the first one that follows the camera. -1: none
int main_view(const Frame& frame);

// `base` as `cam` sees it: the vertices, the models, the lights and the lens
// of the views that follow the camera (View::role). What the game turned to
// face its own camera (Material::Particle) faces this one
void seen_from(const Frame& base, const Camera& cam, Frame& out);

enum class Shading { Normal, Flat, Wire };

struct Options {
    Shading mode = Shading::Normal;
    // Also the faces the game's back-face test left out (View::culled): each
    // one once the camera is in front of it, so none from the game's own
    // camera, where the picture is the game's. In wire frame, all of them
    bool culled = true;
    bool overlays = true;    // also the views that do not follow the camera, and the picture over them (Frame::over, its letters and placed pictures)
    bool behind = true;      // also the picture behind the views (Frame::behind, the pictures placed behind)
    int solo = -1;           // only this view, -1: all
    int selected = -1;       // the selected model (index in Frame::models), -1: none
    // The other copies of the selected model (the models of its Model::id,
    // in any view) are lit as well, in a weaker colour than the selected
    // one: what a tool's change to every copy of the model is to
    bool copies = false;
    // The models a tool has hidden (Model::hidden) leave a trace: their
    // edges, in a colour of their own, and a click picks them. Off: nothing
    // of them is drawn or picked
    bool traces = false;
    // The world's far side, whole, kept in its View::culled for a renderer
    // that casts the world's shadows (not drawn): about half the scenery
    // faces away from the camera, and left out it cast no shadow
    bool world_backs = false;

    bool shows(const Frame& frame, size_t view) const {
        if (view >= frame.views.size() || (solo >= 0 && size_t(solo) != view)) return false;
        return overlays || frame.views[view].follows();
    }
};

// What is drawn: `seen` (seen_from's) with the options applied. The culled
// faces that are shown are among the opaque ones of `out`, and its models
// are gone (the triangles are not where they were). The only culled faces
// `out` has as such are a vehicle's in a view of its own (Frame::vehicle),
// all of them, shown or not: not to be drawn, but what closes its body for
// a renderer that casts its shadow. None in wire frame
void to_show(const Frame& seen, const Options& opt, const Layout& lay, Frame& out);

struct Pick {
    int view = -1;         // index in the frame's views, -1: nothing there
    int model = -1;        // index in the frame's models, -1: a triangle of no known model
    int list = 0;          // 0 opaque, 1 translucent, 2 culled faces
    uint32_t vertex = 0;   // the triangle's first vertex in Frame::vertices
    float distance = 0;    // along the view axis
    float point[3] = {0, 0, 0};
    bool hit() const { return view >= 0; }
};

// The view ray through a point of the window, in the view's own space (from
// the origin; z = -1). false outside the view
bool view_ray(const Frame& frame, const View& v, const Layout& lay, float win_x, float win_y, float dir[3]);

// The tangents of half the angle a view shows, across and down, in a picture
// of this layout (more to the sides of a full-width view when the picture is
// wider than the game's)
void view_angles(const Frame& frame, const View& v, const Layout& lay, float& across, float& down);

// Where a point of a view (as the camera sees it) is drawn in the window:
// view_ray the other way. false: it is not in front of the camera
bool to_window(const Frame& frame, const View& v, const Layout& lay, const float point[3], float& win_x, float& win_y);

// A point in the game's own world numbers in the view's space (View::game_space),
// and back. false: the view has no such numbers (or they do not turn back)
bool from_game(const View& v, const float game[3], float point[3]);
bool to_game(const View& v, const float point[3], float game[3]);

// How much of the view one pixel of the window covers, at distance 1 from the
// camera (times the distance: the size of a pixel there)
float pixel_size(const View& v, const Layout& lay);

// The nearest triangle under a point of the window, as the picture shows it:
// a later layer covers the earlier ones
Pick pick_at(const Frame& seen, const Options& opt, const Layout& lay, float win_x, float win_y);

// The culled faces `culled` of a view whose models were all moved along
// `axis` (of unit length) after the game left those faces out: by how much,
// between 0 and `limit`, told from the faces themselves. Each of them faced
// away from the game's camera where it was, and the normals of its vertices
// say which way it faces: the distance that fits the most faces (0 when it
// fits as many as any other). The game's camera for that view is then that
// far along the axis (View::game_eye), as if it had been moved with them.
// For an adapter whose game moves models once it has culled their faces (a
// car set down on the road) without saying by how much
float moved_along(const Frame& frame, Range culled, const float axis[3], float limit);

// A model's vertices, its culled faces too: their middle and how far the
// farthest is from it
struct Bounds {
    float centre[3] = {0, 0, 0};
    float radius = 0;
    uint32_t vertices = 0;
};
Bounds bounds_of(const Frame& frame, const Model& model, bool culled = true);

}   // namespace nico
