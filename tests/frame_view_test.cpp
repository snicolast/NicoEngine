// A Nico Frame across the game API (frame/frame_view.h) and the tables a
// game's adapter gives its frames through (frame/frame_tables.h): a frame
// made by hand goes to a view and back and is the same, its shared parts
// stay shared while they are the same, and a source and a running game's
// frames made up here reach the engine's side through their tables. No game.
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "frame_tables.h"
#include "frame_view.h"
#include "mesh_frame.h"
#include "frame_instances.h"
#include "nico_frame.h"
#include "nico_game_api.h"
#include "source.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

static bool same_bytes(const void* a, const void* b, size_t n) { return memcmp(a, b, n) == 0; }

// A frame with something in every part of it
static nico::Frame test_frame(uint64_t number) {
    nico::Frame f;
    f.number = number, f.number_before = number - 1, f.ready = 12.5;
    f.screen_w = 496, f.screen_h = 384;
    f.polygons = 2;
    for (int i = 0; i < 6; i++) {
        nico::Vertex v;
        v.pos[0] = float(i), v.pos[1] = 2.0f * i, v.pos[2] = -10.0f - i;
        v.normal[2] = 1, v.uv[0] = 0.25f * i;
        v.color = 0xFF000000u | uint32_t(i * 40);
        v.material = uint32_t(i % 2);
        v.shade = 0.5f, v.source = uint32_t(100 + i), v.moved[0] = 0.125f;
        f.vertices.push_back(v);
    }
    nico::Material m;
    m.flags = nico::Material::Textured | nico::Material::InWorld | nico::Material::with(nico::Material::Surface::NightLights), m.texture = 0x1234, m.fog = 0.5f, m.shininess = 2;
    f.materials.push_back(m);
    m.flags = nico::Material::SelfLit | nico::Material::Particle, m.replacement = 7, m.specular = 0.75f;
    f.materials.push_back(m);
    nico::View view;
    view.role = nico::View::Role::World, view.layer = 3;
    view.w = 496, view.h = 384, view.lens[0] = 1.5f;
    view.fog.density = 0.01f, view.lamp.extent = 50, view.game_space = true, view.game_origin[1] = 4;
    view.opaque = {0, 6}, view.culled = {6, 0}, view.source = 9;
    f.views.push_back(view);
    nico::Model model;
    model.view = 0, model.id = 0x400, model.key = 1, model.polygons = 2, model.origin[2] = -12;
    model.opaque = {0, 6}, model.hidden = true;
    f.models.push_back(model);
    auto picture = std::make_shared<nico::Picture>();
    picture->w = 4, picture->h = 2, picture->pixels = {1, 2, 3, 4, 5, 6, 7, 8};
    f.behind = picture;
    auto over = std::make_shared<nico::Picture>();
    over->w = 2, over->h = 1, over->pixels = {0xFF00FF00u, 0};
    f.over = over;
    auto upper = std::make_shared<nico::Picture>(*over), lower = std::make_shared<nico::Picture>(*over);
    lower->pixels[1] = 0xFFAAAAAAu;
    f.over_upper = upper, f.over_lower = lower, f.over_lower_once = true, f.over_lower_across = -37;
    auto skies = std::make_shared<nico::Skies>();
    nico::DrawnSky sky;
    sky.clear[0] = 0xFF112233u, sky.lit[31] = 0xFF445566u, sky.upper = true, sky.image = 5;
    skies->skies.push_back(sky);
    skies->w = 2, skies->h = 1, skies->at = {nico::Skies::point(3, 4, 0, 1), 0};
    skies->fade[1][2] = -0.5f;
    f.skies = skies;
    auto scroll = std::make_shared<nico::Scroll>();
    scroll->number = 77, scroll->rows = {0, 10, 20, 1, 11, 21};
    f.behind_scroll = scroll;
    f.behind_moves = 2, f.behind_turn = 163;
    auto texels = std::make_shared<nico::Texels>();
    texels->w = 4, texels->h = 4, texels->data.assign(16, 0x7FFF);
    f.texels = texels;
    f.bands.push_back({0, 40, 120, 376});
    f.bands.push_back({300, 384, 200, 200});
    f.band_right_down = {0, 24};
    f.letters.push_back({8, 16, 65, 0xFFFFFFFFu, 0xFF808080u, 0xFF000000u});
    nico::Placed placed;
    placed.x = 10, placed.w = 64, placed.h = 32, placed.image = 3, placed.behind = true;
    placed.only = {1, 0, 1}, placed.blocks = {0, 15, 0}, placed.numbered = {0, 0, 1}, placed.segments = 4, placed.lit_to = 9;
    f.placed.push_back(placed);
    f.placed.push_back({});
    f.fade = -0.25f;
    f.dark_far = 1234.5f;
    f.in_space = true, f.clear_air = true;
    f.starfield = 2;
    const float axes[9] = {0, 1, 0, -1, 0, 0, 0, 0, 1};
    memcpy(f.starfield_axes, axes, sizeof(axes));
    nico::Frame::Glow blade;
    blade.a[2] = -3, blade.b[1] = 1, blade.b[2] = -3.5f;
    blade.color[0] = 0.2f, blade.color[1] = 1, blade.color[2] = 0.3f;
    blade.radius = 0.4f, blade.strength = 0.45f;
    f.glows = {blade, blade};
    f.glows[1].radius = 2;
    f.open_sky.on = true;
    f.open_sky.top[2] = 0.8f, f.open_sky.horizon[0] = 0.74f, f.open_sky.haze[1] = 0.95f;
    return f;
}

