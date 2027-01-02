#include "real3d_frame.h"

#include "blasts.h"
#include "free_view.h"
#include "ground_snap.h"
#include "model_shadows.h"
#include "room.h"
#include "sky_model.h"
#include "steady_casters.h"
#include "water.h"

#include <algorithm>
#include <cstring>
#include <future>
#include <memory>
#include <unordered_map>

#include "tilegen.h"   // SCREEN_W, SCREEN_H

// The hooks a game's game_scene.h may leave out (side_rows, open_sky, model_shadow,
// ground_snap, steady_casters, blasts, water, clear_air, sky_model, lower_once) are looked for
// below as game::name(...). A qualified name is looked up where the template
// is written, so clang refuses one the namespace does not declare at all:
// this stand-in, which nothing can call, makes the name exist and lets the
// game's own overload, or none, decide.
namespace game {
struct AdapterNoHook {};
float side_rows(AdapterNoHook);
void open_sky(AdapterNoHook, AdapterNoHook);
bool model_shadow(AdapterNoHook);
float ground_snap(AdapterNoHook);
nico::CasterRule steady_casters(AdapterNoHook);
nico::BlastRule blasts(AdapterNoHook);
nico::WaterRule water(AdapterNoHook);
bool clear_air(AdapterNoHook);
uint32_t sky_model(AdapterNoHook);
bool lower_once(AdapterNoHook, AdapterNoHook);
}   // namespace game

