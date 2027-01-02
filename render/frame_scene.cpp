#include "frame_scene.h"
#include "free_view.h"
#include "../frame/frame_instances.h"
#include "../frame/room.h"
#include "switches.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

uint64_t R3DScene::instance_at(size_t vertex) const {
    if (!instances || vertex / 3 >= mesh_order.size()) return 0;
    const auto source = mesh_order[vertex / 3];
    return source == nico::NO_INDEX ? 0 : instances->at_source(3 * source);
}

namespace nico {

namespace {

// The polygon flags a material stands for
constexpr struct {
    uint32_t material, r3d;
} FLAGS[] = {
    {Material::Textured, R3D_TEXTURED},  {Material::Cutout, R3D_ALPHA_TEST},  {Material::SeeThrough, R3D_TEX_ALPHA},
    {Material::MirrorU, R3D_MIRROR_U},   {Material::MirrorV, R3D_MIRROR_V},   {Material::SelfLit, R3D_LUMINOUS},
    {Material::OwnShade, R3D_FIXED_SHADE}, {Material::Shiny, R3D_SPECULAR},   {Material::SmoothU, R3D_SMOOTH_U},
    {Material::SmoothV, R3D_SMOOTH_V},   {Material::Negative, R3D_INVERT_RGB}, {Material::Bright, R3D_TRANSLATOR},
    {Material::Layered, R3D_LAYERED},
    {Material::InWorld, R3D_WORLD},      {Material::Bodywork, R3D_CAR},       {Material::Actor, R3D_ACTOR},
    {Material::NoShadow, R3D_NO_SHADOW}, {Material::Particle, R3D_DUST},   // (r3d.frag's dust(), or explosion() of a ParticleKind::Fire: R3DVertex::surface)
    {Material::CastsNoShadow, R3D_CASTS_NO_SHADOW}, {Material::Rain, R3D_GAME_RAIN},
};

uint32_t r3d_flags(const Material& m) {
    uint32_t r = uint32_t(m.shininess & 3) << R3D_SHININESS_SHIFT;
    for (const auto& f : FLAGS)
        if (m.flags & f.material) r |= f.r3d;
    if (const uint32_t much = m.appears()) r |= R3D_APPEARS | ((much * 63 + 7) / 15) << R3D_APPEARS_SHIFT;
    // A tool's mark is drawn self-lit and as coloured: not by the game's shade,
    // nor by how bright it draws its own self-lit polygons (R3D_MARK)
    if (m.flags & Material::Mark) r = (r | R3D_LUMINOUS | R3D_MARK) & ~uint32_t(R3D_FIXED_SHADE);
    return r;
}

// Whether a view drawn with the world's camera is part of the world, and
// casts the sun's shadows as the world does. Its game says so by the material
// of the first solid thing it draws (Material::InWorld, as Frame::vehicle
// reads Bodywork): Star Wars Trilogy draws its walkers, people
// and ships so, and they cast none in the engine, where its own program had
// their shadows. A view with none of the world's materials is left as it is,
// and so is a car's, which the shadow map and the rays know by itself, and
// the sea drawn anew.
// NICO_WITH_WORLD_SHADOWS=0: none of them casts, as before
bool cast_beside_world(const Frame& frame, const View& view) {
    static const bool on = !(nico::env("NICO_WITH_WORLD_SHADOWS") && atoi(nico::env("NICO_WITH_WORLD_SHADOWS")) == 0);
    if (!on || view.role != View::Role::WithWorld || frame.vehicle(view)) return false;
    if (!view.opaque.count || view.opaque.first >= frame.vertices.size()) return false;
    const uint32_t m = frame.vertices[view.opaque.first].material;
    return m < frame.materials.size() && frame.materials[m].is(Material::InWorld) && frame.materials[m].surface() != Material::Surface::Water;
}

}   // namespace

bool hud_bands(const Frame& frame, std::vector<R3DScene::HudBand>& out) {
    out.clear();
    const float wide = frame.screen_w, tall = frame.screen_h;
    if (frame.bands.empty() || frame.bands.size() > size_t(R3DScene::MAX_HUD_BANDS)) return false;
    const bool downs = frame.band_right_down.size() == frame.bands.size();
    for (size_t i = 0; i < frame.bands.size(); i++) {
        const Band& b = frame.bands[i];
        const float down = downs ? frame.band_right_down[i] : 0.0f;
        if (!(b.y0 >= 0 && b.y1 > b.y0 && b.y1 <= tall && b.left >= 0 && b.right >= b.left && b.right <= wide && std::fabs(down) <= tall)) {
            out.clear();
            return false;
        }
        out.push_back({b.y0, b.y1, b.left, b.right, down});
    }
    return true;
}

bool bands_to_splits(const Frame& frame, int splits[3], int rows[3]) {
    const float wide = frame.screen_w, tall = frame.screen_h;
    // The top band, the one under it that keeps its left end, and the bottom one
    const Band *top = nullptr, *under = nullptr, *bottom = nullptr;
    bool known = wide == float(SCREEN_W) && tall == float(SCREEN_H);
    // (the shader is told rows and columns two by two)
    auto row = [](float y) { return y >= 0 && y == float(int(y)) && int(y) % 2 == 0; };
    auto parts = [&](const Band& b) { return b.left > 0 || b.right < wide; };
    for (const Band& b : frame.bands) {
        if (b.left < 0 || b.right < b.left || b.right > wide || !row(b.y0) || !row(b.y1) || b.y1 <= b.y0 || b.y1 > tall) known = false;
        else if (b.y0 == 0 && parts(b)) top = &b;   // (a second one is none of the three below)
    }
    for (const Band& b : frame.bands) {
        if (!known || &b == top || !parts(b)) continue;
        if (top && !under && b.y0 == top->y1 && b.right == wide && int(b.left) == int(top->left)) under = &b;
        else if (!bottom && b.y0 > 0 && b.y1 == tall && b.left == b.right) bottom = &b;
        else known = false;
    }
    known = known && (top || bottom) && !(under && bottom && bottom->y0 < under->y1);
    // (a right end that goes lower is not one of the three's)
    for (float down : frame.band_right_down) known = known && down == 0;
    for (int k = 0; k < 3; k++) splits[k] = 0;
    rows[0] = rows[1] = 0, rows[2] = int(tall);
    if (!known) return false;
    if (top) {
        splits[0] = int(top->left);
        splits[1] = top->right < wide ? int(top->right) : 0;
        rows[0] = rows[1] = int(top->y1);
    }
    if (under) rows[1] = int(under->y1);
    if (bottom) splits[2] = int(bottom->left), rows[2] = int(bottom->y0);
    return true;
}

namespace {

// The ranges to_show would append, in exactly that order. At the original
// eye every culled triangle in the visible list collapses to its first
// corner. Its separate copy for shadows must keep all three positions.
struct PlayLists {
    struct Part {
        Range source;
        bool collapse;
    };
    struct Lists {
        Range opaque, translucent, culled;
    };
    std::vector<Part> parts;
    std::vector<Lists> views;
    size_t count = 0;