static bool same_frame(const nico::Frame& a, const nico::Frame& b) {
    bool same = a.number == b.number && a.number_before == b.number_before && a.ready == b.ready && a.screen_w == b.screen_w &&
                a.screen_h == b.screen_h && a.polygons == b.polygons && a.behind_moves == b.behind_moves && a.behind_turn == b.behind_turn &&
                a.fade == b.fade && a.dark_far == b.dark_far && a.in_space == b.in_space && a.clear_air == b.clear_air && a.starfield == b.starfield &&
                same_bytes(a.starfield_axes, b.starfield_axes, sizeof(a.starfield_axes)) && a.glows == b.glows && a.open_sky == b.open_sky;
    same = same && a.vertices.size() == b.vertices.size() && a.materials == b.materials && a.views.size() == b.views.size() &&
           a.models.size() == b.models.size() && a.bands == b.bands && a.band_right_down == b.band_right_down && a.letters == b.letters && a.placed == b.placed;
    same = same && (a.vertices.empty() || same_bytes(a.vertices.data(), b.vertices.data(), a.vertices.size() * sizeof(nico::Vertex)));
    same = same && (a.views.empty() || same_bytes(a.views.data(), b.views.data(), a.views.size() * sizeof(nico::View)));
    same = same && (a.models.empty() || same_bytes(a.models.data(), b.models.data(), a.models.size() * sizeof(nico::Model)));
    auto same_picture = [](const std::shared_ptr<const nico::Picture>& p, const std::shared_ptr<const nico::Picture>& q) {
        return !p == !q && (!p || (p->w == q->w && p->h == q->h && p->pixels == q->pixels));
    };
    same = same && same_picture(a.behind, b.behind) && same_picture(a.over, b.over) && same_picture(a.over_upper, b.over_upper) &&
           same_picture(a.over_lower, b.over_lower) && a.over_lower_once == b.over_lower_once &&
           a.over_lower_across == b.over_lower_across;
    same = same && !a.skies == !b.skies &&
           (!a.skies || (a.skies->skies == b.skies->skies && a.skies->w == b.skies->w && a.skies->h == b.skies->h &&
                         a.skies->at == b.skies->at && same_bytes(a.skies->fade, b.skies->fade, sizeof(a.skies->fade))));
    same = same && !a.behind_scroll == !b.behind_scroll &&
           (!a.behind_scroll || (a.behind_scroll->number == b.behind_scroll->number && a.behind_scroll->rows == b.behind_scroll->rows));
    same = same && !a.texels == !b.texels && (!a.texels || (a.texels->w == b.texels->w && a.texels->h == b.texels->h && a.texels->data == b.texels->data));
    return same;
}