namespace {

using nico::Material;

// The polygon flags a material stands for (those every game of the board has)
constexpr struct {
    uint32_t r3d, material;
} FLAGS[] = {
    {R3D_TEXTURED, Material::Textured},    {R3D_ALPHA_TEST, Material::Cutout}, {R3D_TEX_ALPHA, Material::SeeThrough},
    {R3D_MIRROR_U, Material::MirrorU},     {R3D_MIRROR_V, Material::MirrorV},  {R3D_LUMINOUS, Material::SelfLit},
    {R3D_FIXED_SHADE, Material::OwnShade}, {R3D_SPECULAR, Material::Shiny},    {R3D_SMOOTH_U, Material::SmoothU},
    {R3D_SMOOTH_V, Material::SmoothV},     {R3D_INVERT_RGB, Material::Negative}, {R3D_TRANSLATOR, Material::Bright},
    {R3D_WORLD, Material::InWorld},        {R3D_ACTOR, Material::Actor},
};

// What the game marks of a vertex: by its flags alone, or, for a game whose
// game_scene.h reads the whole vertex (its texture too), by the vertex
template <class X>
auto traits_of(const X& x, int) -> decltype(uint32_t(game::traits(x))) {
    return game::traits(x);
}
template <class X>
uint32_t traits_of(const X& x, long) {
    return game::traits(x.flags);
}

// How much scenery that has just come into the distance is still dissolved
// into what is behind it, for a builder that says so (the kit's, by
// model3/scene/adapter_scene.h: other builders have the bits for their own)
template <class X>
auto appears_of(const X& x, int) -> decltype(float(fade_in_of(x))) {
    return fade_in_of(x);
}
template <class X>
float appears_of(const X&, long) {
    return 0.0f;
}

uint32_t face_flags(uint32_t flags) {
    uint32_t result = 0;
    for (const auto& f : FLAGS)
        if (flags & f.r3d) result |= f.material;
    return result;
}

Material material_of(const R3DVertex& x, uint32_t flags) {
    Material m;
    m.flags |= flags;
    m.flags |= traits_of(x, 0);
    if (game::drawn_shadow(x)) m.flags |= Material::DrawnShadow;
    if (game::rain(x)) m.flags |= Material::Rain;
    m.flags |= Material::appearing(appears_of(x, 0));
    m.texture = x.tex;
    m.replacement = replacement(x);
    m.fog = x.fog;
    m.specular = x.spec;
    m.shininess = uint8_t((x.flags >> R3D_SHININESS_SHIFT) & 3);
    return m;
}

// The distance where a viewport's scenery has faded into the dark ahead, for
// a builder whose viewport says it (depth_fade); 0 for one that does not
template <class V>
auto dark_far_of(const V& v, int) -> decltype(float(v.depth_fade)) {
    return v.depth_fade;
}
template <class V>
float dark_far_of(const V&, long) {
    return 0.0f;
}
// Whether a viewport's world is in space, and whether it is the game's star
// field, for a builder whose viewports say it (space, stars)
template <class V>
auto in_space(const V& v, int) -> decltype(bool(v.space)) {
    return v.space;
}
template <class V>
bool in_space(const V&, long) {
    return false;
}
template <class V>
auto starfield(const V& v, int) -> decltype(bool(v.stars)) {
    return v.stars;
}
template <class V>
bool starfield(const V&, long) {
    return false;
}
// The star field's axes in view space, for a builder whose scene says them
template <class S>
auto starfield_axes(const S& s, float* out, int) -> decltype(void(s.star_axes[8])) {
    for (int k = 0; k < 9; k++) out[k] = s.star_axes[k];
}
template <class S>
void starfield_axes(const S&, float*, long) {}
// The sky drawn in the place of a sky dome the game left out, for a game whose
// game_scene.h says it (open_sky); none for one that does not
template <class S>
auto open_sky_of(const S& s, nico::Frame::OpenSky& out, int) -> decltype(game::open_sky(s, out)) {
    out = nico::Frame::OpenSky{};
    return game::open_sky(s, out);
}
template <class S>
void open_sky_of(const S&, nico::Frame::OpenSky& out, long) {
    out = nico::Frame::OpenSky{};
}

// How many rows lower a vertex that goes out to a side goes too, for a game
// whose game_scene.h says it (side_rows); 0 for one that does not
template <class X>
auto side_rows_of(const X& x, int) -> decltype(float(game::side_rows(x))) {
    return game::side_rows(x);
}
template <class X>
float side_rows_of(const X&, long) {
    return 0;
}

// The lights of what glows, for a builder whose scene has them (glows: ends,
// colour, radius, strength), the nearest first as it gives them
template <class S>
auto glows_of(const S& s, std::vector<nico::Frame::Glow>& out, int) -> decltype(void(s.glows[0].strength)) {
    out.clear();
    for (const auto& from : s.glows) {
        if (out.size() >= nico::Frame::MAX_GLOWS) break;
        nico::Frame::Glow g;
        for (int k = 0; k < 3; k++) g.a[k] = from.a[k], g.b[k] = from.b[k], g.color[k] = from.color[k];
        g.radius = from.radius, g.strength = from.strength;
        out.push_back(g);
    }
}
template <class S>
void glows_of(const S&, std::vector<nico::Frame::Glow>& out, long) {
    out.clear();
}

// The frame's materials while its vertices are read: one for each kind of
// surface that is met
class Materials {
public:
    explicit Materials(std::vector<Material>& list) : list_(list) {}
    uint32_t of(const R3DVertex& x) {
        // Only the flag translation is shared. Even within one face the
        // game can mark corners differently. Zero flags map to zero.
        if (x.flags != flags_) {
            flags_ = x.flags;
            mapped_ = face_flags(flags_);
        }
        return of(material_of(x, mapped_));
    }
    uint32_t of(const Material& m) {
        // (a polygon's vertices come one after the other: mostly the one before)
        if (last_ != nico::NO_INDEX && list_[last_] == m) return last_;
        std::vector<uint32_t>& same_hash = index_[hash(m)];
        for (uint32_t i : same_hash)
            if (list_[i] == m) return last_ = i;
        same_hash.push_back(uint32_t(list_.size()));
        list_.push_back(m);
        return last_ = same_hash.back();
    }

private:
    static uint64_t hash(const Material& m) {
        uint32_t words[5] = {m.flags, m.texture, m.replacement, 0, 0};
        memcpy(&words[3], &m.fog, 4);
        memcpy(&words[4], &m.specular, 4);
        uint64_t h = 0xcbf29ce484222325ull + m.shininess;
        for (uint32_t w : words) h = (h ^ w) * 0x100000001b3ull;
        return h;
    }
    std::vector<Material>& list_;
    std::unordered_map<uint64_t, std::vector<uint32_t>> index_;
    uint32_t last_ = nico::NO_INDEX;
    uint32_t flags_ = 0, mapped_ = 0;
};

// The scene's vertices as the frame's: the drawn ones, then the hidden ones.
// A heavy scene's are made in parts beside each other, each with a list of
// materials of its own; those go into the frame's in the order of the parts,
// which is the one they would have come in
void take_vertices(const std::vector<R3DVertex>& drawn, const std::vector<R3DVertex>& hidden, nico::Frame& out, Materials& materials) {
    const size_t total = drawn.size() + hidden.size();
    auto take = [&](size_t from, size_t to, Materials& of) {
        for (size_t i = from; i < to; i++) {
            const R3DVertex& x = i < drawn.size() ? drawn[i] : hidden[i - drawn.size()];
            nico::Vertex& v = out.vertices[i];
            memcpy(v.pos, x.pos, sizeof(v.pos));
            for (int k = 0; k < 3; k++) v.moved[k] = x.pos[k] - x.prev[k];
            memcpy(v.normal, x.nrm, sizeof(v.normal));
            memcpy(v.uv, x.uv, sizeof(v.uv));
            v.color = x.color;
            v.shade = x.shade;
            v.material = of.of(x);
            v.source = uint32_t(i);
        }
    };
    constexpr size_t PARTS = 3, ENOUGH = 60000;   // (fewer are made sooner than a thread starts)
    if (total < ENOUGH) return take(0, total, materials);
    struct Part {
        std::vector<Material> list;
        std::future<void> made;
        size_t from, to;
    };
    Part others[PARTS - 1];
    const size_t each = total / PARTS;
    for (size_t k = 0; k + 1 < PARTS; k++) {
        Part& p = others[k];
        p.from = (k + 1) * each, p.to = k + 2 == PARTS ? total : p.from + each;
        p.made = std::async(std::launch::async, [&take, &p] {
            Materials own(p.list);
            take(p.from, p.to, own);
        });
    }
    take(0, each, materials);
    std::vector<uint32_t> index;
    for (Part& p : others) {
        p.made.get();
        index.clear();
        bool same = true;
        for (const Material& m : p.list) index.push_back(materials.of(m)), same = same && index.back() == index.size() - 1;
        if (!same)
            for (size_t i = p.from; i < p.to; i++) out.vertices[i].material = index[out.vertices[i].material];
    }
}

// The shadows a game draws as a part of its models (model_shadows.h), for one
// whose game_scene.h says which polygons could be one (model_shadow): the
// same material, marked as the ones drawn_shadow knows by themselves
template <class S>
auto mark_model_shadows(const S& scene, const std::vector<std::vector<R3DInstance>>& instances, Materials& materials, nico::Frame& out, int)
    -> decltype(void(bool(game::model_shadow(scene.vertices[0])))) {
    const R3DViewport* world = nullptr;
    for (const R3DViewport& v : scene.viewports)
        if (v.world) world = &v;
    if (!world) return;
    for (const R3DViewport& v : scene.viewports) {
        if (v.priority != world->priority || v.build_index >= instances.size()) continue;
        for (const R3DInstance& in : instances[v.build_index]) {
            const uint32_t end = std::min(in.opaque[1], v.opaque_count), first = std::min(in.opaque[0], end);
            const uint32_t at = v.opaque_first + first;
            model_shadows::find(
                scene.vertices.data() + at, end - first, world->world_axes + 3, [](const auto& x) { return game::model_shadow(x); },
                [&](size_t i) {
                    Material m = out.materials[out.vertices[at + i].material];
                    if (m.is(Material::DrawnShadow)) return;
                    m.flags |= Material::DrawnShadow;
                    out.vertices[at + i].material = materials.of(m);
                });
        }
    }
}
template <class S>
void mark_model_shadows(const S&, const std::vector<std::vector<R3DInstance>>&, Materials&, nico::Frame&, long) {}

// What walks and drives set down on the ground (ground_snap.h), for a game
// whose game_scene.h says how many of its units a metre is while it wants it
// so (ground_snap; 0: left where the game puts it)
template <class S>
auto ground_snap_of(const S& scene, int) -> decltype(float(game::ground_snap(scene))) {
    return game::ground_snap(scene);
}
template <class S>
float ground_snap_of(const S&, long) {
    return 0.0f;
}

// What casts the sun's shadow told once for each thing (steady_casters.h), for
// a game whose game_scene.h gives the rule for its world (steady_casters);
// for one that does not, the renderer goes by each triangle's height
template <class S>
auto steady_casters_of(const S& scene, int) -> decltype(nico::CasterRule(game::steady_casters(scene))) {
    return game::steady_casters(scene);
}
template <class S>
nico::CasterRule steady_casters_of(const S&, long) {
    return {};
}

// A place that has air of its own (Frame::clear_air), for a game that knows its places
template <class F>
auto clear_air_of(const F& frame, int) -> decltype(bool(game::clear_air(frame))) {
    return game::clear_air(frame);
}
template <class F>
bool clear_air_of(const F&, long) {
    return false;
}

// The model the sky is (sky_model.h), for a game that draws it in its world
template <class S>
auto sky_model_of(const S& scene, int) -> decltype(uint32_t(game::sky_model(scene))) {
    return game::sky_model(scene);
}
template <class S>
uint32_t sky_model_of(const S&, long) {
    return 0;
}

// A model's vertices (first, end in a list of `count` that starts at `first`) as a range of the frame
nico::Range part(const uint32_t r[2], uint32_t first, uint32_t count) {
    uint32_t from = std::min(r[0], count), to = std::min(r[1], count);
    return to > from ? nico::Range{first + from, to - from} : nico::Range{};
}

}   // namespace