    bool append(Range r, size_t size, bool collapse = false) {
        if (!r.count) return true;
        if (r.first % 3 || r.count % 3 || r.first > size || r.count > size - r.first ||
            r.count > UINT32_MAX - count)
            return false;
        parts.push_back({r, collapse});
        count += r.count;
        return true;
    }

    bool prepare(const Frame& f, const Options& opt) {
        if (f.vertices.size() % 3 || opt.mode != Shading::Normal || !opt.culled ||
            !opt.overlays || !opt.behind || !opt.world_backs || opt.solo >= 0 || opt.selected >= 0)
            return false;
        for (const Model& m : f.models)
            if (m.hidden || m.moved[0] != 0 || m.moved[1] != 0 || m.moved[2] != 0) return false;
        const size_t size = f.vertices.size();
        views.reserve(f.views.size());
        parts.reserve(4 * f.views.size());
        for (const View& v : f.views) {
            if (v.game_eye[0] != 0 || v.game_eye[1] != 0 || v.game_eye[2] != 0) return false;
            // The first opaque material identifies a vehicle and whether a
            // neighbouring view casts shadows. Don't change that decision.
            if (!v.opaque.count && v.follows() && v.culled.count) return false;
            Lists& dst = views.emplace_back();
            dst.opaque.first = uint32_t(count);
            if (!append(v.opaque, size) || (v.follows() && !append(v.culled, size, true))) return false;
            dst.opaque.count = uint32_t(count) - dst.opaque.first;
            dst.translucent = {uint32_t(count), v.translucent.count};
            if (!append(v.translucent, size)) return false;
            if (f.vehicle(v) || v.role == View::Role::World) {
                dst.culled = {uint32_t(count), v.culled.count};
                if (!append(v.culled, size)) return false;
            }
        }
        return true;
    }
};

void convert(const Frame& frame, R3DScene& out, bool drawn_shadows, bool some_without_sun, const PlayLists* play) {
    out.frame = frame.number;
    out.polygons = frame.polygons;
    out.moving = 0;
    out.backs.clear();
    out.dark_far = frame.dark_far;
    memcpy(out.star_axes, frame.starfield_axes, sizeof(out.star_axes));
    out.open_sky = frame.open_sky.on;
    memcpy(out.open_sky_colours, frame.open_sky.top, 12), memcpy(out.open_sky_colours + 3, frame.open_sky.horizon, 12);
    memcpy(out.open_sky_colours + 6, frame.open_sky.haze, 12);
    out.glows.clear();
    for (const Frame::Glow& g : frame.glows) {
        if (out.glows.size() >= size_t(R3DScene::MAX_GLOWS)) break;
        R3DScene::Glow& to = out.glows.emplace_back();
        memcpy(to.a, g.a, sizeof(to.a)), memcpy(to.b, g.b, sizeof(to.b)), memcpy(to.color, g.color, sizeof(to.color));
        to.radius = g.radius, to.strength = g.strength;
    }

    // A game whose people and ships cast their own shadows, beside the world:
    // the patches it draws for them go only where the sun's shadows are in the
    // picture, which the renderer knows (indoors it has none, and the patch
    // is all there is). Nor in the places without daylight of a game that says so
    bool beside = some_without_sun;
    for (const View& view : frame.views) beside = beside || cast_beside_world(frame, view);

    std::vector<uint32_t> flags(frame.materials.size());
    for (size_t i = 0; i < flags.size(); i++) flags[i] = r3d_flags(frame.materials[i]);
    static const Material none;
    auto put = [&](const Vertex& v, const Vertex& position, R3DVertex& x) {
        const bool known = v.material < frame.materials.size();
        const Material& m = known ? frame.materials[v.material] : none;
        memcpy(x.pos, position.pos, sizeof(x.pos));
        memcpy(x.nrm, v.normal, sizeof(x.nrm));
        memcpy(x.uv, v.uv, sizeof(x.uv));
        x.color = v.color;
        // (a patch that is not wanted: there, and nothing of it to see)
        const bool patch = known && m.is(Material::DrawnShadow);
        if (!drawn_shadows && patch && !beside) x.color &= 0x00FFFFFFu;
        x.tex = m.texture;
        x.flags = known ? flags[v.material] : 0;
        x.shade = v.shade;
        x.fog = m.fog;
        x.spec = m.specular;
        x.replace = m.replacement;
        for (int k = 0; k < 3; k++) x.prev[k] = position.pos[k] - position.moved[k];
        x.surface = patch && beside ? uint32_t(R3D_SURFACE_DRAWN_SHADOW) : uint32_t(m.surface());   // (a particle's kind, in the same bits)
    };
    out.mesh = frame.vertices.size() % 3 == 0 ? frame.mesh : nullptr;
    out.instances = frame.vertices.size() % 3 == 0 ? frame.instances : nullptr;
    const bool keep_order = out.mesh || out.instances;
    out.mesh_order.clear();
    const size_t count = play ? play->count : frame.vertices.size();
    if (keep_order) out.mesh_order.reserve(count / 3 + count / 9);
    make_room(out.vertices, count);
    make_room(out.backs, count / 4, 3u << 16);   // (about what a game's own have)
    out.vertices.resize(count);
    auto source = [&](const Vertex* v) {
        const uint32_t src = v->source;
        out.mesh_order.push_back(src % 3 == 0 && v[1].source == src + 1 && v[2].source == src + 2 ? src / 3 : ~0u);
    };
    auto emit = [&](const Vertex& v, const Vertex& position, R3DVertex& x) {
        put(v, position, x);
        const float* m = position.moved;
        out.moving += m[0] != 0 || m[1] != 0 || m[2] != 0;
    };
    if (play) {
        size_t dst = 0;
        for (const auto& part : play->parts) {
            const auto r = part.source;
            for (size_t i = r.first; i < size_t(r.first) + r.count; i += 3) {
                const auto* v = &frame.vertices[i];
                if (keep_order) source(v);
                for (int k = 0; k < 3; ++k)
                    emit(v[k], v[part.collapse ? 0 : k], out.vertices[dst++]);
            }
        }
    } else {
        for (size_t i = 0; i < count; i++) {
            const auto& v = frame.vertices[i];
            emit(v, v, out.vertices[i]);
            if (keep_order && i % 3 == 0) source(&v);
        }
    }

    int splits[3], rows[3];
    // (the three bands the composition is told, or else the bands as they are)
    const bool packed = bands_to_splits(frame, splits, rows);
    if (packed) out.hud_bands.clear();
    else hud_bands(frame, out.hud_bands);
    const bool sides = packed || !out.hud_bands.empty();
    out.viewports.resize(frame.views.size());
    for (size_t i = 0; i < frame.views.size(); i++) {
        const View& view = frame.views[i];
        R3DViewport& v = out.viewports[i];
        v = R3DViewport{};
        v.priority = view.layer;
        v.x = view.x, v.y = view.y, v.w = view.w, v.h = view.h;
        v.side = sides ? frame.side_of(view) : 0;
        // (the rest of the projection is the same for every view: the eye at
        // the origin, a near plane a millimetre away, no far one)
        memset(v.proj, 0, sizeof(v.proj));
        v.proj[0] = view.lens[0], v.proj[5] = view.lens[1], v.proj[8] = view.lens[2], v.proj[9] = view.lens[3];
        v.proj[11] = -1;
        v.proj[14] = 1e-3f;
        memcpy(v.sun, view.light, sizeof(v.sun));
        memcpy(v.sun_given, view.light, sizeof(v.sun_given));
        v.sun_intensity = view.light_strength;
        v.ambient = view.ambient;
        memcpy(v.fog_color, view.fog.color, sizeof(v.fog_color));
        v.fog_density = view.fog.density;
        v.fog_start = view.fog.start;
        v.fog_ambient = view.fog.ambient;
        v.scroll_fog = view.fog.behind;
        v.scroll_attenuation = view.fog.behind_fade;
        v.fog_attenuation = view.lamp.fog_strength;
        memcpy(v.spot_fog_color, view.lamp.fog_color, sizeof(v.spot_fog_color));
        memcpy(v.spot_color, view.lamp.color, sizeof(v.spot_color));
        memcpy(v.spot_center, view.lamp.centre, sizeof(v.spot_center));
        memcpy(v.spot_radius, view.lamp.radius, sizeof(v.spot_radius));
        v.spot_start = view.lamp.start;
        v.spot_extent = view.lamp.extent;
        // (a range that goes past the vertices there are is cut: the renderer draws what it is told)
        auto range = [&](Range r, uint32_t& first, uint32_t& count) {
            size_t n = out.vertices.size();
            first = uint32_t(std::min<size_t>(r.first, n));
            count = uint32_t(std::min<size_t>(r.count, n - first));
        };
        range(play ? play->views[i].opaque : view.opaque, v.opaque_first, v.opaque_count);
        range(play ? play->views[i].translucent : view.translucent, v.trans_first, v.trans_count);
        v.world = view.role == View::Role::World;
        v.with_world = view.role == View::Role::WithWorld;
        v.casts = v.world || cast_beside_world(frame, view);
        // The far side of a body drawn in a view of its own, which the
        // renderer's rays want whole (r3d_raytrace.cpp: the sun came out
        // through the sides the game left out, into the body's own shadow),
        // and of what casts the world's shadows (the rays' and the shadow map's)
        if (frame.vehicle(view) || v.casts) {
            uint32_t first, count;
            range(play ? play->views[i].culled : view.culled, first, count);
            v.back_first = uint32_t(out.backs.size());
            v.back_count = count - count % 3;
            out.backs.resize(out.backs.size() + v.back_count);
            if ((out.mesh || out.instances) && v.back_count) {
                // The extra shadow copy is contiguous even when the viewer
                // has changed the order of the main triangles.
                if (first % 3) { out.mesh.reset(); out.instances.reset(); }
                else for (uint32_t k = 0; k < v.back_count; k += 3)
                    out.mesh_order.push_back(out.mesh_order[(first+k)/3]);
            }
            if ((play || out.mesh) && v.back_count) {
                // A play range addresses the reordered output, not the input.
                // Only a resident packet can refer to its source on the GPU.
                if (out.mesh) v.back_source = first;
                std::copy_n(out.vertices.data() + first, v.back_count, out.backs.data() + v.back_first);
            } else {
                for (uint32_t k = 0; k < v.back_count; k++)
                    put(frame.vertices[first + k], frame.vertices[first + k], out.backs[v.back_first + k]);
            }
        }
        memcpy(v.world_axes, view.world_axes, sizeof(v.world_axes));
        memcpy(v.camera, view.eye, sizeof(v.camera));
        v.ground = view.ground;
        v.scenery_far = view.reach;
        v.space = v.world && frame.in_space;
        v.clear_air = v.world && frame.clear_air;
        v.water = v.with_world && v.opaque_count && out.vertices[v.opaque_first].surface == R3D_SURFACE_WATER && !(out.vertices[v.opaque_first].flags & R3D_DUST);
        v.stars = frame.starfield == i + 1;
    }
}
}   // namespace

void frame_to_scene(const Frame& frame, R3DScene& out, bool drawn_shadows, bool some_without_sun) {
    convert(frame, out, drawn_shadows, some_without_sun, nullptr);
}

bool play_to_scene(const Frame& base, const Options& options, R3DScene& out, bool drawn_shadows, bool some_without_sun) {
    PlayLists play;
    if (!play.prepare(base, options)) return false;
    convert(base, out, drawn_shadows, some_without_sun, &play);
    return true;
}

bool same_play_geometry(const R3DScene& a, const R3DScene& b) {
    auto same = [](const auto& x, const auto& y) {
        return x.size() == y.size() && (x.empty() || !memcmp(x.data(), y.data(), x.size() * sizeof(R3DVertex)));
    };
    if (a.frame != b.frame || a.polygons != b.polygons || a.moving != b.moving || a.mesh != b.mesh ||
        a.instances != b.instances || a.mesh_order != b.mesh_order || a.viewports.size() != b.viewports.size() ||
        !same(a.vertices, b.vertices) || !same(a.backs, b.backs)) return false;
    for (size_t i = 0; i < a.viewports.size(); ++i) {
        const auto& x = a.viewports[i];
        const auto& y = b.viewports[i];
        if (x.opaque_first != y.opaque_first || x.opaque_count != y.opaque_count ||
            x.trans_first != y.trans_first || x.trans_count != y.trans_count ||
            x.back_first != y.back_first || x.back_count != y.back_count || x.back_source != y.back_source ||
            x.casts != y.casts || x.world != y.world || x.with_world != y.with_world) return false;
    }
    return true;
}


bool stand_sun(R3DScene& scene, const Look& look, bool on) {
    const float* held = look.sun_held;
    const float size = std::sqrt(held[0] * held[0] + held[1] * held[1] + held[2] * held[2]);
    const float round = look.sun_round * 0.01745329f, height = look.sun_height * 0.01745329f;
    const float sun[3] = {std::cos(height) * std::cos(round), std::sin(height), std::cos(height) * std::sin(round)};
    auto stood = [&](const R3DViewport& v, float* to) {
        memcpy(to, v.sun_given, 3 * sizeof(float));
        const float given = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
        const float along = to[0] * held[0] + to[1] * held[1] + to[2] * held[2];
        // (within half a degree or so: the game's numbers are not exact)
        if (on && size > 0 && given > 0 && along > 0.9999f * size * given)
            for (int k = 0; k < 3; k++) to[k] = v.world_axes[k] * sun[0] + v.world_axes[3 + k] * sun[1] + v.world_axes[6 + k] * sun[2];
    };
    const R3DViewport* world = nullptr;
    for (const R3DViewport& v : scene.viewports)
        if (v.world) world = &v;
    bool moved = false;
    for (R3DViewport& v : scene.viewports) {
        if (!v.world && !v.with_world) continue;
        // What stands in the world in a view of its own (its people) is under
        // the world's sun: a game lights it from the camera too, and its
        // shadows would turn over it with the camera
        float to[3];
        stood(on && size > 0 && v.casts && world ? *world : v, to);
        moved = moved || memcmp(v.sun, to, sizeof(to)) != 0;
        memcpy(v.sun, to, sizeof(to));
    }
    return moved;
}

void fit_behind(const Picture* p, uint32_t empty, std::vector<uint32_t>& out) {
    out.assign(size_t(BACK_W) * SCREEN_H, empty);
    if (!p || p->h != uint32_t(SCREEN_H) || p->w == 0 || p->pixels.size() < size_t(p->w) * p->h) return;
    const int w = int(p->w), margin = (w - SCREEN_W) / 2;   // (the screen is in the picture's middle)
    const int ROUND = 512;
    std::vector<int> from(BACK_W);
    for (int x = 0; x < BACK_W; x++) {
        int c = x - BACK_MARGIN + margin;
        while (c < 0 && c + ROUND < w) c += ROUND;
        while (c >= w && c - ROUND >= 0) c -= ROUND;
        from[x] = std::clamp(c, 0, w - 1);   // (a picture under 512 wide: its edge goes on)
    }
    for (int y = 0; y < SCREEN_H; y++) {
        const uint32_t* row = &p->pixels[size_t(y) * p->w];
        uint32_t* dst = &out[size_t(y) * BACK_W];
        for (int x = 0; x < BACK_W; x++) dst[x] = row[from[x]];
    }
}

void fit_skies(const Skies* skies, const std::function<bool(int)>& has_picture, std::vector<uint32_t>& out) {
    out.assign(size_t(SKY_COORDS_W) * SKY_COORDS_H, 0u);
    if (!skies || skies->skies.empty() || skies->skies.size() > size_t(SKY_SLOTS) || skies->h != uint32_t(SCREEN_H) || skies->w == 0 ||
        skies->at.size() < size_t(skies->w) * skies->h)
        return;
    // A texel (BGRA): A set where a sky shows; R and G the low bits of x and
    // y in its picture, B their ninth bits (x: 1, y: 2), which sky (<< 2),
    // which fade (32), the upper one (64), and 128: drawn anew (without it:
    // its picture as it is, DrawnSky::picture, only once the card has it)
    bool shown[SKY_SLOTS] = {};
    for (size_t k = 0; k < skies->skies.size(); k++) {
        const DrawnSky& sky = skies->skies[k];
        shown[k] = !sky.picture || (sky.image && has_picture && has_picture(int(k)));
    }
    // (the screen is in the middle, and past the sides of a narrower one it
    // goes on 512 pixels away, as the picture behind does: fit_behind)
    const int w = int(skies->w), margin = (w - SCREEN_W) / 2;
    const int count = int(skies->skies.size()), ROUND = 512;
    for (int y = 0; y < SCREEN_H; y++)
        for (int x = 0; x < BACK_W; x++) {
            int c = x - BACK_MARGIN + margin;
            while (c < 0 && c + ROUND < w) c += ROUND;
            while (c >= w && c - ROUND >= 0) c -= ROUND;
            if (c < 0 || c >= w) continue;
            const uint32_t p = skies->at[size_t(y) * skies->w + size_t(c)];
            const int k = Skies::sky_of(p);
            if (k < 0 || k >= count || !shown[k]) continue;
            const uint32_t px = Skies::x_of(p), py = Skies::y_of(p);
            out[size_t(y) * BACK_W + size_t(x)] = 0xFF000000u | (px & 0xFF) << 16 | (py & 0xFF) << 8 |
                                                  (skies->skies[size_t(k)].picture ? 0u : 0x80u) |
                                                  (skies->skies[size_t(k)].upper ? 0x40u : 0u) | Skies::pair_of(p) << 5 | uint32_t(k) << 2 |
                                                  (py >> 8) << 1 | px >> 8;
        }
    // The row after: each fade, half of it from 128; then from the eighth
    // texel 64 for each sky: the clear sky's colour and the lit clouds' of
    // its 32 bands (the first's A: its own picture is in its slot)
    uint32_t* extra = &out[size_t(SCREEN_H) * SKY_COORDS_W];
    for (int pair = 0; pair < 2; pair++) {
        extra[pair] = 0xFF000000u;
        for (int k = 0; k < 3; k++)
            extra[pair] |= uint32_t(std::clamp(int(std::lround(skies->fade[pair][k] * 127.5f)) + 128, 0, 255)) << (16 - 8 * k);
    }
    for (int k = 0; k < count; k++) {
        const DrawnSky& sky = skies->skies[size_t(k)];
        if (sky.picture) continue;   // (no colours: nothing of it is drawn anew)
        uint32_t* bands = extra + 8 + size_t(k) * 2 * DrawnSky::BANDS;
        const uint32_t has = has_picture && sky.image && has_picture(k) ? 0xFF000000u : 0u;
        for (int b = 0; b < DrawnSky::BANDS; b++) bands[b * 2] = (sky.clear[b] & 0xFFFFFFu) | has, bands[b * 2 + 1] = sky.lit[b] | 0xFF000000u;
    }
}

void fit_over(const Picture* p, std::vector<uint32_t>& out) {
    out.assign(size_t(SCREEN_W) * SCREEN_H, 0u);
    if (!p || p->h != uint32_t(SCREEN_H) || p->w < uint32_t(SCREEN_W) || p->pixels.size() < size_t(p->w) * p->h) return;
    const size_t margin = (p->w - SCREEN_W) / 2;
    for (int y = 0; y < SCREEN_H; y++)
        memcpy(&out[size_t(y) * SCREEN_W], &p->pixels[size_t(y) * p->w + margin], size_t(SCREEN_W) * 4);
}

void ScreenSlots::place(const std::vector<uint32_t>& images, std::vector<std::pair<uint32_t, uint32_t>>& fresh) {
    fresh.clear();
    now_++;
    // (first the ones that have a slot: none of them is taken for another of this frame)
    for (uint32_t image : images)
        if (const uint32_t slot = slot_of(image)) used_[slot] = now_;
    for (uint32_t image : images) {
        if (!image || slot_of(image)) continue;
        uint32_t pick = 0;
        for (uint32_t slot = 1; slot < owner_.size(); slot++) {
            if (used_[slot] == now_) continue;
            // (a free slot was never used, or not since its picture was forgotten: the first of them)
            if (!pick || used_[slot] < used_[pick]) pick = slot;
        }
        if (!pick) break;   // (every slot is this frame's)
        owner_[pick] = image;
        used_[pick] = now_;
        fresh.emplace_back(image, pick);
    }
}

uint32_t ScreenSlots::slot_of(uint32_t image) const {
    if (!image) return 0;
    for (uint32_t slot = 1; slot < owner_.size(); slot++)
        if (owner_[slot] == image) return slot;
    return 0;
}

void ScreenSlots::forget(uint32_t image) {
    if (const uint32_t slot = slot_of(image)) owner_[slot] = 0, used_[slot] = 0;
}

void sharp_to_cells(const Frame& frame, const std::function<uint32_t(uint32_t)>& slot_of, std::vector<uint32_t>& cells) {
    constexpr int SIDE = Letter::SIDE;
    static_assert(SIDE * TEXT_CELLS_X == SCREEN_W && SIDE * TEXT_CELLS_Y == SCREEN_H, "the shader's cells are the letters'");
    cells.assign(size_t(TEXT_ROW_TEXELS) * TEXT_ROWS, 0u);
    if (frame.screen_w != float(SCREEN_W) || frame.screen_h != float(SCREEN_H)) return;
    auto cell = [&](int cx, int cy) { return &cells[(size_t(cy) * TEXT_CELLS_X + size_t(cx)) * TEXT_CELL_TEXELS]; };
    // The row after the cells: how many pictures, then for each its
    // rectangle in cells and its slot, with whether it is behind the views
    // and whether only some cells have it: those name its slot themselves
    uint32_t* list = &cells[size_t(TEXT_CELLS_Y) * TEXT_ROW_TEXELS];
    uint32_t listed = 0;
    for (const Placed& p : frame.placed) {
        if (1 + 2 * (listed + 1) >= uint32_t(TEXT_ROW_TEXELS)) break;
        const uint32_t slot = slot_of(p.image);
        const int x0 = int(p.x) / SIDE, y0 = int(p.y) / SIDE, x1 = int(p.x + p.w) / SIDE, y1 = int(p.y + p.h) / SIDE;
        const bool on_grid = p.x == float(x0 * SIDE) && p.y == float(y0 * SIDE) && p.w == float((x1 - x0) * SIDE) &&
                             p.h == float((y1 - y0) * SIDE);
        if (!slot || slot > 255 || !on_grid || x0 < 0 || y0 < 0 || x1 <= x0 || y1 <= y0 || x1 > TEXT_CELLS_X || y1 > TEXT_CELLS_Y) continue;
        const bool some = !p.only.empty();
        if (some && (p.behind || p.only.size() != size_t(x1 - x0) * size_t(y1 - y0))) continue;
        // (a cell of a bar graph caught between its states: some of its 2x2-pixel blocks
        // in G and B; or, with a segment map, the map's slot and the last lit segment)
        const uint32_t map = p.segments ? slot_of(p.segments) : 0;
        for (size_t i = 0; i < p.only.size(); i++) {
            if (!p.only[i]) continue;
            uint32_t* c = cell(x0 + int(i % size_t(x1 - x0)), y0 + int(i / size_t(x1 - x0)));
            c[1] = 0xFF000000u | slot << 16 | (i < p.blocks.size() ? p.blocks[i] : 0u);
            if (map && map <= 255 && i < p.numbered.size() && p.numbered[i]) c[2] = 0xFF000000u | map << 16 | p.lit_to;
        }
        list[1 + 2 * listed] = uint32_t(y1) << 24 | uint32_t(x0) << 16 | uint32_t(y0) << 8 | uint32_t(x1);
        list[2 + 2 * listed] = slot << 16 | uint32_t(p.behind) << 8 | uint32_t(some);
        listed++;
    }
    list[0] = listed << 16;
    // A letter's cell: its drawing's number (low byte in R, high in G, A
    // set), then its colours
    for (const Letter& l : frame.letters) {
        if (l.x % SIDE || l.y % SIDE || l.x >= SCREEN_W || l.y >= SCREEN_H) continue;
        uint32_t* c = cell(l.x / SIDE, l.y / SIDE);
        if (c[0]) continue;
        c[0] = 0xFF000000u | uint32_t(l.glyph & 0xFF) << 16 | uint32_t(l.glyph >> 8) << 8;
        c[1] = l.top, c[2] = l.bottom, c[3] = l.edge;
    }
}

}   // namespace nico