// ---- A frame there and back -------------------------------------------------

static void test_view_and_read() {
    nico::FrameViewer viewer;
    nico::FrameReader reader;
    const nico::Frame f = test_frame(4242);
    NicoFrameView view{};
    viewer.view(f, view);
    // The lists are the frame's own, pointed to (nothing copied on the game's side)
    CHECK(view.vertex_count == 6 && static_cast<const void*>(view.vertices) == static_cast<const void*>(f.vertices.data()));
    CHECK(view.view_count == 1 && view.views[0].role == NICO_VIEW_WORLD && view.views[0].layer == 3 && view.views[0].game_space == 1);
    CHECK(view.model_count == 1 && view.models[0].hidden == 1 && view.models[0].id == 0x400);
    CHECK(view.materials[1].flags == (NICO_MAT_SELF_LIT | NICO_MAT_PARTICLE) && view.materials[1].replacement == 7);
    CHECK(view.behind && view.behind->serial && view.behind->w == 4 && view.behind->pixels[7] == 8);
    CHECK(view.placed_count == 2 && view.placed[0].behind == 1 && view.placed[0].only_count == 3 && view.placed[1].only == nullptr);
    CHECK(view.skies && view.skies->sky_count == 1 && view.skies->skies[0].upper == 1 && view.skies->skies[0].image == 5);

    nico::Frame got;
    got.number = 1;
    reader.read(view, got);
    CHECK(same_frame(f, got));
    CHECK(got.over_lower && got.over_lower->pixels[1] == 0xFFAAAAAAu && got.over_lower != f.over_lower);
    {   // One plane alone is none; a game of an older version gives neither (its view starts at 0)
        nico::Frame half = test_frame(4242), read;
        half.over_lower = nullptr;
        nico::FrameViewer v;
        NicoFrameView w{};
        v.view(half, w);
        CHECK(w.over && !w.over_upper && !w.over_lower && !w.over_lower_once && w.over_lower_across == 0);
        v.view(f, w);
        w.over_upper = nullptr;
        nico::FrameReader().read(w, read);
        CHECK(read.over && !read.over_upper && !read.over_lower && !read.over_lower_once && read.over_lower_across == 0);
    }
    // (a copy of its own: not the game's pictures)
    CHECK(got.behind && got.behind != f.behind && got.texels != f.texels && got.vertices.data() != f.vertices.data());

    // The next frame with the same shared parts: the engine's copies of them are kept, shared
    nico::Frame next = test_frame(4243);
    next.behind = f.behind, next.over = f.over, next.over_upper = f.over_upper, next.over_lower = f.over_lower, next.over_lower_once = true, next.over_lower_across = 12, next.skies = f.skies, next.behind_scroll = f.behind_scroll, next.texels = f.texels;
    next.vertices[0].pos[0] = 99;
    viewer.view(next, view);
    nico::Frame got_next;
    reader.read(view, got_next);
    CHECK(same_frame(next, got_next) && got_next.vertices[0].pos[0] == 99);
    CHECK(got_next.behind == got.behind && got_next.over == got.over && got_next.over_lower == got.over_lower && got_next.skies == got.skies &&
          got_next.behind_scroll == got.behind_scroll && got_next.texels == got.texels);

    // A new picture behind (the 2D of another vblank): copied anew; the rest still shared
    auto behind = std::make_shared<nico::Picture>(*f.behind);
    behind->pixels[0] = 42;
    next.behind = behind;
    viewer.view(next, view);
    reader.read(view, got_next);
    CHECK(got_next.behind != got.behind && got_next.behind->pixels[0] == 42 && got.behind->pixels[0] == 1 && got_next.texels == got.texels);

    // Parts gone: none on the engine's side either; then back, copied again
    next.skies = nullptr, next.texels = nullptr, next.behind_scroll = nullptr;
    viewer.view(next, view);
    reader.read(view, got_next);
    CHECK(!got_next.skies && !got_next.texels && !got_next.behind_scroll && got_next.behind);
    next.texels = f.texels;
    viewer.view(next, view);
    reader.read(view, got_next);
    CHECK(got_next.texels && got_next.texels != got.texels && got_next.texels->data == f.texels->data);

    // An empty frame: an empty one, whatever `out` held
    viewer.view(nico::Frame{}, view);
    CHECK(view.vertex_count == 0 && view.vertices == nullptr && !view.behind && !view.texels && view.placed_count == 0);
    reader.read(view, got_next);
    CHECK(same_frame(nico::Frame{}, got_next));
    // ... and a view a module filled by hand with nothing in it
    NicoFrameView zero{};
    reader.read(zero, got);
    CHECK(same_frame(nico::Frame{}, got));
}

