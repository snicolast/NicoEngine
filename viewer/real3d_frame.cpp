#include "real3d_frame.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>

#include "tilegen.h"   // SCREEN_W, SCREEN_H

namespace {

using nico::Material;

// The polygon flags a material stands for
constexpr struct {
    uint32_t r3d, material;
} FLAGS[] = {
    {R3D_TEXTURED, Material::Textured},  {R3D_ALPHA_TEST, Material::Cutout}, {R3D_TEX_ALPHA, Material::SeeThrough},
    {R3D_MIRROR_U, Material::MirrorU},   {R3D_MIRROR_V, Material::MirrorV},  {R3D_LUMINOUS, Material::SelfLit},
    {R3D_FIXED_SHADE, Material::OwnShade}, {R3D_SPECULAR, Material::Shiny},
};
constexpr uint32_t ALL_FLAGS = R3D_TEXTURED | R3D_ALPHA_TEST | R3D_TEX_ALPHA | R3D_MIRROR_U | R3D_MIRROR_V | R3D_LUMINOUS |
                               R3D_FIXED_SHADE | R3D_SPECULAR;

uint32_t material_flags(uint32_t r3d) {
    uint32_t m = 0;
    for (const auto& f : FLAGS)
        if (r3d & f.r3d) m |= f.material;
    return m;
}
uint32_t r3d_flags(uint32_t material) {
    uint32_t r = 0;
    for (const auto& f : FLAGS)
        if (material & f.material) r |= f.r3d;
    // A tool's mark is drawn self-lit and by the light's rules, not the game's shade
    if (material & Material::Mark) r = (r | R3D_LUMINOUS) & ~uint32_t(R3D_FIXED_SHADE);
    return r;
}

// The frame's materials while its vertices are read: one for each pair of
// flags and texture that is met
class Materials {
public:
    explicit Materials(std::vector<Material>& list) : list_(list) {}
    uint32_t of(const R3DVertex& x) {
        Material m{material_flags(x.flags), (x.flags & R3D_TEXTURED) ? x.tex : 0u};
        // (a polygon's vertices come one after the other: mostly the one before)
        if (last_ != nico::NO_INDEX && list_[last_] == m) return last_;
        auto [it, is_new] = index_.try_emplace(uint64_t(m.flags) << 32 | m.texture, uint32_t(list_.size()));
        if (is_new) list_.push_back(m);
        return last_ = it->second;
    }

private:
    std::vector<Material>& list_;
    std::unordered_map<uint64_t, uint32_t> index_;
    uint32_t last_ = nico::NO_INDEX;
};

// A model's vertices (first, end in a list of `count` that starts at `first`) as a range of the frame
nico::Range part(const uint32_t r[2], uint32_t first, uint32_t count) {
    uint32_t from = std::min(r[0], count), to = std::min(r[1], count);
    return to > from ? nico::Range{first + from, to - from} : nico::Range{};
}

}   // namespace