void real3d_to_frame(const R3DScene& scene, const ViewBacks& backs, const std::vector<std::vector<R3DInstance>>& instances,
                     nico::Frame& out, float wide, std::vector<uint8_t>* changed) {
    out.number = scene.frame;
    out.screen_w = SCREEN_W, out.screen_h = SCREEN_H;
    out.polygons = scene.polygons;
    out.materials.clear();
    out.views.clear();
    out.models.clear();

    const uint32_t drawn = uint32_t(scene.vertices.size());
#ifdef NICO_MODEL3_MESH_LINKS
    const auto& hidden = backs.direct ? scene.backs : backs.vertices;
#else
    const auto& hidden = backs.vertices;
#endif
    // (kept from frame to frame; blasts.h adds its own after)
    nico::make_room(out.vertices, scene.vertices.size() + hidden.size());
    out.vertices.resize(scene.vertices.size() + hidden.size());
    // The initial copy below preserves position and motion. Other back lists
    // and edits by the HUD and ground passes still need the full comparison.
    if (changed) {
        changed->assign((out.vertices.size() + 2) / 3, 0);
        if (!backs.direct) std::fill(changed->begin() + drawn / 3, changed->end(), 1);
    }
    Materials materials(out.materials);
    take_vertices(scene.vertices, hidden, out, materials);
    mark_model_shadows(scene, instances, materials, out, 0);

    // What goes out with a side of a wider picture, in a view that takes the
    // whole of it: such a view is drawn `wide` times as wide through a lens
    // as many times as wide, so a pixel of the screen is this much across at
    // a unit from the eye whatever `wide` is
    const float sides = nico::sides_out(float(SCREEN_W), float(SCREEN_H), float(SCREEN_W) * wide);
    auto to_sides = [&](const std::vector<R3DVertex>& list, uint32_t first, uint32_t count, uint32_t at, float lens, float lens_y) {
        const float pixel = 2.0f / (lens * float(SCREEN_W));
        // (a row of the screen at a unit from the eye, down the screen: the lens's own sign)
        const float row = lens_y != 0 ? 2.0f / (lens_y * float(SCREEN_H)) : 0.0f;
        for (size_t i = first; i < size_t(first) + count && i < list.size(); i++)
            if (const int side = game::side(list[i])) {
                if (changed) (*changed)[(at + i) / 3] = 1;
                nico::Vertex& v = out.vertices[at + i];
                v.pos[0] += float(side) * sides * pixel * -v.pos[2];
                v.moved[0] += float(side) * sides * pixel * -v.moved[2];   // (where it was went out by its own depth)
                if (const float rows = side_rows_of(list[i], 0); rows != 0 && sides > 0) {
                    v.pos[1] += rows * row * -v.pos[2];
                    v.moved[1] += rows * row * -v.moved[2];
                }
            }
    };

    const R3DViewport* world = nullptr;
    for (const R3DViewport& v : scene.viewports)
        if (v.world) world = &v;
    out.dark_far = world ? dark_far_of(*world, 0) : 0.0f;
    out.in_space = world && in_space(*world, 0);
    out.starfield = 0;
    for (size_t i = 0; i < scene.viewports.size() && !out.starfield; i++)
        if (starfield(scene.viewports[i], 0)) out.starfield = uint32_t(i) + 1;
    if (out.starfield) starfield_axes(scene, out.starfield_axes, 0);
    glows_of(scene, out.glows, 0);
    open_sky_of(scene, out.open_sky, 0);
    for (size_t i = 0; i < scene.viewports.size(); i++) {
        const R3DViewport& v = scene.viewports[i];
        nico::View view;
        view.layer = v.priority;
        view.x = v.x, view.y = v.y, view.w = v.w, view.h = v.h;
        const float lens[4] = {v.proj[0], v.proj[5], v.proj[8], v.proj[9]};
        memcpy(view.lens, lens, sizeof(lens));
        memcpy(view.light, v.sun, sizeof(view.light));
        view.light_strength = v.sun_intensity;
        view.ambient = v.ambient;
        memcpy(view.fog.color, v.fog_color, sizeof(view.fog.color));
        view.fog.density = v.fog_density;
        view.fog.start = v.fog_start;
        view.fog.ambient = v.fog_ambient;
        view.fog.behind = v.scroll_fog;
        view.fog.behind_fade = v.scroll_attenuation;
        memcpy(view.lamp.color, v.spot_color, sizeof(view.lamp.color));
        memcpy(view.lamp.centre, v.spot_center, sizeof(view.lamp.centre));
        memcpy(view.lamp.radius, v.spot_radius, sizeof(view.lamp.radius));
        view.lamp.start = v.spot_start;
        view.lamp.extent = v.spot_extent;
        memcpy(view.lamp.fog_color, v.spot_fog_color, sizeof(view.lamp.fog_color));
        view.lamp.fog_strength = v.fog_attenuation;
        view.ground = v.ground;
        view.reach = v.scenery_far;
        memcpy(view.world_axes, v.world_axes, sizeof(view.world_axes));
        memcpy(view.eye, v.camera, sizeof(view.eye));
        view.opaque = {v.opaque_first, v.opaque_count};
        view.translucent = {v.trans_first, v.trans_count};
        view.culled = {drawn + backs.viewport(i).first, backs.viewport(i).count};
        // A game that moves a viewport's models once their faces are culled
        // and does not say by how much: the faces tell, and the game's
        // camera for them is that far the same way
        float axis[3];
        if (const float limit = game::set_down(scene, v, axis); limit > 0) {
            const float by = nico::moved_along(out, view.culled, axis, limit);
            for (int k = 0; k < 3; k++) view.game_eye[k] = by * axis[k];
        }
        view.source = uint32_t(i);
        const bool full = v.x <= 0.5f && v.w >= SCREEN_W - 0.5f;
        if (full && sides > 0 && v.proj[0] != 0) {
            to_sides(scene.vertices, v.opaque_first, v.opaque_count, 0, v.proj[0], v.proj[5]);
            to_sides(scene.vertices, v.trans_first, v.trans_count, 0, v.proj[0], v.proj[5]);
            to_sides(hidden, backs.viewport(i).first, backs.viewport(i).count, drawn, v.proj[0], v.proj[5]);
        }
        // Its role: the game's word first, then the rule for every game of the board
        int follows = game::follows(v);
        if (!follows) follows = !world || v.world || (full && v.priority == world->priority);
        view.role = follows == 2 ? nico::View::Role::Backdrop
                    : !follows ? nico::View::Role::Overlay
                    : v.world ? nico::View::Role::World : nico::View::Role::WithWorld;
        out.views.push_back(view);
    }

    // The models of each viewport. A viewport a builder adds by itself with
    // what it draws on its own (Sega Rally 2's dust: the world's viewport
    // again, for its particles) names the list of the one it was made from:
    // the models are that one's, the first's
    std::vector<bool> taken(instances.size(), false);
    for (size_t i = 0; i < scene.viewports.size(); i++) {
        const R3DViewport& v = scene.viewports[i];
        if (v.build_index >= instances.size() || taken[v.build_index]) continue;
        taken[v.build_index] = true;
        const auto& list = instances[v.build_index];
        for (size_t n = 0; n < list.size(); n++) {
            const R3DInstance& in = list[n];
            nico::Model m;
            m.view = uint32_t(i);
            m.id = in.start;
            m.key = in.key;
            m.polygons = in.polygons;
            memcpy(m.origin, in.origin, sizeof(m.origin));
            memcpy(m.axes, in.axes, sizeof(m.axes));
            m.opaque = part(in.opaque, v.opaque_first, v.opaque_count);
            m.translucent = part(in.trans, v.trans_first, v.trans_count);
            m.culled = part(backs.model(v.build_index, n), out.views[i].culled.first, out.views[i].culled.count);
            out.models.push_back(m);
        }
    }
    nico::mark_sky(out, sky_model_of(scene, 0));
    static nico::GroundSnap ground;   // (one game to a program, its frames made one at a time)
    ground.apply(out, ground_snap_of(scene, 0), changed ? std::span(*changed) : std::span<uint8_t>{});
    static nico::SteadyCasters casters;
    casters.apply(out, steady_casters_of(scene, 0));
    out.clear_air = clear_air_of(out, 0);
}