static void test_images_look_objects() {
    std::vector<nico::Image> images(2);
    images[0].slot = 3, images[0].w = 1, images[0].h = 2, images[0].rgba = {1, 2, 3, 4, 5, 6, 7, 8};
    images[1].slot = 0, images[1].use = nico::Image::Use::Letters;
    std::vector<NicoImage> views;
    nico::view_images(images, views);
    CHECK(views.size() == 2 && views[0].rgba == images[0].rgba.data() && views[1].use == NICO_IMAGE_LETTERS && !views[1].rgba);
    const std::vector<nico::Image> back = nico::read_images(views.data(), views.size());
    CHECK(back.size() == 2 && back[0].slot == 3 && back[0].rgba == images[0].rgba && back[1].use == nico::Image::Use::Letters && back[1].rgba.empty());
    CHECK(nico::read_images(nullptr, 3).empty());

    nico::Look look;
    look.sun = 0.4f, look.ao_actors = true, look.actors_solid = false, look.lamp_turns = true, look.shadow_rays = 6;
    look.ao_share = 0.04f, look.ao_most = 12, look.ao_traced_cap = true, look.ao_with_world = false, look.relief_reach = 300, look.saturation = 0.8f;
    look.haze_most = 0.5f, look.haze_start = 0.05f, look.haze_reach = 0.3f, look.haze_sky = 0.6f, look.haze_backdrop = 0.35f, look.haze_low = 0.9f, look.smooth_2d = false;
    look.metre = 10, look.painted_shadow = 0.35f, look.shadow_daylight = 0.45f, look.sun_held[1] = 0.924f, look.sun_held[2] = -0.383f, look.sun_round = 300, look.sun_height = 50;
    CHECK(nico::read_look(nico::view_look(look)) == look);
    CHECK(nico::read_look(nico::view_look(nico::Look{})) == nico::Look{});

    std::vector<nico::WorldObject> objects(1);
    objects[0].kind = "CONE", objects[0].type = 7, objects[0].place[2] = 3, objects[0].track = 12, objects[0].shown = true;
    std::vector<NicoWorldObject> object_views;
    nico::view_objects(objects, object_views);
    CHECK(object_views.size() == 1 && strcmp(object_views[0].kind, "CONE") == 0 && object_views[0].shown == 1 && object_views[0].off == 0);
    const std::vector<nico::WorldObject> objects_back = nico::read_objects(object_views.data(), 1);
    CHECK(objects_back.size() == 1 && objects_back[0].kind == "CONE" && objects_back[0].track == 12 && objects_back[0].place[2] == 3 &&
          objects_back[0].shown && !objects_back[0].off);
}

// ---- A source through its table ---------------------------------------------

