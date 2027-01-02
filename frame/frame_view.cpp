// A Nico Frame across the game API (frame_view.h)
#include "frame_view.h"
#include "mesh_frame.h"
#include "frame_instances.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <type_traits>

namespace nico {

// The API's structs of numbers are laid out as the engine's own: a list of
// them is copied whole, either way. A member added to one is added to the
// other, in the same place (and the API's version goes up)
#define NICO_SAME(api, ours, member) static_assert(offsetof(api, member) == offsetof(ours, member), #api "::" #member " is not where " #ours "'s is")
#define NICO_SAME_SIZE(api, ours)                                                                                       \
    static_assert(sizeof(api) == sizeof(ours) && alignof(api) == alignof(ours), #api " is not laid out as " #ours); \
    static_assert(std::is_standard_layout_v<ours> && std::is_trivially_copyable_v<ours>, #ours " is not plain")

static_assert(sizeof(bool) == 1, "a bool of the engine's crosses as a uint8_t");
static_assert(NICO_NO_INDEX == NO_INDEX);

NICO_SAME_SIZE(NicoRange, Range);
NICO_SAME(NicoRange, Range, first);
NICO_SAME(NicoRange, Range, count);

NICO_SAME_SIZE(NicoVertex, Vertex);
NICO_SAME(NicoVertex, Vertex, pos);
NICO_SAME(NicoVertex, Vertex, normal);
NICO_SAME(NicoVertex, Vertex, uv);
NICO_SAME(NicoVertex, Vertex, color);
NICO_SAME(NicoVertex, Vertex, material);
NICO_SAME(NicoVertex, Vertex, shade);
NICO_SAME(NicoVertex, Vertex, source);
NICO_SAME(NicoVertex, Vertex, moved);

NICO_SAME_SIZE(NicoMaterial, Material);
NICO_SAME(NicoMaterial, Material, flags);
NICO_SAME(NicoMaterial, Material, texture);
NICO_SAME(NicoMaterial, Material, replacement);
NICO_SAME(NicoMaterial, Material, fog);
NICO_SAME(NicoMaterial, Material, specular);
NICO_SAME(NicoMaterial, Material, shininess);

NICO_SAME_SIZE(NicoFog, Fog);
NICO_SAME(NicoFog, Fog, color);
NICO_SAME(NicoFog, Fog, density);
NICO_SAME(NicoFog, Fog, start);
NICO_SAME(NicoFog, Fog, ambient);
NICO_SAME(NicoFog, Fog, behind);
NICO_SAME(NicoFog, Fog, behind_fade);

NICO_SAME_SIZE(NicoLamp, Lamp);
NICO_SAME(NicoLamp, Lamp, color);
NICO_SAME(NicoLamp, Lamp, centre);
NICO_SAME(NicoLamp, Lamp, radius);
NICO_SAME(NicoLamp, Lamp, start);
NICO_SAME(NicoLamp, Lamp, extent);
NICO_SAME(NicoLamp, Lamp, fog_color);
NICO_SAME(NicoLamp, Lamp, fog_strength);

static_assert(sizeof(View::Role) == sizeof(uint8_t));
static_assert(uint8_t(View::Role::World) == NICO_VIEW_WORLD && uint8_t(View::Role::WithWorld) == NICO_VIEW_WITH_WORLD &&
              uint8_t(View::Role::Backdrop) == NICO_VIEW_BACKDROP && uint8_t(View::Role::Overlay) == NICO_VIEW_OVERLAY);
NICO_SAME_SIZE(NicoView, View);
NICO_SAME(NicoView, View, role);
NICO_SAME(NicoView, View, layer);
NICO_SAME(NicoView, View, x);
NICO_SAME(NicoView, View, y);
NICO_SAME(NicoView, View, w);
NICO_SAME(NicoView, View, h);
NICO_SAME(NicoView, View, lens);
NICO_SAME(NicoView, View, light);
NICO_SAME(NicoView, View, light_strength);
NICO_SAME(NicoView, View, ambient);
NICO_SAME(NicoView, View, fog);
NICO_SAME(NicoView, View, lamp);
NICO_SAME(NicoView, View, world_axes);
NICO_SAME(NicoView, View, eye);
NICO_SAME(NicoView, View, game_space);
NICO_SAME(NicoView, View, game_origin);
NICO_SAME(NicoView, View, game_axes);
NICO_SAME(NicoView, View, ground);
NICO_SAME(NicoView, View, reach);
NICO_SAME(NicoView, View, opaque);
NICO_SAME(NicoView, View, translucent);
NICO_SAME(NicoView, View, culled);
NICO_SAME(NicoView, View, game_eye);
NICO_SAME(NicoView, View, source);

NICO_SAME_SIZE(NicoModel, Model);
NICO_SAME(NicoModel, Model, view);
NICO_SAME(NicoModel, Model, id);
NICO_SAME(NicoModel, Model, key);
NICO_SAME(NicoModel, Model, polygons);
NICO_SAME(NicoModel, Model, origin);
NICO_SAME(NicoModel, Model, axes);
NICO_SAME(NicoModel, Model, opaque);
NICO_SAME(NicoModel, Model, translucent);
NICO_SAME(NicoModel, Model, culled);
NICO_SAME(NicoModel, Model, moved);
NICO_SAME(NicoModel, Model, hidden);

NICO_SAME_SIZE(NicoBand, Band);
NICO_SAME(NicoBand, Band, y0);
NICO_SAME(NicoBand, Band, y1);
NICO_SAME(NicoBand, Band, left);
NICO_SAME(NicoBand, Band, right);

NICO_SAME_SIZE(NicoLetter, Letter);
NICO_SAME(NicoLetter, Letter, x);
NICO_SAME(NicoLetter, Letter, y);
NICO_SAME(NicoLetter, Letter, glyph);
NICO_SAME(NicoLetter, Letter, top);
NICO_SAME(NicoLetter, Letter, bottom);
NICO_SAME(NicoLetter, Letter, edge);

static_assert(NICO_SKY_BANDS == DrawnSky::BANDS && NICO_SKIES == Skies::MOST);
NICO_SAME_SIZE(NicoDrawnSky, DrawnSky);
NICO_SAME(NicoDrawnSky, DrawnSky, clear);
NICO_SAME(NicoDrawnSky, DrawnSky, lit);
NICO_SAME(NicoDrawnSky, DrawnSky, upper);
NICO_SAME(NicoDrawnSky, DrawnSky, image);
NICO_SAME(NicoDrawnSky, DrawnSky, picture);

static_assert(uint8_t(Image::Use::Texture) == NICO_IMAGE_TEXTURE && uint8_t(Image::Use::Screen) == NICO_IMAGE_SCREEN &&
              uint8_t(Image::Use::Letters) == NICO_IMAGE_LETTERS);

#undef NICO_SAME
#undef NICO_SAME_SIZE

namespace {

// A list of the engine's own, as the API's (laid out alike: above)
template <class Api, class Ours>
const Api* as_api(const std::vector<Ours>& list) {
    return list.empty() ? nullptr : reinterpret_cast<const Api*>(list.data());
}

// ... and a copy of one of the API's (memcpy: the bytes are the same either way)
template <class Ours, class Api>
void copy_list(const Api* from, size_t count, std::vector<Ours>& to) {
    static_assert(sizeof(Api) == sizeof(Ours));
    if (!from) count = 0;
    to.resize(count);
    if (count) memcpy(static_cast<void*>(to.data()), from, count * sizeof(Ours));
}

template <class T>
void copy_values(const T* from, size_t count, std::vector<T>& to) {
    if (!from || !count) {
        to.clear();
        return;
    }
    to.assign(from, from + count);
}

}   // namespace

uint64_t FrameViewer::serial_of(Kept& kept, std::shared_ptr<const void> now) {
    if (!now) {
        kept = {};
        return 0;
    }
    if (now.get() != kept.it.get() || !kept.serial) {
        kept.it = std::move(now);
        kept.serial = ++last_serial_;
    }
    return kept.serial;
}

void FrameViewer::view(const Frame& f, NicoFrameView& out) {
    out = NicoFrameView{};
    if (f.instances) {
        const auto& i = *f.instances;
        out.instances = {i.world, i.entries.size(), i.entries.data(), {}};
        std::copy_n(i.display, 12, out.instances.display);
    }
    if (f.mesh) {
        const auto& m = *f.mesh;
        out.mesh = {serial_of(mesh_, m.store), m.count, uint32_t(m.poses.size()), uint32_t(m.triangles.size()),
                    m.store->corners.get(), m.poses.data(), m.triangles.data()};
    }
    out.number = f.number;
    out.number_before = f.number_before;
    out.ready = f.ready;
    out.screen_w = f.screen_w, out.screen_h = f.screen_h;
    out.polygons = f.polygons;
    out.vertex_count = f.vertices.size(), out.vertices = as_api<NicoVertex>(f.vertices);
    out.material_count = f.materials.size(), out.materials = as_api<NicoMaterial>(f.materials);
    out.view_count = f.views.size(), out.views = as_api<NicoView>(f.views);
    out.model_count = f.models.size(), out.models = as_api<NicoModel>(f.models);
    out.band_count = f.bands.size(), out.bands = as_api<NicoBand>(f.bands);
    out.band_right_down = f.band_right_down.size() == f.bands.size() && !f.bands.empty() ? f.band_right_down.data() : nullptr;
    out.letter_count = f.letters.size(), out.letters = as_api<NicoLetter>(f.letters);

    auto picture = [&](const std::shared_ptr<const Picture>& p, Kept& kept, NicoPicture& view) -> const NicoPicture* {
        const uint64_t serial = serial_of(kept, p);
        if (!p) return nullptr;
        view = {serial, p->w, p->h, p->pixels.empty() ? nullptr : p->pixels.data()};
        return &view;
    };
    out.behind = picture(f.behind, behind_, behind_view_);
    out.over = picture(f.over, over_, over_view_);
    const bool planes = f.over_upper && f.over_lower;
    out.over_upper = picture(planes ? f.over_upper : nullptr, over_upper_, over_upper_view_);
    out.over_lower = picture(planes ? f.over_lower : nullptr, over_lower_, over_lower_view_);
    const bool once = planes && f.over_lower_once;
    out.over_lower_once = once ? 1 : 0, out.over_lower_across = once ? f.over_lower_across : 0;
    if (const uint64_t serial = serial_of(skies_, f.skies); f.skies) {
        const Skies& s = *f.skies;
        skies_view_ = NicoSkies{};
        skies_view_.serial = serial;
        skies_view_.sky_count = s.skies.size(), skies_view_.skies = as_api<NicoDrawnSky>(s.skies);
        skies_view_.w = s.w, skies_view_.h = s.h;
        skies_view_.at = s.at.empty() ? nullptr : s.at.data();
        memcpy(skies_view_.fade, s.fade, sizeof(s.fade));
        out.skies = &skies_view_;
    }
    if (const uint64_t serial = serial_of(scroll_, f.behind_scroll); f.behind_scroll) {
        const Scroll& s = *f.behind_scroll;
        scroll_view_ = {serial, s.number, s.rows.size(), s.rows.empty() ? nullptr : s.rows.data()};
        out.behind_scroll = &scroll_view_;
    }
    out.behind_moves = f.behind_moves, out.behind_turn = f.behind_turn;
    if (const uint64_t serial = serial_of(texels_, f.texels); f.texels) {
        const Texels& t = *f.texels;
        texels_view_ = {serial, t.w, t.h, t.data.empty() ? nullptr : t.data.data()};
        out.texels = &texels_view_;
    }

    placed_.resize(f.placed.size());
    for (size_t i = 0; i < f.placed.size(); i++) {
        const Placed& p = f.placed[i];
        NicoPlaced& v = placed_[i];
        v = NicoPlaced{};
        v.x = p.x, v.y = p.y, v.w = p.w, v.h = p.h;
        v.image = p.image;
        v.behind = p.behind ? 1 : 0;
        v.only_count = p.only.size(), v.only = p.only.empty() ? nullptr : p.only.data();
        v.blocks_count = p.blocks.size(), v.blocks = p.blocks.empty() ? nullptr : p.blocks.data();
        v.numbered_count = p.numbered.size(), v.numbered = p.numbered.empty() ? nullptr : p.numbered.data();
        v.segments = p.segments;
        v.lit_to = p.lit_to;
    }
    out.placed_count = placed_.size(), out.placed = placed_.empty() ? nullptr : placed_.data();
    out.fade = f.fade;
    out.dark_far = f.dark_far;
    out.space = (f.in_space ? uint32_t(NICO_SPACE_WORLD) : 0u) | (f.clear_air ? uint32_t(NICO_CLEAR_AIR) : 0u);
    out.starfield = f.starfield;
    memcpy(out.starfield_axes, f.starfield_axes, sizeof(out.starfield_axes));
    out.open_sky = f.open_sky.on ? 1u : 0u;
    memcpy(out.open_sky_colours, f.open_sky.top, 12), memcpy(out.open_sky_colours + 3, f.open_sky.horizon, 12);
    memcpy(out.open_sky_colours + 6, f.open_sky.haze, 12);
    out.glow_count = uint32_t(std::min<size_t>(f.glows.size(), NICO_MAX_GLOWS));
    for (uint32_t i = 0; i < NICO_MAX_GLOWS; i++) {
        NicoGlow& g = out.glows[i];
        if (i >= out.glow_count) {
            g = NicoGlow{};
            continue;
        }
        const Frame::Glow& from = f.glows[i];
        memcpy(g.a, from.a, sizeof(g.a)), memcpy(g.b, from.b, sizeof(g.b)), memcpy(g.color, from.color, sizeof(g.color));
        g.radius = from.radius, g.strength = from.strength;
    }
}

void FrameReader::read(const NicoFrameView& v, Frame& out) {
    out.mesh.reset();
    const auto& m = v.mesh;
    if (m.serial && m.corner_count && m.corner_count <= MeshStore::capacity && m.corners &&
        m.triangle_count && m.triangles && m.triangle_count == v.vertex_count / 3 && v.vertex_count % 3 == 0 &&
        m.pose_count && m.pose_count <= (1u << 18) && m.poses) try {
        if (m.serial != mesh_.serial || m.corner_count < copied_) {
            mesh_ = {m.serial, std::make_shared<MeshStore>()};
            copied_ = 0;
        }
        // Skipped game frames are safe. Every view includes the full prefix.
        std::copy(m.corners + copied_, m.corners + m.corner_count, mesh_.it->corners.get() + copied_);
        copied_ = m.corner_count;
        auto frame = std::make_shared<MeshFrame>();
        frame->store = mesh_.it;
        frame->count = m.corner_count;
        frame->poses.assign(m.poses, m.poses + m.pose_count);
        frame->triangles.assign(m.triangles, m.triangles + m.triangle_count);
        out.mesh = std::move(frame);
    } catch (const std::bad_alloc&) {
        mesh_ = {};
        copied_ = 0;
    }
    out.number = v.number;
    out.number_before = v.number_before;
    out.ready = v.ready;
    out.screen_w = v.screen_w, out.screen_h = v.screen_h;
    out.polygons = v.polygons;
    copy_list(v.vertices, v.vertex_count, out.vertices);
    copy_list(v.materials, v.material_count, out.materials);
    copy_list(v.views, v.view_count, out.views);
    copy_list(v.models, v.model_count, out.models);
    out.instances.reset();
    const auto& placements = v.instances;
    if (placements.world && placements.count && placements.count <= 65536 && placements.entries) {
        try {
            auto snapshot = std::make_shared<FrameInstances>();
            snapshot->world = placements.world;
            std::copy_n(placements.display, 12, snapshot->display);
            snapshot->entries.assign(placements.entries, placements.entries + placements.count);
            if (snapshot->bind(out)) out.instances = std::move(snapshot);
        } catch (const std::bad_alloc&) {
            // The frame can still be presented without the optional catalogue.
        }
    }
    copy_list(v.bands, v.band_count, out.bands);
    copy_values(v.band_right_down, v.band_right_down ? out.bands.size() : 0, out.band_right_down);
    copy_list(v.letters, v.letter_count, out.letters);

    // (a shared part: the copy kept while its serial stays, a new one when it changes)
    auto picture = [](const NicoPicture* p, Kept<Picture>& kept) -> std::shared_ptr<const Picture> {
        if (!p) {
            kept = {};
            return nullptr;
        }
        if (p->serial && p->serial == kept.serial) return kept.it;
        auto copy = std::make_shared<Picture>();
        copy->w = p->w, copy->h = p->h;
        copy_values(p->pixels, size_t(p->w) * p->h, copy->pixels);
        kept = {p->serial, copy};
        return copy;
    };
    out.behind = picture(v.behind, behind_);
    out.over = picture(v.over, over_);
    const bool planes = v.over_upper && v.over_lower;
    out.over_upper = picture(planes ? v.over_upper : nullptr, over_upper_);
    out.over_lower = picture(planes ? v.over_lower : nullptr, over_lower_);
    out.over_lower_once = planes && v.over_lower_once != 0;
    out.over_lower_across = out.over_lower_once ? v.over_lower_across : 0;
    if (!v.skies) {
        skies_ = {};
        out.skies = nullptr;
    } else if (v.skies->serial && v.skies->serial == skies_.serial) {
        out.skies = skies_.it;
    } else {
        auto copy = std::make_shared<Skies>();
        copy_list(v.skies->skies, v.skies->sky_count < size_t(Skies::MOST) ? v.skies->sky_count : size_t(Skies::MOST), copy->skies);
        copy->w = v.skies->w, copy->h = v.skies->h;
        copy_values(v.skies->at, size_t(copy->w) * copy->h, copy->at);
        memcpy(copy->fade, v.skies->fade, sizeof(copy->fade));
        skies_ = {v.skies->serial, copy};
        out.skies = copy;
    }
    if (!v.behind_scroll) {
        scroll_ = {};
        out.behind_scroll = nullptr;
    } else if (v.behind_scroll->serial && v.behind_scroll->serial == scroll_.serial) {
        out.behind_scroll = scroll_.it;
    } else {
        auto copy = std::make_shared<Scroll>();
        copy->number = v.behind_scroll->number;
        copy_values(v.behind_scroll->rows, v.behind_scroll->row_count, copy->rows);
        scroll_ = {v.behind_scroll->serial, copy};
        out.behind_scroll = copy;
    }
    out.behind_moves = v.behind_moves, out.behind_turn = v.behind_turn;
    if (!v.texels) {
        texels_ = {};
        out.texels = nullptr;
    } else if (v.texels->serial && v.texels->serial == texels_.serial) {
        out.texels = texels_.it;
    } else {
        auto copy = std::make_shared<Texels>();
        copy->w = v.texels->w, copy->h = v.texels->h;
        copy_values(v.texels->data, size_t(copy->w) * copy->h, copy->data);
        texels_ = {v.texels->serial, copy};
        out.texels = copy;
    }

    out.placed.resize(v.placed ? v.placed_count : 0);
    for (size_t i = 0; i < out.placed.size(); i++) {
        const NicoPlaced& p = v.placed[i];
        Placed& to = out.placed[i];
        to.x = p.x, to.y = p.y, to.w = p.w, to.h = p.h;
        to.image = p.image;
        to.behind = p.behind != 0;
        copy_values(p.only, p.only_count, to.only);
        copy_values(p.blocks, p.blocks_count, to.blocks);
        copy_values(p.numbered, p.numbered_count, to.numbered);
        to.segments = p.segments;
        to.lit_to = p.lit_to;
    }
    out.fade = v.fade;
    out.dark_far = v.dark_far;
    out.in_space = (v.space & NICO_SPACE_WORLD) != 0;
    out.clear_air = (v.space & NICO_CLEAR_AIR) != 0;
    out.starfield = v.starfield;
    if (out.starfield) memcpy(out.starfield_axes, v.starfield_axes, sizeof(out.starfield_axes));
    else {
        static const float identity[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        memcpy(out.starfield_axes, identity, sizeof(identity));
    }
    out.open_sky = Frame::OpenSky{};
    if (v.open_sky) {
        out.open_sky.on = true;
        memcpy(out.open_sky.top, v.open_sky_colours, 12), memcpy(out.open_sky.horizon, v.open_sky_colours + 3, 12);
        memcpy(out.open_sky.haze, v.open_sky_colours + 6, 12);
    }
    out.glows.resize(std::min<size_t>(v.glow_count, NICO_MAX_GLOWS));
    for (size_t i = 0; i < out.glows.size(); i++) {
        const NicoGlow& from = v.glows[i];
        Frame::Glow& g = out.glows[i];
        memcpy(g.a, from.a, sizeof(g.a)), memcpy(g.b, from.b, sizeof(g.b)), memcpy(g.color, from.color, sizeof(g.color));
        g.radius = from.radius, g.strength = from.strength;
    }
}

void view_images(const std::vector<Image>& images, std::vector<NicoImage>& out) {
    out.resize(images.size());
    for (size_t i = 0; i < images.size(); i++) {
        const Image& image = images[i];
        out[i] = {image.slot, image.w, image.h, image.rgba.empty() ? nullptr : image.rgba.data(), int32_t(image.use)};
    }
}

std::vector<Image> read_images(const NicoImage* images, size_t count) {
    std::vector<Image> out;
    if (!images) return out;
    out.resize(count);
    for (size_t i = 0; i < count; i++) {
        const NicoImage& from = images[i];
        Image& image = out[i];
        image.slot = from.slot;
        image.w = from.w, image.h = from.h;
        if (from.rgba && from.w > 0 && from.h > 0) image.rgba.assign(from.rgba, from.rgba + size_t(from.w) * size_t(from.h) * 4);
        image.use = from.use == NICO_IMAGE_SCREEN ? Image::Use::Screen : from.use == NICO_IMAGE_LETTERS ? Image::Use::Letters : Image::Use::Texture;
    }
    return out;
}

NicoLook view_look(const Look& l) {
    NicoLook v{};
    v.sun = l.sun, v.self_lit = l.self_lit, v.contrast = l.contrast, v.hdr_knee = l.hdr_knee, v.hdr_least = l.hdr_least, v.sky_glow = l.sky_glow;
    v.shadow_depth = l.shadow_depth, v.shadow_range = l.shadow_range, v.shadow_indoors = l.shadow_indoors;
    v.ao_radius = l.ao_radius, v.ao_low = l.ao_low, v.ao_high = l.ao_high, v.ao_traced = l.ao_traced;
    v.ao_actors = l.ao_actors, v.actors_solid = l.actors_solid, v.alpha_dlaa = l.alpha_dlaa, v.lamp_turns = l.lamp_turns;
    v.ao_rays = l.ao_rays, v.shadow_rays = l.shadow_rays;
    v.ao_share = l.ao_share, v.ao_most = l.ao_most, v.relief_reach = l.relief_reach, v.saturation = l.saturation;
    v.ao_traced_cap = l.ao_traced_cap, v.ao_with_world = l.ao_with_world;
    v.haze_most = l.haze_most, v.haze_start = l.haze_start, v.haze_reach = l.haze_reach, v.haze_sky = l.haze_sky, v.haze_backdrop = l.haze_backdrop, v.haze_low = l.haze_low;
    v.smooth_2d = l.smooth_2d;
    v.metre = l.metre, v.painted_shadow = l.painted_shadow, v.shadow_daylight = l.shadow_daylight;
    memcpy(v.sun_held, l.sun_held, sizeof(v.sun_held)), v.sun_round = l.sun_round, v.sun_height = l.sun_height;
    return v;
}

Look read_look(const NicoLook& v) {
    Look l;
    l.sun = v.sun, l.self_lit = v.self_lit, l.contrast = v.contrast, l.hdr_knee = v.hdr_knee, l.hdr_least = v.hdr_least, l.sky_glow = v.sky_glow;
    l.shadow_depth = v.shadow_depth, l.shadow_range = v.shadow_range, l.shadow_indoors = v.shadow_indoors;
    l.ao_radius = v.ao_radius, l.ao_low = v.ao_low, l.ao_high = v.ao_high, l.ao_traced = v.ao_traced;
    l.ao_actors = v.ao_actors != 0, l.actors_solid = v.actors_solid != 0, l.alpha_dlaa = v.alpha_dlaa != 0, l.lamp_turns = v.lamp_turns != 0;
    l.ao_rays = v.ao_rays, l.shadow_rays = v.shadow_rays;
    l.ao_share = v.ao_share, l.ao_most = v.ao_most, l.relief_reach = v.relief_reach, l.saturation = v.saturation;
    l.ao_traced_cap = v.ao_traced_cap != 0, l.ao_with_world = v.ao_with_world != 0;
    l.haze_most = v.haze_most, l.haze_start = v.haze_start, l.haze_reach = v.haze_reach, l.haze_sky = v.haze_sky, l.haze_backdrop = v.haze_backdrop, l.haze_low = v.haze_low;
    l.smooth_2d = v.smooth_2d != 0;
    l.metre = v.metre, l.painted_shadow = v.painted_shadow, l.shadow_daylight = v.shadow_daylight;
    memcpy(l.sun_held, v.sun_held, sizeof(l.sun_held)), l.sun_round = v.sun_round, l.sun_height = v.sun_height;
    return l;
}

void view_objects(const std::vector<WorldObject>& objects, std::vector<NicoWorldObject>& out) {
    out.resize(objects.size());
    for (size_t i = 0; i < objects.size(); i++) {
        const WorldObject& o = objects[i];
        out[i] = {o.kind.c_str(), o.type, {o.place[0], o.place[1], o.place[2]}, o.track, o.shown ? 1 : 0, o.off ? 1 : 0};
    }
}

std::vector<WorldObject> read_objects(const NicoWorldObject* objects, size_t count) {
    std::vector<WorldObject> out;
    if (!objects) return out;
    out.resize(count);
    for (size_t i = 0; i < count; i++) {
        const NicoWorldObject& from = objects[i];
        WorldObject& o = out[i];
        o.kind = from.kind ? from.kind : "";
        o.type = from.type;
        memcpy(o.place, from.place, sizeof(o.place));
        o.track = from.track;
        o.shown = from.shown != 0, o.off = from.off != 0;
    }
    return out;
}

}   // namespace nico
