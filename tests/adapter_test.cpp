// The Model 3 adapter (model3/) for one game, without a window: a snapshot
// written and read back, and a frame made by hand (a viewport, two copies of
// a model of two polygons) taken through the game's own scene builder, turned
// into a Nico Frame by the adapter, put through the free camera, picking and
// the view modes (tests/frame_test.cpp tests those by themselves) and turned
// into the scene the engine's renderer draws (render/frame_scene.h): for what
// every game of the board has, the scene the game's own builder made.
// Then the same through the door the viewer uses (frame/source.h), and the
// 2D layers with a pack's letters and pictures (model3/screen_pack.h).
// On Windows it also checks that the engine names a texture as the texture
// packs do, in each of the twelve texel formats.
//
// Compiled inside the game's namespace, as the adapter (CMakeLists.txt): the
// scene's types without `::` are the game's, with it the engine's.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>

#include "capture.h"
#include "free_view.h"
#include "game_scene.h"
#include "nico_frame.h"
#include "frame_scene.h"
#include "real3d_frame.h"
#include "real3d_memory.h"
#include "real3d_textures.h"
#include "source.h"
#include "tilegen.h"
#include "game_space.h"
#include "scene_report.h"
#include "whole_world.h"

#include "../common/fnv1a.h"
#include "game_packs.h"
#include "image_io.h"
#include "screen_pack.h"
#if NICO_GAME_PACKS
#include "pack2d.h"
#include "text_hd.h"
#endif

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