static int g_sources_gone = 0;

class TestSource final : public nico::Source {
public:
    ~TestSource() override { g_sources_gone++; }
    bool load_data(const std::string& dir, std::string& note) override {
        note = "data in " + dir;
        return dir == "data";
    }
    bool set_texture_pack(const std::string& dir, uint32_t slots) override { return dir == "pack" && slots == 64; }
    bool open(const std::string& path, std::string& error) override {
        if (path != "snap.bin") {
            error = "no snapshot " + path;
            return false;
        }
        open_ = true;
        return true;
    }
    void wide(float by) override { wide_ = by; }
    void lighting(nico::Lighting lit) override { lit_ = lit; }
    nico::Look look() const override {
        nico::Look l;
        l.sun = 0.6f, l.alpha_dlaa = true;
        return l;
    }
    void whole(bool on, bool discarded) override { whole_ = on && discarded; }
    void frame(nico::PackUse pack, nico::Frame& out) override {
        out.clear();
        if (!open_) return;
        out = test_frame(10);
        out.screen_w = 496.0f * wide_;
        out.polygons = (pack.textures ? 100 : 0) + (pack.screen ? 10 : 0) + (lit_.shadows ? 1000 : 0) + (whole_ ? 5000 : 0);
        nico::Image& image = images_.emplace_back();
        image.slot = 11, image.w = image.h = 1, image.rgba = {9, 9, 9, 9};
    }
    std::vector<nico::Image> take_images() override { return std::move(images_); }

private:
    bool open_ = false, whole_ = false;
    float wide_ = 1;
    nico::Lighting lit_;
    std::vector<nico::Image> images_;
};

static void test_source_table() {
    {
        std::unique_ptr<nico::Source> source = nico::table_source(nico::source_table(std::make_unique<TestSource>()));
        CHECK(source != nullptr);
        std::string note, error;
        CHECK(source->load_data("data", note) && note == "data in data");
        CHECK(!source->load_data("elsewhere", note) && note == "data in elsewhere");
        CHECK(source->set_texture_pack("pack", 64) && !source->set_texture_pack("pack", 32));
        CHECK(source->look().sun == 0.6f && source->look().alpha_dlaa && source->look().shadow_rays == nico::Look{}.shadow_rays);
        nico::Frame f;
        f.number = 3;
        source->frame({}, f);
        CHECK(f.number == 0 && f.vertices.empty() && !f.behind);   // (none open: an empty frame)
        CHECK(!source->open("other.bin", error) && error == "no snapshot other.bin");
        CHECK(source->open("snap.bin", error));
        source->wide(1.5f);
        source->lighting({true, true});
        source->whole(true, true);
        source->frame({.textures = true}, f);
        CHECK(f.number == 10 && f.screen_w == 744 && f.polygons == 6100 && f.vertices.size() == 6 && f.behind && f.behind->pixels[2] == 3);
        const std::vector<nico::Image> images = source->take_images();
        CHECK(images.size() == 1 && images[0].slot == 11 && images[0].rgba.size() == 4);
        CHECK(source->take_images().empty());
        CHECK(g_sources_gone == 0);
    }
    CHECK(g_sources_gone == 1);   // (the table closed with the engine's Source, and the game's Source with it)
    CHECK(nico::table_source(nullptr) == nullptr && nico::source_table(nullptr) == nullptr);
}

// ---- A running game's frames through their table ----------------------------

struct FramesLog {
    int started = 0, stops = 0, pauses = 0, agains = 0, gone = 0;
    bool paused = false, ahead = false, smooth = false;
    float wide = 1;
    nico::Lighting lit;
};
static FramesLog g_log;