// A game's explosions and smoke drawn anew (blasts.h), for one whose
// game_scene.h tells its own pictures of them and whether they are wanted
// now (blasts); for one that does not, they stay as the game draws them
template <class S>
auto blasts_of(const S& scene, int) -> decltype(nico::BlastRule(game::blasts(scene))) {
    return game::blasts(scene);
}
template <class S>
nico::BlastRule blasts_of(const S&, long) {
    return {};
}
nico::Blasts g_blasts;   // (one game to a program, its frames made one at a time)

bool blasts_wanted(const R3DScene& scene) { return blasts_of(scene, 0).of != nullptr; }
void take_blasts(const R3DScene& scene, nico::Frame& out, std::vector<uint8_t>& changed) { g_blasts.take(out, blasts_of(scene, 0), changed); }
void give_blasts(nico::Frame& out) { g_blasts.give(out); }

// A game's sea drawn anew (water.h), as its explosions
template <class S>
auto water_of(const S& scene, int) -> decltype(nico::WaterRule(game::water(scene))) {
    return game::water(scene);
}
template <class S>
nico::WaterRule water_of(const S&, long) {
    return {};
}
nico::Water g_water;

bool water_wanted(const R3DScene& scene) { return water_of(scene, 0).texture != 0; }
void take_water(const R3DScene& scene, nico::Frame& out, std::vector<uint8_t>& changed) { g_water.take(out, water_of(scene, 0), changed); }
void give_water(nico::Frame& out, float wide, bool whole) { g_water.give(out, wide, whole); }