static bool close_to(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

// (in this file, for the test of the door: the adapter's own)
const nico::Game& game_entry();

// Where the renderer draws a point of a viewport (R3DRenderer::record_world): the game's or the engine's
template <typename Viewport>
static void to_window(const Viewport& v, const nico::Layout& lay, const float* p, float& x, float& y) {
    bool full = v.x <= 0.5f && v.w >= SCREEN_W - 0.5f;
    float widen = full ? lay.view_w / SCREEN_W : 1.0f;
    float vx = full ? 0.0f : v.x + lay.game_x0, vw = full ? lay.view_w : v.w;
    float cx = v.proj[0] / widen * p[0] + v.proj[8] / widen * p[2], cy = v.proj[5] * p[1] + v.proj[9] * p[2], cw = -p[2];
    x = lay.ox + (vx + (cx / cw + 1) / 2 * vw) * lay.scale * lay.px_aspect;
    y = lay.oy + (v.y + (cy / cw + 1) / 2 * v.h) * lay.scale;
}

static void test_capture_file() {
    std::mt19937 rng(77);
    Capture c;
    Memory m = test_frame();
    c.state = m.state(123456789012ull);
    c.texels.resize(2048 * 2048);
    for (auto& t : c.texels) t = uint16_t(rng());
    c.vram.resize(TILEGEN_SIZE);
    for (auto& b : c.vram) b = uint8_t(rng());
    const char* path = "adapter_test_capture.bin";
    CHECK(save_capture(path, c));
    Capture back;
    std::string error;
    CHECK(load_capture(path, back, error));
    if (back.state) {
        CHECK(back.state->frame == c.state->frame);
        CHECK(back.state->pages.size() == c.state->pages.size());
        for (const auto& [key, page] : c.state->pages) {
            auto it = back.state->pages.find(key);
            CHECK(it != back.state->pages.end() && *it->second == *page);
        }
        CHECK(back.texels == c.texels);
        CHECK(back.vram == c.vram);
        CHECK(back.path == path);
    }
    // Not a snapshot, a snapshot cut short and no file at all
    if (FILE* f = fopen(path, "wb")) {
        fwrite("not a snapshot at all", 1, 21, f);
        fclose(f);
    }
    CHECK(!load_capture(path, back, error) && !error.empty());
    if (FILE* f = fopen(path, "wb")) {
        uint32_t head[4] = {0x3153574C, 1, 0, 3};
        fwrite(head, 4, 4, f);
        fclose(f);
    }
    CHECK(!load_capture(path, back, error));
    remove(path);
    CHECK(!load_capture(path, back, error));
}

// The views' roles: which viewports go with a camera that moves
static void test_roles() {
    using Role = nico::View::Role;
    R3DScene s;
    auto add = [&](int priority, float x, float w, bool world) {
        R3DViewport v;
        v.priority = priority;
        v.x = x;
        v.w = w;
        v.world = world;
        memset(v.proj, 0, sizeof(v.proj));
        s.viewports.push_back(v);
    };
    add(1, 0, 496, false);   // no world yet: everything goes with the camera
    add(2, 16, 96, false);
    nico::Frame f;
    real3d_to_frame(s, ViewBacks{}, {}, f);
    CHECK(f.views.size() == 2 && f.views[0].role == Role::WithWorld && f.views[1].role == Role::WithWorld);
    CHECK(f.screen_w == SCREEN_W && f.screen_h == SCREEN_H && f.vertices.empty() && f.models.empty());
    s.viewports.clear();
    add(1, 0, 496, true);    // the world
    add(1, 0, 496, false);   // the player's car, drawn with it
    add(1, 16, 96, false);   // a gauge of the HUD
    add(2, 0, 496, false);   // the countdown, over everything
    s.viewports[0].world_axes[3] = 0, s.viewports[0].world_axes[4] = 0, s.viewports[0].world_axes[5] = 2;
    real3d_to_frame(s, ViewBacks{}, {}, f);
    CHECK(f.views.size() == 4 && f.views[0].role == Role::World && f.views[1].role == Role::WithWorld);
    CHECK(f.views[2].role == Role::Overlay && f.views[3].role == Role::Overlay);
    CHECK(f.views[2].layer == 1 && f.views[3].layer == 2 && f.views[2].x == 16 && f.views[2].w == 96 && f.views[3].source == 3);
    float up[3];
    nico::world_up(f, up);
    CHECK(close_to(up[0], 0) && close_to(up[1], 0) && close_to(up[2], 1));
}

// A heavy scene's vertices are made in parts beside each other: the same
// frame, to its list of materials in the order they came, as one by one
static void test_parts() {
    R3DScene s;
    std::mt19937 rng(77);
    auto fill = [&](std::vector<R3DVertex>& list, size_t count) {
        list.resize(count);
        for (size_t i = 0; i < count; i++) {
            R3DVertex& x = list[i];
            x.pos[0] = float(i), x.prev[0] = float(i) - 2;
            x.color = uint32_t(rng());
            // (runs of one material, some new ones farther on, and most seen before)
            if (i % 300 == 0) x.tex = uint32_t(rng() % (1 + i / 400));
            else x.tex = list[i - 1].tex;
        }
    };
    fill(s.vertices, 90001);
    ViewBacks backs;
    fill(backs.vertices, 30001);
    nico::Frame f;
    f.vertices.reserve(10);
    std::vector<uint8_t> changed;
    real3d_to_frame(s, backs, {}, f, 1.0f, &changed);
    CHECK(f.vertices.size() == 120002 && changed.size() == (120002 + 2) / 3);
    std::vector<uint32_t> order;   // the textures, as they first came
    size_t wrong = 0;
    for (size_t i = 0; i < f.vertices.size(); i++) {
        const R3DVertex& x = i < s.vertices.size() ? s.vertices[i] : backs.vertices[i - s.vertices.size()];
        auto it = std::find(order.begin(), order.end(), x.tex);
        if (it == order.end()) it = order.insert(it, x.tex);
        const nico::Vertex& v = f.vertices[i];
        wrong += v.material != uint32_t(it - order.begin()) || v.source != i || v.color != x.color || v.pos[0] != x.pos[0] || v.moved[0] != 2;
    }
    CHECK(wrong == 0 && f.materials.size() == order.size() && order.size() > 100);
    for (size_t i = 0; i < order.size() && i < f.materials.size(); i++) wrong += f.materials[i].texture != order[i];
    CHECK(wrong == 0);
}

static size_t count_flag(const ::R3DScene& s, uint32_t flag) {
    size_t n = 0;
    for (const ::R3DVertex& x : s.vertices) n += (x.flags & flag) != 0;
    return n;
}

// A game's polygon flags as the engine's renderer gets them: those every
// game of the board has, bit for bit; of the marks, the world's and an
// actor's; the one that keeps shadows off, where the game has it (The Lost
// World has not); and Sega Rally 2's cars. The rest is the game's own
// renderer's (bit 17 is an explosion in Star Wars Trilogy and a drop of rain
// in The Lost World, bit 22 the first one's sand, the top byte how far some
// scenery of the second has faded in). Bit 23 is a particle of Sega Rally
// 2's remade dust, which the engine's renderer draws
static uint32_t engine_flags(uint32_t flags) {
    const bool sr2 = strcmp(game::ID, "sr2") == 0, lw = strcmp(game::ID, "lw") == 0, swt = strcmp(game::ID, "swt") == 0;
    // (Star Wars Trilogy's self-lit surfaces cast no sun shadow: R3D_CASTS_NO_SHADOW)
    return (flags & 0x3FFFu) | (flags & (1u << 16 | 1u << 18)) | (lw ? 0u : flags & (1u << 20)) | (sr2 ? flags & (1u << 17 | 1u << 23) : 0u) |
           (swt && (flags & R3D_LUMINOUS) ? 1u << 21 : 0u);
}
// A vertex the engine's renderer is given against the game's it was made from, but for where it is
static bool same_surface(const ::R3DVertex& d, const R3DVertex& from) {
    return d.flags == engine_flags(from.flags) && d.tex == from.tex && d.color == from.color && d.shade == from.shade &&
           d.fog == from.fog && d.spec == from.spec && d.replace == replacement(from) && memcmp(d.uv, from.uv, sizeof(from.uv)) == 0;
}

static void test_scene() {
    Memory m = test_frame();
    auto state = m.state(42);
    R3DTextureRam ram;
    std::vector<uint16_t> texels(2048 * 2048);
    std::mt19937 rng(5);
    for (auto& t : texels) t = uint16_t(rng());
    ram.load_all(texels);

    R3DSceneBuilder builder;
    game::setup_builder(builder);   // as the adapter
    use_pack(builder, nullptr, &ram);
    R3DScene base;
    builder.build(*state, base);
    // What the adapter relies on: the builder's lists and its record of each model
    CHECK(base.viewports.size() == 1);
    CHECK(base.polygons == 4);
    CHECK(base.vertices.size() == 12);
    if (base.viewports.size() != 1 || base.vertices.size() != 12) return;
    const R3DViewport& v = base.viewports[0];
    CHECK(v.opaque_first == 0 && v.opaque_count == 12 && v.trans_count == 0);
    CHECK(close_to(v.w, 496) && close_to(v.h, 384) && close_to(v.proj[0], 1) && close_to(v.proj[8], 0) && close_to(v.proj[9], 0));
    const auto& instances = builder.instances();
    CHECK(instances.size() == 1 && v.build_index == 0);
    if (instances.size() != 1 || instances[0].size() != 2) {
        CHECK(!"two models");
        return;
    }
    // (siblings are drawn first: B, then A)
    const R3DInstance &b = instances[0][0], &a = instances[0][1];
    CHECK(a.start == MODEL && b.start == MODEL && a.polygons == 2 && a.key != b.key);
    CHECK(b.opaque[0] == 0 && b.opaque[1] == 6 && a.opaque[0] == 6 && a.opaque[1] == 12);
    // The culled faces: each copy's triangle facing away, kept by the game's
    // builder or found by the adapter (view_backs.h), with nothing changed in
    // the frame or in the VROM they were read from
    std::vector<uint8_t> vrom(256, 0x5A);
    const std::vector<uint8_t> vrom_before = vrom;
    const R3DPage model_page = *state->pages.at(0x9800);
    ViewBacks backs;
    view_find_backs(*state, vrom, nullptr, ram, base, instances, backs);
    CHECK(vrom == vrom_before && *state->pages.at(0x9800) == model_page);
    CHECK(backs.vertices.size() == 6 && backs.viewports.size() == 1 && backs.viewport(0).first == 0 && backs.viewport(0).count == 6);
    if (backs.vertices.size() != 6) return;
    {
        const uint32_t *bb = backs.model(0, 0), *ab = backs.model(0, 1);
        CHECK(bb[0] == 0 && bb[1] == 3 && ab[0] == 3 && ab[1] == 6);
        CHECK(backs.model(0, 2)[1] == 0 && backs.model(3, 0)[1] == 0 && backs.viewport(1).count == 0);
        // (A's triangle: below its quad, 20 units ahead)
        for (size_t i = ab[0]; i < ab[1]; i++) CHECK(close_to(backs.vertices[i].pos[2], -20) && backs.vertices[i].pos[1] < -1.5f);
    }
    CHECK(close_to(a.origin[0], 0) && close_to(a.origin[1], 0) && close_to(a.origin[2], -20) && close_to(b.origin[0], 6));
    for (const R3DVertex& x : base.vertices) CHECK(close_to(x.pos[2], -20) && (x.flags & R3D_TEXTURED));
    const uint32_t tex = base.vertices[0].tex;
    CHECK(tex == (TEX_X | TEX_Y << 11));

    // (all a renderer wants of a vertex has to go through the frame: some of
    // it on the quads, as a game's builder would leave it, with the marks
    // that are not every game's: bits 17, 20 and 22 and the top byte)
    const uint32_t OWN_FLAGS = R3D_WORLD | R3D_SMOOTH_U | R3D_INVERT_RGB | 2u << R3D_SHININESS_SHIFT | 1u << 17 | 1u << 20 | 1u << 22 | 0x5Au << 24;
    for (R3DVertex& x : base.vertices) {
        x.flags |= OWN_FLAGS;
        x.fog = 0.25f, x.spec = 0.5f, x.shade = 0.75f;
#if NICO_GAME_PACKS
        x.replace = 3;
#endif
    }
    // ... and of a viewport: its light, its fog, its lamp (the builder's `v` is this one)
    {
        R3DViewport& w = base.viewports[0];
        w.fog_color[0] = 0.1f, w.fog_color[1] = 0.2f, w.fog_color[2] = 0.3f;
        w.fog_density = 0.004f, w.fog_start = 0.05f, w.fog_ambient = 0.6f;
        w.scroll_fog = 0.7f, w.scroll_attenuation = 0.8f, w.fog_attenuation = 0.9f;
        w.spot_fog_color[1] = 1, w.spot_color[0] = 1, w.spot_color[2] = 1;
        w.spot_center[0] = 0.11f, w.spot_center[1] = -0.12f, w.spot_radius[0] = 0.4f, w.spot_radius[1] = 0.3f;
        w.spot_start = 0.02f, w.spot_extent = 12.0f;
        w.ground = -1.5f, w.scenery_far = 570.0f;
        w.camera[0] = 3, w.camera[1] = 4, w.camera[2] = 5;
    }

    // The frame as the engine holds it: the scene's vertices followed by the
    // culled ones, one view, the two models with their parts of its lists and
    // two materials (the quads' texture, the triangles' plain colour)
    nico::Frame frame;
    real3d_to_frame(base, backs, instances, frame);
    CHECK(frame.number == 42 && frame.polygons == 4 && frame.screen_w == SCREEN_W && frame.screen_h == SCREEN_H);
    CHECK(frame.vertices.size() == 18 && frame.views.size() == 1 && frame.models.size() == 2 && frame.materials.size() == 2);
    CHECK(!frame.behind && !frame.over && !frame.texels);   // (the scene has none: the source's to give)
    if (frame.vertices.size() != 18 || frame.views.size() != 1 || frame.models.size() != 2) return;
    const nico::View& view = frame.views[0];
    CHECK(view.follows() && view.role == nico::View::Role::WithWorld && view.source == 0 && view.layer == v.priority);
    CHECK(view.x == v.x && view.y == v.y && view.w == v.w && view.h == v.h);
    CHECK(view.opaque.first == 0 && view.opaque.count == 12 && view.translucent.count == 0);
    CHECK(view.culled.first == 12 && view.culled.count == 6);
    CHECK(view.lens[0] == v.proj[0] && view.lens[1] == v.proj[5] && view.lens[2] == v.proj[8] && view.lens[3] == v.proj[9]);
    CHECK(memcmp(view.light, v.sun, sizeof(v.sun)) == 0 && view.light[2] != 0);
    CHECK(view.light_strength == v.sun_intensity && view.light_strength == 1 && view.ambient == v.ambient && view.ambient > 0.4f);
    CHECK(view.fog.color[1] == 0.2f && view.fog.density == 0.004f && view.fog.start == 0.05f && view.fog.ambient == 0.6f);
    CHECK(view.fog.behind == 0.7f && view.fog.behind_fade == 0.8f && view.lamp.fog_strength == 0.9f && view.lamp.fog_color[1] == 1);
    CHECK(view.lamp.color[0] == 1 && view.lamp.color[1] == 0 && view.lamp.centre[1] == -0.12f && view.lamp.radius[0] == 0.4f);
    CHECK(view.lamp.start == 0.02f && view.lamp.extent == 12.0f && view.ground == -1.5f && view.reach == 570.0f && view.eye[2] == 5);
    const nico::Model &mb = frame.models[0], &ma = frame.models[1];
    CHECK(ma.view == 0 && ma.id == MODEL && ma.key == a.key && mb.key == b.key && ma.polygons == 2);
    CHECK(mb.opaque.first == 0 && mb.opaque.count == 6 && ma.opaque.first == 6 && ma.opaque.count == 6);
    CHECK(mb.culled.first == 12 && mb.culled.count == 3 && ma.culled.first == 15 && ma.culled.count == 3);
    CHECK(ma.translucent.count == 0 && memcmp(ma.origin, a.origin, 12) == 0 && memcmp(mb.axes, b.axes, 36) == 0);
    for (uint32_t i = 0; i < 18; i++) {
        const nico::Vertex& x = frame.vertices[i];
        const R3DVertex& from = i < 12 ? base.vertices[i] : backs.vertices[i - 12];
        CHECK(x.source == i && memcmp(x.pos, from.pos, 12) == 0 && memcmp(x.normal, from.nrm, 12) == 0 && x.color == from.color);
        CHECK(memcmp(x.uv, from.uv, 8) == 0 && x.shade == from.shade);
        const nico::Material& m = frame.material(x);
        CHECK(m.is(nico::Material::Textured) == (i < 12) && m.texture == from.tex && !m.is(nico::Material::Mark));
        CHECK(m.replacement == replacement(from) && m.fog == from.fog && m.specular == from.spec && m.shininess == (i < 12 ? 2 : 0));
        CHECK(m.is(nico::Material::InWorld) == (i < 12) && !m.is(nico::Material::Actor));
        CHECK(m.is(nico::Material::NoShadow) == (i < 12 && strcmp(game::ID, "lw") != 0));
        CHECK(m.is(nico::Material::CastsNoShadow) == (strcmp(game::ID, "swt") == 0 && m.is(nico::Material::SelfLit)));
        CHECK(m.is(nico::Material::SmoothU) == (i < 12) && !m.is(nico::Material::SmoothV) && m.is(nico::Material::Negative) == (i < 12));
        CHECK(m.is(nico::Material::Bodywork) == (i < 12 && strcmp(game::ID, "sr2") == 0));
        CHECK(x.material == (i < 12 ? frame.vertices[0].material : frame.vertices[12].material));
    }
    CHECK(nico::bounds_of(frame, ma, false).vertices == 6);
    nico::Bounds bounds = nico::bounds_of(frame, ma);
    CHECK(bounds.vertices == 9 && bounds.radius > 1.0f && bounds.radius < 3.0f && close_to(bounds.centre[0], 0) && close_to(bounds.centre[2], -20));

    // For the engine's renderer: a frame nothing has touched is the scene
    // the game's builder made, its culled faces after the rest and not drawn
    ::R3DScene drawn;
    nico::frame_to_scene(frame, drawn);
    CHECK(drawn.vertices.size() == 18 && drawn.viewports.size() == 1 && drawn.frame == base.frame && drawn.polygons == base.polygons);
    // (Sega Rally 2's cars alone have their far side beside the scene, for the rays: the view's culled faces)
    const bool cars = strcmp(game::ID, "sr2") == 0;
    CHECK(drawn.backs.size() == (cars ? 6u : 0u) && drawn.moving == 0);
    CHECK(drawn.viewports.size() == 1 && drawn.viewports[0].back_first == 0 && drawn.viewports[0].back_count == drawn.backs.size());
    for (size_t i = 0; i < drawn.backs.size() && i < backs.vertices.size(); i++)
        CHECK(memcmp(drawn.backs[i].pos, backs.vertices[i].pos, 12) == 0 && same_surface(drawn.backs[i], backs.vertices[i]));
    if (drawn.vertices.size() != 18 || drawn.viewports.size() != 1) return;
    for (size_t i = 0; i < 18; i++) {
        const R3DVertex& from = i < 12 ? base.vertices[i] : backs.vertices[i - 12];
        const ::R3DVertex& d = drawn.vertices[i];
        CHECK(memcmp(d.pos, from.pos, 12) == 0 && memcmp(d.nrm, from.nrm, 12) == 0 && same_surface(d, from));
        CHECK(memcmp(d.prev, from.pos, 12) == 0);   // (a still picture)
    }
    CHECK(drawn.vertices[0].flags & ::R3D_WORLD);
    CHECK(((drawn.vertices[0].flags & ::R3D_CAR) != 0) == (strcmp(game::ID, "sr2") == 0) && !(drawn.vertices[0].flags & (1u << 22)));
    {
        const ::R3DViewport& d = drawn.viewports[0];
        CHECK(memcmp(d.proj, v.proj, sizeof(v.proj)) == 0 && memcmp(d.sun, v.sun, sizeof(v.sun)) == 0);
        CHECK(memcmp(d.world_axes, v.world_axes, sizeof(v.world_axes)) == 0 && memcmp(d.camera, v.camera, sizeof(v.camera)) == 0);
        CHECK(memcmp(d.fog_color, v.fog_color, sizeof(v.fog_color)) == 0 && d.fog_density == v.fog_density && d.fog_start == v.fog_start);
        CHECK(d.fog_ambient == v.fog_ambient && d.scroll_fog == v.scroll_fog && d.scroll_attenuation == v.scroll_attenuation);
        CHECK(d.fog_attenuation == v.fog_attenuation && memcmp(d.spot_fog_color, v.spot_fog_color, 12) == 0);
        CHECK(memcmp(d.spot_color, v.spot_color, 12) == 0 && memcmp(d.spot_center, v.spot_center, 8) == 0);
        CHECK(memcmp(d.spot_radius, v.spot_radius, 8) == 0 && d.spot_start == v.spot_start && d.spot_extent == v.spot_extent);
        CHECK(d.priority == v.priority && d.x == v.x && d.y == v.y && d.w == v.w && d.h == v.h && d.ground == v.ground);
        CHECK(d.scenery_far == v.scenery_far && d.world == v.world && d.sun_intensity == v.sun_intensity && d.ambient == v.ambient);
        CHECK(d.opaque_first == 0 && d.opaque_count == 12 && d.trans_count == 0 && d.back_count == (cars ? 6u : 0u));
    }

    // Picking through the adapter's lens, where the game's renderer draws:
    // from the game's camera, in a 4:3 window twice the Model 3 screen
    nico::Layout lay{496, 2, 1, 0, 0, 0};
    nico::Options opt;
    nico::Frame seen, shown;
    nico::Camera cam;
    nico::seen_from(frame, cam, seen);
    float x, y;
    to_window(v, lay, a.origin, x, y);
    CHECK(close_to(x, 496) && close_to(y, 384));
    nico::Pick pick = nico::pick_at(seen, opt, lay, x, y);
    CHECK(pick.hit() && pick.view == 0 && pick.model == 1 && pick.list == 0 && close_to(pick.distance, 20));
    to_window(v, lay, b.origin, x, y);
    pick = nico::pick_at(seen, opt, lay, x, y);
    CHECK(pick.hit() && pick.model == 0 && pick.list == 0);
    // The triangle facing away, below A: not there from the game's camera,
    // which is behind it, but in the wire frame, with the culled faces shown
    const float under_a[3] = {0, -2.3f, -20};
    to_window(v, lay, under_a, x, y);
    CHECK(!nico::pick_at(seen, opt, lay, x, y).hit());
    opt.mode = nico::Shading::Wire;
    pick = nico::pick_at(seen, opt, lay, x, y);
    CHECK(pick.hit() && pick.model == 1 && pick.list == 2);
    opt.culled = false;
    CHECK(!nico::pick_at(seen, opt, lay, x, y).hit());
    opt.culled = true;
    opt.mode = nico::Shading::Normal;
    // The camera moved and turned: A is where the renderer will draw it, in
    // a 4:3 window and in a 16:9 one, where it widens the full-screen viewports
    float up[3];
    nico::world_up(frame, up);
    cam.move(up, 6, 0, 0);
    cam.turn(up, 0.2f, -0.1f);
    cam.move(up, 0.5f, -0.25f, 3);
    nico::seen_from(frame, cam, seen);
    nico::to_show(seen, opt, lay, shown);
    nico::frame_to_scene(shown, drawn);
    const ::R3DViewport& dv = drawn.viewports[0];
    float at[3];
    cam.to_view(a.origin, at);
    to_window(dv, lay, at, x, y);
    pick = nico::pick_at(seen, opt, lay, x, y);
    CHECK(pick.hit() && pick.model == 1 && close_to(pick.distance, -at[2], 1e-2f));
    nico::Layout wide{384.0f * 16 / 9, 2.5f, 1, 0, 0, (384.0f * 16 / 9 - 496) / 2};
    to_window(dv, wide, at, x, y);
    pick = nico::pick_at(seen, opt, wide, x, y);
    CHECK(pick.hit() && pick.model == 1);
    // What the renderer is given of that: the vertices where the camera sees
    // them and still (no previous place), the rest of each as the game made
    // it. The camera is still behind the culled faces: each is a point (its
    // first vertex), of which nothing is drawn
    // (a car's far side is there once more, after the lists and whole, and
    // beside the scene for the rays: where the camera sees it)
    const size_t far_side = cars ? 6 : 0;
    CHECK(drawn.vertices.size() == 18 + far_side && dv.opaque_count == 18 && dv.trans_count == 0);
    CHECK(drawn.backs.size() == far_side && dv.back_first == 0 && dv.back_count == far_side);
    for (size_t i = 0; i < far_side && i < drawn.backs.size(); i++) {
        float p[3];
        cam.to_view(backs.vertices[i].pos, p);
        for (const ::R3DVertex* d : {&drawn.backs[i], &drawn.vertices[18 + i]})
            CHECK(close_to(d->pos[0], p[0]) && close_to(d->pos[1], p[1]) && close_to(d->pos[2], p[2]) && same_surface(*d, backs.vertices[i]));
    }
    for (size_t i = 0; i < 18 && i < drawn.vertices.size(); i++) {
        const ::R3DVertex& d = drawn.vertices[i];
        const R3DVertex& from = i < 12 ? base.vertices[i] : backs.vertices[i - 12];
        float p[3];
        cam.to_view(i < 12 ? from.pos : backs.vertices[(i - 12) / 3 * 3].pos, p);
        CHECK(close_to(d.pos[0], p[0]) && close_to(d.pos[1], p[1]) && close_to(d.pos[2], p[2]) && memcmp(d.prev, d.pos, 12) == 0);
        CHECK(same_surface(d, from));
    }
    // The sun turns with the view: from the camera's own back axis it is straight behind
    nico::Camera round;
    round.turn(up, 3.1415927f, 0);
    nico::seen_from(frame, round, seen);
    nico::to_show(seen, opt, lay, shown);
    nico::frame_to_scene(shown, drawn);
    CHECK(close_to(drawn.viewports[0].sun[2], -v.sun[2]) && close_to(drawn.vertices[0].pos[2], 20));
    // A wider lens is the viewport's projection, and only its two scales
    nico::Camera wide_lens;
    wide_lens.lens = 2;
    nico::seen_from(frame, wide_lens, seen);
    nico::to_show(seen, opt, lay, shown);
    nico::frame_to_scene(shown, drawn);
    for (int k = 0; k < 16; k++) CHECK(drawn.viewports[0].proj[k] == (k == 0 || k == 5 ? v.proj[k] / 2 : v.proj[k]));

    // The view modes as the renderer is given them
    auto show = [&] {
        nico::to_show(seen, opt, lay, shown);
        nico::frame_to_scene(shown, drawn);
    };
    cam.reset();
    nico::seen_from(frame, cam, seen);
    show();
    const size_t whole = 18;   // with the culled faces
    CHECK(drawn.viewports.size() == 1 && drawn.vertices.size() == whole + far_side);
    CHECK(drawn.viewports[0].opaque_first == 0 && drawn.viewports[0].opaque_count == whole && drawn.viewports[0].trans_count == 0);
    CHECK(count_flag(drawn, R3D_LUMINOUS) == 0 && count_flag(drawn, R3D_TEXTURED) == 12 && count_flag(drawn, R3D_INVERT_RGB) == 12);
    opt.culled = false;
    show();
    CHECK(drawn.vertices.size() == 12 + far_side && drawn.viewports[0].opaque_count == 12 && drawn.backs.size() == far_side);
    opt.culled = true;
    // A selected: its 9 vertices tinted, and its outline (4 edges of the
    // quad, 3 of the triangle, 6 vertices each)
    const size_t edges = 7, tinted = 9;
    opt.selected = 1;
    show();
    CHECK(drawn.vertices.size() == whole + edges * 6 + far_side && drawn.viewports[0].opaque_count == whole + edges * 6);
    CHECK(count_flag(drawn, R3D_LUMINOUS) == tinted + edges * 6 && count_flag(drawn, R3D_FIXED_SHADE) == 0);
    CHECK(count_flag(drawn, R3D_TEXTURED) == 12);
    for (size_t i = 0; i < 6; i++) CHECK(!(drawn.vertices[i].flags & R3D_LUMINOUS) && (drawn.vertices[6 + i].flags & R3D_LUMINOUS));
    // (the tinted ones keep their material's all; the lines are the tools' alone)
    CHECK(drawn.vertices[6].tex == tex && drawn.vertices[6].fog == base.vertices[6].fog && drawn.vertices[6].replace == replacement(base.vertices[6]));
    {
        const ::R3DVertex& line = drawn.vertices[whole];
        CHECK(line.flags == (uint32_t(R3D_LUMINOUS) | uint32_t(R3D_MARK)) && line.tex == 0 && line.replace == 0 && line.nrm[2] == 1 && memcmp(line.prev, line.pos, 12) == 0);
    }
    // The tint and the lines as the renderer is given them: orange, and the outline yellow
    {
        uint32_t c = drawn.vertices[6].color;
        CHECK((c & 0xFFFFFF) == 0x40B0FF && (c >> 24) == (base.vertices[6].color >> 24));
        CHECK((drawn.vertices[whole].color & 0xFFFFFF) == 0x30D8FF);
    }
    opt.selected = 7;   // a model that is not there: no selection
    show();
    CHECK(drawn.vertices.size() == whole + far_side && count_flag(drawn, R3D_LUMINOUS) == 0);
    opt.selected = -1;
    opt.mode = nico::Shading::Flat;
    show();
    CHECK(drawn.vertices.size() == whole + far_side && count_flag(drawn, R3D_TEXTURED) == 0 && count_flag(drawn, R3D_ALPHA_TEST | R3D_TEX_ALPHA) == 0);
    // (with its texture goes what only a texture has: the pack's picture, the inverted colours. The rest stays)
    CHECK(count_flag(drawn, R3D_INVERT_RGB) == 0 && count_flag(drawn, R3D_WORLD) == 12);
    for (const ::R3DVertex& d : drawn.vertices) CHECK(d.replace == 0);
    for (size_t i = 0; i < 12; i++) CHECK(drawn.vertices[i].fog == 0.25f && drawn.vertices[i].spec == 0.5f && drawn.vertices[i].shade == 0.75f);
    // A material of a tool's own on a vertex of the game: drawn in exactly
    // its colour, so self-lit, whatever shading the material asks for
    {
        nico::Frame marked = frame;
        nico::Material own;
        own.flags = nico::Material::Mark | nico::Material::OwnShade;
        marked.materials.push_back(own);
        marked.vertices[0].material = uint32_t(marked.materials.size() - 1);
        marked.vertices[0].color = 0xFF3C7830u;
        nico::frame_to_scene(marked, drawn);
        const ::R3DVertex& d = drawn.vertices[0];
        CHECK(d.flags == (uint32_t(R3D_LUMINOUS) | uint32_t(R3D_MARK)) && d.color == 0xFF3C7830u && d.replace == 0 && d.fog == 0);
        CHECK(same_surface(drawn.vertices[1], base.vertices[1]));
    }
    // The wire frame: 2 quads and 2 triangles, lines as wide as 1.2 pixels of the window
    opt.mode = nico::Shading::Wire;
    show();
    CHECK(drawn.vertices.size() == (2 * 4 + 2 * 3) * 6 && drawn.viewports[0].opaque_count == drawn.vertices.size() && drawn.backs.empty());
    CHECK(count_flag(drawn, R3D_LUMINOUS) == drawn.vertices.size() && count_flag(drawn, R3D_TEXTURED) == 0);
    {
        // (the first edge runs along the top of B's quad: its two sides 1.2 pixels apart)
        float x0, y0, x1, y1;
        to_window(v, lay, drawn.vertices[0].pos, x0, y0);
        to_window(v, lay, drawn.vertices[1].pos, x1, y1);
        CHECK(close_to(std::hypot(x1 - x0, y1 - y0), 1.2f, 0.05f));
    }
    opt.solo = 3;
    show();
    CHECK(drawn.viewports.size() == 1 && drawn.vertices.empty() && drawn.viewports[0].opaque_count == 0);
    opt = nico::Options{};

    // The model's textures, read from the frame's texture memory
    namespace real3d = nico::real3d;
    real3d::TextureWord word = real3d::texture_word(tex);
    CHECK(word.x == int(TEX_X) && word.y == int(TEX_Y) && word.w == 32 && word.h == 32 && word.format == 0);
    CHECK(real3d::model_textures(frame, ma).size() == 1 && real3d::model_textures(frame, ma)[0].rgba.empty());   // (no memory yet)
    auto memory = std::make_shared<nico::Texels>();
    memory->w = memory->h = 2048;
    memory->data = texels;
    frame.texels = memory;
    std::vector<real3d::TextureUse> uses = real3d::model_textures(frame, ma);
    CHECK(uses.size() == 1);
    if (uses.size() == 1) {
        CHECK(uses[0].tex == tex && uses[0].triangles == 2 && uses[0].rgba.size() == 32 * 32 * 4);
        uint8_t first[4];
        real3d::decode_texel(texels[TEX_Y * 2048 + TEX_X], 0, first);
        CHECK(memcmp(first, uses[0].rgba.data(), 4) == 0);
        CHECK(real3d::texture_file_name(uses[0].hash).size() == 20);
    }

#if defined(_WIN32) && NICO_GAME_PACKS
    // The engine's name for a texture is the texture packs': a pack that
    // dumps writes <hash>.png for each texture it is asked about
    const char* dump = "adapter_test_textures";
    TexturePack pack;
    pack.init("adapter_test_no_such_folder", dump);
    for (uint32_t format = 0; format < 12; format++) {
        // (other sizes and places too, across the edge of a texture page)
        uint32_t t = ((TEX_X + 96 * format) & 2047) | ((1000 + 40 * format) & 2047) << 11 | (format % 4) << 22 | (format % 3) << 25 | format << 28;
        std::vector<uint8_t> rgba;
        uint64_t hash = real3d::decode_texture(t, *memory, rgba);
        pack.lookup(t, ram);
        std::string file = std::string(dump) + "/" + real3d::texture_file_name(hash);
        FILE* written = fopen(file.c_str(), "rb");
        if (written) fclose(written);
        else printf("format %u: the pack did not write %s\n", format, file.c_str());
        CHECK(written != nullptr);
        remove(file.c_str());
    }
    std::error_code ignored;
    std::filesystem::remove(dump, ignored);
#endif
}

// A model drawn see-through (fading in or out): its culled faces found as
// well, see-through as it is. Where the game's builder keeps them itself,
// what it keeps
static void test_see_through_backs() {
    if (game::KEEPS_BACKS) return;
    Memory m = test_frame(MODEL, nullptr, true);
    auto state = m.state(44);
    R3DTextureRam ram;
    ram.load_all(std::vector<uint16_t>(2048 * 2048));
    R3DSceneBuilder builder;
    game::setup_builder(builder);
    use_pack(builder, nullptr, &ram);
    R3DScene base;
    builder.build(*state, base);
    CHECK(base.viewports.size() == 1 && base.vertices.size() == 12);
    if (base.viewports.size() != 1 || base.vertices.size() != 12) return;
    CHECK(base.viewports[0].opaque_count == 0 && base.viewports[0].trans_count == 12);
    std::vector<uint8_t> vrom;
    ViewBacks backs;
    view_find_backs(*state, vrom, nullptr, ram, base, builder.instances(), backs);
    CHECK(backs.vertices.size() == 6 && backs.model(0, 0)[1] == 3 && backs.model(0, 1)[0] == 3 && backs.model(0, 1)[1] == 6);
    for (const R3DVertex& x : backs.vertices) {
        const uint32_t alpha = x.color >> 24;
        CHECK(close_to(x.pos[2], -20) && x.pos[1] < -1.5f && alpha > 0 && alpha < 0xFF);
    }
    // In the frame, as the view's culled faces, with the alpha they have
    nico::Frame f;
    real3d_to_frame(base, backs, builder.instances(), f);
    CHECK(f.views.size() == 1 && f.views[0].culled.count == 6 && f.views[0].translucent.count == 12);
    if (f.views.size() == 1 && f.views[0].culled.count == 6)
        for (uint32_t k = 0; k < 6; k++) CHECK((f.vertices[f.views[0].culled.first + k].color >> 24) == (backs.vertices[k].color >> 24));
}

// The culled faces of a model kept in ROM: found, and the VROM left as it was
static void test_vrom_backs() {
    std::vector<uint8_t> vrom(VROM_WORDS * 4, 0);
    Memory m = test_frame(VROM_MODEL, &vrom);
    auto state = m.state(43);
    const std::vector<uint8_t> vrom_before = vrom;
    R3DTextureRam ram;
    ram.load_all(std::vector<uint16_t>(2048 * 2048));
    R3DSceneBuilder builder;
    game::setup_builder(builder);
    builder.set_vrom(vrom.data(), vrom.size());
    use_pack(builder, nullptr, &ram);
    R3DScene base;
    builder.build(*state, base);
    CHECK(base.viewports.size() == 1 && base.vertices.size() == 12);
    CHECK(builder.instances().size() == 1 && builder.instances()[0].size() == 2 && builder.instances()[0][0].start == VROM_MODEL);
    ViewBacks backs;
    view_find_backs(*state, vrom, nullptr, ram, base, builder.instances(), backs);
    CHECK(vrom == vrom_before);
    CHECK(backs.vertices.size() == 6 && backs.model(0, 0)[1] == 3 && backs.model(0, 1)[0] == 3 && backs.model(0, 1)[1] == 6);
    for (const R3DVertex& x : backs.vertices) CHECK(close_to(x.pos[2], -20) && x.pos[1] < -1.5f);
    // Without the VROM the models are not there, and nothing is found or written
    std::vector<uint8_t> none;
    R3DSceneBuilder empty;
    game::setup_builder(empty);
    use_pack(empty, nullptr, &ram);
    empty.build(*state, base);
    view_find_backs(*state, none, nullptr, ram, base, empty.instances(), backs);
    CHECK(backs.vertices.empty() && none.empty() && backs.viewports.size() == base.viewports.size());
}

// The dark patch Sega Rally 2 draws under each car, as the frame names it:
// what a renderer that casts the cars' shadows leaves out
static void test_drawn_shadow() {
    const bool sr2 = strcmp(game::ID, "sr2") == 0;
    // (the renderer's extras are on from the first for the game they were
    // made for, and for Star Wars Trilogy, whose side asks for them too)
    CHECK((game_entry().extras != 0) == (sr2 || strcmp(game::ID, "swt") == 0));
    R3DScene scene;
    const uint32_t patch = R3D_WORLD | R3D_LUMINOUS;
    // The patch, then what is like it but for one thing: not in the world,
    // lit, textured, not black, not see-through
    const struct {
        uint32_t flags, color;
        bool is;
    } kinds[] = {{patch, 0xB3000000u, true},          {patch, 0x00000000u, true},  {patch | R3D_NO_SHADOW, 0x40000000u, true},
                 {R3D_LUMINOUS, 0xB3000000u, false},  {R3D_WORLD, 0xB3000000u, false}, {patch | R3D_TEXTURED, 0xB3000000u, false},
                 {patch, 0xB3000001u, false},         {patch, 0xB3010000u, false}, {patch, 0xFF000000u, false}};
    for (const auto& k : kinds)
        for (int c = 0; c < 3; c++) {
            R3DVertex x{};
            x.pos[0] = float(c), x.pos[1] = float(c * c), x.pos[2] = -10;
            x.flags = k.flags, x.color = k.color;
            scene.vertices.push_back(x);
        }
    R3DViewport v{};
    v.w = SCREEN_W, v.h = SCREEN_H;
    v.proj[0] = 1, v.proj[5] = -1;
    v.world = true;
    v.trans_first = 0, v.trans_count = uint32_t(scene.vertices.size());
    scene.viewports.push_back(v);
    nico::Frame frame;
    real3d_to_frame(scene, ViewBacks{}, {}, frame);
    CHECK(frame.vertices.size() == std::size(kinds) * 3 && frame.views.size() == 1);
    if (frame.vertices.size() != std::size(kinds) * 3) return;
    for (size_t i = 0; i < frame.vertices.size(); i++)
        CHECK(frame.material(frame.vertices[i]).is(nico::Material::DrawnShadow) == (sr2 && kinds[i / 3].is));
    // For the renderer: as the game drew them, or the patches with nothing of them to see
    ::R3DScene drawn, bare;
    nico::frame_to_scene(frame, drawn);
    nico::frame_to_scene(frame, bare, false);
    CHECK(drawn.vertices.size() == frame.vertices.size() && bare.vertices.size() == frame.vertices.size());
    if (drawn.vertices.size() != frame.vertices.size() || bare.vertices.size() != frame.vertices.size()) return;
    for (size_t i = 0; i < frame.vertices.size(); i++) {
        const auto& k = kinds[i / 3];
        CHECK(drawn.vertices[i].color == k.color && drawn.vertices[i].flags == engine_flags(k.flags));
        CHECK(bare.vertices[i].color == (sr2 && k.is ? k.color & 0x00FFFFFFu : k.color) && bare.vertices[i].flags == drawn.vertices[i].flags);
    }
}

// A viewport a builder adds with what it draws by itself names the models'
// list of the one it was made from: the models are the first one's, and no
// model has a part of the second one's lists
static void test_shared_models() {
    R3DScene scene;
    for (int k = 0; k < 9; k++) {
        R3DVertex x{};
        x.pos[0] = float(k % 3), x.pos[1] = float(k / 3), x.pos[2] = -10;
        x.color = 0x80FFFFFFu;
        scene.vertices.push_back(x);
    }
    R3DViewport v{};
    v.w = SCREEN_W, v.h = SCREEN_H;
    v.proj[0] = 1, v.proj[5] = -1;
    v.world = true;
    v.build_index = 0;
    v.trans_first = 0, v.trans_count = 3;
    scene.viewports.push_back(v);
    v.world = false;
    v.trans_first = 3, v.trans_count = 6;
    scene.viewports.push_back(v);
    R3DInstance in{};
    in.start = MODEL, in.key = 7, in.polygons = 1;
    in.trans[0] = 0, in.trans[1] = 3;
    const std::vector<std::vector<R3DInstance>> instances = {{in}};
    nico::Frame frame;
    real3d_to_frame(scene, ViewBacks{}, instances, frame);
    CHECK(frame.views.size() == 2 && frame.models.size() == 1);
    if (frame.views.size() != 2 || frame.models.size() != 1) return;
    CHECK(frame.models[0].view == 0 && frame.models[0].id == MODEL && frame.models[0].translucent.first == 0 && frame.models[0].translucent.count == 3);
    CHECK(frame.views[1].translucent.first == 3 && frame.views[1].translucent.count == 6);
    // (each its own list: each its models)
    scene.viewports[1].build_index = 1;
    real3d_to_frame(scene, ViewBacks{}, {{in}, {in}}, frame);
    CHECK(frame.models.size() == 2 && frame.models[1].view == 1 && frame.models[1].translucent.first == 3);
}

#if __has_include("r3d_dust.h")
// Sega Rally 2's remade dust (its builder's r3d_dust.cpp, which only that
// game has): the builder takes the game's flat fan of dust behind a wheel out
// and puts particles in its place, in a viewport of their own after the
// world's. Here the builder's own code makes them, from a fan made by hand as
// the game draws one: a strip on the ground behind a wheel 20 units ahead, in
// a car's viewport, twelve rungs of it from the wheel (the highest u) back.
// `ahead`: how far the wheel has gone on
static R3DScene dust_scene(uint64_t number, float ahead, std::vector<std::vector<R3DInstance>>& instances) {
    R3DScene s;
    s.frame = number;
    constexpr int RUNGS = 12;
    auto corner = [&](int rung, float x) {
        R3DVertex v{};
        v.pos[0] = x, v.pos[1] = -1, v.pos[2] = -20 - ahead + 0.5f * float(rung);
        v.nrm[1] = 1;
        v.uv[0] = 1.0f - 0.05f * float(rung), v.uv[1] = 0;
        v.color = 0x806090B0u;   // (the ground's colour: a light brown)
        v.flags = R3D_TEXTURED | R3D_TEX_ALPHA | R3D_FIXED_SHADE;
        v.tex = 0x1234;
        v.fog = 1;
        memcpy(v.prev, v.pos, sizeof(v.prev));
        s.vertices.push_back(v);
    };
    for (int r = 0; r + 1 < RUNGS; r++) {
        corner(r, -0.3f), corner(r, 0.3f), corner(r + 1, -0.3f);
        corner(r, 0.3f), corner(r + 1, 0.3f), corner(r + 1, -0.3f);
    }
    R3DViewport world{};
    world.w = SCREEN_W, world.h = SCREEN_H;
    world.proj[0] = 1, world.proj[5] = -float(SCREEN_W) / float(SCREEN_H), world.proj[11] = -1;
    world.world = true;
    world.world_axes[0] = world.world_axes[4] = world.world_axes[8] = 1;
    world.camera[2] = -ahead;   // (the camera follows the car)
    world.sun[1] = 1, world.sun_intensity = 0.8f, world.ambient = 0.4f;
    world.fog_density = 0.002f, world.scroll_fog = 0.5f;
    world.build_index = 0;
    R3DViewport car = world;
    car.world = false;
    car.build_index = 1;
    car.trans_first = 0, car.trans_count = uint32_t(s.vertices.size());
    s.viewports = {world, car};
    // The fan's model, in polygon RAM and in the world's own axes
    R3DInstance fan{};
    fan.start = fan.model = 0x4000, fan.key = 9, fan.polygons = 2 * (RUNGS - 1);
    fan.axes[0] = fan.axes[4] = fan.axes[8] = 1;
    fan.origin[2] = -ahead;
    fan.trans[0] = 0, fan.trans[1] = car.trans_count;
    instances = {{}, {fan}};
    return s;
}

static void test_dust() {
    using nico::Material;
    R3DTextureRam ram;
    std::vector<std::vector<R3DInstance>> instances;
    const uint32_t FAN = 66;
    auto fan_alpha = [](const R3DScene& s) {
        uint32_t most = 0;
        for (uint32_t i = 0; i < 66 && i < s.vertices.size(); i++) most = std::max(most, s.vertices[i].color >> 24);
        return most;
    };
    // A frame by itself (the builder as the adapter sets it up): the game's fan
    R3DSceneBuilder builder;
    game::setup_builder(builder);
    R3DScene s = dust_scene(100, 0, instances);
    CHECK(s.vertices.size() == FAN);
    r3d_sr2_dust(s, instances, &ram);
    CHECK(s.viewports.size() == 2 && s.vertices.size() == FAN && fan_alpha(s) == 0x80);

    // The dust remade, as a game that runs has it: the fan is there with
    // nothing of it to see, and the cloud it has left so far is in a viewport
    // after the car's, the world's but for being the world
    r3d_set_sr2_dust(true);
    r3d_sr2_dust(s, instances, &ram);
    CHECK(s.viewports.size() == 3 && s.vertices.size() > FAN && fan_alpha(s) == 0);
    if (s.viewports.size() != 3 || s.vertices.size() <= FAN) {
        game::setup_builder(builder);
        return;
    }
    const R3DViewport& own = s.viewports[2];
    const uint32_t particles = own.trans_count;
    CHECK(!own.world && own.build_index == 0 && own.opaque_count == 0 && own.trans_first == FAN && particles == s.vertices.size() - FAN);
    CHECK(particles >= 6 * 20 && particles % 6 == 0);
    bool puffs = false, lumps = false;
    for (uint32_t i = FAN; i < s.vertices.size(); i++) {
        CHECK(s.vertices[i].flags == (R3D_DUST | R3D_WORLD | R3D_NO_SHADOW));
        ((s.vertices[i].tex & 3) == 0 ? puffs : lumps) = true;
    }
    CHECK(puffs && lumps);

    // In the frame: a view that goes with the world, of particles each with
    // the builder's words about it, and no model has a part of it
    ViewBacks backs;
    backs.viewports.resize(s.viewports.size());
    backs.models = {{}, {{0, 0}}};
    nico::Frame frame;
    real3d_to_frame(s, backs, instances, frame);
    CHECK(frame.views.size() == 3 && frame.vertices.size() == s.vertices.size() && frame.models.size() == 1);
    if (frame.views.size() != 3 || frame.vertices.size() != s.vertices.size() || frame.models.size() != 1) {
        game::setup_builder(builder);
        return;
    }
    const nico::View& view = frame.views[2];
    CHECK(view.role == nico::View::Role::WithWorld && view.layer == frame.views[0].layer && frame.full_width(view));
    CHECK(view.opaque.count == 0 && view.translucent.first == FAN && view.translucent.count == particles && view.culled.count == 0);
    CHECK(view.fog.behind == 0 && view.fog.density == frame.views[0].fog.density && view.light_strength == 0.8f);
    CHECK(frame.models[0].view == 1 && frame.models[0].translucent.first == 0 && frame.models[0].translucent.count == FAN);
    for (uint32_t i = 0; i < frame.vertices.size(); i++) {
        const nico::Vertex& x = frame.vertices[i];
        const Material& m = frame.material(x);
        CHECK(frame.particle(x) == (i >= FAN));
        if (i < FAN) continue;
        CHECK(m.flags == (Material::Particle | Material::InWorld | Material::NoShadow));
        CHECK(m.texture == s.vertices[i].tex && m.specular == s.vertices[i].spec && m.fog == 1 && m.replacement == 0 && x.shade == s.vertices[i].shade);
        CHECK(x.shade >= 0 && x.shade <= 1 && std::fabs(x.uv[0]) == 1 && std::fabs(x.uv[1]) == 1);
    }
    // The renderer is given each as the game's own renderer is
    ::R3DScene drawn;
    nico::frame_to_scene(frame, drawn);
    CHECK(drawn.vertices.size() == s.vertices.size() && drawn.viewports.size() == 3);
    if (drawn.vertices.size() != s.vertices.size() || drawn.viewports.size() != 3) {
        game::setup_builder(builder);
        return;
    }
    for (uint32_t i = FAN; i < s.vertices.size(); i++) {
        const ::R3DVertex& d = drawn.vertices[i];
        CHECK(same_surface(d, s.vertices[i]) && memcmp(d.pos, s.vertices[i].pos, 12) == 0 && memcmp(d.nrm, s.vertices[i].nrm, 12) == 0);
        CHECK(d.flags == (::R3D_DUST | ::R3D_WORLD | ::R3D_NO_SHADOW));
    }
    const ::R3DViewport &w = drawn.viewports[0], &d = drawn.viewports[2];
    CHECK(w.world && !d.world && d.priority == w.priority && d.opaque_count == 0 && d.trans_first == FAN && d.trans_count == particles && d.back_count == 0);
    CHECK(memcmp(d.proj, w.proj, sizeof(d.proj)) == 0 && memcmp(d.sun, w.sun, sizeof(d.sun)) == 0 && d.sun_intensity == w.sun_intensity &&
          d.ambient == w.ambient && d.fog_density == w.fog_density && d.scroll_fog == 0 && w.scroll_fog == 0.5f);
    CHECK(memcmp(d.world_axes, w.world_axes, sizeof(d.world_axes)) == 0 && memcmp(d.camera, w.camera, sizeof(d.camera)) == 0);
    // From a camera of one's own every one of them is turned to it: a puff
    // faces it, a stone's streak (which lies along its flight) as much as it
    // faced the game's
    auto facing = [](const nico::Vertex* q) {   // (-1: too small to have a side)
        float c[3], n[3];
        for (int k = 0; k < 3; k++) c[k] = 0.5f * (q[0].pos[k] + q[2].pos[k]);
        const float e1[3] = {q[1].pos[0] - q[0].pos[0], q[1].pos[1] - q[0].pos[1], q[1].pos[2] - q[0].pos[2]};
        const float e2[3] = {q[2].pos[0] - q[0].pos[0], q[2].pos[1] - q[0].pos[1], q[2].pos[2] - q[0].pos[2]};
        n[0] = e1[1] * e2[2] - e1[2] * e2[1], n[1] = e1[2] * e2[0] - e1[0] * e2[2], n[2] = e1[0] * e2[1] - e1[1] * e2[0];
        const float nl = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), cl = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
        return nl < 1e-9f || cl < 1e-3f ? -1.0f : std::fabs(n[0] * c[0] + n[1] * c[1] + n[2] * c[2]) / (nl * cl);
    };
    nico::Camera cam;
    cam.pos[0] = 15, cam.pos[1] = 4, cam.pos[2] = -18;
    nico::Frame seen;
    nico::seen_from(frame, cam, seen);
    size_t turned = 0;
    for (uint32_t i = FAN; i + 5 < seen.vertices.size(); i += 6) {
        const float was = facing(&frame.vertices[i]), now = facing(&seen.vertices[i]);
        if (was < 0 || now < 0) continue;
        CHECK(std::fabs(now - was) < 1e-2f);
        if ((frame.material(frame.vertices[i]).texture & 3) == 0) CHECK(now > 0.999f);
        turned += memcmp(seen.vertices[i].normal, frame.vertices[i].normal, 12) != 0;
    }
    CHECK(turned >= 20);

    // The next frame of the game, the wheel half a unit on: the cloud goes
    // on (what was raised is still there, older); the same frame built again
    // raises nothing new
    R3DScene next = dust_scene(101, 0.5f, instances);
    r3d_sr2_dust(next, instances, &ram);
    CHECK(next.viewports.size() == 3 && next.viewports[2].trans_count >= 6 * 20);
    const size_t then = next.vertices.size();
    next = dust_scene(101, 0.5f, instances);
    r3d_sr2_dust(next, instances, &ram);
    CHECK(next.vertices.size() == then);
    // Off again (a snapshot's frame built in between): the fan, and nothing kept
    game::setup_builder(builder);
    next = dust_scene(102, 1.0f, instances);
    r3d_sr2_dust(next, instances, &ram);
    CHECK(next.viewports.size() == 2 && next.vertices.size() == FAN && fan_alpha(next) == 0x80);
    real3d_to_frame(next, ViewBacks{}, instances, frame);
    CHECK(frame.views.size() == 2);
    for (const nico::Vertex& x : frame.vertices) CHECK(!frame.particle(x));
}
static const char* const DUST = " of particles";
#else
static void test_dust() {}   // (a game whose builder has no dust of its own)
static const char* const DUST = "";
#endif