class TestFrames final : public nico::LiveFrames {
public:
    ~TestFrames() override { g_log.gone++; }
    bool set_texture_pack(const std::string& dir, uint32_t) override { return dir == "pack"; }
    void started() override { g_log.started++; }
    void stop() override { g_log.stops++; }
    void wide(float by) override { g_log.wide = by; }
    void lighting(nico::Lighting lit) override { g_log.lit = lit; }
    void whole(bool, bool) override {}
    void ahead(bool on, bool smooth) override { g_log.ahead = on, g_log.smooth = smooth; }
    void pause(bool on) override {
        g_log.paused = on;
        if (on) g_log.pauses++;
    }
    void again() override {
        g_log.agains++;
        fresh_ = true;
    }
    bool skies() const override { return true; }
    std::vector<nico::WorldObject> objects() const override {
        nico::WorldObject o;
        o.kind = "SIGN", o.track = 4;
        return {o};
    }
    std::string report() const override { return "frame " + std::to_string(number_); }
    std::string times() const override { return "fast"; }
    bool frame(nico::PackUse, nico::Frame& out) override {
        if (!fresh_) return false;
        fresh_ = false;
        out = test_frame(number_);
        return true;
    }
    std::vector<nico::Image> take_images() override { return {}; }

    uint64_t number_ = 500;
    bool fresh_ = true;
};

static void test_live_frames_table() {
    {
        nico::TableFrames frames(nico::live_frames_table(std::make_unique<TestFrames>()));
        CHECK(frames.set_texture_pack("pack", 64) && !frames.set_texture_pack("none", 64));
        frames.started();
        frames.wide(1.25f);
        frames.lighting({true, false});
        frames.ahead(true, true);
        CHECK(g_log.ahead && g_log.smooth);
        frames.ahead(false, true);
        CHECK(!g_log.ahead && !g_log.smooth);
        frames.ahead(true);
        CHECK(g_log.ahead && !g_log.smooth);
        CHECK(g_log.started == 1 && g_log.wide == 1.25f && g_log.lit == (nico::Lighting{true, false}) && g_log.ahead);
        CHECK(frames.skies() && frames.times().rfind("fast; read into the engine's frame ", 0) == 0 && frames.report() == "frame 500");
        const std::vector<nico::WorldObject> objects = frames.objects();
        CHECK(objects.size() == 1 && objects[0].kind == "SIGN" && objects[0].track == 4);

        nico::Frame f;
        CHECK(frames.frame({}, f) && f.number == 500 && f.vertices.size() == 6 && f.behind);
        const auto behind = f.behind;
        f.number = 42;
        CHECK(!frames.frame({}, f) && f.number == 42);   // (nothing new: left as it was)

        // A setting changed while no frame is made: taken, the frame made again
        bool paused_while = false;
        CHECK(frames.changing([&] { return paused_while = g_log.paused, true; }));
        CHECK(paused_while && !g_log.paused && g_log.pauses == 1 && g_log.agains == 1);
        CHECK(frames.frame({}, f) && f.number == 500 && f.behind && f.behind != behind);   // (another picture of the game's: copied anew)
        // ... and one not taken: not made again
        CHECK(!frames.changing([] { return false; }) && g_log.pauses == 2 && g_log.agains == 1 && !g_log.paused);
        CHECK(!frames.frame({}, f));

        frames.stop();
        CHECK(g_log.stops == 1 && g_log.gone == 0);
    }
    CHECK(g_log.gone == 1);   // (closed with the engine's side)
}