void real3d_to_frame(const R3DScene& scene, const ViewBacks& backs, const std::vector<std::vector<R3DInstance>>& instances,
                     nico::Frame& out) {
    out.number = scene.frame;
    out.screen_w = SCREEN_W, out.screen_h = SCREEN_H;
    out.polygons = scene.polygons;
    out.materials.clear();
    out.views.clear();
    out.models.clear();

    const uint32_t drawn = uint32_t(scene.vertices.size());
    out.vertices.resize(scene.vertices.size() + backs.vertices.size());
    Materials materials(out.materials);
    auto take = [&](const std::vector<R3DVertex>& list, uint32_t at) {
        for (size_t i = 0; i < list.size(); i++) {
            const R3DVertex& x = list[i];
            nico::Vertex& v = out.vertices[at + i];
            memcpy(v.pos, x.pos, sizeof(v.pos));
            memcpy(v.normal, x.nrm, sizeof(v.normal));
            memcpy(v.uv, x.uv, sizeof(v.uv));
            v.color = x.color;
            v.material = materials.of(x);
            v.source = at + uint32_t(i);
        }
    };
    take(scene.vertices, 0);
    take(backs.vertices, drawn);

    const R3DViewport* world = nullptr;
    for (const R3DViewport& v : scene.viewports)
        if (v.world) world = &v;
    for (size_t i = 0; i < scene.viewports.size(); i++) {
        const R3DViewport& v = scene.viewports[i];
        nico::View view;
        view.layer = v.priority;
        view.x = v.x, view.y = v.y, view.w = v.w, view.h = v.h;
        const float lens[4] = {v.proj[0], v.proj[5], v.proj[8], v.proj[9]};
        memcpy(view.lens, lens, sizeof(lens));
        memcpy(view.light, v.sun, sizeof(view.light));
        memcpy(view.world_axes, v.world_axes, sizeof(view.world_axes));
        memcpy(view.eye, v.camera, sizeof(view.eye));
        view.opaque = {v.opaque_first, v.opaque_count};
        view.translucent = {v.trans_first, v.trans_count};
        view.culled = {drawn + backs.viewport(i).first, backs.viewport(i).count};
        view.source = uint32_t(i);
        // Its role: the game's word first, then the rule for every game of the board
        const bool full = v.x <= 0.5f && v.w >= SCREEN_W - 0.5f;
        int follows = game::follows(v);
        if (!follows) follows = !world || v.world || (full && v.priority == world->priority);
        view.role = follows == 2 ? nico::View::Role::Backdrop
                    : !follows ? nico::View::Role::Overlay
                    : v.world ? nico::View::Role::World : nico::View::Role::WithWorld;
        out.views.push_back(view);
    }

    for (size_t i = 0; i < scene.viewports.size(); i++) {
        const R3DViewport& v = scene.viewports[i];
        if (v.build_index >= instances.size()) continue;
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
}

void real3d_to_scene(const nico::Frame& frame, const R3DScene& scene, const ViewBacks& backs, R3DScene& out) {
    out.frame = frame.number;
    out.polygons = frame.polygons;
    out.moving = 0;

    // Each material's flags, and whether a renderer that brightens what is
    // self-lit has to be given its colour darker for it to come out as written
    std::vector<uint32_t> flags(frame.materials.size());
    for (size_t i = 0; i < flags.size(); i++) flags[i] = r3d_flags(frame.materials[i].flags);
    const bool dim_marks = game::LUMINOUS_GAIN != 1.0f;
    auto dimmed = [](uint32_t rgba) {
        auto channel = [](uint32_t c) { return uint32_t(float(c & 255u) / game::LUMINOUS_GAIN + 0.5f); };
        return (rgba & 0xFF000000u) | channel(rgba >> 16) << 16 | channel(rgba >> 8) << 8 | channel(rgba);
    };

    const size_t drawn = scene.vertices.size();
    out.vertices.resize(frame.vertices.size());
    for (size_t i = 0; i < frame.vertices.size(); i++) {
        const nico::Vertex& v = frame.vertices[i];
        R3DVertex& x = out.vertices[i];
        if (v.source < drawn) x = scene.vertices[v.source];
        else if (v.source != nico::NO_INDEX && v.source - drawn < backs.vertices.size()) x = backs.vertices[v.source - drawn];
        else x = R3DVertex{};
        memcpy(x.pos, v.pos, sizeof(x.pos));
        memcpy(x.prev, v.pos, sizeof(x.prev));   // (a still picture: nothing is in between two game frames)
        memcpy(x.nrm, v.normal, sizeof(x.nrm));
        memcpy(x.uv, v.uv, sizeof(x.uv));
        x.color = v.color;
        if (v.material >= frame.materials.size()) continue;
        const Material& m = frame.materials[v.material];
        const bool was_textured = (x.flags & R3D_TEXTURED) != 0;
        x.flags = (x.flags & ~ALL_FLAGS) | flags[v.material];
        if (m.is(Material::Textured)) {
            x.tex = m.texture;
        } else if (was_textured) {   // a tool took its texture away, and what goes with it
            x.flags &= ~uint32_t(R3D_INVERT_RGB);
            x.replace = 0;
        }
        if (dim_marks && m.is(Material::Mark)) x.color = dimmed(x.color);
    }

    out.viewports.resize(frame.views.size());
    for (size_t i = 0; i < frame.views.size(); i++) {
        const nico::View& view = frame.views[i];
        R3DViewport& v = out.viewports[i];
        v = view.source < scene.viewports.size() ? scene.viewports[view.source] : R3DViewport{};
        v.priority = view.layer;
        v.x = view.x, v.y = view.y, v.w = view.w, v.h = view.h;
        v.proj[0] = view.lens[0], v.proj[5] = view.lens[1], v.proj[8] = view.lens[2], v.proj[9] = view.lens[3];
        memcpy(v.sun, view.light, sizeof(v.sun));
        memcpy(v.world_axes, view.world_axes, sizeof(v.world_axes));
        memcpy(v.camera, view.eye, sizeof(v.camera));
        v.opaque_first = view.opaque.first, v.opaque_count = view.opaque.count;
        v.trans_first = view.translucent.first, v.trans_count = view.translucent.count;
    }
    game::clear_backs(out);   // (a game that keeps its own: the frame's are the viewer's to show)
}