// Star Wars Trilogy's builder is told what the game is at (which stage, a
// duel) by the game that runs, before each of its frames; a frame by itself
// is built knowing nothing of it, whatever a game that ran before left said
#if __has_include("r3d_explosions.h")
static void test_alone() {
    r3d_set_swt_stage(3);
    r3d_set_swt_duel(true);
    R3DSceneBuilder b;
    game::setup_builder(b);
    CHECK(r3d_swt_stage() == -1);
}
#else
static void test_alone() {}
#endif

// The door the viewer comes through (frame/source.h): the snapshot's frame
// with all a renderer needs in it, its pictures and its texture memory too
static void test_source() {
    const nico::Game& entry = game_entry();
    CHECK(strcmp(entry.name, game::NAME) == 0 && strcmp(entry.id, game::ID) == 0 && entry.repo[0] && strstr(entry.exe, ".exe"));
    std::unique_ptr<nico::Source> source = entry.source();
    CHECK(source != nullptr);
    if (!source) return;
    nico::Frame f;
    f.number = 9;
    source->frame({}, f);   // nothing open yet: an empty frame
    CHECK(f.number == 0 && f.views.empty() && !f.texels);

    std::mt19937 rng(11);
    Capture c;
    c.state = test_frame().state(4242);
    c.texels.resize(2048 * 2048);
    for (auto& t : c.texels) t = uint16_t(rng());
    c.vram.assign(TILEGEN_SIZE, 0);
    const char* path = "adapter_test_source.bin";
    CHECK(save_capture(path, c));
    std::string note, error;
    CHECK(!source->load_data("adapter_test_no_such_folder", note) && !note.empty());   // (no VROM: the model is in RAM)
    CHECK(!source->set_texture_pack("adapter_test_no_such_folder", 64));
    CHECK(!source->open("adapter_test_no_such_file.bin", error) && !error.empty());
    CHECK(source->open(path, error));
    remove(path);
    source->frame({}, f);
    CHECK(f.number == 4242 && f.views.size() == 1 && f.models.size() == 2 && f.vertices.size() == 18 && f.polygons == 4);
    CHECK(f.texels && f.texels->w == 2048 && f.texels->h == 2048 && f.texels->data == c.texels);
    CHECK(f.behind && f.behind->w == uint32_t(BACK_W) && f.behind->h == uint32_t(SCREEN_H) && f.behind->pixels.size() == size_t(BACK_W) * SCREEN_H);
    CHECK(f.over && f.over->w == uint32_t(SCREEN_W) && f.over->h == uint32_t(SCREEN_H) && f.over->pixels.size() == size_t(SCREEN_W) * SCREEN_H);
    CHECK(source->take_images().empty());
    // The same snapshot again: the same frame, and the same pictures, not copies
    nico::Frame again;
    source->frame(nico::PackUse::all(), again);   // (with a pack that is not there)
    CHECK(again.vertices.size() == f.vertices.size() && again.behind == f.behind && again.over == f.over && again.texels == f.texels);
    for (size_t i = 0; i < f.vertices.size() && i < again.vertices.size(); i++)
        CHECK(memcmp(f.vertices[i].pos, again.vertices[i].pos, 12) == 0 && f.vertices[i].material == again.vertices[i].material);
    // With the renderer casting the sun's shadows: none of its textures has
    // a shadow painted in, so the same frame. A pack with no pictures and
    // nothing painted to leave out is not used
    source->lighting({false, true});
    nico::Frame lit;
    source->frame({}, lit);
    CHECK(lit.vertices.size() == f.vertices.size() && lit.materials.size() == f.materials.size() && source->take_images().empty());
    for (size_t i = 0; i < f.materials.size() && i < lit.materials.size(); i++) CHECK(lit.materials[i].texture == f.materials[i].texture);
    source->lighting({});
    {
        TexturePack none;
        CHECK(!game::pack_for(none, false, false) && !game::pack_for(none, true, false));
    }
    // What the engine's renderer makes of it
    ::R3DScene drawn;
    nico::frame_to_scene(f, drawn);
    std::vector<uint32_t> back, front;
    nico::fit_behind(f.behind.get(), 0xFF000000u, back);
    nico::fit_over(f.over.get(), front);
    CHECK(drawn.viewports.size() == 1 && drawn.viewports[0].opaque_count == 12 && drawn.vertices.size() == 18);
    CHECK(back.size() == size_t(::BACK_W) * ::SCREEN_H && front.size() == size_t(::SCREEN_W) * ::SCREEN_H);
    if (f.behind && back.size() == size_t(::BACK_W) * ::SCREEN_H) {
        // (the screen's own columns are the picture's, wherever its margins end)
        const size_t row = 200, from = (f.behind->w - SCREEN_W) / 2;
        CHECK(memcmp(&back[row * ::BACK_W + ::BACK_MARGIN], &f.behind->pixels[row * f.behind->w + from], SCREEN_W * 4) == 0);
    }
    // A snapshot that cannot be read leaves the one that was open
    CHECK(!source->open("adapter_test_no_such_file.bin", error));
    source->frame({}, again);
    CHECK(again.number == 4242 && again.vertices.size() == 18);
}

