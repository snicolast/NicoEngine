#include "free_view.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace nico {

namespace {

inline float dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline void cross3(const float* a, const float* b, float* out) {
    float r[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    memcpy(out, r, sizeof(r));
}
inline bool normalize3(float* v) {
    float len = std::sqrt(dot3(v, v));
    if (len < 1e-20f) return false;
    for (int i = 0; i < 3; i++) v[i] /= len;
    return true;
}
// v turned about a unit axis (Rodrigues)
void turn3(const float* axis, float angle, float* v) {
    float c = std::cos(angle), s = std::sin(angle), d = dot3(axis, v), x[3];
    cross3(axis, v, x);
    for (int i = 0; i < 3; i++) v[i] = v[i] * c + x[i] * s + axis[i] * d * (1 - c);
}

// A view's place in the picture and the x terms of its lens as it is drawn
// there: the full-width views take the whole widened picture, the others
// keep their place on the game's screen, or go out with the side of the
// screen they belong to (Frame::side_of)
struct Place {
    float x, w;     // the screen's pixels inside the picture
    float l0, l2;   // lens[0], lens[2]
};
Place place_of(const Frame& f, const View& v, const Layout& lay) {
    float widen = f.screen_w > 0 ? lay.view_w / f.screen_w : 1.0f;
    if (f.full_width(v) && widen > 0) return {0.0f, lay.view_w, v.lens[0] / widen, v.lens[2] / widen};
    return {v.x + lay.game_x0 + float(f.side_of(v)) * lay.side_x, v.w, v.lens[0], v.lens[2]};
}

// How much of the view a window pixel covers at a unit from the eye (the lines' width)
float pixel_slope(const View& v, const Layout& lay) {
    float tall = v.h * lay.scale * std::fabs(v.lens[1]);
    return tall > 1e-6f ? 2.0f / tall : 0.0f;
}

constexpr float WIRE_NEAR = 0.02f;
// The tools' own colours, as they are to be seen (Material::Mark). RGBA, R in the low byte
constexpr uint32_t WIRE_OPAQUE = 0xFFD8D8D8u, WIRE_TRANS = 0xFFE8C060u, WIRE_BACK = 0xFF707070u, WIRE_SELECTED = 0xFF30D8FFu,
                   WIRE_HIDDEN = 0xFF5048F0u, TINT_SELECTED = 0x0040B0FFu;
// The other copies of the selected model (Options::copies): the selection's
// colours, weaker, and its outline thinner
constexpr uint32_t WIRE_COPY = 0xFF48B0E0u, TINT_COPY = 0x0098D8FFu;
constexpr float COPY_LINE = 0.6f;

// One edge as a thin quad turned to the eye, in the lines' material: `half`
// its half width in window pixels
void add_edge(std::vector<Vertex>& out, const float* a_in, const float* b_in, uint32_t color, uint32_t material, float slope,
              float half) {
    float a[3] = {a_in[0], a_in[1], a_in[2]}, b[3] = {b_in[0], b_in[1], b_in[2]};
    if (a[2] > -WIRE_NEAR && b[2] > -WIRE_NEAR) return;   // behind the eye
    if (a[2] > -WIRE_NEAR || b[2] > -WIRE_NEAR) {         // crosses the near plane: cut there
        float* behind = a[2] > -WIRE_NEAR ? a : b;
        const float* ahead = a[2] > -WIRE_NEAR ? b : a;
        float t = (-WIRE_NEAR - ahead[2]) / (behind[2] - ahead[2]);
        for (int i = 0; i < 3; i++) behind[i] = ahead[i] + (behind[i] - ahead[i]) * t;
    }
    float along[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, mid[3] = {a[0] + b[0], a[1] + b[1], a[2] + b[2]}, side[3];
    cross3(along, mid, side);
    if (!normalize3(side)) return;   // seen end on, or no length
    float wa = half * slope * -a[2], wb = half * slope * -b[2];
    Vertex v;
    v.color = color;
    v.material = material;
    auto put = [&](const float* p, float w) {
        // (a hair nearer than the surface it runs along, so the outline of a selected model shows)
        for (int i = 0; i < 3; i++) v.pos[i] = (p[i] + side[i] * w) * 0.9985f;
        out.push_back(v);
    };
    put(a, -wa), put(a, wa), put(b, wb);
    put(a, -wa), put(b, wb), put(b, -wb);
}

// The edges of the triangles of `r`. A four-sided polygon comes cut into
// (0, 1, 2) and (0, 2, 3): its diagonal is left out
// (a particle has none: it is no shape of the game's, only where a renderer
// draws a puff)
void add_wire(std::vector<Vertex>& out, const Frame& frame, Range r, uint32_t color, uint32_t material, float slope, float half) {
    const std::vector<Vertex>& src = frame.vertices;
    if (r.first >= src.size()) return;
    size_t end = std::min<size_t>(src.size(), size_t(r.first) + r.count);
    auto same = [](const Vertex& p, const Vertex& q) { return memcmp(p.pos, q.pos, sizeof(p.pos)) == 0; };
    for (size_t i = r.first; i + 2 < end;) {
        const Vertex* t = &src[i];
        if (frame.particle(t[0])) {
            i += 3;
            continue;
        }
        auto edge = [&](int from, int to) { add_edge(out, t[from].pos, t[to].pos, color, material, slope, half); };
        if (i + 5 < end && same(t[0], t[3]) && same(t[2], t[4])) {
            edge(0, 1), edge(1, 2), edge(4, 5), edge(5, 3);
            i += 6;
        } else {
            edge(0, 1), edge(1, 2), edge(2, 0);
            i += 3;
        }
    }
}

// Copies the vertices of `r` to the end of out; returns where they start there
size_t append(std::vector<Vertex>& out, const std::vector<Vertex>& src, Range r) {
    size_t at = out.size();
    if (r.first >= src.size()) return at;
    size_t end = std::min<size_t>(src.size(), size_t(r.first) + r.count);
    out.insert(out.end(), src.begin() + ptrdiff_t(r.first), src.begin() + ptrdiff_t(end));
    return at;
}

// The part of `r` that is inside `within`
Range clip(Range r, Range within) {
    uint32_t first = std::max(r.first, within.first), end = std::min(r.end(), within.end());
    return end > first ? Range{first, end - first} : Range{};
}

// The models of a view that a tool has hidden and left in the lists
// (Model::hidden): their parts of one of the view's lists, in order
std::vector<Range> hidden_parts(const Frame& frame, size_t view, Range all, Range Model::* part) {
    std::vector<Range> parts;
    for (const Model& m : frame.models) {
        if (!m.hidden || m.view != view) continue;
        Range r = clip(m.*part, all);
        if (r.count) parts.push_back(r);
    }
    std::sort(parts.begin(), parts.end(), [](const Range& a, const Range& b) { return a.first < b.first; });
    return parts;
}
bool in_parts(const std::vector<Range>& parts, uint32_t vertex) {
    if (parts.empty()) return false;
    auto after = std::upper_bound(parts.begin(), parts.end(), vertex, [](uint32_t v, const Range& r) { return v < r.first; });
    return after != parts.begin() && (after - 1)->has(vertex);
}
// What is left of `all` without them
std::vector<Range> without(Range all, const std::vector<Range>& parts) {
    std::vector<Range> rest;
    uint32_t from = all.first;
    for (const Range& r : parts) {
        if (r.first > from) rest.push_back({from, r.first - from});
        from = std::max(from, r.end());
    }
    if (all.end() > from) rest.push_back({from, all.end() - from});
    return rest;
}

// The materials a frame that is shown adds to the ones it was given: each
// one made once, the first time a vertex wants it
class Derived {
public:
    explicit Derived(std::vector<Material>& list) : list_(list) {}
    // The lines' own: plain colour
    uint32_t line() {
        if (line_ == NO_INDEX) {
            Material m;
            m.flags = Material::SelfLit | Material::Mark;
            line_ = add(m);
        }
        return line_;
    }
    // The selected model's: its own texture under a colour nothing dims
    uint32_t tinted(uint32_t m) {
        return of(tinted_, m, [](Material x) {
            // (nor makes brighter: 16 times the tint came out white)
            x.flags = (x.flags | Material::SelfLit | Material::Mark) & ~uint32_t(Material::OwnShade | Material::Bright);
            return x;
        });
    }
    // Without its texture (a particle has none to lose: as it is)
    uint32_t flat(uint32_t m) {
        return of(flat_, m, [](Material x) {
            if (x.is(Material::Particle)) return x;
            x.flags &= ~uint32_t(Material::Textured | Material::Cutout | Material::SeeThrough | Material::MirrorU | Material::MirrorV |
                                 Material::SmoothU | Material::SmoothV | Material::Negative);
            x.texture = x.replacement = 0;
            return x;
        });
    }

private:
    uint32_t add(Material m) {
        list_.push_back(m);
        return uint32_t(list_.size() - 1);
    }
    template <typename Change>
    uint32_t of(std::vector<uint32_t>& made, uint32_t m, Change change) {
        if (m >= list_.size()) return m;
        if (made.size() <= m) made.resize(list_.size(), NO_INDEX);
        if (made[m] == NO_INDEX) {
            Material changed = change(list_[m]);
            made[m] = changed == list_[m] ? m : add(changed);
        }
        return made[m];
    }
    std::vector<Material>& list_;
    std::vector<uint32_t> tinted_, flat_;
    uint32_t line_ = NO_INDEX;
};

// A culled triangle (one that faced away from the game's camera, at
// `game_eye`): is the camera of now, at the origin, on the side it faces?
// Only once it has crossed the triangle's plane: from the game's own camera
// none of them is, which is why the game left them out
bool faces_camera(const float* game_eye, const Vertex* tri) {
    const float *a = tri[0].pos, *b = tri[1].pos, *c = tri[2].pos;
    double e1[3], e2[3];
    for (int i = 0; i < 3; i++) e1[i] = double(b[i]) - a[i], e2[i] = double(c[i]) - a[i];
    const double n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
    double now = 0, then = 0;   // which side of its plane the two cameras are on
    for (int i = 0; i < 3; i++) now += n[i] * a[i], then += n[i] * (double(a[i]) - game_eye[i]);
    return (now < 0) != (then < 0) && now != 0 && then != 0;
}

// Where the game's camera is for each culled triangle of a view: the view's
// own (View::game_eye), but for the triangles of a model a tool has moved
// (Model::moved), which the game left out as seen from where the model was:
// its camera, moved as much
class GameEyes {
public:
    GameEyes(const Frame& frame, size_t view) : eye_(frame.views[view].game_eye) {
        for (const Model& m : frame.models) {
            if (m.view != view || !m.culled.count || (m.moved[0] == 0 && m.moved[1] == 0 && m.moved[2] == 0)) continue;
            Moved& x = moved_.emplace_back();
            x.part = m.culled;
            for (int i = 0; i < 3; i++) x.eye[i] = eye_[i] + m.moved[i];
        }
        std::sort(moved_.begin(), moved_.end(), [](const Moved& a, const Moved& b) { return a.part.first < b.part.first; });
    }
    // `vertex`: the triangle's first, in Frame::vertices
    const float* of(uint32_t vertex) const {
        if (moved_.empty()) return eye_;
        auto after = std::upper_bound(moved_.begin(), moved_.end(), vertex, [](uint32_t v, const Moved& x) { return v < x.part.first; });
        return after != moved_.begin() && (after - 1)->part.has(vertex) ? (after - 1)->eye : eye_;
    }

private:
    struct Moved {
        Range part;
        float eye[3];
    };
    const float* eye_;
    std::vector<Moved> moved_;
};

// A particle (Material::Particle: six vertices, its corners 0 1 2, 0 2 3)
// that faces a camera at the origin, turned about its middle to face one at
// `eye`: the least turn that does it, so one that stood upright still does
// for a camera at the same height
void face(Vertex* q, const float* eye) {
    float c[3], was[3], now[3], axis[3];
    for (int k = 0; k < 3; k++) {
        c[k] = 0.5f * (q[0].pos[k] + q[2].pos[k]);
        was[k] = -c[k], now[k] = eye[k] - c[k];
    }
    if (!normalize3(was) || !normalize3(now)) return;
    cross3(was, now, axis);
    const float sine = std::sqrt(dot3(axis, axis));
    if (!normalize3(axis)) return;   // (the same way, or from right behind it)
    const float angle = std::atan2(sine, dot3(was, now));
    for (int i = 0; i < 6; i++) {
        float d[3] = {q[i].pos[0] - c[0], q[i].pos[1] - c[1], q[i].pos[2] - c[2]};
        turn3(axis, angle, d);
        for (int k = 0; k < 3; k++) q[i].pos[k] = c[k] + d[k];
        turn3(axis, angle, q[i].normal);
    }
}

// Ray from the origin against a triangle, from either side: the distance along dir, or 0
float ray_triangle(const float* dir, const float* a, const float* b, const float* c) {
    float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    float p[3], q[3];
    cross3(dir, e2, p);
    float det = dot3(e1, p);
    if (std::fabs(det) < 1e-20f) return 0;
    float inv = 1.0f / det;
    float from[3] = {-a[0], -a[1], -a[2]};
    float u = dot3(from, p) * inv;
    if (u < 0 || u > 1) return 0;
    cross3(from, e1, q);
    float v = dot3(dir, q) * inv;
    if (v < 0 || u + v > 1) return 0;
    float t = dot3(e2, q) * inv;
    return t > 1e-3f ? t : 0;
}

}  // namespace

bool Camera::moved() const {
    static const Camera still;
    return memcmp(pos, still.pos, sizeof(pos)) != 0 || memcmp(rot, still.rot, sizeof(rot)) != 0 || lens != still.lens;
}

void Camera::turn(const float* up, float yaw, float pitch) {
    float *right = rot, *above = rot + 3, *back = rot + 6;
    for (float* axis : {right, above, back}) turn3(up, yaw, axis);
    float about[3] = {right[0], right[1], right[2]};
    turn3(about, pitch, above);
    turn3(about, pitch, back);
    // (the rounding of many small turns: square and unit again)
    normalize3(back);
    cross3(above, back, right);
    if (!normalize3(right)) return reset();
    cross3(back, right, above);
}

void Camera::move(const float* up, float right, float rise, float forward) {
    for (int i = 0; i < 3; i++) pos[i] += rot[i] * right + up[i] * rise - rot[6 + i] * forward;
}

void Camera::orbit(const float* up, float yaw, float pitch, float distance) {
    float pivot[3];
    for (int i = 0; i < 3; i++) pivot[i] = pos[i] - rot[6 + i] * distance;
    turn(up, yaw, pitch);
    for (int i = 0; i < 3; i++) pos[i] = pivot[i] + rot[6 + i] * distance;
}

void Camera::track(float right, float rise) {
    for (int i = 0; i < 3; i++) pos[i] += rot[i] * right + rot[3 + i] * rise;
}

void Camera::to_view(const float* point, float* out) const {
    float d[3] = {point[0] - pos[0], point[1] - pos[1], point[2] - pos[2]};
    rotate(d, out);
}

void Camera::rotate(const float* dir, float* out) const {
    float r[3] = {dot3(rot, dir), dot3(rot + 3, dir), dot3(rot + 6, dir)};
    memcpy(out, r, sizeof(r));
}

void world_up(const Frame& frame, float up[3]) {
    up[0] = 0, up[1] = 1, up[2] = 0;
    for (const View& v : frame.views)
        if (v.role == View::Role::World) {
            float axis[3] = {v.world_axes[3], v.world_axes[4], v.world_axes[5]};
            if (normalize3(axis)) memcpy(up, axis, sizeof(axis));
        }
}

int main_view(const Frame& frame) {
    int best = -1;
    for (size_t i = 0; i < frame.views.size(); i++)
        if (frame.views[i].follows() && (best < 0 || frame.views[i].role == View::Role::World)) best = int(i);
    return best;
}

void seen_from(const Frame& base, const Camera& cam, Frame& out) {
    out.instances = base.instances;
    out.number = base.number;
    out.screen_w = base.screen_w, out.screen_h = base.screen_h;
    out.polygons = base.polygons;
    out.vertices = base.vertices;
    out.materials = base.materials;
    out.views = base.views;
    out.models = base.models;
    out.behind = base.behind, out.over = base.over, out.texels = base.texels;
    out.over_upper = base.over_upper, out.over_lower = base.over_lower,
    out.over_lower_once = base.over_lower_once, out.over_lower_across = base.over_lower_across;
    out.bands = base.bands, out.band_right_down = base.band_right_down;
    out.letters = base.letters, out.placed = base.placed, out.fade = base.fade, out.dark_far = base.dark_far;
    out.in_space = base.in_space, out.clear_air = base.clear_air, out.starfield = base.starfield;
    memcpy(out.starfield_axes, base.starfield_axes, sizeof(out.starfield_axes));
    out.glows = base.glows, out.open_sky = base.open_sky;
    out.skies = base.skies;
    out.behind_scroll = base.behind_scroll, out.behind_moves = base.behind_moves, out.behind_turn = base.behind_turn;
    const bool shifted = cam.pos[0] != 0 || cam.pos[1] != 0 || cam.pos[2] != 0;
    // How far each vertex went since the frame before is the game camera's
    // view of it: another camera sees the world still where the game's turned
    // through it, so nothing is drawn between frames but from the game's own
    const bool own_camera = !cam.moved();
    for (View& v : out.views) {
        if (!v.follows()) continue;
        // (around: what only turns with the camera stays around it, wherever it goes)
        const bool around = v.role == View::Role::Backdrop;
        for (Range r : {v.opaque, v.translucent, v.culled}) {
            size_t end = std::min<size_t>(out.vertices.size(), size_t(r.first) + r.count);
            // What the game turned to its camera is turned to this one (not
            // what only turns with it: the eye is where it was)
            for (size_t i = r.first; !around && shifted && i + 5 < end; i += out.particle(out.vertices[i]) ? 6 : 3)
                if (out.particle(out.vertices[i])) face(&out.vertices[i], cam.pos);
            for (size_t i = r.first; i < end; i++) {
                Vertex& x = out.vertices[i];
                if (around) cam.rotate(x.pos, x.pos);
                else cam.to_view(x.pos, x.pos);
                cam.rotate(x.normal, x.normal);
                if (!own_camera) memset(x.moved, 0, sizeof(x.moved));
            }
        }
        // Where the game's camera was (what only turns stays seen from the same place)
        if (around) cam.rotate(v.game_eye, v.game_eye);
        else cam.to_view(v.game_eye, v.game_eye);
        // (the off-centre terms are ratios of the lens's sides: they stay)
        if (cam.lens > 0) v.lens[0] /= cam.lens, v.lens[1] /= cam.lens;
        // The eye along the world's axes, before they are turned
        if (!around)
            for (int k = 0; k < 3; k++) v.eye[k] += dot3(v.world_axes + 3 * k, cam.pos);
        cam.rotate(v.light, v.light);
        for (int k = 0; k < 3; k++) cam.rotate(v.world_axes + 3 * k, v.world_axes + 3 * k);
        // (the game's world numbers go where its world goes)
        if (around) cam.rotate(v.game_origin, v.game_origin);
        else cam.to_view(v.game_origin, v.game_origin);
        for (int k = 0; k < 3; k++) cam.rotate(v.game_axes + 3 * k, v.game_axes + 3 * k);
    }
    // (the star field turns as what only turns with the camera)
    for (int k = 0; k < 3; k++) cam.rotate(out.starfield_axes + 3 * k, out.starfield_axes + 3 * k);
    // (what glows is where its world is)
    for (Frame::Glow& g : out.glows) cam.to_view(g.a, g.a), cam.to_view(g.b, g.b);
    for (Model& m : out.models) {
        if (m.view >= out.views.size() || !out.views[m.view].follows()) continue;
        if (out.views[m.view].role == View::Role::Backdrop) cam.rotate(m.origin, m.origin);
        else cam.to_view(m.origin, m.origin);
        for (int k = 0; k < 3; k++) cam.rotate(m.axes + 3 * k, m.axes + 3 * k);
        cam.rotate(m.moved, m.moved);
    }
}

void to_show(const Frame& seen, const Options& opt, const Layout& lay, Frame& out) {
    out.instances = seen.instances;   // vertex.source stays in the base frame
    out.number = seen.number;
    out.screen_w = seen.screen_w, out.screen_h = seen.screen_h;
    out.polygons = seen.polygons;
    out.vertices.clear();
    out.vertices.reserve(seen.vertices.size());
    out.materials = seen.materials;
    out.views.clear();
    out.models.clear();
    out.behind = opt.behind ? seen.behind : nullptr;
    out.skies = opt.behind ? seen.skies : nullptr;   // (the skies drawn anew are of the picture behind)
    out.behind_scroll = opt.behind ? seen.behind_scroll : nullptr;   // (... and how it scrolled)
    out.behind_moves = seen.behind_moves, out.behind_turn = seen.behind_turn;
    out.over = opt.overlays ? seen.over : nullptr;
    out.over_upper = opt.overlays ? seen.over_upper : nullptr;
    out.over_lower = opt.overlays ? seen.over_lower : nullptr;
    out.over_lower_once = seen.over_lower_once, out.over_lower_across = seen.over_lower_across;
    out.texels = seen.texels;
    out.bands = seen.bands, out.band_right_down = seen.band_right_down;
    // (what a pack draws sharp goes with the picture it stands in for)
    out.letters.clear();
    out.placed.clear();
    if (opt.overlays) out.letters = seen.letters;
    for (const Placed& p : seen.placed)
        if (p.behind ? opt.behind : opt.overlays) out.placed.push_back(p);
    out.fade = seen.fade;
    out.dark_far = seen.dark_far;
    out.in_space = seen.in_space, out.clear_air = seen.clear_air, out.starfield = seen.starfield;
    memcpy(out.starfield_axes, seen.starfield_axes, sizeof(out.starfield_axes));
    out.glows = seen.glows, out.open_sky = seen.open_sky;
    Derived derived(out.materials);
    const Model* picked = opt.selected >= 0 && size_t(opt.selected) < seen.models.size() ? &seen.models[size_t(opt.selected)] : nullptr;
    for (size_t i = 0; i < seen.views.size(); i++) {
        const View& src = seen.views[i];
        View v = src;
        v.opaque = v.translucent = {uint32_t(out.vertices.size()), 0};
        v.culled = {};
        if (!opt.shows(seen, i)) {
            out.views.push_back(v);
            continue;
        }
        const Model* sel = picked && picked->view == i ? picked : nullptr;
        // The other copies of it in this view
        std::vector<const Model*> copies;
        if (picked && opt.copies)
            for (const Model& m : seen.models)
                if (m.view == i && m.id == picked->id && &m != picked) copies.push_back(&m);
        const bool culled = opt.culled && src.follows();
        const float slope = pixel_slope(src, lay);
        auto wire = [&](Range r, uint32_t color, float half) {
            if (r.count) add_wire(out.vertices, seen, r, color, derived.line(), slope, half);
        };
        // (the selected model's after its copies': over theirs where they meet)
        auto outline = [&](float half) {
            auto edges = [&](const Model& m, uint32_t color, float wide) {
                wire(clip(m.opaque, src.opaque), color, wide);
                wire(clip(m.translucent, src.translucent), color, wide);
                if (culled) wire(clip(m.culled, src.culled), color, wide);
            };
            for (const Model* m : copies) edges(*m, WIRE_COPY, half * COPY_LINE);
            if (sel) edges(*sel, WIRE_SELECTED, half);
        };
        // What a tool has hidden: left out, but for a trace of it where one is wanted
        const std::vector<Range> gone[3] = {hidden_parts(seen, i, src.opaque, &Model::opaque),
                                            hidden_parts(seen, i, src.translucent, &Model::translucent),
                                            hidden_parts(seen, i, src.culled, &Model::culled)};
        auto traces = [&] {
            if (!opt.traces) return;
            for (int which = 0; which < 3; which++)
                if (which != 2 || culled)
                    for (Range r : gone[which]) wire(r, WIRE_HIDDEN, 0.6f);
        };
        if (opt.mode == Shading::Wire) {
            for (Range r : without(src.opaque, gone[0])) wire(r, WIRE_OPAQUE, 0.6f);
            if (culled)
                for (Range r : without(src.culled, gone[2])) wire(r, WIRE_BACK, 0.6f);
            for (Range r : without(src.translucent, gone[1])) wire(r, WIRE_TRANS, 0.6f);
            traces();
            outline(1.4f);
            v.opaque.count = uint32_t(out.vertices.size()) - v.opaque.first;
            v.translucent.first = uint32_t(out.vertices.size());
            out.views.push_back(v);
            continue;
        }
        // A list of the view as it is, the selected model's part of it (and its copies') in its own colour
        // (what is hidden stays in the list, shrunk to points: nothing of it is drawn)
        auto list = [&](Range all, Range Model::* part, const std::vector<Range>& hidden) {
            size_t at = append(out.vertices, seen.vertices, all);
            for (Range r : hidden)
                // The resident shader collapses each triangle onto its own first corner.
                // Preserve the source mapping and collapse motion in exactly the same way.
                for (size_t first = at + (r.first - all.first), end = std::min(out.vertices.size(), first + r.count);
                     first < end; first += 3) {
                    const auto& point = out.vertices[first];
                    for (size_t k = first + 1; k < end && k < first + 3; ++k) {
                        memcpy(out.vertices[k].pos, point.pos, sizeof(point.pos));
                        memcpy(out.vertices[k].moved, point.moved, sizeof(point.moved));
                    }
                }
            auto tint = [&](const Model& m, uint32_t color) {
                Range r = clip(m.*part, all);
                for (size_t k = at + (r.first - all.first), end = std::min(out.vertices.size(), k + r.count); r.count && k < end; k++) {
                    Vertex& x = out.vertices[k];
                    x.color = (x.color & 0xFF000000u) | color;
                    x.material = derived.tinted(x.material);
                }
            };
            for (const Model* m : copies) tint(*m, TINT_COPY);
            if (sel) tint(*sel, TINT_SELECTED);
        };
        list(src.opaque, &Model::opaque, gone[0]);
        // (the culled faces shown that are see-through, a model's fading in
        // or out, by the alpha in their colour: drawn with the see-through ones)
        std::vector<Vertex> seen_through;
        if (culled) {
            // The ones the camera is in front of. The others stay in the
            // list, each shrunk to a point: nothing of them is drawn, and
            // a model's part of the list is where it was
            const size_t at = out.vertices.size();
            list(src.culled, &Model::culled, gone[2]);
            const GameEyes eyes(seen, i);
            for (size_t k = at; k + 2 < out.vertices.size(); k += 3) {
                Vertex* tri = &out.vertices[k];
                const bool shown = faces_camera(eyes.of(src.culled.first + uint32_t(k - at)), tri);
                const uint32_t alpha = tri[0].color >> 24;   // (0: none said, as solid)
                if (shown && (alpha == 0 || alpha == 0xFF)) continue;
                if (shown) seen_through.insert(seen_through.end(), tri, tri + 3);
                for (Vertex* x : {tri + 1, tri + 2}) {
                    memcpy(x->pos, tri[0].pos, sizeof(tri[0].pos));
                    memcpy(x->moved, tri[0].moved, sizeof(tri[0].moved));
                }
            }
        }
        traces();
        outline(1.0f);
        v.opaque.count = uint32_t(out.vertices.size()) - v.opaque.first;
        v.translucent.first = uint32_t(out.vertices.size());
        list(src.translucent, &Model::translucent, gone[1]);
        out.vertices.insert(out.vertices.end(), seen_through.begin(), seen_through.end());
        v.translucent.count = uint32_t(out.vertices.size()) - v.translucent.first;
        // The far side of a vehicle that has the view to itself, and of the
        // world when asked (Options::world_backs), whole and from wherever it
        // is looked at: not to be drawn, but there for a renderer that casts
        // their shadows (what a tool has hidden is not). Without the world's,
        // as the camera turned the hills' sides came and went, their shadows
        // sweeping over the road in chunks (Sega Rally 2's issue 131)
        if (seen.vehicle(src) || (opt.world_backs && src.role == View::Role::World)) {
            const size_t at = out.vertices.size();
            for (Range r : without(src.culled, gone[2])) append(out.vertices, seen.vertices, r);
            v.culled = {uint32_t(at), uint32_t(out.vertices.size() - at)};
        }
        if (opt.mode == Shading::Flat)
            for (size_t k = v.opaque.first; k < out.vertices.size(); k++) out.vertices[k].material = derived.flat(out.vertices[k].material);
        out.views.push_back(v);
    }
}

bool view_ray(const Frame& frame, const View& v, const Layout& lay, float win_x, float win_y, float dir[3]) {
    if (lay.scale <= 0 || lay.px_aspect <= 0 || v.h <= 0) return false;
    Place p = place_of(frame, v, lay);
    if (p.w <= 0 || std::fabs(p.l0) < 1e-9f || std::fabs(v.lens[1]) < 1e-9f) return false;
    // Window pixels to the screen's pixels inside the picture, then to the view's own -1..1
    float px = (win_x - lay.ox) / (lay.scale * lay.px_aspect), py = (win_y - lay.oy) / lay.scale;
    float nx = (px - p.x) / p.w * 2 - 1, ny = (py - v.y) / v.h * 2 - 1;
    if (nx < -1 || nx > 1 || ny < -1 || ny > 1) return false;
    // nx = (l0 x + l2 z) / -z, ny = (l1 y + l3 z) / -z, at z = -1
    dir[0] = (nx + p.l2) / p.l0;
    dir[1] = (ny + v.lens[3]) / v.lens[1];
    dir[2] = -1;
    return true;
}

bool from_game(const View& v, const float game[3], float point[3]) {
    if (!v.game_space) return false;
    for (int i = 0; i < 3; i++) point[i] = v.game_origin[i] + game[0] * v.game_axes[i] + game[1] * v.game_axes[3 + i] + game[2] * v.game_axes[6 + i];
    return true;
}

bool to_game(const View& v, const float point[3], float game[3]) {
    if (!v.game_space) return false;
    // (the axes as the columns of a 3 x 3, its inverse by its cofactors)
    const float* a = v.game_axes;
    const double m[9] = {a[0], a[3], a[6], a[1], a[4], a[7], a[2], a[5], a[8]};
    const double det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
    if (!(std::fabs(det) > 1e-12)) return false;
    const double d[3] = {double(point[0]) - v.game_origin[0], double(point[1]) - v.game_origin[1], double(point[2]) - v.game_origin[2]};
    const double inv[9] = {m[4] * m[8] - m[5] * m[7], m[2] * m[7] - m[1] * m[8], m[1] * m[5] - m[2] * m[4],
                           m[5] * m[6] - m[3] * m[8], m[0] * m[8] - m[2] * m[6], m[2] * m[3] - m[0] * m[5],
                           m[3] * m[7] - m[4] * m[6], m[1] * m[6] - m[0] * m[7], m[0] * m[4] - m[1] * m[3]};
    for (int i = 0; i < 3; i++) game[i] = float((inv[i * 3] * d[0] + inv[i * 3 + 1] * d[1] + inv[i * 3 + 2] * d[2]) / det);
    return true;
}

bool to_window(const Frame& frame, const View& v, const Layout& lay, const float point[3], float& win_x, float& win_y) {
    if (!(point[2] < -1e-4f) || lay.scale <= 0) return false;
    const Place p = place_of(frame, v, lay);
    const float nx = (p.l0 * point[0] + p.l2 * point[2]) / -point[2], ny = (v.lens[1] * point[1] + v.lens[3] * point[2]) / -point[2];
    win_x = lay.ox + (p.x + (nx + 1) / 2 * p.w) * lay.scale * lay.px_aspect;
    win_y = lay.oy + (v.y + (ny + 1) / 2 * v.h) * lay.scale;
    return std::isfinite(win_x) && std::isfinite(win_y);
}

void view_angles(const Frame& frame, const View& v, const Layout& lay, float& across, float& down) {
    float l0 = std::fabs(place_of(frame, v, lay).l0), l1 = std::fabs(v.lens[1]);
    across = l0 > 1e-9f ? 1.0f / l0 : 0.0f;
    down = l1 > 1e-9f ? 1.0f / l1 : 0.0f;
}

// (view_ray's dir[1] from one row of the window to the next)
float pixel_size(const View& v, const Layout& lay) { return pixel_slope(v, lay); }

Pick pick_at(const Frame& seen, const Options& opt, const Layout& lay, float win_x, float win_y) {
    Pick best;
    const auto& views = seen.views;
    // Layer by layer, the last drawn first: each starts with a cleared depth
    // buffer, so whatever it draws covers the ones before
    for (size_t j = views.size(); j > 0 && !best.hit();) {
        size_t i = j;
        while (i > 0 && views[i - 1].layer == views[j - 1].layer) i--;
        for (size_t k = i; k < j; k++) {
            const View& v = views[k];
            float dir[3];
            if (!opt.shows(seen, k) || !view_ray(seen, v, lay, win_x, win_y, dir)) continue;
            const GameEyes eyes(seen, k);
            auto test = [&](Range r, int which, Range Model::* part) {
                const std::vector<Range> gone = hidden_parts(seen, k, r, part);
                size_t end = std::min<size_t>(seen.vertices.size(), size_t(r.first) + r.count);
                for (size_t t = r.first; t + 2 < end; t += 3) {
                    const Vertex* tri = &seen.vertices[t];
                    // What a tool has hidden: all of it where it leaves a trace, or else nothing
                    const bool trace = in_parts(gone, uint32_t(t));
                    if (seen.particle(tri[0])) continue;   // (dust in the air: what is behind it is picked)
                    if (trace && !opt.traces) continue;
                    if (!trace && which == 1 && (tri[0].color >> 24) < 16) continue;   // all but invisible (fades)
                    // (a culled face is there once the camera is in front of it; in wire frame, all are)
                    if (!trace && which == 2 && opt.mode != Shading::Wire && !faces_camera(eyes.of(uint32_t(t)), tri)) continue;
                    float d = ray_triangle(dir, tri[0].pos, tri[1].pos, tri[2].pos);
                    if (d <= 0 || (best.hit() && d >= best.distance)) continue;
                    best.view = int(k);
                    best.list = which;
                    best.vertex = uint32_t(t);
                    best.distance = d;
                    for (int c = 0; c < 3; c++) best.point[c] = dir[c] * d;
                }
            };
            test(v.opaque, 0, &Model::opaque);
            test(v.translucent, 1, &Model::translucent);
            if (opt.culled && v.follows()) test(v.culled, 2, &Model::culled);
        }
        j = i;
    }
    if (!best.hit()) return best;
    // The model that triangle belongs to
    for (size_t n = 0; n < seen.models.size(); n++) {
        const Model& m = seen.models[n];
        if (m.view != uint32_t(best.view)) continue;
        const Range& r = best.list == 0 ? m.opaque : best.list == 1 ? m.translucent : m.culled;
        if (r.has(best.vertex)) {
            best.model = int(n);
            break;
        }
    }
    return best;
}

float moved_along(const Frame& frame, Range culled, const float axis[3], float limit) {
    // What each face asks of the distance: no less than, no more than
    std::vector<float> least, most;
    const size_t end = std::min<size_t>(frame.vertices.size(), size_t(culled.first) + culled.count);
    for (size_t t = culled.first; t + 2 < end; t += 3) {
        const Vertex* tri = &frame.vertices[t];
        const float* a = tri[0].pos;
        double e1[3], e2[3], sum[3];
        for (int i = 0; i < 3; i++) {
            e1[i] = double(tri[1].pos[i]) - a[i], e2[i] = double(tri[2].pos[i]) - a[i];
            sum[i] = double(tri[0].normal[i]) + tri[1].normal[i] + tri[2].normal[i];
        }
        double n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        const double size = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), long_sum = std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
        // Which way it faces: its plane's normal, on the side its vertices' normals are
        const double side = n[0] * sum[0] + n[1] * sum[1] + n[2] * sum[2];
        if (!(size > 0) || !(std::fabs(side) > 0.05 * size * long_sum)) continue;   // (no area, or normals that do not say)
        if (side < 0)
            for (double& c : n) c = -c;
        // The game's camera, `s` along the axis, is behind it: (s axis - a) . n <= 0
        double along = 0, at = 0;
        for (int i = 0; i < 3; i++) along += n[i] * axis[i], at += n[i] * a[i];
        if (std::fabs(along) <= 1e-6 * size) continue;   // (the axis runs in its plane: any distance does)
        (along > 0 ? most : least).push_back(float(at / along));
    }
    std::sort(least.begin(), least.end());
    std::sort(most.begin(), most.end());
    auto fits = [&](float s) {
        return (std::upper_bound(least.begin(), least.end(), s) - least.begin()) + (most.end() - std::lower_bound(most.begin(), most.end(), s));
    };
    // The distances where a face begins or stops to fit cut 0..limit into
    // stretches: the middle of the first one that fits the most
    std::vector<float> marks = {0.0f, limit};
    for (const auto* bounds : {&least, &most})
        for (float b : *bounds)
            if (b > 0 && b < limit) marks.push_back(b);
    std::sort(marks.begin(), marks.end());
    float best = 0;
    auto most_fit = fits(0.0f);
    for (size_t i = 0; i + 1 < marks.size(); i++) {
        if (marks[i + 1] <= marks[i]) continue;
        const float middle = 0.5f * (marks[i] + marks[i + 1]);
        if (fits(middle) > most_fit) most_fit = fits(middle), best = middle;
    }
    return best;
}

Bounds bounds_of(const Frame& frame, const Model& model, bool culled) {
    Bounds b;
    double sum[3] = {0, 0, 0};
    auto all = [&](auto&& fn) {
        for (Range r : {model.opaque, model.translucent, culled ? model.culled : Range{}}) {
            size_t end = std::min<size_t>(frame.vertices.size(), size_t(r.first) + r.count);
            for (size_t i = r.first; i < end; i++) fn(frame.vertices[i]);
        }
    };
    all([&](const Vertex& x) {
        for (int c = 0; c < 3; c++) sum[c] += x.pos[c];
        b.vertices++;
    });
    if (!b.vertices) return b;
    for (int c = 0; c < 3; c++) b.centre[c] = float(sum[c] / b.vertices);
    all([&](const Vertex& x) {
        float d[3] = {x.pos[0] - b.centre[0], x.pos[1] - b.centre[1], x.pos[2] - b.centre[2]};
        b.radius = std::max(b.radius, std::sqrt(dot3(d, d)));
    });
    return b;
}

}   // namespace nico