// The bands of the screen that go out to its sides, for a game whose
// game_scene.h also says how many rows lower their right ends go
template <class S>
auto bands_of(const S& scene, const nico::Picture* over, nico::Frame& out, int)
    -> decltype(game::bands(scene, over, out.bands, out.band_right_down)) {
    return game::bands(scene, over, out.bands, out.band_right_down);
}
template <class S>
void bands_of(const S& scene, const nico::Picture* over, nico::Frame& out, long) {
    game::bands(scene, over, out.bands);
    out.band_right_down.clear();
}

// Whether what the lower of the two planes over the views has is a thing by
// itself, and how far across it goes (nico::Frame::over_lower_once), for a
// game whose game_scene.h says it
template <class P>
auto lower_once_of(const P& lower, float& across, int) -> decltype(bool(game::lower_once(lower, across))) {
    return game::lower_once(lower, across);
}
template <class P>
bool lower_once_of(const P&, float&, long) {
    return false;
}

void screen_to_frame(const R3DScene* scene, const Layers& layers, nico::Frame& out) {
    out.behind = layers.behind;
    out.over = layers.over;
    out.over_upper = layers.upper;
    out.over_lower = layers.lower;
    out.over_lower_once = false, out.over_lower_across = 0;
    out.letters = layers.letters;
    out.placed = layers.placed;
    out.fade = layers.fade;
    out.skies = layers.skies;
    out.behind_scroll = layers.scroll;
    out.bands.clear();
    out.band_right_down.clear();
    if (!scene) return;
    if (game::nothing_to_show(*scene, out.letters)) {
        static const std::shared_ptr<const nico::Picture> black = [] {
            auto p = std::make_shared<nico::Picture>();
            p->w = SCREEN_W, p->h = SCREEN_H;
            p->pixels.assign(size_t(SCREEN_W) * SCREEN_H, 0xFF000000u);
            return p;
        }();
        out.vertices.clear();
        out.materials.clear();
        out.views.clear();
        out.models.clear();
        out.letters.clear();
        out.placed.clear();
        out.polygons = 0;
        out.behind = black;
        out.skies = nullptr;
        out.behind_scroll = nullptr;
        out.over = nullptr;
        out.over_upper = out.over_lower = nullptr;
        out.fade = 0;
        out.dark_far = 0;
        out.in_space = false;
        out.starfield = 0;
        out.glows.clear();
        out.open_sky = nico::Frame::OpenSky{};
        return;
    }
    bands_of(*scene, layers.whole ? layers.whole.get() : layers.upper ? layers.upper.get() : layers.over.get(), out, 0);
    // (nothing goes out: nothing to keep apart)
    if (out.bands.empty()) out.over_upper = out.over_lower = nullptr;
    if (out.over_lower) out.over_lower_once = lower_once_of(*out.over_lower, out.over_lower_across, 0);
}