// A picture wider than the game's: what the game draws over its whole screen
// is made that wide where the game's own window does it (Sega Rally 2), and
// the race's HUD is told to go out to the sides
static void test_wide() {
    // One quad so near that it covers the whole screen
    Memory m = test_frame();
    m.cullf(NODE_A + 4, 0.9f);
    m.cull(NODE_A + 8, 0);
    Capture c;
    c.state = m.state(77);
    c.texels.assign(2048 * 2048, 0);
    c.vram.assign(TILEGEN_SIZE, 0);
    const char* path = "adapter_test_wide.bin";
    CHECK(save_capture(path, c));
    std::unique_ptr<nico::Source> source = game_entry().source();
    std::string error;
    CHECK(source && source->open(path, error));
    remove(path);
    if (!source) return;
    nico::Frame as_is, wide, back;
    source->frame({}, as_is);
    source->wide(1.5f);
    source->frame({}, wide);
    source->wide(1.0f);
    source->frame({}, back);
    CHECK(as_is.views.size() == 1 && as_is.views[0].opaque.count == 6 && wide.vertices.size() == as_is.vertices.size());
    if (as_is.views.size() != 1 || wide.vertices.size() != as_is.vertices.size() || back.vertices.size() != as_is.vertices.size()) return;
    CHECK(as_is.views[0].role != nico::View::Role::World && as_is.full_width(as_is.views[0]));
    const bool widens = strcmp(game::ID, "sr2") == 0;
    bool to_a_side = false;
    for (uint32_t i = 0; i < as_is.views[0].opaque.count; i++) {
        const float* a = as_is.vertices[as_is.views[0].opaque.first + i].pos;
        const float* w = wide.vertices[wide.views[0].opaque.first + i].pos;
        CHECK(close_to(w[0], a[0] * (widens ? 1.5f : 1.0f)) && w[1] == a[1] && w[2] == a[2]);
        CHECK(memcmp(back.vertices[back.views[0].opaque.first + i].pos, a, 12) == 0);
        to_a_side = to_a_side || std::fabs(a[0]) > 0.5f;
    }
    CHECK(to_a_side);
    // (no HUD in it; The Lost World's top rows are one while their middle is empty)
    const bool lw = strcmp(game::ID, "lw") == 0;
    CHECK(as_is.bands.size() == (lw ? 1u : 0u) && wide.bands == as_is.bands);

    // The same frame with models that do not fill the screen: none is touched
    c.state = test_frame().state(78);
    CHECK(save_capture(path, c));
    CHECK(source->open(path, error));
    remove(path);
    source->frame({}, as_is);
    source->wide(1.5f);
    source->frame({}, wide);
    CHECK(as_is.vertices.size() == 18 && wide.vertices.size() == 18);
    for (size_t i = 0; i < as_is.vertices.size() && i < wide.vertices.size(); i++)
        CHECK(memcmp(as_is.vertices[i].pos, wide.vertices[i].pos, 12) == 0);

    // A race's HUD on the picture over the views, the rev counter's needle in a small viewport under its dial
    R3DScene scene;
    scene.vertices.resize(3);
    R3DViewport world, needle;
    world.opaque_count = 3;
    needle.x = 16, needle.y = 272, needle.w = 96, needle.h = 96;
    needle.opaque_count = 3;
    scene.viewports = {world, needle};
    auto over = std::make_shared<nico::Picture>();
    over->w = SCREEN_W, over->h = SCREEN_H;
    over->pixels.assign(size_t(SCREEN_W) * SCREEN_H, 0u);
    auto fill = [&](int x0, int x1, int y0, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) over->pixels[size_t(y) * SCREEN_W + x] = 0xFFFFFFFFu;
    };
    fill(16, 130, 16, 60), fill(366, 480, 16, 70), fill(16, 200, 280, 370), fill(330, 480, 340, 370);
    nico::Frame f;
    f.screen_w = SCREEN_W, f.screen_h = SCREEN_H;
    f.bands = {{1, 2, 3, 4}};   // (whatever it had)
    Layers layers;
    screen_to_frame(&scene, layers, f);   // no picture over the views
    CHECK(f.bands.empty());
    layers.over = over;
    f.bands = {{1, 2, 3, 4}};
    screen_to_frame(nullptr, layers, f);   // no 3D yet: the picture, and no bands
    CHECK(f.over == over && f.bands.empty());
    screen_to_frame(&scene, layers, f);
    if (strcmp(game::ID, "sr2") == 0) {
        CHECK(f.bands.size() == 3);
        int splits[3], rows[3];
        CHECK(nico::bands_to_splits(f, splits, rows) && splits[0] == 138 && splits[1] == 362 && splits[2] == 232);
        CHECK(rows[0] == 128 && rows[1] == 200 && rows[2] == 264);
        nico::View gauge;
        gauge.x = needle.x, gauge.y = needle.y, gauge.w = needle.w, gauge.h = needle.h;
        CHECK(f.side_of(gauge) == -1);
        // Without the needle (the results after the race): as it is
        scene.viewports[1].opaque_count = 0;
        screen_to_frame(&scene, layers, f);
        CHECK(f.bands.empty());
        scene.viewports[1].opaque_count = 3;
        // With the pack's letters and pictures taken out of the picture, the
        // rule reads the picture as it was whole
        auto holed = std::make_shared<nico::Picture>(*over);
        for (int y = 16; y < 60; y++)
            for (int x = 16; x < 130; x++) holed->pixels[size_t(y) * SCREEN_W + x] = 0;
        layers.over = holed;
        screen_to_frame(&scene, layers, f);
        CHECK(f.bands.empty() && f.over == holed);
        layers.whole = over;
        screen_to_frame(&scene, layers, f);
        CHECK(f.bands.size() == 3 && f.over == holed);
    } else if (lw) {
        // The Lost World: the top rows, each half to its side, whatever the
        // 3D is, as the renderer's shader takes them
        CHECK(f.bands.size() == 1 && f.bands[0] == (nico::Band{0, 32, 248, 248}));
        int splits[3], rows[3];
        CHECK(nico::bands_to_splits(f, splits, rows) && splits[0] == 248 && splits[1] == 248 && splits[2] == 0);
        CHECK(rows[0] == 32 && rows[1] == 32 && rows[2] == SCREEN_H);
        scene.viewports.clear();
        screen_to_frame(&scene, layers, f);
        CHECK(f.bands.size() == 1);
        // Not while their middle is taken (rows 0 to 35, columns 160 to 335:
        // a twentieth of it is 316 pixels): a boss's name plate, a picture
        auto plate = std::make_shared<nico::Picture>(*over);
        auto paint = [&](int x0, int x1, int y0, int y1) {
            for (int y = y0; y < y1; y++)
                for (int x = x0; x < x1; x++) plate->pixels[size_t(y) * SCREEN_W + x] = 0xFF2040FFu;
        };
        paint(200, 279, 10, 14);   // 316 pixels
        layers.over = plate;
        screen_to_frame(&scene, layers, f);
        CHECK(f.bands.size() == 1);
        paint(279, 280, 10, 11);   // one more
        screen_to_frame(&scene, layers, f);
        CHECK(f.bands.empty());
        plate->pixels.assign(plate->pixels.size(), 0u);
        paint(0, 160, 0, 36), paint(336, SCREEN_W, 0, 36), paint(160, 336, 36, 80);   // (all around it: none of it counts)
        screen_to_frame(&scene, layers, f);
        CHECK(f.bands.size() == 1);
        // With the pack's letters taken out of the picture, the rule reads
        // the picture as it was whole
        layers.whole = over;
        paint(160, 336, 0, 36);
        screen_to_frame(&scene, layers, f);
        CHECK(f.bands.size() == 1 && f.over == plate);
        layers.whole = plate, layers.over = over;
        screen_to_frame(&scene, layers, f);
        CHECK(f.bands.empty() && f.over == over);
        // (a picture of another size: no rule)
        auto small = std::make_shared<nico::Picture>();
        small->w = 64, small->h = 64;
        small->pixels.assign(64 * 64, 0u);
        layers.whole = nullptr, layers.over = small;
        screen_to_frame(&scene, layers, f);
        CHECK(f.bands.empty());
    } else {
        CHECK(f.bands.empty());
    }
}