static void check_mesh_views() {
    nico::FrameViewer viewer;
    nico::FrameReader reader;
    nico::Frame in, out, old;
    NicoFrameView view{};
    in.vertices.resize(3);
    auto store = std::make_shared<nico::MeshStore>();
    auto publish = [&](uint32_t count) {
        auto m = std::make_shared<nico::MeshFrame>();
        m->store = store;
        m->count = count;
        m->triangles.push_back({count - 4, 0, 7});
        m->poses.emplace_back().current[2] = float(count);
        in.mesh = m;
        viewer.view(in, view);
    };
    store->corners[0].shade = 5;
    publish(4);
    reader.read(view, old);
    const auto first = view.mesh.serial;
    CHECK(first && old.mesh && old.mesh->count == 4 && old.mesh->store.get() != store.get());
    CHECK(old.mesh && old.mesh->store->corners[0].shade == 5);
    store->corners[4].shade = 7;
    publish(8);   // skipped by the player
    store->corners[8].shade = 9;
    publish(12);
    reader.read(view, out);
    CHECK(view.mesh.serial == first && out.mesh && out.mesh->count == 12);
    CHECK(old.mesh && out.mesh && old.mesh->store == out.mesh->store && old.mesh->count == 4);
    CHECK(out.mesh && out.mesh->store->corners[4].shade == 7 && out.mesh->store->corners[8].shade == 9);
    CHECK(out.mesh && out.mesh->triangles[0].corner == 8 && out.mesh->poses[0].current[2] == 12);
    CHECK(old.mesh && old.mesh->poses[0].current[2] == 4);
    view.mesh.triangle_count = 2;
    reader.read(view, out);
    CHECK(!out.mesh && out.vertices.size() == 3);
    store = std::make_shared<nico::MeshStore>();
    store->corners[0].shade = 11;
    publish(4);
    reader.read(view, out);
    CHECK(view.mesh.serial != first && old.mesh && out.mesh && out.mesh->store != old.mesh->store);
    CHECK(out.mesh && out.mesh->store->corners[0].shade == 11 && old.mesh->store->corners[0].shade == 5);
    in.mesh.reset();
    viewer.view(in, view);
    reader.read(view, out);
    CHECK(!view.mesh.serial && !out.mesh && out.vertices.size() == 3);
}

static void check_instances() {
    nico::FrameViewer viewer;
    nico::FrameReader reader;
    auto in = test_frame(42);
    nico::Frame out, old;
    NicoFrameView view{};
    auto data = std::make_shared<nico::FrameInstances>();
    data->world = 5;
    data->display[9] = 3;
    NicoSceneryInstance live{};
    live.id = 81;
    live.first = 10;
    live.last = 42;
    live.model = in.models.front().id;
    live.observations = 9;
    live.transform[9] = 7;
    auto absent = live;
    absent.last = 41;
    absent.id = 82;
    absent.model_index = NICO_NO_INDEX;
    data->entries = {live, absent};
    in.instances = data;
    viewer.view(in, view);
    reader.read(view, old);
    CHECK(old.instances && old.instances->world == 5 && old.instances->entries.size() == 2);
    if (!old.instances) return;
    CHECK(old.instances->at_model(0) == 81 && !old.instances->at_model(1));
    CHECK(old.instances->at_source(0) == 81 && old.instances->at_source(5) == 81);
    CHECK(!old.instances->at_source(6) && old.instances->find(82) && !old.instances->find(83));
    CHECK(old.instances->position(old.instances->entries.front(), 0) == 10);
    data->entries.front().id = 91;
    data->world = 6;
    viewer.view(in, view);
    reader.read(view, out);
    CHECK(out.instances && out.instances->world == 6 && out.instances->at_model(0) == 91);
    CHECK(old.instances->world == 5 && old.instances->at_model(0) == 81 && old.instances->find(81));
    // A malformed optional table may not take the original geometry with it.
    data->entries.back().model_index = 99;
    reader.read(view, out);
    CHECK(!out.instances && out.vertices.size() == 6);
    data->entries.back().model_index = 0;
    data->entries.back().last = 42;
    reader.read(view, out);
    CHECK(!out.instances && out.models.size() == 1);
    in.instances.reset();
    viewer.view(in, view);
    reader.read(view, old);
    CHECK(!view.instances.world && !old.instances && old.models.size() == 1);
}

int main() {
    check_instances();
    check_mesh_views();
    test_view_and_read();
    test_images_look_objects();
    test_source_table();
    test_live_frames_table();
    if (g_failed) {
        printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    printf("frame_view_test: all passed\n");
    return 0;
}
