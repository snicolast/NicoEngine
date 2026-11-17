// The capture viewer (viewer/) without a window: a snapshot written and
// read back, and a frame made by hand (a viewport, two copies of a model of
// two polygons) taken through the game's own scene builder, turned into a
// Nico Frame by the Model 3 adapter, put through the free camera, picking and
// the view modes (tests/frame_test.cpp tests those by themselves) and turned
// back into a scene for the game's renderer.
// On Windows it also checks that the viewer names a texture as the texture
// packs do, in each of the twelve texel formats.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>

#include "capture.h"
#include "free_view.h"
#include "game_scene.h"
#include "nico_frame.h"
#include "real3d_frame.h"
#include "textures.h"
#include "tilegen.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "texture_pack.h"
#endif

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

static bool close_to(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

// Real3D memory written word by word, as the game's bus does
struct Memory {
    std::map<uint32_t, std::shared_ptr<R3DPage>> pages;
    void write(uint32_t ppc_addr, uint32_t v) {
        auto& page = pages[ppc_addr >> 16];
        if (!page) {
            page = std::make_shared<R3DPage>();
            page->fill(0);
        }
        memcpy(page->data() + (ppc_addr & 0xFFFC), &v, 4);
    }
    // Culling RAM (word addresses: low below 0x100000, high from 0x800000) and polygon RAM
    void cull(uint32_t addr, uint32_t v) {
        if (addr >= 0x800000) write(0x8E000000 + (addr & 0x3FFFF) * 4, v);
        else write(0x8C000000 + addr * 4, v);
    }
    void cullf(uint32_t addr, float f) {
        uint32_t v;
        memcpy(&v, &f, 4);
        cull(addr, v);
    }
    void poly(uint32_t addr, uint32_t v) { write(0x98000000 + addr * 4, v); }
    std::shared_ptr<R3DFrameState> state(uint64_t frame) const {
        auto s = std::make_shared<R3DFrameState>();
        for (const auto& [key, page] : pages) s->pages[key] = page;
        s->frame = frame;
        return s;
    }
};

// 24-bit fixed point in bits 8-31: a vertex coordinate (11 fraction bits), a face normal (22)
static uint32_t coord(float v) { return uint32_t(int32_t(std::lround(v * 2048.0f))) << 8; }
static uint32_t normal(float v) { return uint32_t(int32_t(std::lround(v * 4194304.0f))) << 8; }

constexpr uint32_t VIEWPORT = 0x800000, MATRICES = 0x100, LODS = 0x200, NODE_A = 0x300, NODE_B = 0x340, MODEL = 0x400;
constexpr uint32_t TEX_X = 32, TEX_Y = 64;
constexpr uint32_t VROM_MODEL = 0x100000 + 0x123, VROM_WORDS = 0x400;   // the same model kept in ROM

// One viewport over the whole screen with a square 90 degree view; two nodes,
// each placing the same model 20 units ahead (B 6 units to the right of A).
// The model: a 2 x 2 textured quad facing the camera and, below it, a
// triangle facing away (one-sided: the back-face test leaves it out). The
// model is in polygon RAM, or in `vrom` at `model`.
// Real3D axes: x ahead, y to the right, z down (docs/real3d_spec.md 4.2)
static Memory test_frame(uint32_t model = MODEL, std::vector<uint8_t>* vrom = nullptr) {
    Memory m;
    m.cull(VIEWPORT + 0x00, 0);            // priority 0
    m.cull(VIEWPORT + 0x01, 0x01000000);   // no next viewport
    m.cull(VIEWPORT + 0x02, NODE_A);
    m.cullf(VIEWPORT + 0x04, -1.0f);       // the sun, towards the camera
    m.cullf(VIEWPORT + 0x07, 1.0f);
    m.cullf(VIEWPORT + 0x08, 0.5f);
    m.cullf(VIEWPORT + 0x09, 0.5f * 496.0f / 384.0f);
    m.cullf(VIEWPORT + 0x0A, 0.5f);
    m.cullf(VIEWPORT + 0x0B, 0.5f);
    m.cull(VIEWPORT + 0x14, (496 * 4) | (384 * 4) << 16);
    m.cull(VIEWPORT + 0x16, MATRICES);
    m.cull(VIEWPORT + 0x17, LODS);
    m.cull(VIEWPORT + 0x24, 0x8000);       // ambient
    // Matrix 0, the coordinate system: no translation, rows of the identity
    m.cullf(MATRICES + 3, 1.0f);
    m.cullf(MATRICES + 7, 1.0f);
    m.cullf(MATRICES + 11, 1.0f);
    auto node = [&](uint32_t addr, float right, uint32_t sibling) {
        m.cull(addr + 0, 0x11);            // a node with a translation
        m.cull(addr + 3, 0x7F << 12);      // no LOD
        m.cullf(addr + 4, 20.0f);
        m.cullf(addr + 5, right);
        m.cullf(addr + 6, 0.0f);
        m.cull(addr + 7, 0x01000000 | model);
        m.cull(addr + 8, sibling);
    };
    node(NODE_A, 0.0f, NODE_B);
    node(NODE_B, 6.0f, 0);
    // (the model's words: in polygon RAM, or in a VROM of VROM_WORDS)
    uint32_t p = model;
    auto put = [&](uint32_t word) {
        if (vrom) memcpy(vrom->data() + size_t(p++ & (VROM_WORDS - 1)) * 4, &word, 4);
        else m.poly(p++, word);
    };
    auto vertex = [&](float x, float y, float z, uint32_t u, uint32_t v) {
        put(coord(x));
        put(coord(y));
        put(coord(z));
        put(u << 16 | v);
    };
    // The quad: its normal towards the camera, colour in the header, a 32 x 32 texture
    put(0x40);
    put(normal(-1.0f) | 0x02);
    put(0);
    put(0);
    put(0xFF804000);
    put(0x80 | (TEX_Y / 32));
    put(0x800000 | 0x400);
    vertex(0, -1, -1, 0, 0);
    vertex(0, 1, -1, 256, 0);
    vertex(0, 1, 1, 256, 256);
    vertex(0, -1, 1, 0, 256);
    // The triangle: its normal away from the camera, untextured, the last polygon
    put(0);
    put(normal(1.0f) | 0x02 | 0x04);
    put(0);
    put(0);
    put(0x20FF2000);
    put(0);
    put(0x800000);
    vertex(0, -1, 2, 0, 0);
    vertex(0, 1, 2, 0, 0);
    vertex(0, 0, 3, 0, 0);
    return m;
}

// Where the renderer draws a point of a viewport (R3DRenderer::record_world)
static void to_window(const R3DViewport& v, const nico::Layout& lay, const float* p, float& x, float& y) {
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
    const char* path = "viewer_test_capture.bin";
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

static size_t count_flag(const R3DScene& s, uint32_t flag) {
    size_t n = 0;
    for (const R3DVertex& x : s.vertices) n += (x.flags & flag) != 0;
    return n;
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
    game::setup_builder(builder);   // as the viewer
    builder.set_texture_pack(nullptr, &ram);
    R3DScene base;
    builder.build(*state, base);
    // What the viewer relies on: the builder's lists and its record of each model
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
    // builder or found by the viewer (view_backs.h), with nothing changed in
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

    // (what a frame does not hold has to reach the renderer all the same:
    // some of it on the quads, as a game's builder would leave it)
    const uint32_t OWN_FLAGS = R3D_WORLD | R3D_NO_SHADOW | R3D_SMOOTH_U | R3D_INVERT_RGB;
    for (R3DVertex& x : base.vertices) {
        x.flags |= OWN_FLAGS;
        x.fog = 0.25f, x.spec = 0.5f, x.shade = 0.75f, x.replace = 3;
    }

    // The frame as the engine holds it: the scene's vertices followed by the
    // culled ones, one view, the two models with their parts of its lists and
    // two materials (the quads' texture, the triangles' plain colour)
    nico::Frame frame;
    real3d_to_frame(base, backs, instances, frame);
    CHECK(frame.number == 42 && frame.polygons == 4 && frame.screen_w == SCREEN_W && frame.screen_h == SCREEN_H);
    CHECK(frame.vertices.size() == 18 && frame.views.size() == 1 && frame.models.size() == 2 && frame.materials.size() == 2);
    if (frame.vertices.size() != 18 || frame.views.size() != 1 || frame.models.size() != 2) return;
    const nico::View& view = frame.views[0];
    CHECK(view.follows() && view.role == nico::View::Role::WithWorld && view.source == 0 && view.layer == v.priority);
    CHECK(view.x == v.x && view.y == v.y && view.w == v.w && view.h == v.h);
    CHECK(view.opaque.first == 0 && view.opaque.count == 12 && view.translucent.count == 0);
    CHECK(view.culled.first == 12 && view.culled.count == 6);
    CHECK(view.lens[0] == v.proj[0] && view.lens[1] == v.proj[5] && view.lens[2] == v.proj[8] && view.lens[3] == v.proj[9]);
    CHECK(memcmp(view.light, v.sun, sizeof(v.sun)) == 0 && view.light[2] != 0);
    const nico::Model &mb = frame.models[0], &ma = frame.models[1];
    CHECK(ma.view == 0 && ma.id == MODEL && ma.key == a.key && mb.key == b.key && ma.polygons == 2);
    CHECK(mb.opaque.first == 0 && mb.opaque.count == 6 && ma.opaque.first == 6 && ma.opaque.count == 6);
    CHECK(mb.culled.first == 12 && mb.culled.count == 3 && ma.culled.first == 15 && ma.culled.count == 3);
    CHECK(ma.translucent.count == 0 && memcmp(ma.origin, a.origin, 12) == 0 && memcmp(mb.axes, b.axes, 36) == 0);
    for (uint32_t i = 0; i < 18; i++) {
        const nico::Vertex& x = frame.vertices[i];
        const R3DVertex& from = i < 12 ? base.vertices[i] : backs.vertices[i - 12];
        CHECK(x.source == i && memcmp(x.pos, from.pos, 12) == 0 && memcmp(x.normal, from.nrm, 12) == 0 && x.color == from.color);
        CHECK(memcmp(x.uv, from.uv, 8) == 0);
        const nico::Material& m = frame.material(x);
        CHECK(m.is(nico::Material::Textured) == (i < 12) && m.texture == (i < 12 ? tex : 0u) && !m.is(nico::Material::Mark));
        CHECK(x.material == (i < 12 ? frame.vertices[0].material : frame.vertices[12].material));
    }
    CHECK(nico::bounds_of(frame, ma, false).vertices == 6);
    nico::Bounds bounds = nico::bounds_of(frame, ma);
    CHECK(bounds.vertices == 9 && bounds.radius > 1.0f && bounds.radius < 3.0f && close_to(bounds.centre[0], 0) && close_to(bounds.centre[2], -20));

    // And back, for the game's renderer: a frame nothing has touched is the
    // scene it was made from, its culled faces after the rest and not drawn
    R3DScene drawn;
    real3d_to_scene(frame, base, backs, drawn);
    CHECK(drawn.vertices.size() == 18 && drawn.viewports.size() == 1 && drawn.frame == base.frame && drawn.polygons == base.polygons);
    if (drawn.vertices.size() != 18 || drawn.viewports.size() != 1) return;
    for (size_t i = 0; i < 18; i++) {
        R3DVertex from = i < 12 ? base.vertices[i] : backs.vertices[i - 12];
        memcpy(from.prev, from.pos, sizeof(from.pos));   // (a still picture)
        CHECK(memcmp(&drawn.vertices[i], &from, sizeof(from)) == 0);
    }
    {
        const R3DViewport& d = drawn.viewports[0];
        CHECK(memcmp(d.proj, v.proj, sizeof(v.proj)) == 0 && memcmp(d.sun, v.sun, sizeof(v.sun)) == 0);
        CHECK(memcmp(d.world_axes, v.world_axes, sizeof(v.world_axes)) == 0 && memcmp(d.camera, v.camera, sizeof(v.camera)) == 0);
        CHECK(memcmp(d.frustum, v.frustum, sizeof(v.frustum)) == 0 && memcmp(d.fog_color, v.fog_color, sizeof(v.fog_color)) == 0);
        CHECK(d.priority == v.priority && d.x == v.x && d.y == v.y && d.w == v.w && d.h == v.h && d.node == v.node);
        CHECK(d.build_index == v.build_index && d.world == v.world && d.sun_intensity == v.sun_intensity && d.ambient == v.ambient);
        CHECK(d.opaque_first == 0 && d.opaque_count == 12 && d.trans_count == 0);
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
    // The triangle facing away, below A: there only with the culled faces shown
    const float under_a[3] = {0, -2.3f, -20};
    to_window(v, lay, under_a, x, y);
    pick = nico::pick_at(seen, opt, lay, x, y);
    CHECK(pick.hit() && pick.model == 1 && pick.list == 2);
    opt.culled = false;
    CHECK(!nico::pick_at(seen, opt, lay, x, y).hit());
    opt.culled = true;
    // The camera moved and turned: A is where the renderer will draw it, in
    // a 4:3 window and in a 16:9 one, where it widens the full-screen viewports
    float up[3];
    nico::world_up(frame, up);
    cam.move(up, 6, 0, 0);
    cam.turn(up, 0.2f, -0.1f);
    cam.move(up, 0.5f, -0.25f, 3);
    nico::seen_from(frame, cam, seen);
    nico::to_show(seen, opt, lay, shown);
    real3d_to_scene(shown, base, backs, drawn);
    const R3DViewport& dv = drawn.viewports[0];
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
    // them and still (no previous place), the rest of each as the game made it
    CHECK(drawn.vertices.size() == 18 && dv.opaque_count == 18 && dv.trans_count == 0);
    for (size_t i = 0; i < drawn.vertices.size(); i++) {
        const R3DVertex &d = drawn.vertices[i], &from = i < 12 ? base.vertices[i] : backs.vertices[i - 12];
        float p[3];
        cam.to_view(from.pos, p);
        CHECK(close_to(d.pos[0], p[0]) && close_to(d.pos[1], p[1]) && close_to(d.pos[2], p[2]) && memcmp(d.prev, d.pos, 12) == 0);
        CHECK(d.flags == from.flags && d.tex == from.tex && d.color == from.color && d.shade == from.shade && d.fog == from.fog);
        CHECK(d.spec == from.spec && d.replace == from.replace);
    }
    // The sun turns with the view: from the camera's own back axis it is straight behind
    nico::Camera round;
    round.turn(up, 3.1415927f, 0);
    nico::seen_from(frame, round, seen);
    nico::to_show(seen, opt, lay, shown);
    real3d_to_scene(shown, base, backs, drawn);
    CHECK(close_to(drawn.viewports[0].sun[2], -v.sun[2]) && close_to(drawn.vertices[0].pos[2], 20));
    // A wider lens is the viewport's projection, and only its two scales
    nico::Camera wide_lens;
    wide_lens.lens = 2;
    nico::seen_from(frame, wide_lens, seen);
    nico::to_show(seen, opt, lay, shown);
    real3d_to_scene(shown, base, backs, drawn);
    for (int k = 0; k < 16; k++) CHECK(drawn.viewports[0].proj[k] == (k == 0 || k == 5 ? v.proj[k] / 2 : v.proj[k]));

    // The view modes as the renderer is given them
    auto show = [&] {
        nico::to_show(seen, opt, lay, shown);
        real3d_to_scene(shown, base, backs, drawn);
    };
    cam.reset();
    nico::seen_from(frame, cam, seen);
    show();
    const size_t whole = 18;   // with the culled faces
    CHECK(drawn.viewports.size() == 1 && drawn.vertices.size() == whole);
    CHECK(drawn.viewports[0].opaque_first == 0 && drawn.viewports[0].opaque_count == whole && drawn.viewports[0].trans_count == 0);
    CHECK(count_flag(drawn, R3D_LUMINOUS) == 0 && count_flag(drawn, R3D_TEXTURED) == 12 && count_flag(drawn, R3D_INVERT_RGB) == 12);
    opt.culled = false;
    show();
    CHECK(drawn.vertices.size() == 12 && drawn.viewports[0].opaque_count == 12);
    opt.culled = true;
    // A selected: its 9 vertices tinted, and its outline (4 edges of the
    // quad, 3 of the triangle, 6 vertices each)
    const size_t edges = 7, tinted = 9;
    opt.selected = 1;
    show();
    CHECK(drawn.vertices.size() == whole + edges * 6 && drawn.viewports[0].opaque_count == whole + edges * 6);
    CHECK(count_flag(drawn, R3D_LUMINOUS) == tinted + edges * 6 && count_flag(drawn, R3D_FIXED_SHADE) == 0);
    CHECK(count_flag(drawn, R3D_TEXTURED) == 12);
    for (size_t i = 0; i < 6; i++) CHECK(!(drawn.vertices[i].flags & R3D_LUMINOUS) && (drawn.vertices[6 + i].flags & R3D_LUMINOUS));
    // (the tinted ones keep what the frame does not hold; the lines are the viewer's alone)
    CHECK(drawn.vertices[6].tex == tex && drawn.vertices[6].fog == base.vertices[6].fog && drawn.vertices[6].replace == base.vertices[6].replace);
    {
        const R3DVertex& line = drawn.vertices[whole];
        CHECK(line.flags == R3D_LUMINOUS && line.tex == 0 && line.replace == 0 && line.nrm[2] == 1 && memcmp(line.prev, line.pos, 12) == 0);
    }
    // The tint and the lines as the renderer shows them (it may brighten what
    // is self-lit): orange, not burned out, and the outline yellow
    {
        float gain = game::LUMINOUS_GAIN;
        uint32_t c = drawn.vertices[6].color;
        CHECK(close_to((c & 255) * gain, 0xFF, 1.0f) && close_to((c >> 8 & 255) * gain, 0xB0, 1.0f) && close_to((c >> 16 & 255) * gain, 0x40, 1.0f));
        CHECK((c >> 24) == (base.vertices[6].color >> 24));
        c = drawn.vertices[whole].color;
        CHECK(close_to((c & 255) * gain, 0xFF, 1.0f) && close_to((c >> 8 & 255) * gain, 0xD8, 1.0f) && close_to((c >> 16 & 255) * gain, 0x30, 1.0f));
    }
    opt.selected = 7;   // a model that is not there: no selection
    show();
    CHECK(drawn.vertices.size() == whole && count_flag(drawn, R3D_LUMINOUS) == 0);
    opt.selected = -1;
    opt.mode = nico::Shading::Flat;
    show();
    CHECK(drawn.vertices.size() == whole && count_flag(drawn, R3D_TEXTURED) == 0 && count_flag(drawn, R3D_ALPHA_TEST | R3D_TEX_ALPHA) == 0);
    // (with its texture goes what only a texture has: the pack's picture, the inverted colours. The rest stays)
    CHECK(count_flag(drawn, R3D_INVERT_RGB) == 0 && count_flag(drawn, R3D_WORLD) == 12);
    for (const R3DVertex& d : drawn.vertices) CHECK(d.replace == 0);
    for (size_t i = 0; i < 12; i++) CHECK(drawn.vertices[i].fog == 0.25f && drawn.vertices[i].spec == 0.5f && drawn.vertices[i].shade == 0.75f);
    // A material of a tool's own on a vertex of the game: drawn in exactly
    // its colour, so self-lit, and with what the renderer adds taken off first
    {
        nico::Frame marked = frame;
        marked.materials.push_back({nico::Material::Mark | nico::Material::OwnShade, 0});
        marked.vertices[0].material = uint32_t(marked.materials.size() - 1);
        marked.vertices[0].color = 0xFF3C7830u;
        real3d_to_scene(marked, base, backs, drawn);
        const R3DVertex& d = drawn.vertices[0];
        float gain = game::LUMINOUS_GAIN;
        CHECK((d.flags & R3D_LUMINOUS) && !(d.flags & (R3D_FIXED_SHADE | R3D_TEXTURED | R3D_INVERT_RGB)) && (d.flags & R3D_WORLD));
        CHECK(close_to((d.color & 255) * gain, 0x30, 1.0f) && close_to((d.color >> 8 & 255) * gain, 0x78, 1.0f) && (d.color >> 24) == 0xFF);
        CHECK(d.replace == 0 && drawn.vertices[1].flags == base.vertices[1].flags && drawn.vertices[1].color == base.vertices[1].color);
    }
    // The wire frame: 2 quads and 2 triangles, lines as wide as 1.2 pixels of the window
    opt.mode = nico::Shading::Wire;
    show();
    CHECK(drawn.vertices.size() == (2 * 4 + 2 * 3) * 6 && drawn.viewports[0].opaque_count == drawn.vertices.size());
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

    // The model's textures
    TextureWord word = texture_word(tex);
    CHECK(word.x == int(TEX_X) && word.y == int(TEX_Y) && word.w == 32 && word.h == 32 && word.format == 0);
    std::vector<TextureUse> uses = model_textures(frame, ma, ram);
    CHECK(uses.size() == 1);
    if (uses.size() == 1) {
        CHECK(uses[0].tex == tex && uses[0].triangles == 2 && uses[0].rgba.size() == 32 * 32 * 4);
        uint8_t first[4];
        decode_texel(texels[TEX_Y * 2048 + TEX_X], 0, first);
        CHECK(memcmp(first, uses[0].rgba.data(), 4) == 0);
        CHECK(texture_file_name(uses[0].hash).size() == 20);
    }

#ifdef _WIN32
    // The viewer's name for a texture is the texture packs': a pack that
    // dumps writes <hash>.png for each texture it is asked about
    const char* dump = "viewer_test_textures";
    TexturePack pack;
    pack.init("viewer_test_no_such_folder", dump);
    for (uint32_t format = 0; format < 12; format++) {
        // (other sizes and places too, across the edge of a texture page)
        uint32_t t = ((TEX_X + 96 * format) & 2047) | ((1000 + 40 * format) & 2047) << 11 | (format % 4) << 22 | (format % 3) << 25 | format << 28;
        std::vector<uint8_t> rgba;
        uint64_t hash = decode_texture(t, ram, rgba);
        pack.lookup(t, ram);
        std::string file = std::string(dump) + "/" + texture_file_name(hash);
        bool there = GetFileAttributesA(file.c_str()) != INVALID_FILE_ATTRIBUTES;
        if (!there) printf("format %u: the pack did not write %s\n", format, file.c_str());
        CHECK(there);
        DeleteFileA(file.c_str());
    }
    RemoveDirectoryA(dump);
#endif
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
    builder.set_texture_pack(nullptr, &ram);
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
    empty.set_texture_pack(nullptr, &ram);
    empty.build(*state, base);
    view_find_backs(*state, none, nullptr, ram, base, empty.instances(), backs);
    CHECK(backs.vertices.empty() && none.empty() && backs.viewports.size() == base.viewports.size());
}

int main() {
    test_capture_file();
    test_roles();
    test_scene();
    test_vrom_backs();
    if (g_failed) return 1;
    printf("viewer (%s): capture file, the frame and back, picking, view modes and textures all as expected\n", game::NAME);
    return 0;
}