// The black bars of a game's cinematics: polygons over the scene, as wide as
// the game's screen, which the game's own program takes out. The builder as
// the adapter sets it up folds each into a point, and every list is as long
// as with them in
static void test_bars() {
    Memory m = test_frame();
    // A second viewport, drawn over the first, with one model: a black quad
    // without a texture across the top of the screen (at 20 units ahead the
    // screen is 40 across and 31 down)
    constexpr uint32_t VIEWPORT_2 = VIEWPORT + 0x40, NODE_C = 0x380, BAR = 0x480;
    m.cull(VIEWPORT + 0x01, VIEWPORT_2);
    m.cull(VIEWPORT_2 + 0x00, 1 << 3);         // priority 1
    m.cull(VIEWPORT_2 + 0x01, 0x01000000);
    m.cull(VIEWPORT_2 + 0x02, NODE_C);
    m.cullf(VIEWPORT_2 + 0x04, -1.0f);
    m.cullf(VIEWPORT_2 + 0x07, 1.0f);
    m.cullf(VIEWPORT_2 + 0x08, 0.5f);
    m.cullf(VIEWPORT_2 + 0x09, 0.5f * 496.0f / 384.0f);
    m.cullf(VIEWPORT_2 + 0x0A, 0.5f);
    m.cullf(VIEWPORT_2 + 0x0B, 0.5f);
    m.cull(VIEWPORT_2 + 0x14, (496 * 4) | (384 * 4) << 16);
    m.cull(VIEWPORT_2 + 0x16, MATRICES);
    m.cull(VIEWPORT_2 + 0x17, LODS);
    m.cull(VIEWPORT_2 + 0x24, 0x8000);
    m.cull(NODE_C + 0, 0x11);
    m.cull(NODE_C + 3, 0x7F << 12);
    m.cullf(NODE_C + 4, 20.0f);
    m.cullf(NODE_C + 5, 0.0f);
    m.cullf(NODE_C + 6, 0.0f);
    m.cull(NODE_C + 7, 0x01000000 | BAR);
    m.cull(NODE_C + 8, 0);
    uint32_t p = BAR;
    for (uint32_t word : {0x40u, normal(-1.0f) | 0x02 | 0x04, 0u, 0u, 0u, 0u, 0x800000u}) m.poly(p++, word);
    const float corners[4][2] = {{-19.5f, -17}, {19.5f, -17}, {19.5f, -11}, {-19.5f, -11}};   // (z is down)
    for (const auto& c : corners) {
        m.poly(p++, coord(0));
        m.poly(p++, coord(c[0]));
        m.poly(p++, coord(c[1]));
        m.poly(p++, 0);
    }
    auto state = m.state(9);
    R3DTextureRam ram;
    ram.load_all(std::vector<uint16_t>(2048 * 2048));

    R3DSceneBuilder left_in, adapters;
    game::setup_builder(left_in);
    left_in.set_remove_letterbox(false);
    use_pack(left_in, nullptr, &ram);
    game::setup_builder(adapters);
    use_pack(adapters, nullptr, &ram);
    R3DScene with, without;
    left_in.build(*state, with);
    adapters.build(*state, without);
    CHECK(with.viewports.size() == 2 && without.viewports.size() == 2 && with.vertices.size() == 18 && without.vertices.size() == 18);
    if (with.viewports.size() != 2 || without.viewports.size() != 2 || with.vertices.size() != 18 || without.vertices.size() != 18) return;
    const R3DViewport &bar = with.viewports[1], &gone = without.viewports[1];
    CHECK(bar.priority == 1 && bar.opaque_count == 6 && gone.opaque_count == 6 && gone.opaque_first == bar.opaque_first);
    CHECK(left_in.instances().size() == 2 && adapters.instances().size() == 2);
    if (bar.opaque_count != 6 || gone.opaque_count != 6 || gone.opaque_first != bar.opaque_first) return;
    auto area = [](const R3DVertex* t) {
        return std::fabs((t[1].pos[0] - t[0].pos[0]) * (t[2].pos[1] - t[0].pos[1]) - (t[2].pos[0] - t[0].pos[0]) * (t[1].pos[1] - t[0].pos[1]));
    };
    for (uint32_t t = 0; t < 6; t += 3) {
        CHECK((with.vertices[bar.opaque_first + t].color & 0xFFFFFFu) == 0 && area(&with.vertices[bar.opaque_first + t]) > 100);
        CHECK(area(&without.vertices[gone.opaque_first + t]) == 0);
        CHECK(memcmp(without.vertices[gone.opaque_first + t].pos, with.vertices[bar.opaque_first + t].pos, 12) == 0);
    }
    // (the scene under them is as it was)
    for (uint32_t i = 0; i < 12; i++) CHECK(memcmp(with.vertices[i].pos, without.vertices[i].pos, 12) == 0);

    // The frame: the same models with the same counts, and the culled faces
    // found all the same (a second build, where the builder keeps none)
    std::vector<uint8_t> vrom(256, 0);
    ViewBacks backs;
    view_find_backs(*state, vrom, nullptr, ram, without, adapters.instances(), backs);
    nico::Frame frame;
    real3d_to_frame(without, backs, adapters.instances(), frame);
    CHECK(frame.views.size() == 2 && frame.models.size() == 3 && frame.views[1].opaque.count == 6 && frame.views[0].culled.count == 6);
    if (frame.models.size() == 3) CHECK(frame.models[2].view == 1 && frame.models[2].id == BAR && frame.models[2].opaque.count == 6);
}

