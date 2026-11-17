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
// keep their place on the game's screen
struct Place {
    float x, w;     // the screen's pixels inside the picture
    float l0, l2;   // lens[0], lens[2]
};
Place place_of(const Frame& f, const View& v, const Layout& lay) {
    float widen = f.screen_w > 0 ? lay.view_w / f.screen_w : 1.0f;
    if (f.full_width(v) && widen > 0) return {0.0f, lay.view_w, v.lens[0] / widen, v.lens[2] / widen};
    return {v.x + lay.game_x0, v.w, v.lens[0], v.lens[2]};
}

// How much of the view a window pixel covers at a unit from the eye (the lines' width)
float pixel_slope(const View& v, const Layout& lay) {
    float tall = v.h * lay.scale * std::fabs(v.lens[1]);
    return tall > 1e-6f ? 2.0f / tall : 0.0f;
}

constexpr float WIRE_NEAR = 0.02f;
// The tools' own colours, as they are to be seen (Material::Mark). RGBA, R in the low byte
constexpr uint32_t WIRE_OPAQUE = 0xFFD8D8D8u, WIRE_TRANS = 0xFFE8C060u, WIRE_BACK = 0xFF707070u, WIRE_SELECTED = 0xFF30D8FFu,
                   TINT_SELECTED = 0x0040B0FFu;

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
void add_wire(std::vector<Vertex>& out, const std::vector<Vertex>& src, Range r, uint32_t color, uint32_t material, float slope,
              float half) {
    if (r.first >= src.size()) return;
    size_t end = std::min<size_t>(src.size(), size_t(r.first) + r.count);
    auto same = [](const Vertex& p, const Vertex& q) { return memcmp(p.pos, q.pos, sizeof(p.pos)) == 0; };
    for (size_t i = r.first; i + 2 < end;) {
        const Vertex* t = &src[i];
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
            x.flags = (x.flags | Material::SelfLit | Material::Mark) & ~uint32_t(Material::OwnShade);
            return x;
        });
    }
    // Without its texture
    uint32_t flat(uint32_t m) {
        return of(flat_, m, [](Material x) {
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
    out.number = base.number;
    out.screen_w = base.screen_w, out.screen_h = base.screen_h;
    out.polygons = base.polygons;
    out.vertices = base.vertices;
    out.materials = base.materials;
    out.views = base.views;
    out.models = base.models;
    out.behind = base.behind, out.over = base.over, out.texels = base.texels;
    for (View& v : out.views) {
        if (!v.follows()) continue;
        // (around: what only turns with the camera stays around it, wherever it goes)
        const bool around = v.role == View::Role::Backdrop;
        for (Range r : {v.opaque, v.translucent, v.culled}) {
            size_t end = std::min<size_t>(out.vertices.size(), size_t(r.first) + r.count);
            for (size_t i = r.first; i < end; i++) {
                Vertex& x = out.vertices[i];
                if (around) cam.rotate(x.pos, x.pos);
                else cam.to_view(x.pos, x.pos);
                cam.rotate(x.normal, x.normal);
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
    }
    for (Model& m : out.models) {
        if (m.view >= out.views.size() || !out.views[m.view].follows()) continue;
        if (out.views[m.view].role == View::Role::Backdrop) cam.rotate(m.origin, m.origin);
        else cam.to_view(m.origin, m.origin);
        for (int k = 0; k < 3; k++) cam.rotate(m.axes + 3 * k, m.axes + 3 * k);
        cam.rotate(m.moved, m.moved);
    }
}

void to_show(const Frame& seen, const Options& opt, const Layout& lay, Frame& out) {
    out.number = seen.number;
    out.screen_w = seen.screen_w, out.screen_h = seen.screen_h;
    out.polygons = seen.polygons;
    out.vertices.clear();
    out.vertices.reserve(seen.vertices.size());
    out.materials = seen.materials;
    out.views.clear();
    out.models.clear();
    out.behind = opt.behind ? seen.behind : nullptr;
    out.over = opt.overlays ? seen.over : nullptr;
    out.texels = seen.texels;
    Derived derived(out.materials);
    for (size_t i = 0; i < seen.views.size(); i++) {
        const View& src = seen.views[i];
        View v = src;
        v.opaque = v.translucent = {uint32_t(out.vertices.size()), 0};
        v.culled = {};
        if (!opt.shows(seen, i)) {
            out.views.push_back(v);
            continue;
        }
        const Model* sel = nullptr;
        if (opt.selected >= 0 && size_t(opt.selected) < seen.models.size() && seen.models[size_t(opt.selected)].view == i)
            sel = &seen.models[size_t(opt.selected)];
        const bool culled = opt.culled && src.follows();
        const float slope = pixel_slope(src, lay);
        auto wire = [&](Range r, uint32_t color, float half) {
            if (r.count) add_wire(out.vertices, seen.vertices, r, color, derived.line(), slope, half);
        };
        auto outline = [&](float half) {
            if (!sel) return;
            wire(clip(sel->opaque, src.opaque), WIRE_SELECTED, half);
            wire(clip(sel->translucent, src.translucent), WIRE_SELECTED, half);
            if (culled) wire(clip(sel->culled, src.culled), WIRE_SELECTED, half);
        };
        if (opt.mode == Shading::Wire) {
            wire(src.opaque, WIRE_OPAQUE, 0.6f);
            if (culled) wire(src.culled, WIRE_BACK, 0.6f);
            wire(src.translucent, WIRE_TRANS, 0.6f);
            outline(1.4f);
            v.opaque.count = uint32_t(out.vertices.size()) - v.opaque.first;
            v.translucent.first = uint32_t(out.vertices.size());
            out.views.push_back(v);
            continue;
        }
        // A list of the view as it is, the selected model's part of it in its own colour
        auto list = [&](Range all, Range Model::* part) {
            size_t at = append(out.vertices, seen.vertices, all);
            if (!sel) return;
            Range r = clip(sel->*part, all);
            for (size_t k = at + (r.first - all.first), end = std::min(out.vertices.size(), k + r.count); r.count && k < end; k++) {
                Vertex& x = out.vertices[k];
                x.color = (x.color & 0xFF000000u) | TINT_SELECTED;
                x.material = derived.tinted(x.material);
            }
        };
        list(src.opaque, &Model::opaque);
        if (culled) {
            // The ones the camera is in front of. The others stay in the
            // list, each shrunk to a point: nothing of them is drawn, and
            // a model's part of the list is where it was
            const size_t at = out.vertices.size();
            list(src.culled, &Model::culled);
            const GameEyes eyes(seen, i);
            for (size_t k = at; k + 2 < out.vertices.size(); k += 3) {
                Vertex* tri = &out.vertices[k];
                if (faces_camera(eyes.of(src.culled.first + uint32_t(k - at)), tri)) continue;
                memcpy(tri[1].pos, tri[0].pos, sizeof(tri[0].pos));
                memcpy(tri[2].pos, tri[0].pos, sizeof(tri[0].pos));
            }
        }
        outline(1.0f);
        v.opaque.count = uint32_t(out.vertices.size()) - v.opaque.first;
        v.translucent.first = uint32_t(out.vertices.size());
        list(src.translucent, &Model::translucent);
        v.translucent.count = uint32_t(out.vertices.size()) - v.translucent.first;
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
            auto test = [&](Range r, int which) {
                size_t end = std::min<size_t>(seen.vertices.size(), size_t(r.first) + r.count);
                for (size_t t = r.first; t + 2 < end; t += 3) {
                    const Vertex* tri = &seen.vertices[t];
                    if (which == 1 && (tri[0].color >> 24) < 16) continue;   // all but invisible (fades)
                    // (a culled face is there once the camera is in front of it; in wire frame, all are)
                    if (which == 2 && opt.mode != Shading::Wire && !faces_camera(eyes.of(uint32_t(t)), tri)) continue;
                    float d = ray_triangle(dir, tri[0].pos, tri[1].pos, tri[2].pos);
                    if (d <= 0 || (best.hit() && d >= best.distance)) continue;
                    best.view = int(k);
                    best.list = which;
                    best.vertex = uint32_t(t);
                    best.distance = d;
                    for (int c = 0; c < 3; c++) best.point[c] = dir[c] * d;
                }
            };
            test(v.opaque, 0);
            test(v.translucent, 1);
            if (opt.culled && v.follows()) test(v.culled, 2);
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