// What a game says goes out with a side of a wider picture, in a view that
// takes the whole screen (The Lost World's ammunition): the frame has it
// moved across by what the sides go out, wherever it is in depth
static void test_sides() {
    const bool lw = strcmp(game::ID, "lw") == 0;
    R3DScene s;
    R3DViewport whole, small;
    for (R3DViewport* v : {&whole, &small}) {
        memset(v->proj, 0, sizeof(v->proj));
        v->proj[0] = 1.25f, v->proj[5] = 1.6f, v->proj[11] = -1;
        v->x = 0, v->y = 0, v->w = SCREEN_W, v->h = SCREEN_H;
    }
    small.x = 16, small.w = 96;
    whole.opaque_first = 0, whole.opaque_count = 3, whole.trans_first = 3, whole.trans_count = 3;
    small.opaque_first = 6, small.opaque_count = 3;
    s.viewports = {whole, small};
    s.vertices.resize(9);
    const uint32_t LEFT = 1u << 14, RIGHT = 1u << 15;   // (the builder's marks: R3D_HUD_LEFT, R3D_HUD_RIGHT)
    const uint32_t flags[9] = {LEFT, RIGHT, 0, RIGHT, LEFT, LEFT, LEFT, RIGHT, 0};
    for (int i = 0; i < 9; i++) {
        s.vertices[i].pos[0] = float(i) - 4, s.vertices[i].pos[1] = float(i % 3), s.vertices[i].pos[2] = -10.0f - float(i);
        s.vertices[i].flags = flags[i];
    }
    ViewBacks backs;   // (one culled face in the whole view)
    backs.vertices.assign(3, s.vertices[1]);
    backs.viewports = {{0, 3}, {0, 0}};
    CHECK(game::side(s.vertices[0]) == (lw ? -1 : 0) && game::side(s.vertices[1]) == (lw ? 1 : 0) && game::side(s.vertices[2]) == 0);

    nico::Frame as_is, wide, widest;
    real3d_to_frame(s, backs, {}, as_is);
    real3d_to_frame(s, backs, {}, wide, 1.25f);     // 620 pixels: the sides are 62 out
    real3d_to_frame(s, backs, {}, widest, 2.0f);    // wider than 16:9: as far as there
    CHECK(as_is.vertices.size() == 12 && wide.vertices.size() == 12 && widest.vertices.size() == 12);
    if (as_is.vertices.size() != 12 || wide.vertices.size() != 12 || widest.vertices.size() != 12) return;
    const float furthest = (SCREEN_H * 16.0f / 9.0f - SCREEN_W) / 2;
    CHECK(close_to(nico::sides_out(SCREEN_W, SCREEN_H, 620), 62) && close_to(nico::sides_out(SCREEN_W, SCREEN_H, 992), furthest) &&
          nico::sides_out(SCREEN_W, SCREEN_H, SCREEN_W) == 0 && nico::sides_out(SCREEN_W, SCREEN_H, 400) == 0);
    for (size_t i = 0; i < 12; i++) {
        const R3DVertex& from = i < 9 ? s.vertices[i] : backs.vertices[i - 9];
        CHECK(memcmp(as_is.vertices[i].pos, from.pos, 12) == 0);
        const int side = i >= 6 && i < 9 ? 0 : game::side(from);   // (the small view's keep their place: the view itself may go)
        const std::pair<const nico::Frame*, float> wider[] = {{&wide, 62.0f}, {&widest, furthest}};
        for (const auto& [frame, by] : wider) {
            const float* pos = frame->vertices[i].pos;
            CHECK(pos[1] == from.pos[1] && pos[2] == from.pos[2]);
            if (!side) CHECK(pos[0] == from.pos[0]);
            // On the screen: `by` pixels of the game's, in the view as it is drawn (to_window)
            nico::Layout lay;
            lay.view_w = frame == &wide ? 620.0f : 992.0f;
            lay.game_x0 = (lay.view_w - SCREEN_W) / 2;
            float x0, y0, x1, y1;
            to_window(s.viewports[0], lay, from.pos, x0, y0);
            to_window(s.viewports[0], lay, pos, x1, y1);
            CHECK(close_to(x1 - x0, float(side) * by, 0.01f) && close_to(y1, y0));
        }
    }
    if (lw) CHECK(wide.vertices[0].pos[0] < as_is.vertices[0].pos[0] && wide.vertices[1].pos[0] > as_is.vertices[1].pos[0]);
}

// A tile generator's memory with one layer over the 3D image (A, 4 bits a
// pixel, not scrolled), every cell of it empty
static std::vector<uint8_t> test_vram() {
    std::vector<uint8_t> vram(TILEGEN_SIZE, 0);
    auto put = [&](uint32_t at, uint32_t v) { memcpy(&vram[at], &v, 4); };
    put(0x180000 + 0x60, 0x80000000u);          // layer A on
    put(0x180000 + 0x20, 1u << 8 | 1u << 12);   // ... over the 3D image, 4 bits a pixel
    for (int y = 0; y < SCREEN_H; y++) put(0xF7000 + 4 * uint32_t(y), 0xFFFF0000u);   // A, not A', on every column
    // Colours 1, 2 and 3 of the tiles' palette (0x10): red, green, blue; colour 0 shows nothing
    put(0x100000, 0x8000), put(0x100000 + 0x10 * 4, 0x8000);
    put(0x100000 + 0x11 * 4, 0x001F), put(0x100000 + 0x12 * 4, 0x03E0), put(0x100000 + 0x13 * 4, 0x7C00);
    return vram;
}
// ... a cell of it showing the tile whose name table entry is `e`
// (0x10 | n: the pattern 32 + 2 n, with that palette)
static void set_cell(std::vector<uint8_t>& vram, int cx, int cy, uint32_t e) {
    uint32_t word;
    const size_t at = 0xF8000 + size_t(cy * 32 + cx / 2) * 4;
    memcpy(&word, &vram[at], 4);
    word = (cx & 1) ? (word & 0xFFFF0000u) | e : (word & 0xFFFFu) | e << 16;
    memcpy(&vram[at], &word, 4);
}

// The game's skies drawn anew: what the game's own renderer is told of them
// (the sky coordinates of its tilegen.h) read as a frame's drawn skies, and,
// where the game's own code finds skies (The Lost World), a sky layer made
// by hand taken through it
static void test_skies() {
    using nico::Skies;
    const size_t PIXELS = size_t(BACK_W) * SCREEN_H;
    std::vector<uint32_t> coords(size_t(TileGen::SKY_COORDS_W) * TileGen::SKY_COORDS_H, 0u);
    uint32_t ids[Skies::MOST] = {0, 0, 0, 0, 0, 0, 41, 42};
    CHECK(TileGen::SKY_COORDS_W == BACK_W && TileGen::SKY_COORDS_H > SCREEN_H && !coords_to_skies(coords.data(), ids));
    // (BGRA: A set where a sky shows; x's low bits in R, y's in G; in B the
    // ninth bits, the slot << 2, the pair 32, upper 64, drawn anew 128)
    auto texel = [](uint32_t x, uint32_t y, uint32_t slot, uint32_t pair, bool upper, bool drawn) {
        return 0xFF000000u | (x & 255) << 16 | (y & 255) << 8 | slot << 2 | pair << 5 | (upper ? 0x40u : 0u) | (drawn ? 0x80u : 0u) | (y >> 8) << 1 | x >> 8;
    };
    // A pack's picture in the place of a backdrop: a sky that is that picture
    coords[5] = texel(300, 20, 4, 1, false, false);
    {
        const uint32_t with_one[Skies::MOST] = {0, 0, 0, 0, 40, 0, 41, 42};
        auto one = coords_to_skies(coords.data(), with_one);
        CHECK(one && one->skies.size() == 1 && one->at.size() == PIXELS);
        if (one && one->skies.size() == 1 && one->at.size() == PIXELS) {
            CHECK(one->skies[0].picture && one->skies[0].image == 40 && !one->skies[0].upper && one->skies[0].clear[0] == 0);
            CHECK(one->at[5] == Skies::point(300, 20, 0, 1) && one->at[4] == 0);
        }
    }
    coords[5] = 0;
    coords[size_t(3) * BACK_W + 9] = texel(511, 300, 7, 1, false, true);
    coords[size_t(3) * BACK_W + 10] = texel(0, 301, 7, 0, false, true);
    coords[size_t(1) * BACK_W + 2] = texel(256, 511, 6, 1, true, true);   // (met first: the first of the frame's)
    coords[PIXELS - 1] = texel(1, 2, 5, 0, false, true);                  // (a slot with no picture)
    uint32_t* extra = &coords[PIXELS];
    extra[0] = 0xFF000000u | 0u << 16 | 128u << 8 | 255u;     // the pairs' fades: all the way down, none, all the way up
    extra[1] = 0xFF000000u | 192u << 16 | 64u << 8 | 128u;
    for (uint32_t slot = 5; slot < 8; slot++)
        for (uint32_t b = 0; b < 32; b++)
            extra[8 + slot * 64 + b * 2] = 0xFF000000u | slot << 16 | b, extra[8 + slot * 64 + b * 2 + 1] = 0xFF800000u | slot << 8 | b;
    auto skies = coords_to_skies(coords.data(), ids);
    CHECK(skies && skies->w == uint32_t(BACK_W) && skies->h == uint32_t(SCREEN_H) && skies->at.size() == PIXELS && skies->skies.size() == 3);
    if (skies && skies->skies.size() == 3 && skies->at.size() == PIXELS) {
        CHECK(skies->skies[0].upper && skies->skies[0].image == 41 && !skies->skies[1].upper && skies->skies[1].image == 42 && skies->skies[2].image == 0);
        CHECK(skies->skies[0].clear[0] == 0xFF060000u && skies->skies[0].clear[31] == 0xFF06001Fu && skies->skies[0].lit[31] == 0xFF80061Fu);
        CHECK(skies->skies[1].clear[5] == 0xFF070005u && skies->skies[1].lit[0] == 0xFF800700u && skies->skies[2].clear[1] == 0xFF050001u);
        CHECK(skies->at[size_t(1) * BACK_W + 2] == Skies::point(256, 511, 0, 1) && skies->at[size_t(3) * BACK_W + 9] == Skies::point(511, 300, 1, 1));
        CHECK(skies->at[size_t(3) * BACK_W + 10] == Skies::point(0, 301, 1, 0) && skies->at[PIXELS - 1] == Skies::point(1, 2, 2, 0));
        CHECK(skies->at[5] == 0 && skies->at[0] == 0);
        size_t shown = 0;
        for (uint32_t at : skies->at) shown += at != 0;
        CHECK(shown == 4);
        CHECK(close_to(skies->fade[0][0], -1, 0.01f) && close_to(skies->fade[0][1], 0, 0.001f) && close_to(skies->fade[0][2], 1, 0.01f));
        CHECK(close_to(skies->fade[1][0], 0.5f, 0.01f) && close_to(skies->fade[1][1], -0.5f, 0.01f) && close_to(skies->fade[1][2], 0, 0.001f));
    }

    // A sky as the game has them: layer B, 8 bits a pixel, under the 3D
    // image, its 512 x 512 picture all painted: blue with a paler streak
    // across each tile, and dark trees along its bottom rows (from row 456)
    std::vector<uint8_t> vram = test_vram();
    auto put = [&](uint32_t at, uint32_t v) { memcpy(&vram[at], &v, 4); };
    put(0x180000 + 0x68, 0x80000000u);   // layer B on, not scrolled
    for (int y = 0; y < SCREEN_H; y++) put(0xF7000 + 4 * uint32_t(y), 0xFFFFFFFFu);   // A and B, not A' and B', on every column
    constexpr uint32_t BLUE = 0x20, PALE = 0x21, DARK = 0x22, SKY_TILE = 0x200, TREE_TILE = 0x201, BANK = SKY_TILE & 0x7F00;   // (a tile's high bits choose its 256 colours)
    put(0x100000 + (BANK | BLUE) * 4, 8u | 16u << 5 | 28u << 10);    // (15 bits: red, green, blue from the low ones)
    put(0x100000 + (BANK | PALE) * 4, 28u | 29u << 5 | 30u << 10);
    put(0x100000 + (BANK | DARK) * 4, 1u | 3u << 5 | 1u << 10);
    for (uint32_t fy = 0; fy < 8; fy++) {
        const uint32_t sky_row = fy == 3 ? PALE * 0x01010101u : BLUE * 0x01010101u;
        put(SKY_TILE * 64 + fy * 8, sky_row), put(SKY_TILE * 64 + fy * 8 + 4, sky_row);
        put(TREE_TILE * 64 + fy * 8, DARK * 0x01010101u), put(TREE_TILE * 64 + fy * 8 + 4, BLUE * 0x01010101u);   // (half of each tile)
    }
    for (uint32_t ty = 0; ty < 64; ty++)
        for (uint32_t pair = 0; pair < 32; pair++) {
            const uint32_t e = ty >= 57 ? TREE_TILE : SKY_TILE;
            put(0xF8000 + 0x2000 * 2 + (ty * 32 + pair) * 4, e << 16 | e);
        }
    ScreenPack screen;
    Layers plain, drawn;
    screen.compose(vram.data(), false, plain);
    CHECK(!plain.skies && plain.behind && plain.behind->w == uint32_t(BACK_W) && plain.behind->pixels.size() == PIXELS);
    if (!plain.behind || plain.behind->pixels.size() != PIXELS) return;
    // (the layer's blue as the game's code shows it: 8, 16 and 28 of 31)
    const uint32_t BLUE_SHOWN = plain.behind->pixels[size_t(100) * BACK_W + BACK_MARGIN + 50];
    CHECK((BLUE_SHOWN >> 24) == 0xFF && ((BLUE_SHOWN >> 16) & 0xFF) / 8 == 8 && ((BLUE_SHOWN >> 8) & 0xFF) / 8 == 16 && (BLUE_SHOWN & 0xFF) / 8 == 28);
    CHECK(screen.take_images().empty());
    screen.compose(vram.data(), false, drawn, true);
#if NICO_GAME_PACKS
    // A pack with a picture for that backdrop (its sky/ folder, the file
    // named after the backdrop's hash as the game's own finder names it): a
    // sharp frame has a sky that is that picture, twice as fine and all of
    // one colour here, at the layer's own points; a frame that is not sharp
    // has nothing of it
    {
        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() / "nico_adapter_test_sky_pack";
        std::error_code ignored;
        fs::remove_all(dir, ignored);
        fs::create_directories(dir / "sky");
        std::vector<uint32_t> plane;
        TileGen::layer_plane(vram.data(), 2, false, plane);   // (layer B, 8 bits a pixel)
        char name[32];
        snprintf(name, sizeof name, "%016llx.png", static_cast<unsigned long long>(fnv1a_words(plane.data(), plane.size())));
        std::vector<uint8_t> paint(size_t(1024) * 1024 * 4);
        for (size_t i = 0; i < paint.size(); i += 4) paint[i] = 200, paint[i + 1] = 100, paint[i + 2] = 50, paint[i + 3] = 255;
        CHECK(png_save((dir / "sky" / name).string(), 1024, 1024, paint.data()));
        ScreenPack with_sky;
        CHECK(with_sky.init(dir.string()) && with_sky.active());
        Layers sharp, flat;
        with_sky.compose(vram.data(), true, sharp);
        CHECK(sharp.skies && sharp.skies->skies.size() == 1 && sharp.skies->at.size() == PIXELS);
        if (sharp.skies && sharp.skies->skies.size() == 1 && sharp.skies->at.size() == PIXELS) {
            const nico::DrawnSky& made = sharp.skies->skies[0];
            CHECK(made.picture && !made.upper && made.image != 0);
            bool everywhere = true;
            for (int y = 0; y < SCREEN_H; y += 7)
                for (int x = 0; x < BACK_W; x += 5)
                    everywhere = everywhere && sharp.skies->at[size_t(y) * BACK_W + size_t(x)] == Skies::point(uint32_t(x - BACK_MARGIN) & 511, uint32_t(y), 0, 1);
            CHECK(everywhere);
            std::vector<nico::Image> images = with_sky.take_images();
            CHECK(images.size() == 1);
            if (images.size() == 1)
                CHECK(images[0].use == nico::Image::Use::Screen && images[0].slot == made.image && images[0].w == 1024 && images[0].h == 1024 &&
                      images[0].rgba.size() == paint.size() && images[0].rgba[0] == 200 && images[0].rgba[1] == 100 && images[0].rgba[2] == 50);
            // (the picture behind has it too, as coarse as the layer: whoever knows of no skies shows that)
            const uint32_t c = sharp.behind->pixels[size_t(10) * BACK_W + BACK_MARGIN + 10];
            CHECK(std::abs(int((c >> 16) & 0xFF) - 200) <= 2 && std::abs(int((c >> 8) & 0xFF) - 100) <= 2 && std::abs(int(c & 0xFF) - 50) <= 2);
        }
        with_sky.compose(vram.data(), false, flat);
        CHECK(!flat.skies && flat.behind && plain.behind && flat.behind->pixels == plain.behind->pixels && with_sky.take_images().empty());
        fs::remove_all(dir, ignored);
    }
#endif
    if (!game::DRAWN_SKIES) {
        // (a game whose own code draws no sky anew: as it was)
        CHECK(!drawn.skies && drawn.behind && plain.behind && drawn.behind->pixels == plain.behind->pixels && screen.take_images().empty());
        return;
    }
    CHECK(drawn.skies && drawn.behind && drawn.behind->pixels.size() == PIXELS);
    if (!drawn.skies || !drawn.behind || drawn.behind->pixels.size() != PIXELS) return;
    const Skies& s = *drawn.skies;
    CHECK(s.skies.size() == 1 && s.w == uint32_t(BACK_W) && s.h == uint32_t(SCREEN_H) && s.at.size() == PIXELS);
    if (s.skies.size() != 1 || s.at.size() != PIXELS) return;
    // Every pixel of the picture behind shows it, at the point of the layer
    // that is there (it is not scrolled, and comes round every 512 pixels)
    bool everywhere = true;
    for (int y = 0; y < SCREEN_H; y += 7)
        for (int x = 0; x < BACK_W; x += 5)
            everywhere = everywhere && s.at[size_t(y) * BACK_W + size_t(x)] == Skies::point(uint32_t(x - BACK_MARGIN) & 511, uint32_t(y), 0, 1);
    CHECK(everywhere && s.at[0] == Skies::point(uint32_t(-BACK_MARGIN) & 511, 0, 0, 1) && s.at[PIXELS - 1] != 0);
    CHECK(s.fade[0][0] == 0 && s.fade[1][2] == 0);
    // Its colours, band by band: the clear sky's is the picture's blue, the
    // lit clouds' a paler one; and where there are only trees, as above them
    const nico::DrawnSky& sky = s.skies[0];
    auto channel = [](uint32_t c, int shift) { return int((c >> shift) & 0xFF); };
    CHECK(!sky.upper && sky.image != 0);
    for (int b = 0; b < nico::DrawnSky::BANDS; b++) {
        CHECK((sky.clear[b] >> 24) == 0xFF && (sky.lit[b] >> 24) == 0xFF);
        for (int shift = 0; shift <= 16; shift += 8) {
            CHECK(std::abs(channel(sky.clear[b], shift) - channel(BLUE_SHOWN, shift)) <= 2);
            CHECK(channel(sky.lit[b], shift) > channel(sky.clear[b], shift));
        }
    }
    // The picture behind has the sky drawn anew, as flat as the screen: no
    // longer the layer's own pixels, and still a sky (more blue than red)
    size_t changed = 0, blue = 0;
    for (size_t i = 0; i < PIXELS; i++) {
        const uint32_t c = drawn.behind->pixels[i];
        changed += c != plain.behind->pixels[i];
        blue += (c >> 24) == 0xFF && channel(c, 0) > channel(c, 16);
    }
    CHECK(changed > PIXELS * 9 / 10 && blue == PIXELS);
    // The game's own picture of it comes once, under the number the sky names: the layer as it was painted
    std::vector<nico::Image> images = screen.take_images();
    CHECK(images.size() == 1 && screen.take_images().empty());
    if (images.size() == 1) {
        const nico::Image& image = images[0];
        CHECK(image.use == nico::Image::Use::Screen && image.slot == sky.image && image.w == 512 && image.h == 512 && image.rgba.size() == 512 * 512 * 4);
        if (image.rgba.size() == 512 * 512 * 4) {
            auto pixel = [&](int x, int y) { return &image.rgba[(size_t(y) * 512 + size_t(x)) * 4]; };
            CHECK(pixel(9, 0)[0] == 8 * 255 / 31 && pixel(9, 0)[1] == 16 * 255 / 31 && pixel(9, 0)[2] == 28 * 255 / 31 && pixel(9, 0)[3] == 255);
            CHECK(pixel(9, 3)[0] == 28 * 255 / 31 && pixel(0, 460)[1] == 3 * 255 / 31 && pixel(4, 460)[2] == 28 * 255 / 31);
        }
    }
    // The same again: the same sky, and its picture is not sent twice; then without: as it was
    Layers again;
    screen.compose(vram.data(), false, again, true);
    CHECK(again.skies && again.skies->skies.size() == 1 && again.skies->skies[0] == sky && again.skies->at == s.at && screen.take_images().empty());
    CHECK(again.behind && again.behind->pixels == drawn.behind->pixels);
    screen.compose(vram.data(), false, again);
    CHECK(!again.skies && again.behind && again.behind->pixels == plain.behind->pixels);
    // In a frame: the layers' skies are the frame's
    nico::Frame f;
    f.screen_w = SCREEN_W, f.screen_h = SCREEN_H;
    screen_to_frame(nullptr, drawn, f);
    CHECK(f.skies == drawn.skies && f.behind == drawn.behind);
    // A picture that is no sky (half of it empty) stays the game's own
    for (uint32_t ty = 0; ty < 32; ty++)
        for (uint32_t pair = 0; pair < 32; pair++) put(0xF8000 + 0x2000 * 2 + (ty * 32 + pair) * 4, 0);
    screen.compose(vram.data(), false, again, true);
    CHECK(!again.skies && screen.take_images().empty());
}

#if NICO_GAME_PACKS
// The 2D with a pack: a letter the pack has a drawing of and a picture it
// has for four cells, one of which the game has changed since
static void test_sharp() {
    namespace fs = std::filesystem;
    const fs::path dir = "adapter_test_pack";
    std::error_code ignored;
    fs::remove_all(dir, ignored);
    fs::create_directories(dir / "text");
    fs::create_directories(dir / "2d");

    std::vector<uint8_t> vram = test_vram();
    // Patterns: 32 the letter (colours 1 and 2), 34 all colour 1, 36 all colour 2
    memset(&vram[32 * 32], 0x12, 32), memset(&vram[34 * 32], 0x11, 32), memset(&vram[36 * 32], 0x22, 32);
    set_cell(vram, 10, 5, 0x10);
    set_cell(vram, 20, 10, 0x11), set_cell(vram, 21, 10, 0x11), set_cell(vram, 20, 11, 0x11), set_cell(vram, 21, 11, 0x12);
    const uint32_t RED = 0xFFFF0000u, GREEN = 0xFF00FF00u, BLUE = 0xFF0000FFu;

    // Without a pack: the board's picture, whole
    ScreenPack none;
    CHECK(!none.init((dir / "nothing").string()) && !none.active());
    Layers plain;
    plain.letters.resize(1), plain.placed.resize(1), plain.fade = 1;
    none.compose(vram.data(), true, plain);
    auto at = [](const Layers& l, int x, int y) { return l.over->pixels[size_t(y) * SCREEN_W + size_t(x)]; };
    CHECK(plain.over && plain.behind && !plain.whole && plain.letters.empty() && plain.placed.empty() && plain.fade == 0);
    if (!plain.over) return;
    CHECK(at(plain, 80, 40) == RED && at(plain, 81, 40) == GREEN && at(plain, 88, 40) == 0 && at(plain, 80, 48) == 0);
    CHECK(at(plain, 160, 80) == RED && at(plain, 175, 95) == GREEN && at(plain, 176, 80) == 0);
    CHECK(none.take_images().empty());

    // The pack: the letter is pattern 32 while it has those pixels (drawing
    // 5 of the sheet; colour 1 at its top, 2 at its bottom, 3 its edge), and
    // a picture for the four cells as they were when all were colour 1
    {
        FILE* f = fopen((dir / "text" / "glyphs.txt").string().c_str(), "w");
        CHECK(f != nullptr);
        if (!f) return;
        fprintf(f, "# a letter\n%x %016llx 5 1 2 3\n", 32u, (unsigned long long)fnv1a_bytes(&vram[32 * 32], 32));
        fclose(f);
        std::vector<uint8_t> sheet(size_t(32) * 16 * 4, 200), picture(size_t(4) * 2 * 4, 90);
        CHECK(png_save((dir / "text" / "atlas.png").string(), 32, 16, sheet.data()));
        CHECK(png_save((dir / "2d" / "dial.png").string(), 4, 2, picture.data()));
        std::vector<uint32_t> was(size_t(SCREEN_W) * SCREEN_H, 0u);
        for (int y = 80; y < 96; y++)
            for (int x = 160; x < 176; x++) was[size_t(y) * SCREEN_W + size_t(x)] = RED;
        std::vector<uint64_t> hashes;
        Pack2D::hash_cells(was.data(), hashes);
        f = fopen((dir / "2d" / "dial.txt").string().c_str(), "w");
        CHECK(f != nullptr);
        if (!f) return;
        fprintf(f, "rect 20 10 2 2\n");
        for (int cell : {10 * 62 + 20, 10 * 62 + 21, 11 * 62 + 20, 11 * 62 + 21}) fprintf(f, "%016llx\n", (unsigned long long)hashes[size_t(cell)]);
        fclose(f);
    }
    ScreenPack pack;
    CHECK(pack.init(dir.string()) && pack.active());
    Layers asked;
    pack.compose(vram.data(), false, asked);   // not asked for: as without
    CHECK(asked.over && asked.over->pixels == plain.over->pixels && asked.behind->pixels == plain.behind->pixels);
    CHECK(!asked.whole && asked.letters.empty() && asked.placed.empty() && pack.take_images().empty());

    Layers sharp;
    pack.compose(vram.data(), true, sharp);
    CHECK(sharp.over && sharp.whole && sharp.letters.size() == 1 && sharp.placed.size() == 1);
    if (!sharp.over || !sharp.whole || sharp.letters.size() != 1 || sharp.placed.size() != 1) return;
    const nico::Letter& l = sharp.letters[0];
    CHECK(l.x == 80 && l.y == 40 && l.glyph == 5 && l.top == RED && l.bottom == GREEN && l.edge == BLUE);
    const nico::Placed& p = sharp.placed[0];
    CHECK(p.x == 160 && p.y == 80 && p.w == 16 && p.h == 16 && p.image != 0 && !p.behind && p.only.empty());
    // The letter's cell and the picture's unchanged cells are left out of
    // the picture; the cell the game changed stays, over the new picture
    size_t differ = 0;
    for (size_t i = 0; i < sharp.over->pixels.size(); i++) {
        const int x = int(i % SCREEN_W), y = int(i / SCREEN_W);
        const bool letter = x >= 80 && x < 88 && y >= 40 && y < 48;
        const bool replaced = x >= 160 && x < 176 && y >= 80 && y < 96 && !(x >= 168 && y >= 88);
        differ += sharp.over->pixels[i] != (letter || replaced ? 0u : plain.over->pixels[i]);
        // ... and the picture as it was whole shows wherever the board's did
        differ += (sharp.whole->pixels[i] >> 24 != 0) != (plain.over->pixels[i] >> 24 != 0);
    }
    CHECK(differ == 0 && at(sharp, 175, 95) == GREEN);
    CHECK(sharp.behind->pixels == plain.behind->pixels);
    // Its pictures, once: the sheet of letters and the one that is placed
    std::vector<nico::Image> images = pack.take_images();
    CHECK(images.size() == 2);
    if (images.size() == 2) {
        const nico::Image& placed = images[0].use == nico::Image::Use::Screen ? images[0] : images[1];
        const nico::Image& sheet = images[0].use == nico::Image::Use::Screen ? images[1] : images[0];
        CHECK(placed.use == nico::Image::Use::Screen && placed.slot == p.image && placed.w == 4 && placed.h == 2 && placed.rgba.size() == 32 && placed.rgba[0] == 90);
        CHECK(sheet.use == nico::Image::Use::Letters && sheet.w == 32 && sheet.h == 16 && sheet.rgba.size() == 32 * 16 * 4 && sheet.rgba[0] == 200);
    }
    Layers again;
    pack.compose(vram.data(), true, again);
    CHECK(again.letters == sharp.letters && again.placed == sharp.placed && again.over->pixels == sharp.over->pixels && pack.take_images().empty());
    // The same pack read again: its pictures are handed over again
    CHECK(pack.init(dir.string()));
    pack.compose(vram.data(), true, again);
    CHECK(again.letters == sharp.letters && again.placed == sharp.placed && pack.take_images().size() == 2);
    // Another pack of the same game (the running game's, beside the
    // snapshots'): the same picture has the same number, and is given too
    ScreenPack other;
    Layers others;
    CHECK(other.init(dir.string()));
    other.compose(vram.data(), true, others);
    CHECK(others.placed == sharp.placed && other.take_images().size() == 2);

    // A pack with pictures and no letters: the picture as it was whole is still told
    {
        const fs::path only_2d = "adapter_test_pack_2d";
        fs::remove_all(only_2d, ignored);
        fs::create_directories(only_2d);
        fs::copy(dir / "2d", only_2d / "2d");
        ScreenPack pictures;
        Layers l2;
        CHECK(pictures.init(only_2d.string()));
        pictures.compose(vram.data(), true, l2);
        CHECK(l2.letters.empty() && l2.placed.size() == 1 && l2.whole && l2.whole->pixels == plain.over->pixels && at(l2, 160, 80) == 0 && at(l2, 80, 40) == RED);
        fs::remove_all(only_2d, ignored);
    }

    // The letter's pattern with other pixels (the game loaded something else
    // there) is no letter; a fade of the layers over the 3D image is the frame's
    vram[32 * 32] = 0x21;
    const uint32_t down = 0x00F0F0F0u;   // (-16 a channel, in steps of 2)
    memcpy(&vram[0x180000 + 0x40], &down, 4);
    pack.compose(vram.data(), true, again);
    CHECK(again.letters.empty() && again.placed.size() == 1 && at(again, 80, 40) != 0);
    CHECK(close_to(again.fade, -32.0f / 255.0f));

    // What the game's own renderer is given, read as a frame's letters and
    // pictures and written back as the engine's renderer takes them: the same
    std::mt19937 rng(5);
    std::vector<uint32_t> cells(size_t(TextHD::ROW_TEXELS) * TextHD::ROWS, 0u);
    for (int i = 0; i < 300; i++) {
        uint32_t* c = &cells[size_t(rng() % (TextHD::CELLS_X * TextHD::CELLS_Y)) * TextHD::CELL_TEXELS];
        const uint32_t glyph = rng() % 2000;
        c[0] = 0xFF000000u | (glyph & 0xFF) << 16 | (glyph >> 8) << 8;
        c[1] = 0xFF000000u | (rng() & 0xFFFFFF), c[2] = 0xFF000000u | (rng() & 0xFFFFFF), c[3] = (rng() & 1) ? 0u : 0xFF000000u | (rng() & 0xFFFFFF);
    }
    uint32_t* list = &cells[size_t(TextHD::CELLS_Y) * TextHD::ROW_TEXELS];
    auto listed = [&](int i, int x0, int y0, int x1, int y1, uint32_t slot, bool behind, bool lit) {
        list[1 + 2 * i] = uint32_t(y1) << 24 | uint32_t(x0) << 16 | uint32_t(y0) << 8 | uint32_t(x1);
        list[2 + 2 * i] = slot << 16 | uint32_t(behind) << 8 | uint32_t(lit);
    };
    listed(0, 2, 34, 14, 46, 3, false, false);   // a dial
    listed(1, 2, 34, 14, 46, 7, false, true);    // ... and its lit state, in three cells
    listed(2, 0, 0, 62, 48, 2, true, false);     // a picture behind the 3D image
    list[0] = 3u << 16;
    for (int cell : {35 * 62 + 3, 35 * 62 + 4, 40 * 62 + 13}) {
        uint32_t* c = &cells[size_t(cell) * TextHD::CELL_TEXELS];
        c[0] = c[2] = c[3] = 0;
        c[1] = 0xFF000000u | 7u << 16;
    }
    {
        // (a letter inside the dial whose top colour reads as the lit state's mark: a letter all the same)
        uint32_t* c = &cells[size_t(44 * 62 + 5) * TextHD::CELL_TEXELS];
        c[0] = 0xFF000000u | 1u << 16;
        c[1] = 0xFF000000u | 7u << 16, c[2] = 0xFF123456u, c[3] = 0;
    }
    const std::vector<uint32_t> same = {0, 1, 2, 3, 4, 5, 6, 7};
    nico::Frame f;
    f.screen_w = SCREEN_W, f.screen_h = SCREEN_H;
    cells_to_sharp(cells.data(), same, same, f.letters, f.placed);
    CHECK(f.placed.size() == 3);
    if (f.placed.size() == 3) {
        CHECK(f.placed[0].image == 3 && f.placed[0].x == 16 && f.placed[0].y == 272 && f.placed[0].w == 96 && f.placed[0].h == 96 && f.placed[0].only.empty());
        size_t lit = 0;
        for (uint8_t on : f.placed[1].only) lit += on;
        CHECK(f.placed[1].image == 7 && f.placed[1].only.size() == 144 && lit == 3 && f.placed[1].only[12 + 1] && f.placed[1].only[6 * 12 + 11]);
        CHECK(f.placed[2].image == 2 && f.placed[2].behind && !f.placed[0].behind && f.placed[2].w == SCREEN_W && f.placed[2].h == SCREEN_H);
    }
    std::vector<uint32_t> back;
    nico::sharp_to_cells(f, [](uint32_t image) { return image; }, back);
    CHECK(back == cells);
    // A slot the pack never told of: that picture is left out, the rest stay
    cells_to_sharp(cells.data(), {0, 1, 2, 3}, same, f.letters, f.placed);
    CHECK(f.placed.size() == 2 && f.placed[0].image == 3 && f.placed[1].image == 2);
    cells_to_sharp(cells.data(), {0, 1, 2, 0, 4, 5, 6, 7}, same, f.letters, f.placed);
    CHECK(f.placed.size() == 2 && f.placed[0].image == 7 && f.placed[1].image == 2);
    // The pictures behind the 3D image have numbers of their own
    cells_to_sharp(cells.data(), same, {0, 1, 90}, f.letters, f.placed);
    CHECK(f.placed.size() == 3 && f.placed[0].image == 3 && f.placed[2].image == 90);
    cells_to_sharp(cells.data(), same, {}, f.letters, f.placed);
    CHECK(f.placed.size() == 2 && !f.placed[0].behind && !f.placed[1].behind);

    // Through the door the viewer uses: the pack is the texture pack's folder
    std::unique_ptr<nico::Source> source = game_entry().source();
    Capture c;
    c.state = test_frame().state(5);
    c.texels.assign(2048 * 2048, 0);
    c.vram = test_vram();
    memset(&c.vram[32 * 32], 0x12, 32);
    set_cell(c.vram, 10, 5, 0x10);
    // (and a picture for the model's texture: the pack's other half)
    auto memory = std::make_shared<nico::Texels>();
    memory->w = memory->h = 2048;
    memory->data = c.texels;
    std::vector<uint8_t> decoded;
    const uint64_t hash = nico::real3d::decode_texture(TEX_X | TEX_Y << 11, *memory, decoded);
    const std::vector<uint8_t> paint(size_t(8) * 8 * 4, 200);
    CHECK(png_save((dir / nico::real3d::texture_file_name(hash)).string(), 8, 8, paint.data()));
    const char* path = "adapter_test_sharp.bin";
    std::string error;
    CHECK(save_capture(path, c) && source && source->set_texture_pack(dir.string(), 64) && source->open(path, error));
    remove(path);
    auto replaced = [](const nico::Frame& frame) {
        size_t n = 0;
        for (const nico::Material& m : frame.materials) n += m.replacement != 0;
        return n;
    };
    const size_t cell = size_t(40) * SCREEN_W + 80;
    nico::Frame with, without;
    source->frame({}, without);
    CHECK(without.letters.empty() && without.over && without.over->pixels[cell] == RED && replaced(without) == 0 && source->take_images().empty());
    // Each half of the pack by itself: its textures leave the 2D the board's, its 2D leaves the textures the game's
    nico::Frame half;
    source->frame({.textures = true}, half);
    CHECK(half.letters.empty() && half.placed.empty() && half.over == without.over);
    images = source->take_images();
#ifdef _WIN32   // (the game's texture pack reads its folder with Windows' own calls)
    CHECK(replaced(half) >= 1 && !images.empty() && images[0].use == nico::Image::Use::Texture && images[0].w == 8 && images[0].h == 8);
#else
    CHECK(replaced(half) == 0 && images.empty());
#endif
    for (const nico::Image& image : images) CHECK(image.use == nico::Image::Use::Texture);
    const size_t painted = replaced(half);
    source->frame({.screen = true}, half);
    CHECK(half.letters.size() == 1 && half.over != without.over && half.over->pixels[cell] == 0 && replaced(half) == 0);
    images = source->take_images();
    CHECK(images.size() == 1 && images[0].use == nico::Image::Use::Letters);
    source->frame(nico::PackUse::all(), with);
    CHECK(with.letters.size() == 1 && with.over && with.over != without.over && with.over->pixels[cell] == 0 && replaced(with) == painted);
    CHECK(source->take_images().empty());   // (both handed over already)
    source->frame(nico::PackUse::all(), without);   // (the same again: the same pictures, not drawn again)
    CHECK(without.over == with.over && without.letters == with.letters);
    source->frame({}, without);
    CHECK(without.letters.empty() && without.over->pixels[size_t(40) * SCREEN_W + 80] == RED);
    fs::remove_all(dir, ignored);
}
#else
static void test_sharp() {}   // (a game whose own code has no pack: game_packs.h)
#endif

// The whole of the memory (whole_world.h): a model the game leaves out for
// being too far away, and one it turned off, each built when asked for
static void test_whole() {
    Memory m = test_frame();
    m.cull(NODE_A + 3, 0u << 12);   // A with the LOD table's first entry...
    for (int k = 0; k < 4; k++) m.cullf(LODS + uint32_t(k) * 2, 1e6f);   // ...that leaves out all that is not huge on screen
    m.cull(NODE_B + 0, 0x11 | 0x300);   // B turned off
    auto state = m.state(7);
    const std::map<uint32_t, R3DPage> before = [&] {
        std::map<uint32_t, R3DPage> copy;
        for (const auto& [key, page] : state->pages) copy[key] = *page;
        return copy;
    }();
    R3DTextureRam ram;
    auto models = [&](const R3DFrameState& s) {
        R3DSceneBuilder builder;
        game::setup_builder(builder);
        use_pack(builder, nullptr, &ram);
        R3DScene scene;
        builder.build(s, scene);
        size_t n = 0;
        for (const auto& list : builder.instances()) n += list.size();
        return n;
    };
    CHECK(models(*state) == 0);
    WholeWorld stats;
    const auto whole = whole_world(state, false, &stats);
    CHECK(models(*whole) == 1 && stats.nodes == 1 && stats.models == 1 && stats.discarded == 0);
    const auto all = whole_world(state, true, &stats);
    CHECK(models(*all) == 2 && stats.nodes == 2 && stats.models == 2 && stats.discarded == 1);
    // (the frame itself as it was: the pages written are copies)
    CHECK(state->pages.size() == before.size());
    for (const auto& [key, page] : state->pages) CHECK(before.count(key) && *page == before.at(key));
    CHECK(models(*state) == 0 && !whole_world(nullptr, true));
}

// The scene graph as text: each node once with where it puts what is below
// it (the view's space: A 20 ahead, B 6 to the right of it; the Real3D's x
// ahead is the view's -z, its y right the view's x), its model, and
// one the game turned off named and not gone into
static void test_report() {
    Memory m = test_frame();
    std::string text = scene_report(*m.state(9));
    auto has = [&](const std::string& part) { return text.find(part) != std::string::npos; };
    CHECK(has("frame 9") && has("VP 0x800000 w 00000000 01000000 00000300"));
    CHECK(has("N 1 0x000300 0x000000 w 00000011") && has("own T 20 0 0 at 0 0 -20 axes 0 0 -1 1 0 0 0 -1 0"));
    CHECK(has("D 2 0x000300 model 0x000400 at 0 0 -20"));
    CHECK(has("N 1 0x000340 0x000000") && has("D 2 0x000340 model 0x000400 at 6 0 -20"));
    m.cull(NODE_B + 0, 0x11 | 0x300);
    text = scene_report(*m.state(9));
    CHECK(has("N 1 0x000340 0x000000 w 00000311") && has(" off\n") && !has("model 0x000400 at 6"));
    // (a loop: each node once, and no more than asked for)
    m.cull(NODE_A + 8, NODE_A);
    text = scene_report(*m.state(9), 5);
    CHECK(has("N 1 0x000300") && !has("stopped"));
    CHECK(scene_report(R3DFrameState{}).find("N ") == std::string::npos);
}

// The game's world numbers in the frame: the viewport hangs from a root whose
// matrix is the camera (turned a quarter about z and moved), the nodes below
// it in the world's numbers. A game whose camera is its world's root has them
// in its views, exact: the model A puts at (20, 0, 0) of the world is where
// those numbers say. The others have none
static void test_game_space() {
    constexpr uint32_t ROOT = 0x380;
    Memory m = test_frame();
    m.cull(VIEWPORT + 0x02, ROOT);
    m.cull(ROOT + 0, 0x02);                // a culling node...
    m.cull(ROOT + 3, 1u | (0x7Fu << 12));  // ...with matrix 1, no LOD
    m.cull(ROOT + 7, NODE_A);
    m.cull(ROOT + 8, 0x01000000);          // (no sibling)
    const float camera[12] = {3, 4, 0, 0, 1, 0, -1, 0, 0, 0, 0, 1};   // (the translation, then rows: x to the right of y...)
    for (uint32_t i = 0; i < 12; i++) m.cullf(MATRICES + 12 + i, camera[i]);
    auto state = m.state(11);
    float origin[3], axes[9];
    CHECK(camera_root(*state, VIEWPORT, origin, axes));
    CHECK(!camera_root(*test_frame().state(11), VIEWPORT, origin, axes));   // (a root with a translation alone: no camera)
    CHECK(below_camera_root(*state, VIEWPORT) == (std::vector<uint32_t>{NODE_A, NODE_B}));   // (A, and its sibling)
    CHECK(below_camera_root(*test_frame().state(11), VIEWPORT).empty());
    R3DTextureRam ram;
    R3DSceneBuilder builder;
    game::setup_builder(builder);
    use_pack(builder, nullptr, &ram);
    R3DScene scene;
    builder.build(*state, scene);
    ViewBacks backs;
    nico::Frame f;
    real3d_to_frame(scene, backs, builder.instances(), f);
    frame_game_space(*state, scene, f);
    CHECK(f.views.size() == 1 && f.models.size() == 2);
    if (f.views.size() != 1 || f.models.size() != 2) return;
    const nico::View& v = f.views[0];
    CHECK(v.game_space == game::CAMERA_ROOT);
    if (!v.game_space) return;
    const float a_world[3] = {20, 0, 0}, b_world[3] = {20, 6, 0};
    float a[3], b[3], back[3];
    CHECK(nico::from_game(v, a_world, a) && nico::from_game(v, b_world, b));
    auto near = [](const float* p, const float* q) { return std::fabs(p[0] - q[0]) + std::fabs(p[1] - q[1]) + std::fabs(p[2] - q[2]) < 1e-3f; };
    // (the builder goes to a node's sibling first: B is the first model)
    CHECK(near(a, f.models[1].origin) && near(b, f.models[0].origin));
    CHECK(nico::to_game(v, f.models[0].origin, back) && near(back, b_world));
}

int adapter_test_main() {
    test_capture_file();
    test_roles();
    test_parts();
    test_scene();
    test_drawn_shadow();
    test_shared_models();
    test_dust();
    test_alone();
    test_vrom_backs();
    test_see_through_backs();
    test_source();
    test_wide();
    test_bars();
    test_sides();
    test_skies();
    test_sharp();
    test_whole();
    test_report();
    test_game_space();
    if (g_failed) return 1;
    printf("adapter (%s): capture file, the frame, the scene for the renderer, a drawn shadow, a builder's own viewport%s, picking, view modes, textures, the source, a wider picture, a cinematic's bars, what goes out to the sides, the skies drawn anew, a pack's letters and pictures, the whole of the memory, its report and the game's world numbers all as expected\n", game::NAME, DUST);
    return 0;
}
