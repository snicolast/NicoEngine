// Nico Frame and the tools that work on it (frame/), with no game at all: a
// frame made by hand (a star far away, a world with two copies of a model, a
// gauge of a HUD over it) looked at from the free camera, picked from and
// shown in each view mode, with its pictures and its materials.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

#include <array>
#include <string>
#include <vector>

#include "entities.h"
#include "free_view.h"
#include "gizmo.h"
#include "nico_game_api.h"
#include "room.h"
#include "sky_model.h"

// The game API's material bits are nico::Material's (api/nico_game_api.h)
static_assert(uint32_t(NICO_MAT_TEXTURED) == uint32_t(nico::Material::Textured) && uint32_t(NICO_MAT_CUTOUT) == uint32_t(nico::Material::Cutout) &&
              uint32_t(NICO_MAT_SEE_THROUGH) == uint32_t(nico::Material::SeeThrough) && uint32_t(NICO_MAT_MIRROR_U) == uint32_t(nico::Material::MirrorU) &&
              uint32_t(NICO_MAT_MIRROR_V) == uint32_t(nico::Material::MirrorV) && uint32_t(NICO_MAT_SELF_LIT) == uint32_t(nico::Material::SelfLit) &&
              uint32_t(NICO_MAT_OWN_SHADE) == uint32_t(nico::Material::OwnShade) && uint32_t(NICO_MAT_SHINY) == uint32_t(nico::Material::Shiny) &&
              uint32_t(NICO_MAT_SMOOTH_U) == uint32_t(nico::Material::SmoothU) && uint32_t(NICO_MAT_SMOOTH_V) == uint32_t(nico::Material::SmoothV) &&
              uint32_t(NICO_MAT_NEGATIVE) == uint32_t(nico::Material::Negative) && uint32_t(NICO_MAT_BRIGHT) == uint32_t(nico::Material::Bright) &&
              uint32_t(NICO_MAT_LAYERED) == uint32_t(nico::Material::Layered) &&
              uint32_t(NICO_MAT_IN_WORLD) == uint32_t(nico::Material::InWorld) && uint32_t(NICO_MAT_BODYWORK) == uint32_t(nico::Material::Bodywork) &&
              uint32_t(NICO_MAT_ACTOR) == uint32_t(nico::Material::Actor) && uint32_t(NICO_MAT_NO_SHADOW) == uint32_t(nico::Material::NoShadow) &&
              uint32_t(NICO_MAT_DRAWN_SHADOW) == uint32_t(nico::Material::DrawnShadow) && uint32_t(NICO_MAT_PARTICLE) == uint32_t(nico::Material::Particle) &&
              uint32_t(NICO_MAT_CASTS_NO_SHADOW) == uint32_t(nico::Material::CastsNoShadow) &&
              uint32_t(NICO_MAT_RAIN) == uint32_t(nico::Material::Rain) &&
              uint32_t(NICO_MAT_SURFACE_SHIFT) == uint32_t(nico::Material::SurfaceShift) &&
              uint32_t(NICO_MAT_SURFACE_MASK) == uint32_t(nico::Material::SurfaceBits) &&
              uint32_t(NICO_MAT_APPEARS_MASK) == uint32_t(nico::Material::AppearsBits) &&
              uint32_t(NICO_SURFACE_NIGHT_LIGHTS) == uint32_t(nico::Material::Surface::NightLights) &&
              uint32_t(NICO_PARTICLE_FIRE) == uint32_t(nico::Material::ParticleKind::Fire) &&
              uint32_t(NICO_PARTICLE_SMOKE) == uint32_t(nico::Material::ParticleKind::Smoke) &&
              uint32_t(NICO_SURFACE_GLOSSY_BLACK) == uint32_t(nico::Material::Surface::GlossyBlack) &&
              uint32_t(NICO_SURFACE_GLOSSY_BLACK_HARD) == uint32_t(nico::Material::Surface::GlossyBlackHard) &&
              uint32_t(NICO_SURFACE_SAND) == uint32_t(nico::Material::Surface::Sand) &&
              uint32_t(NICO_SURFACE_WATER) == uint32_t(nico::Material::Surface::Water) &&
              uint32_t(NICO_SURFACE_SKY) == uint32_t(nico::Material::Surface::Sky) &&
              NICO_MAX_GLOWS == nico::Frame::MAX_GLOWS && sizeof(NicoGlow) == sizeof(float) * 11,
              "the game API's material bits are nico::Material's");
#include "mod.h"
#include "model_log.h"
#include "nico_frame.h"

using namespace nico;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

static bool close_to(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

static void test_camera() {
    Camera cam;
    CHECK(!cam.moved());
    const float up[3] = {0, 1, 0};
    float p[3] = {1, 2, -3}, q[3];
    cam.to_view(p, q);
    CHECK(close_to(q[0], 1) && close_to(q[1], 2) && close_to(q[2], -3));
    // Forward is -Z; right and up are +X and +Y
    cam.move(up, 2, 3, 5);
    CHECK(cam.moved() && close_to(cam.pos[0], 2) && close_to(cam.pos[1], 3) && close_to(cam.pos[2], -5));
    cam.to_view(p, q);
    CHECK(close_to(q[0], -1) && close_to(q[1], -1) && close_to(q[2], 2));
    // A quarter turn to the left: what was to the left is now ahead
    cam.reset();
    cam.turn(up, 1.5707963f, 0);
    float left[3] = {-10, 0, 0};
    cam.to_view(left, q);
    CHECK(close_to(q[0], 0) && close_to(q[1], 0) && close_to(q[2], -10));
    // Looking up: what was above is now ahead
    cam.reset();
    cam.turn(up, 0, 1.5707963f);
    float above[3] = {0, 10, 0};
    cam.to_view(above, q);
    CHECK(close_to(q[0], 0) && close_to(q[1], 0) && close_to(q[2], -10));
    // An orbit keeps the point it turns about straight ahead and as far away
    cam.reset();
    cam.move(up, 1, 2, 3);
    float pivot[3] = {1, 2, -3 - 7};
    for (int i = 0; i < 300; i++) cam.orbit(up, 0.021f, i % 3 ? 0.004f : -0.011f, 7);
    cam.to_view(pivot, q);
    CHECK(close_to(q[0], 0, 1e-2f) && close_to(q[1], 0, 1e-2f) && close_to(q[2], -7, 1e-2f));
    // Dragged to the right, the camera goes round to the left of what it looks at
    cam.reset();
    cam.orbit(up, -1.5707963f, 0, 5);
    CHECK(close_to(cam.pos[0], -5) && close_to(cam.pos[1], 0) && close_to(cam.pos[2], -5));
    // A track slides it along its own right and up, whatever the world's up is
    cam.reset();
    cam.turn(up, 0, 1.5707963f);   // looking straight up: its own up is now +Z
    cam.track(2, 3);
    CHECK(close_to(cam.pos[0], 2) && close_to(cam.pos[1], 0) && close_to(cam.pos[2], 3));
    // Many small turns leave its axes square and of unit length
    cam.reset();
    for (int i = 0; i < 5000; i++) cam.turn(up, 0.013f, i % 2 ? 0.007f : -0.0065f);
    for (int a = 0; a < 3; a++)
        for (int b = 0; b < 3; b++) {
            float d = cam.rot[a * 3] * cam.rot[b * 3] + cam.rot[a * 3 + 1] * cam.rot[b * 3 + 1] + cam.rot[a * 3 + 2] * cam.rot[b * 3 + 2];
            CHECK(close_to(d, a == b ? 1.0f : 0.0f, 1e-4f));
        }
}

// The frame. Its views, in the order they are drawn:
//   0  a backdrop: one self-lit triangle 1000 units away, up and to the left
//   1  the world, a square 90 degree view: two copies of a model 20 units
//      ahead (B, drawn first, 6 units to the right of A). The model: a 2 x 2
//      textured quad facing the camera and, below it, a triangle that faces
//      away (culled). A has a pane of glass above it as well
//   2  a gauge of the HUD in a corner of the screen: one triangle
// Models: B, A, the gauge
enum : uint32_t { TEXTURED, GLASS, PLAIN, STAR };   // its materials
constexpr uint32_t STAR_AT = 0, B_QUAD = 3, A_QUAD = 9, A_GLASS = 15, B_BACK = 18, A_BACK = 21, GAUGE = 24, VERTICES = 27;
constexpr int BACKDROP = 0, WORLD = 1, HUD = 2, MODEL_B = 0, MODEL_A = 1, MODEL_GAUGE = 2;

static Frame test_frame() {
    Frame f;
    f.number = 42;
    f.screen_w = 496, f.screen_h = 384;
    f.polygons = 7;
    f.materials = {{Material::Textured | Material::Bright, 7}, {Material::Textured | Material::SeeThrough, 9}, {Material::OwnShade, 0}, {Material::SelfLit, 0}};
    auto put = [&](float x, float y, float z, uint32_t material, uint32_t color = 0xFF808080u) {
        Vertex v;
        v.pos[0] = x, v.pos[1] = y, v.pos[2] = z;
        v.color = color;
        v.material = material;
        v.source = uint32_t(f.vertices.size());
        f.vertices.push_back(v);
    };
    auto triangle = [&](float x, float y, float z, float half, float rise, uint32_t material, uint32_t color = 0xFF808080u) {
        put(x - half, y, z, material, color), put(x + half, y, z, material, color), put(x, y + rise, z, material, color);
    };
    auto quad = [&](float x) {
        const float c[4][2] = {{x - 1, -1}, {x + 1, -1}, {x + 1, 1}, {x - 1, 1}};
        for (int i : {0, 1, 2, 0, 2, 3}) put(c[i][0], c[i][1], -20, TEXTURED);
    };
    triangle(-800, 600, -1000, 100, 100, STAR);
    quad(6);
    quad(0);
    triangle(0, 2, -20, 1, 1, GLASS, 0x80FFFFFFu);
    triangle(6, -2, -20, 1, -1, PLAIN);
    triangle(0, -2, -20, 1, -1, PLAIN);
    triangle(0, -1.25f, -5, 1.25f, 2.5f, PLAIN);

    View back;
    back.role = View::Role::Backdrop;
    back.layer = 0;
    back.w = 496, back.h = 384;
    back.lens[0] = 1, back.lens[1] = -496.0f / 384.0f;
    back.opaque = {STAR_AT, 3};
    back.source = 0;
    View world = back;
    world.role = View::Role::World;
    world.layer = 1;
    world.light[1] = 0.6f, world.light[2] = 0.8f;
    world.eye[0] = 100, world.eye[1] = 5, world.eye[2] = 200;
    world.opaque = {B_QUAD, 12};
    world.translucent = {A_GLASS, 3};
    world.culled = {B_BACK, 6};
    world.source = 1;
    View hud;
    hud.layer = 2;
    hud.x = 16, hud.y = 16, hud.w = 96, hud.h = 96;
    hud.lens[0] = 2, hud.lens[1] = -2;
    hud.opaque = {GAUGE, 3};
    hud.source = 2;
    f.views = {back, world, hud};

    Model b;
    b.view = WORLD;
    b.id = 0x400, b.key = 1, b.polygons = 2;
    b.origin[0] = 6, b.origin[2] = -20;
    b.opaque = {B_QUAD, 6};
    b.culled = {B_BACK, 3};
    Model a = b;
    a.key = 2, a.polygons = 3;
    a.origin[0] = 0;
    a.opaque = {A_QUAD, 6};
    a.translucent = {A_GLASS, 3};
    a.culled = {A_BACK, 3};
    Model gauge;
    gauge.view = HUD;
    gauge.id = 0x500, gauge.polygons = 1;
    gauge.origin[2] = -5;
    gauge.opaque = {GAUGE, 3};
    f.models = {b, a, gauge};
    return f;
}

// The triangles of a list that have an area (one shrunk to a point is not drawn)
static size_t count_drawn(const Frame& f, Range r) {
    size_t n = 0;
    for (size_t i = r.first; i + 2 < size_t(r.first) + r.count && i + 2 < f.vertices.size(); i += 3)
        n += memcmp(f.vertices[i].pos, f.vertices[i + 1].pos, 12) != 0 || memcmp(f.vertices[i].pos, f.vertices[i + 2].pos, 12) != 0;
    return n;
}

// The camera on the far side of the two models, looking back at them: A is
// 20 units ahead again, and the triangles that faced away now face it
static Camera camera_behind() {
    const float up[3] = {0, 1, 0};
    Camera cam;
    cam.turn(up, 3.1415927f, 0);
    cam.pos[2] = -40;
    return cam;
}

static size_t count_material(const Frame& f, uint32_t flag) {
    size_t n = 0;
    for (const Vertex& x : f.vertices) n += f.material(x).is(flag);
    return n;
}

static void test_views() {
    Frame f = test_frame();
    CHECK(f.vertices.size() == VERTICES);
    CHECK(f.full_width(f.views[WORLD]) && !f.full_width(f.views[HUD]));
    CHECK(main_view(f) == WORLD);
    float up[3];
    world_up(f, up);
    CHECK(up[0] == 0 && up[1] == 1 && up[2] == 0);
    f.views[WORLD].world_axes[3] = 0, f.views[WORLD].world_axes[4] = 0, f.views[WORLD].world_axes[5] = 2;
    world_up(f, up);
    CHECK(close_to(up[0], 0) && close_to(up[1], 0) && close_to(up[2], 1));
    // Without a world: straight up, and the first view that goes with the camera
    f.views[WORLD].role = View::Role::WithWorld;
    world_up(f, up);
    CHECK(up[1] == 1 && main_view(f) == BACKDROP);
    f.views[BACKDROP].role = f.views[WORLD].role = View::Role::Overlay;
    CHECK(main_view(f) == -1);

    f = test_frame();
    Options opt;
    CHECK(opt.shows(f, BACKDROP) && opt.shows(f, WORLD) && opt.shows(f, HUD) && !opt.shows(f, 3));
    opt.overlays = false;
    CHECK(opt.shows(f, BACKDROP) && opt.shows(f, WORLD) && !opt.shows(f, HUD));
    opt.solo = WORLD;
    CHECK(!opt.shows(f, BACKDROP) && opt.shows(f, WORLD));

    // The side of the screen a view goes out with in a wider picture: the one
    // an end of the band its middle row is in holds it whole
    CHECK(f.side_of(f.views[HUD]) == 0 && f.side_of(f.views[WORLD]) == 0);
    f.bands = {{0, 128, 140, 300}, {128, 200, 140, 496}, {264, 384, 250, 250}};
    View gauge = f.views[HUD];   // (16, 16, 96 x 96)
    CHECK(f.side_of(gauge) == -1 && f.side_of(f.views[WORLD]) == 0 && f.side_of(f.views[BACKDROP]) == 0);
    gauge.x = 60;   // (across where the band parts)
    CHECK(f.side_of(gauge) == 0);
    gauge.x = 300;
    CHECK(f.side_of(gauge) == 1);
    gauge.x = 299;
    CHECK(f.side_of(gauge) == 0);
    gauge.y = 100;   // (its middle row in the band below, which has no right end)
    gauge.x = 300;
    CHECK(f.side_of(gauge) == 0);
    gauge.x = 16;
    CHECK(f.side_of(gauge) == -1);
    gauge.y = 180;   // (between two bands)
    CHECK(f.side_of(gauge) == 0);
    gauge.y = 280;
    CHECK(f.side_of(gauge) == -1);
    gauge.x = 250;
    CHECK(f.side_of(gauge) == 1);
    f.bands = {{0, 128, 0, 300}};   // (nothing goes left)
    CHECK(f.side_of(f.views[HUD]) == 0);
    // A view that takes the screen's whole width is made wider, and goes with no side
    f.bands = {{0, 384, 496, 496}};
    CHECK(f.side_of(f.views[HUD]) == -1 && f.side_of(f.views[WORLD]) == 0 && f.side_of(f.views[BACKDROP]) == 0);
    f.bands.clear();

    Bounds whole = bounds_of(f, f.models[MODEL_A]), drawn = bounds_of(f, f.models[MODEL_A], false);
    CHECK(whole.vertices == 12 && drawn.vertices == 9);
    CHECK(close_to(whole.centre[0], 0) && close_to(whole.centre[2], -20) && whole.radius > 2.0f && whole.radius < 4.0f);
}

static void test_seen_from() {
    const Frame base = test_frame();
    const float up[3] = {0, 1, 0};
    Frame seen;
    Camera cam;
    seen_from(base, cam, seen);
    CHECK(seen.vertices.size() == VERTICES && seen.views.size() == 3 && seen.models.size() == 3 && seen.materials.size() == 4);
    for (const View& v : seen.views) CHECK(v.game_eye[0] == 0 && v.game_eye[1] == 0 && v.game_eye[2] == 0);
    CHECK(seen.number == 42 && seen.polygons == 7 && seen.screen_w == 496);
    for (size_t i = 0; i < VERTICES; i++) CHECK(memcmp(seen.vertices[i].pos, base.vertices[i].pos, 12) == 0);

    // 6 units to the right: B is straight ahead, the eye is that much farther
    // along the world's x. The star is no nearer and the gauge is where it was
    cam.move(up, 6, 0, 0);
    seen_from(base, cam, seen);
    CHECK(close_to(seen.vertices[B_QUAD].pos[0], -1) && close_to(seen.vertices[A_QUAD].pos[0], -7));
    CHECK(close_to(seen.vertices[B_BACK].pos[0], -1) && close_to(seen.vertices[A_GLASS].pos[0], -7));
    CHECK(close_to(seen.models[MODEL_B].origin[0], 0) && close_to(seen.models[MODEL_B].origin[2], -20));
    CHECK(close_to(seen.views[WORLD].eye[0], 106) && close_to(seen.views[WORLD].eye[1], 5) && close_to(seen.views[WORLD].eye[2], 200));
    CHECK(memcmp(seen.vertices[STAR_AT].pos, base.vertices[STAR_AT].pos, 12) == 0);
    CHECK(memcmp(seen.vertices[GAUGE].pos, base.vertices[GAUGE].pos, 12) == 0);
    CHECK(seen.models[MODEL_GAUGE].origin[2] == -5 && seen.views[BACKDROP].eye[0] == 0);
    // Where the game's camera was, as the camera of now sees it: 6 to the left
    // in the world; what only turns and what stays put are seen from where they were
    CHECK(close_to(seen.views[WORLD].game_eye[0], -6) && seen.views[WORLD].game_eye[1] == 0 && seen.views[WORLD].game_eye[2] == 0);
    for (int k = 0; k < 3; k++) CHECK(seen.views[BACKDROP].game_eye[k] == 0 && seen.views[HUD].game_eye[k] == 0);
    // What glows is where its world is: a blade 6 units to the left of it now
    {
        Frame lit = base;
        Frame::Glow blade;
        blade.a[2] = -10, blade.b[1] = 1, blade.b[2] = -10, blade.radius = 0.5f, blade.strength = 0.45f;
        lit.glows = {blade};
        Frame lit_seen;
        seen_from(lit, cam, lit_seen);
        CHECK(lit_seen.glows.size() == 1 && close_to(lit_seen.glows[0].a[0], -6) && close_to(lit_seen.glows[0].b[0], -6) &&
              close_to(lit_seen.glows[0].b[1], 1) && close_to(lit_seen.glows[0].a[2], -10) && lit_seen.glows[0].radius == 0.5f);
    }

    // Turned right round: the world and the star are behind, the light comes
    // from the other side, the gauge has not moved
    Camera round;
    round.turn(up, 3.1415927f, 0);
    seen_from(base, round, seen);
    CHECK(close_to(seen.vertices[A_QUAD].pos[2], 20) && close_to(seen.vertices[STAR_AT].pos[2], 1000, 0.1f));
    CHECK(close_to(seen.views[WORLD].light[2], -0.8f) && close_to(seen.views[WORLD].light[1], 0.6f));
    CHECK(close_to(seen.views[WORLD].world_axes[0], -1) && close_to(seen.views[WORLD].world_axes[4], 1));
    CHECK(close_to(seen.models[MODEL_A].axes[0], -1) && close_to(seen.models[MODEL_A].axes[8], -1));
    CHECK(close_to(seen.vertices[A_QUAD].normal[2], -1));
    CHECK(seen.vertices[GAUGE].pos[2] == -5 && seen.models[MODEL_GAUGE].axes[0] == 1);
    // (a camera that only turned is where the game's was)
    for (int k = 0; k < 3; k++) CHECK(close_to(seen.views[WORLD].game_eye[k], 0, 1e-5f));
    seen_from(base, camera_behind(), seen);
    CHECK(close_to(seen.views[WORLD].game_eye[0], 0) && close_to(seen.views[WORLD].game_eye[2], -40));
    CHECK(close_to(seen.vertices[A_QUAD].pos[2], -20) && close_to(seen.vertices[A_BACK].pos[2], -20));

    // The game's world numbers go with the world: a point of them is in the
    // same place of it seen from any camera, and back
    {
        Frame g = base;
        View& w = g.views[WORLD];
        w.game_space = true;
        const float axes[9] = {0, 0, -1, 0, 1, 0, 1, 0, 0}, origin[3] = {3, -1, -25};   // (turned a quarter about y)
        memcpy(w.game_axes, axes, sizeof(axes)), memcpy(w.game_origin, origin, sizeof(origin));
        float place[3];
        const float b_world[3] = {-5, 1, -3};   // (20 ahead of the game's camera)
        CHECK(from_game(w, b_world, place) && close_to(place[0], 0) && close_to(place[1], 0) && close_to(place[2], -20));
        Camera moved;
        moved.move(up, 7, 2, -4);
        moved.turn(up, 0.4f, -0.2f);
        Frame gs;
        seen_from(g, moved, gs);
        float back[3];
        CHECK(from_game(gs.views[WORLD], b_world, place) && to_game(gs.views[WORLD], place, back));
        float there[3];
        moved.to_view(w.game_origin, there);
        for (int k = 0; k < 3; k++) CHECK(close_to(back[k], b_world[k], 1e-3f));
        CHECK(close_to(gs.views[WORLD].game_origin[0], there[0]) && close_to(gs.views[WORLD].game_origin[2], there[2]));
        CHECK(!from_game(base.views[WORLD], b_world, place) && !to_game(base.views[WORLD], place, back));   // (none known)
    }

    // What only turns with the camera stays around it wherever the camera goes
    Camera away;
    away.move(up, 50, 10, -30);
    away.turn(up, 0.3f, 0.1f);
    seen_from(base, away, seen);
    float turned[3];
    away.rotate(base.vertices[STAR_AT].pos, turned);
    const float* p = seen.vertices[STAR_AT].pos;
    CHECK(close_to(p[0], turned[0], 0.01f) && close_to(p[1], turned[1], 0.01f) && close_to(p[2], turned[2], 0.01f));
    away.to_view(base.vertices[A_QUAD].pos, turned);
    p = seen.vertices[A_QUAD].pos;
    CHECK(close_to(p[0], turned[0]) && close_to(p[1], turned[1]) && close_to(p[2], turned[2]));

    // A lens twice as wide: the views that go with the camera show twice as
    // much, a pixel covers twice as much, and nothing has moved
    Layout lay{496, 2, 1, 0, 0, 0};
    Camera wide;
    wide.lens = 2;
    CHECK(wide.moved());
    seen_from(base, wide, seen);
    const View &v = base.views[WORLD], &w = seen.views[WORLD];
    CHECK(close_to(w.lens[0], 0.5f) && close_to(seen.views[BACKDROP].lens[0], 0.5f) && seen.views[HUD].lens[0] == 2);
    CHECK(close_to(pixel_size(w, lay), 2 * pixel_size(v, lay), 1e-6f));
    float across, down, across2, down2, edge[3], edge2[3];
    view_angles(base, v, lay, across, down);
    view_angles(seen, w, lay, across2, down2);
    CHECK(close_to(across, 1) && close_to(down, 384.0f / 496.0f) && close_to(across2, 2 * across) && close_to(down2, 2 * down));
    CHECK(view_ray(base, v, lay, 496, 1, edge) && view_ray(seen, w, lay, 496, 1, edge2));
    CHECK(close_to(edge2[1], 2 * edge[1]) && close_to(std::fabs(edge[1]), down, 0.01f));
    for (size_t i = 0; i < VERTICES; i++) CHECK(memcmp(seen.vertices[i].pos, base.vertices[i].pos, 12) == 0);
    // (in a picture wider than the game's a full-width view shows more to the sides, and no more up and down)
    Layout wider{384.0f * 16 / 9, 2.5f, 1, 0, 0, (384.0f * 16 / 9 - 496) / 2};
    view_angles(base, v, wider, across2, down2);
    CHECK(close_to(across2, across * wider.view_w / 496) && close_to(down2, down));
}

static void test_pick() {
    const Frame base = test_frame();
    const View& world = base.views[WORLD];
    // A 4:3 window twice the game's screen
    Layout lay{496, 2, 1, 0, 0, 0};
    Options opt;
    float dir[3];
    CHECK(view_ray(base, world, lay, 496, 384, dir) && close_to(dir[0], 0) && close_to(dir[1], 0) && dir[2] == -1);
    CHECK(!view_ray(base, world, lay, -5, 384, dir) && !view_ray(base, world, lay, 496, 800, dir));
    CHECK(view_ray(base, base.views[HUD], lay, 128, 128, dir) && !view_ray(base, base.views[HUD], lay, 300, 128, dir));
    // A pixel of the window, as the rays of two rows one apart tell it
    float lower[3];
    // (to_window: view_ray the other way, for what is in front of the camera)
    for (float wx : {120.0f, 496.0f, 801.5f}) {
        CHECK(view_ray(base, world, lay, wx, 211, dir));
        const float far[3] = {dir[0] * 7, dir[1] * 7, dir[2] * 7}, behind_eye[3] = {0, 0, 3};
        float bx, by;
        CHECK(to_window(base, world, lay, far, bx, by) && close_to(bx, wx, 1e-3f) && close_to(by, 211, 1e-3f));
        CHECK(!to_window(base, world, lay, behind_eye, bx, by));
    }
    CHECK(view_ray(base, world, lay, 496, 300, dir) && view_ray(base, world, lay, 496, 301, lower));
    CHECK(pixel_size(world, lay) > 0 && close_to(std::fabs(lower[1] - dir[1]), pixel_size(world, lay), 1e-6f));

    float x, y;
    to_window(base, world, lay, base.models[MODEL_A].origin, x, y);
    CHECK(close_to(x, 496) && close_to(y, 384));
    Pick pick = pick_at(base, opt, lay, x, y);
    CHECK(pick.hit() && pick.view == WORLD && pick.model == MODEL_A && pick.list == 0 && close_to(pick.distance, 20));
    CHECK(pick.vertex >= A_QUAD && pick.vertex < A_QUAD + 6 && close_to(pick.point[2], -20));
    to_window(base, world, lay, base.models[MODEL_B].origin, x, y);
    pick = pick_at(base, opt, lay, x, y);
    CHECK(pick.hit() && pick.model == MODEL_B && pick.list == 0);
    // The triangle facing away, below A: not there from the game's camera,
    // which is behind it (the picture is the game's), but for the wire frame
    const float under_a[3] = {0, -2.3f, -20};
    to_window(base, world, lay, under_a, x, y);
    CHECK(!pick_at(base, opt, lay, x, y).hit());
    opt.mode = Shading::Wire;
    pick = pick_at(base, opt, lay, x, y);
    CHECK(pick.hit() && pick.model == MODEL_A && pick.list == 2 && pick.vertex == A_BACK);
    opt.culled = false;
    CHECK(!pick_at(base, opt, lay, x, y).hit());
    opt.culled = true;
    opt.mode = Shading::Normal;
    {
        // From the far side it faces the camera: there, with the culled faces shown
        Frame behind;
        seen_from(base, camera_behind(), behind);
        to_window(behind, behind.views[WORLD], lay, under_a, x, y);
        pick = pick_at(behind, opt, lay, x, y);
        CHECK(pick.hit() && pick.model == MODEL_A && pick.list == 2 && pick.vertex == A_BACK && close_to(pick.distance, 20));
        opt.culled = false;
        CHECK(!pick_at(behind, opt, lay, x, y).hit());
        opt.culled = true;
        // A step to the side of the game's camera crosses no triangle's plane: still not there
        const float up[3] = {0, 1, 0};
        Camera aside;
        aside.move(up, 3, 1, 5);
        seen_from(base, aside, behind);
        float moved[3];
        aside.to_view(under_a, moved);
        to_window(behind, behind.views[WORLD], lay, moved, x, y);
        CHECK(!pick_at(behind, opt, lay, x, y).hit());
        to_window(base, world, lay, under_a, x, y);
    }
    // The glass above A, unless it has all but faded away
    const float over_a[3] = {0, 2.3f, -20};
    to_window(base, world, lay, over_a, x, y);
    pick = pick_at(base, opt, lay, x, y);
    CHECK(pick.hit() && pick.model == MODEL_A && pick.list == 1 && pick.vertex == A_GLASS);
    {
        Frame faded = base;
        for (uint32_t i = A_GLASS; i < A_GLASS + 3; i++) faded.vertices[i].color = 0x08FFFFFFu;
        CHECK(!pick_at(faded, opt, lay, x, y).hit());
    }
    // The gauge, in its own corner and through its own lens; without the
    // HUD there is nothing behind it. The star belongs to no model
    pick = pick_at(base, opt, lay, 128, 150);
    CHECK(pick.hit() && pick.view == HUD && pick.model == MODEL_GAUGE && close_to(pick.distance, 5));
    opt.overlays = false;
    CHECK(!pick_at(base, opt, lay, 128, 150).hit());
    opt.overlays = true;
    const float star[3] = {-800, 633, -1000};
    to_window(base, base.views[BACKDROP], lay, star, x, y);
    pick = pick_at(base, opt, lay, x, y);
    CHECK(pick.hit() && pick.view == BACKDROP && pick.model == -1);
    // A later layer covers an earlier one, however near that one's triangles are
    {
        Frame near_star = base;
        for (uint32_t i = STAR_AT; i < STAR_AT + 3; i++) near_star.vertices[i].pos[2] = -2;
        const float behind_a[3] = {0, 0, -2};
        for (uint32_t i = STAR_AT; i < STAR_AT + 3; i++) near_star.vertices[i].pos[0] += 800, near_star.vertices[i].pos[1] -= 633;
        to_window(base, world, lay, behind_a, x, y);
        pick = pick_at(near_star, opt, lay, x, y);
        CHECK(pick.hit() && pick.view == WORLD && pick.model == MODEL_A);
        opt.solo = BACKDROP;
        pick = pick_at(near_star, opt, lay, x, y);
        CHECK(pick.hit() && pick.view == BACKDROP && close_to(pick.distance, 2));
        opt.solo = -1;
    }
    CHECK(!pick_at(base, opt, lay, 900, 700).hit());
    opt.solo = 5;   // a view that is not there: nothing is shown
    CHECK(!pick_at(base, opt, lay, 496, 384).hit());
    opt.solo = -1;

    // From the free camera: B is where its ray says, in a 4:3 and in a 16:9 window
    const float up[3] = {0, 1, 0};
    Camera cam;
    cam.move(up, 6, 0, 0);
    Frame seen;
    seen_from(base, cam, seen);
    pick = pick_at(seen, opt, lay, 496, 384);
    CHECK(pick.hit() && pick.model == MODEL_B && close_to(pick.distance, 20));
    cam.turn(up, 0.2f, -0.1f);
    cam.move(up, 0.5f, -0.25f, 3);
    seen_from(base, cam, seen);
    const float* a = seen.models[MODEL_A].origin;
    to_window(seen, seen.views[WORLD], lay, a, x, y);
    pick = pick_at(seen, opt, lay, x, y);
    CHECK(pick.hit() && pick.model == MODEL_A && close_to(pick.distance, -a[2], 1e-2f));
    Layout wide{384.0f * 16 / 9, 2.5f, 1, 0, 0, (384.0f * 16 / 9 - 496) / 2};
    to_window(seen, seen.views[WORLD], wide, a, x, y);
    pick = pick_at(seen, opt, wide, x, y);
    CHECK(pick.hit() && pick.model == MODEL_A);
    to_window(seen, seen.views[WORLD], wide, seen.models[MODEL_B].origin, x, y);
    pick = pick_at(seen, opt, wide, x, y);
    CHECK(pick.hit() && pick.model == MODEL_B);
    // (the gauge keeps its place on the game's screen, in the middle of the wider picture)
    pick = pick_at(seen, opt, wide, (wide.game_x0 + 64) * wide.scale, 75 * wide.scale);
    CHECK(pick.hit() && pick.view == HUD);
    // In an end of a band of the screen it goes out with that side, as far as the layout says
    wide.side_x = 40;
    pick = pick_at(seen, opt, wide, (wide.game_x0 + 64) * wide.scale, 75 * wide.scale);
    CHECK(pick.hit() && pick.view == HUD);   // (no bands: where it was)
    seen.bands = {{0, 128, 140, 300}};
    pick = pick_at(seen, opt, wide, (wide.game_x0 + 64 - 40) * wide.scale, 75 * wide.scale);
    CHECK(pick.hit() && pick.view == HUD);
    float ray[3], moved[3];
    // (its rectangle, 16 to 112 across, is 40 further left)
    CHECK(view_ray(seen, seen.views[HUD], wide, (wide.game_x0 + 16 - 40 + 2) * wide.scale, 75 * wide.scale, ray));
    CHECK(!view_ray(seen, seen.views[HUD], wide, (wide.game_x0 + 112 - 2) * wide.scale, 75 * wide.scale, ray));
    CHECK(view_ray(seen, seen.views[HUD], wide, (wide.game_x0 + 64 - 40) * wide.scale, 64 * wide.scale, moved));
    seen.bands.clear();
    CHECK(view_ray(seen, seen.views[HUD], wide, (wide.game_x0 + 64) * wide.scale, 64 * wide.scale, ray));
    CHECK(close_to(ray[0], moved[0]) && close_to(ray[1], moved[1]));
}

static void test_to_show() {
    const Frame base = test_frame();
    Layout lay{496, 2, 1, 0, 0, 0};
    Options opt;
    Frame shown;
    to_show(base, opt, lay, shown);
    // Everything, the culled faces among the opaque ones of their view; the
    // lists are view by view, each one's opaque then its translucent
    CHECK(shown.vertices.size() == VERTICES && shown.views.size() == 3 && shown.models.empty() && shown.materials.size() == 4);
    CHECK(shown.number == 42 && shown.polygons == 7 && shown.screen_h == 384);
    const View& w = shown.views[WORLD];
    CHECK(shown.views[BACKDROP].opaque.first == 0 && shown.views[BACKDROP].opaque.count == 3);
    CHECK(w.opaque.first == 3 && w.opaque.count == 18 && w.translucent.first == 21 && w.translucent.count == 3 && w.culled.count == 0);
    CHECK(shown.views[HUD].opaque.first == 24 && shown.views[HUD].opaque.count == 3 && shown.views[HUD].translucent.count == 0);
    CHECK(shown.vertices[3 + 12].source == B_BACK && shown.vertices[21].source == A_GLASS);
    // From the game's camera none of the culled faces is drawn, as in the
    // game: each is in the list, shrunk to a point (the two quads are whole)
    CHECK(count_drawn(shown, w.opaque) == 4 && count_drawn(shown, w.translucent) == 1);
    {
        // From the far side both are, and nothing else changes
        Frame behind, from_behind;
        seen_from(base, camera_behind(), behind);
        to_show(behind, opt, lay, from_behind);
        const View& b = from_behind.views[WORLD];
        CHECK(from_behind.vertices.size() == VERTICES && b.opaque.first == 3 && b.opaque.count == 18);
        CHECK(count_drawn(from_behind, b.opaque) == 6 && from_behind.vertices[3 + 12].source == B_BACK);
        for (size_t k = 0; k < 3; k++) CHECK(memcmp(from_behind.vertices[3 + 12 + k].pos, behind.vertices[B_BACK + k].pos, 12) == 0);
        // A's culled triangle see-through (a model fading in): drawn with
        // the see-through ones, after them, and left a point among the opaque
        Frame fading = base, fading_behind, fading_shown;
        for (uint32_t k = A_BACK; k < A_BACK + 3; k++) fading.vertices[k].color = 0x80808080u;
        seen_from(fading, camera_behind(), fading_behind);
        to_show(fading_behind, opt, lay, fading_shown);
        const View& fb = fading_shown.views[WORLD];
        CHECK(fb.opaque.count == 18 && count_drawn(fading_shown, fb.opaque) == 5);
        CHECK(fb.translucent.first == 21 && fb.translucent.count == 6 && count_drawn(fading_shown, fb.translucent) == 2);
        CHECK(fading_shown.vertices.size() == VERTICES + 3 && fading_shown.vertices[fb.translucent.first + 3].source == A_BACK);
        CHECK(fading_shown.vertices[fb.translucent.first + 3].color == 0x80808080u);
        // (from the game's camera it is not drawn, as the solid ones)
        to_show(fading, opt, lay, fading_shown);
        CHECK(fading_shown.views[WORLD].translucent.count == 3 && fading_shown.vertices.size() == VERTICES);
        // (a step aside is not the far side)
        const float up[3] = {0, 1, 0};
        Camera aside;
        aside.move(up, 3, 1, 5);
        seen_from(base, aside, behind);
        to_show(behind, opt, lay, from_behind);
        CHECK(count_drawn(from_behind, from_behind.views[WORLD].opaque) == 4);
    }
    CHECK(w.lens[1] == base.views[WORLD].lens[1] && w.layer == 1 && w.role == View::Role::World && w.source == 1);
    CHECK(count_material(shown, Material::Mark) == 0);
    opt.culled = false;
    to_show(base, opt, lay, shown);
    CHECK(shown.vertices.size() == VERTICES - 6 && shown.views[WORLD].opaque.count == 12);
    opt.culled = true;
    opt.overlays = false;
    {   // (the two planes of the picture over the views go with it)
        Frame planes = base;
        planes.over = planes.over_upper = planes.over_lower = std::make_shared<Picture>();
        planes.over_lower_once = true, planes.over_lower_across = 25;
        to_show(planes, opt, lay, shown);
        CHECK(!shown.over && !shown.over_upper && !shown.over_lower);
        opt.overlays = true;
        to_show(planes, opt, lay, shown);
        CHECK(shown.over_upper == planes.over_upper && shown.over_lower == planes.over_lower && shown.over_lower_once && shown.over_lower_across == 25);
        opt.overlays = false;
    }
    to_show(base, opt, lay, shown);
    CHECK(shown.vertices.size() == VERTICES - 3 && shown.views.size() == 3 && shown.views[HUD].opaque.count == 0);
    opt.overlays = true;

    // A selected: its 12 vertices in the selection's colour over their own
    // texture, and its outline (4 edges of the quad, 3 of each triangle; 6
    // vertices an edge) drawn with the opaque ones
    const size_t edges = 10, tinted = 12;
    opt.selected = MODEL_A;
    to_show(base, opt, lay, shown);
    CHECK(shown.vertices.size() == VERTICES + edges * 6);
    CHECK(shown.views[WORLD].opaque.count == 18 + edges * 6 && shown.views[WORLD].translucent.count == 3);
    CHECK(count_material(shown, Material::Mark) == tinted + edges * 6);
    for (const Vertex& x : shown.vertices) {
        const Material& m = shown.material(x);
        bool of_a = x.source != NO_INDEX && (base.models[MODEL_A].opaque.has(x.source) || base.models[MODEL_A].translucent.has(x.source) ||
                                         base.models[MODEL_A].culled.has(x.source));
        CHECK(m.is(Material::Mark) == (of_a || x.source == NO_INDEX));
        if (!m.is(Material::Mark)) {
            CHECK(x.color == base.vertices[x.source].color && x.material == base.vertices[x.source].material);
            continue;
        }
        CHECK(m.is(Material::SelfLit) && !m.is(Material::OwnShade) && !m.is(Material::Bright));
        if (x.source == NO_INDEX) {   // a line: plain colour
            CHECK(!m.is(Material::Textured) && (x.color >> 24) == 0xFF);
            continue;
        }
        const Material& was = base.material(base.vertices[x.source]);
        CHECK(m.is(Material::Textured) == was.is(Material::Textured) && m.texture == was.texture);
        CHECK((x.color & 0xFFFFFF) == 0x40B0FF && (x.color >> 24) == (base.vertices[x.source].color >> 24));
    }
    // Its copies lit as well (B is of the same model, the gauge is not): B's
    // 9 vertices in the weaker colour, and its 7 edges, thinner, before A's
    opt.copies = true;
    to_show(base, opt, lay, shown);
    CHECK(shown.vertices.size() == VERTICES + (edges + 7) * 6);
    CHECK(shown.views[WORLD].opaque.count == 18 + (edges + 7) * 6 && shown.views[HUD].opaque.count == 3);
    CHECK(count_material(shown, Material::Mark) == tinted + 9 + (edges + 7) * 6);
    {
        size_t of_a = 0, of_b = 0;
        for (const Vertex& x : shown.vertices) {
            if (x.source == NO_INDEX) continue;
            const Vertex& was = base.vertices[x.source];
            const Model &a = base.models[MODEL_A], &b = base.models[MODEL_B];
            const bool in_a = a.opaque.has(x.source) || a.translucent.has(x.source) || a.culled.has(x.source);
            const bool in_b = b.opaque.has(x.source) || b.culled.has(x.source);
            of_a += in_a, of_b += in_b;
            CHECK(shown.material(x).is(Material::Mark) == (in_a || in_b));
            CHECK((x.color >> 24) == (was.color >> 24));
            CHECK((x.color & 0xFFFFFF) == (in_a ? 0x40B0FFu : in_b ? 0x98D8FFu : was.color & 0xFFFFFF));
            if (in_b) CHECK(shown.material(x).is(Material::SelfLit) && shown.material(x).texture == base.material(was).texture);
        }
        CHECK(of_a == tinted && of_b == 9);
        // (the lines come after the view's 18 opaque vertices: B's, then A's over them)
        const uint32_t lines = shown.views[WORLD].opaque.first + 18;
        for (size_t k = 0; k < (edges + 7) * 6; k++) CHECK(shown.vertices[lines + k].color == (k < 7 * 6 ? 0xFF48B0E0u : 0xFF30D8FFu));
        float x0, y0, x1, y1;
        to_window(shown, shown.views[WORLD], lay, shown.vertices[lines].pos, x0, y0);
        to_window(shown, shown.views[WORLD], lay, shown.vertices[lines + 1].pos, x1, y1);
        CHECK(close_to(std::hypot(x1 - x0, y1 - y0), 1.2f, 0.05f));
        to_window(shown, shown.views[WORLD], lay, shown.vertices[lines + 7 * 6].pos, x0, y0);
        to_window(shown, shown.views[WORLD], lay, shown.vertices[lines + 7 * 6 + 1].pos, x1, y1);
        CHECK(close_to(std::hypot(x1 - x0, y1 - y0), 2.0f, 0.05f));
    }
    // A copy is of the model wherever it is: one in another view is lit too
    {
        Frame twice = base;
        twice.models[MODEL_GAUGE].id = twice.models[MODEL_A].id;
        to_show(twice, opt, lay, shown);
        CHECK(shown.views[HUD].opaque.count == 3 + 3 * 6 && count_material(shown, Material::Mark) == tinted + 9 + 3 + (edges + 7 + 3) * 6);
        CHECK((shown.vertices[shown.views[HUD].opaque.first].color & 0xFFFFFF) == 0x98D8FF);
        // The one in the other view selected: it the strong one, the two of the world the weak
        opt.selected = MODEL_GAUGE;
        to_show(twice, opt, lay, shown);
        CHECK((shown.vertices[shown.views[HUD].opaque.first].color & 0xFFFFFF) == 0x40B0FF);
        CHECK((shown.vertices[shown.views[WORLD].opaque.first].color & 0xFFFFFF) == 0x98D8FF);
        CHECK((shown.vertices[shown.views[WORLD].opaque.first + 6].color & 0xFFFFFF) == 0x98D8FF);
        CHECK(count_material(shown, Material::Mark) == tinted + 9 + 3 + (edges + 7 + 3) * 6);
        // (the view it is in not shown: its copies are lit all the same)
        opt.overlays = false;
        to_show(twice, opt, lay, shown);
        CHECK(shown.views[HUD].opaque.count == 0 && count_material(shown, Material::Mark) == tinted + 9 + (edges + 7) * 6);
        opt.overlays = true;
    }
    // A model with no other copy, and nothing selected: as without
    opt.selected = MODEL_GAUGE;
    to_show(base, opt, lay, shown);
    CHECK(shown.vertices.size() == VERTICES + 3 * 6 && count_material(shown, Material::Mark) == 3 + 3 * 6);
    opt.selected = -1;
    to_show(base, opt, lay, shown);
    CHECK(shown.vertices.size() == VERTICES && count_material(shown, Material::Mark) == 0);
    opt.copies = false;
    opt.selected = 7;   // a model that is not there: no selection
    to_show(base, opt, lay, shown);
    CHECK(shown.vertices.size() == VERTICES && count_material(shown, Material::Mark) == 0);
    // The selected model with its culled faces hidden: 7 edges, 9 vertices
    opt.selected = MODEL_A;
    opt.culled = false;
    to_show(base, opt, lay, shown);
    CHECK(shown.vertices.size() == VERTICES - 6 + 7 * 6 && count_material(shown, Material::Mark) == 9 + 7 * 6);
    opt.culled = true;

    // No textures: each material without its own, the rest of it as it was
    opt.mode = Shading::Flat;
    to_show(base, opt, lay, shown);
    CHECK(shown.vertices.size() == VERTICES + edges * 6 && count_material(shown, Material::Textured) == 0);
    CHECK(count_material(shown, Material::SeeThrough) == 0 && count_material(shown, Material::Mark) == tinted + edges * 6);
    CHECK(count_material(shown, Material::OwnShade) == 3 + 3);   // (B's culled triangle and the gauge)
    for (size_t i = 0; i < 4; i++) CHECK(shown.materials[i] == base.materials[i]);
    opt.selected = -1;
    to_show(base, opt, lay, shown);
    CHECK(shown.vertices.size() == VERTICES && shown.materials.size() == 4 + 2 && count_material(shown, Material::Textured) == 0);

    // The wire frame: every edge a thin quad, the lines 1.2 pixels of the window wide
    opt.mode = Shading::Wire;
    to_show(base, opt, lay, shown);
    CHECK(shown.views[BACKDROP].opaque.count == 3 * 6 && shown.views[HUD].opaque.count == 3 * 6);
    CHECK(shown.views[WORLD].opaque.count == (2 * 4 + 3 * 3) * 6 && shown.views[WORLD].translucent.count == 0);
    CHECK(shown.vertices.size() == (3 + 2 * 4 + 3 * 3 + 3) * 6);
    CHECK(count_material(shown, Material::Mark) == shown.vertices.size() && count_material(shown, Material::Textured) == 0);
    for (const Vertex& x : shown.vertices) CHECK(x.source == NO_INDEX);
    {
        // (the first edge of the world runs along the bottom of B's quad)
        float x0, y0, x1, y1;
        uint32_t first = shown.views[WORLD].opaque.first;
        to_window(shown, shown.views[WORLD], lay, shown.vertices[first].pos, x0, y0);
        to_window(shown, shown.views[WORLD], lay, shown.vertices[first + 1].pos, x1, y1);
        CHECK(close_to(std::hypot(x1 - x0, y1 - y0), 1.2f, 0.05f));
    }
    opt.selected = MODEL_B;   // its outline over the rest: 4 + 3 edges more
    to_show(base, opt, lay, shown);
    CHECK(shown.views[WORLD].opaque.count == (2 * 4 + 3 * 3 + 7) * 6);
    opt.copies = true;        // and its copy's, A's 10 edges, before its own
    to_show(base, opt, lay, shown);
    CHECK(shown.views[WORLD].opaque.count == (2 * 4 + 3 * 3 + 7 + 10) * 6);
    {
        const uint32_t lines = shown.views[WORLD].opaque.first + (2 * 4 + 3 * 3) * 6;
        for (size_t k = 0; k < (10 + 7) * 6; k++) CHECK(shown.vertices[lines + k].color == (k < 10 * 6 ? 0xFF48B0E0u : 0xFF30D8FFu));
    }
    opt.copies = false;
    opt.selected = -1;
    // An edge that goes behind the eye is cut in front of it; one wholly behind is left out
    {
        Frame through = base;
        through.vertices[GAUGE].pos[2] = 3;
        through.vertices[GAUGE + 1].pos[2] = 3;
        opt.solo = HUD;
        to_show(through, opt, lay, shown);
        CHECK(shown.vertices.size() == 2 * 6);
        for (const Vertex& x : shown.vertices) CHECK(x.pos[2] < 0);
    }
    opt.solo = 5;
    to_show(base, opt, lay, shown);
    CHECK(shown.views.size() == 3 && shown.vertices.empty() && shown.views[WORLD].opaque.count == 0);
}

// What a frame holds besides its views (the pictures behind and over them,
// the texture memory) goes through both tools untouched and uncopied, and the
// options say which pictures are drawn
// A vehicle in a view of its own: its far side stays whole beside what is
// drawn, for a renderer that casts its shadow
static void test_vehicle() {
    Frame base = test_frame();
    Layout lay{496, 2, 1, 0, 0, 0};
    Options opt;
    Frame shown;
    // (the world's view is no vehicle's: test_to_show has it with no culled faces)
    CHECK(!base.vehicle(base.views[WORLD]) && !base.vehicle(base.views[HUD]));
    base.materials[TEXTURED].flags |= Material::Bodywork;
    base.views[WORLD].role = View::Role::WithWorld;
    CHECK(base.vehicle(base.views[WORLD]) && !base.vehicle(base.views[BACKDROP]) && !base.vehicle(base.views[HUD]));
    View none = base.views[WORLD];
    none.opaque = {};
    CHECK(!base.vehicle(none));
    none.opaque = {B_QUAD, 0};   // (nothing drawn, where a car's bodywork begins)
    CHECK(!base.vehicle(none));
    none.opaque = {4000, 3};
    CHECK(!base.vehicle(none));
    base.vertices[B_QUAD].material = 99;   // (a first vertex of no material)
    CHECK(!base.vehicle(base.views[WORLD]));
    base.vertices[B_QUAD].material = TEXTURED;

    auto whole = [&](const Frame& f, Range r, std::initializer_list<uint32_t> sources) {
        if (r.count != sources.size() * 3 || size_t(r.first) + r.count > f.vertices.size()) return false;
        size_t at = r.first;
        for (uint32_t source : sources)
            for (uint32_t k = 0; k < 3; k++, at++) {
                // (as it is in the frame it was made of, each triangle with its area)
                if (f.vertices[at].source != source + k) return false;
            }
        return count_drawn(f, r) == r.count / 3;
    };
    // From the game's camera: drawn as before (none of the far side), and the far side after the lists
    to_show(base, opt, lay, shown);
    const View* w = &shown.views[WORLD];
    CHECK(w->opaque.first == 3 && w->opaque.count == 18 && w->translucent.first == 21 && w->translucent.count == 3);
    CHECK(count_drawn(shown, w->opaque) == 4);
    CHECK(w->culled.first == 24 && whole(shown, w->culled, {B_BACK, A_BACK}));
    CHECK(shown.views[HUD].opaque.first == 30 && shown.views[HUD].opaque.count == 3 && shown.views[HUD].culled.count == 0);
    CHECK(shown.views[BACKDROP].culled.count == 0 && shown.vertices.size() == VERTICES + 6);
    CHECK(shown.vehicle(*w));   // (a renderer knows it the same way)
    // From behind, where they are drawn too: whole all the same
    Frame behind;
    seen_from(base, camera_behind(), behind);
    to_show(behind, opt, lay, shown);
    w = &shown.views[WORLD];
    CHECK(count_drawn(shown, w->opaque) == 6 && whole(shown, w->culled, {B_BACK, A_BACK}));
    // With the culled faces not shown they are not drawn, and still there for the shadow
    opt.culled = false;
    to_show(behind, opt, lay, shown);
    w = &shown.views[WORLD];
    CHECK(w->opaque.count == 12 && count_drawn(shown, w->opaque) == 4 && whole(shown, w->culled, {B_BACK, A_BACK}));
    opt.culled = true;
    // Without its textures too
    opt.mode = Shading::Flat;
    to_show(base, opt, lay, shown);
    w = &shown.views[WORLD];
    CHECK(whole(shown, w->culled, {B_BACK, A_BACK}) && shown.vehicle(*w));
    {
        // (the far side too: a face of it with a texture has none)
        Frame painted = base;
        for (uint32_t k = 0; k < 3; k++) painted.vertices[B_BACK + k].material = TEXTURED;
        to_show(painted, opt, lay, shown);
        const Range far_side = shown.views[WORLD].culled;
        CHECK(far_side.count == 6);
        for (uint32_t k = far_side.first; k < far_side.end() && k < shown.vertices.size(); k++) {
            const Material& m = shown.material(shown.vertices[k]);
            CHECK(!m.is(Material::Textured) && m.texture == 0);
            CHECK(m.is(Material::Bodywork) == (k < far_side.first + 3));
        }
        opt.mode = Shading::Normal;
        to_show(painted, opt, lay, shown);
        CHECK(shown.material(shown.vertices[shown.views[WORLD].culled.first]).is(Material::Textured));
    }
    // In wire frame there are only lines: none
    opt.mode = Shading::Wire;
    to_show(base, opt, lay, shown);
    CHECK(shown.views[WORLD].culled.count == 0);
    opt.mode = Shading::Normal;
    // A model a tool has hidden casts nothing: its far side is not there
    base.models[MODEL_B].hidden = true;
    to_show(base, opt, lay, shown);
    CHECK(whole(shown, shown.views[WORLD].culled, {A_BACK}));
    base.models[MODEL_A].hidden = true;
    to_show(base, opt, lay, shown);
    CHECK(shown.views[WORLD].culled.count == 0);
    base.models[MODEL_B].hidden = base.models[MODEL_A].hidden = false;
    // The view alone, or not shown at all
    opt.solo = HUD;
    to_show(base, opt, lay, shown);
    CHECK(shown.views[WORLD].culled.count == 0 && shown.views[WORLD].opaque.count == 0);
    opt.solo = WORLD;
    to_show(base, opt, lay, shown);
    CHECK(whole(shown, shown.views[WORLD].culled, {B_BACK, A_BACK}));
}

// Particles (Material::Particle): what a game turns to its camera, two of
// them in a view of their own drawn after the world, one right in front of
// model A. A camera elsewhere finds them turned to itself; they have no
// edges, keep their material in every mode and are not picked
static void test_particles() {
    Frame base = test_frame();
    const uint32_t PUFF = uint32_t(base.materials.size());
    base.materials.push_back({Material::Particle | Material::InWorld | Material::NoShadow, 0x12345, 0, 1.0f, 1.5f});
    const float centres[2][3] = {{0, 0, -10}, {3, 1, -12}};
    const float half = 1.5f;
    const uint32_t first = uint32_t(base.vertices.size());
    auto unit = [](float* v) {
        const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        for (int k = 0; k < 3; k++) v[k] /= l;
    };
    for (const float* c : centres) {
        // (as a game makes one: upright, its normal towards the eye)
        float d[3] = {-c[0], -c[1], -c[2]};
        unit(d);
        float r[3] = {d[2], 0, -d[0]};   // up x d
        unit(r);
        const float u[3] = {d[1] * r[2] - d[2] * r[1], d[2] * r[0] - d[0] * r[2], d[0] * r[1] - d[1] * r[0]};
        const float sign[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        for (int i : {0, 1, 2, 0, 2, 3}) {
            Vertex v;
            for (int k = 0; k < 3; k++) v.pos[k] = c[k] + half * (sign[i][0] * r[k] + sign[i][1] * u[k]), v.normal[k] = d[k];
            v.uv[0] = sign[i][0], v.uv[1] = sign[i][1];
            v.color = 0x80C0B0A0u;
            v.material = PUFF;
            v.shade = 0.25f;
            v.source = uint32_t(base.vertices.size());
            base.vertices.push_back(v);
        }
    }
    View dust = base.views[WORLD];
    dust.role = View::Role::WithWorld;
    dust.layer = 3;
    dust.opaque = {first, 0};
    dust.translucent = {first, 12};
    dust.culled = {};
    base.views.push_back(dust);
    const size_t DUST = base.views.size() - 1;
    CHECK(base.particle(base.vertices[first]) && !base.particle(base.vertices[A_QUAD]));
    Vertex stray;
    stray.material = 99;
    CHECK(!base.particle(stray));

    // The same frame with nothing in it a particle: what the camera does to any vertex
    Frame plain = base;
    plain.materials[PUFF].flags &= ~uint32_t(Material::Particle);
    auto middle = [](const Vertex* q, float* c) {
        for (int k = 0; k < 3; k++) c[k] = 0.5f * (q[0].pos[k] + q[2].pos[k]);
    };
    const float up[3] = {0, 1, 0};
    // From the game's camera, and from one that only turns: as any other vertex
    Frame seen, other;
    Camera cam;
    for (int turned = 0; turned < 2; turned++) {
        if (turned) cam.turn(up, 0.7f, -0.2f);
        seen_from(base, cam, seen);
        seen_from(plain, cam, other);
        for (uint32_t i = first; i < first + 12; i++)
            CHECK(memcmp(seen.vertices[i].pos, other.vertices[i].pos, 12) == 0 && memcmp(seen.vertices[i].normal, other.vertices[i].normal, 12) == 0);
    }
    // From a quarter of the way round the first one, at its height: it has
    // turned about the world's up, still upright, and faces the camera
    cam.reset();
    cam.pos[0] = 10, cam.pos[2] = -10;
    seen_from(base, cam, seen);
    seen_from(plain, cam, other);
    {
        const Vertex* q = &seen.vertices[first];
        const float want[4][3] = {{-10, -half, half}, {-10, -half, -half}, {-10, half, -half}, {-10, half, half}};
        const int corner[6] = {0, 1, 2, 0, 2, 3};
        for (int i = 0; i < 6; i++) {
            for (int k = 0; k < 3; k++) CHECK(close_to(q[i].pos[k], want[corner[i]][k]));
            CHECK(close_to(q[i].normal[0], 1) && close_to(q[i].normal[1], 0) && close_to(q[i].normal[2], 0));
            // (and nothing else of it is another)
            CHECK(q[i].uv[0] == base.vertices[first + uint32_t(i)].uv[0] && q[i].color == 0x80C0B0A0u && q[i].material == PUFF && q[i].shade == 0.25f &&
                  q[i].source == first + uint32_t(i));
        }
        // What is no particle is where it was
        CHECK(close_to(other.vertices[first].pos[0], -half - 10) && close_to(other.vertices[first].pos[2], 0));
        for (uint32_t i = 0; i < first; i++) CHECK(memcmp(seen.vertices[i].pos, other.vertices[i].pos, 12) == 0);
    }
    // From anywhere: each one about its own middle, as big, flat towards the camera
    const float eyes[4][3] = {{4, 7, -3}, {-20, 1, -30}, {0, -5, -10.5f}, {3, 1, -40}};
    for (const float* eye : eyes) {
        cam.reset();
        cam.turn(up, 0.4f, 0.3f);
        memcpy(cam.pos, eye, sizeof(cam.pos));
        seen_from(base, cam, seen);
        for (int n = 0; n < 2; n++) {
            const Vertex* q = &seen.vertices[first + 6 * uint32_t(n)];
            float c[3], was[3];
            middle(q, c);
            cam.to_view(centres[n], was);
            float to_eye[3] = {-c[0], -c[1], -c[2]};
            unit(to_eye);
            for (int k = 0; k < 3; k++) CHECK(close_to(c[k], was[k]));
            for (int i = 0; i < 6; i++) {
                const float d[3] = {q[i].pos[0] - c[0], q[i].pos[1] - c[1], q[i].pos[2] - c[2]};
                CHECK(close_to(d[0] * to_eye[0] + d[1] * to_eye[1] + d[2] * to_eye[2], 0));
                CHECK(close_to(std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), half * std::sqrt(2.0f)));
                for (int k = 0; k < 3; k++) CHECK(close_to(q[i].normal[k], to_eye[k]));
            }
            // (its sides as long, its corners in the same order round it)
            const float side[3] = {q[1].pos[0] - q[0].pos[0], q[1].pos[1] - q[0].pos[1], q[1].pos[2] - q[0].pos[2]};
            const float rise[3] = {q[2].pos[0] - q[1].pos[0], q[2].pos[1] - q[1].pos[1], q[2].pos[2] - q[1].pos[2]};
            const float face[3] = {side[1] * rise[2] - side[2] * rise[1], side[2] * rise[0] - side[0] * rise[2], side[0] * rise[1] - side[1] * rise[0]};
            CHECK(close_to(face[0] * to_eye[0] + face[1] * to_eye[1] + face[2] * to_eye[2], 4 * half * half, 1e-2f));
        }
    }
    // From its own middle, or from right behind it: left as it is
    for (const float z : {-10.0f, -25.0f}) {
        cam.reset();
        cam.pos[2] = z;
        seen_from(base, cam, seen);
        seen_from(plain, cam, other);
        for (uint32_t i = first; i < first + 6; i++) CHECK(memcmp(seen.vertices[i].pos, other.vertices[i].pos, 12) == 0);
    }
    // In a view that only turns with the camera (what is infinitely far
    // away) the eye is where it was: as any other vertex. And in one that
    // stays where the game drew it nothing moves at all
    for (View::Role role : {View::Role::Backdrop, View::Role::Overlay}) {
        Frame far = base, far_plain = plain;
        far.views[DUST].role = far_plain.views[DUST].role = role;
        cam.reset();
        cam.turn(up, 0.5f, 0.1f);
        cam.pos[0] = 10, cam.pos[1] = 3;
        seen_from(far, cam, seen);
        seen_from(far_plain, cam, other);
        for (uint32_t i = first; i < first + 12; i++) {
            CHECK(memcmp(seen.vertices[i].pos, other.vertices[i].pos, 12) == 0 && memcmp(seen.vertices[i].normal, other.vertices[i].normal, 12) == 0);
            CHECK((memcmp(seen.vertices[i].pos, base.vertices[i].pos, 12) == 0) == (role == View::Role::Overlay));
        }
    }
    // Among triangles that are no particle's, three before it (a list is
    // not all particles, nor do they begin at a sixth vertex): turned all the same
    {
        Frame mixed = base;
        for (int k = 0; k < 3; k++) mixed.vertices.insert(mixed.vertices.begin() + first, base.vertices[A_GLASS + 2 - k]);
        mixed.views[DUST].translucent = {first, 15};
        cam.reset();
        cam.pos[0] = 10, cam.pos[2] = -10;
        seen_from(mixed, cam, seen);
        seen_from(base, cam, other);
        for (uint32_t i = 0; i < 12; i++) CHECK(memcmp(seen.vertices[first + 3 + i].pos, other.vertices[first + i].pos, 12) == 0);
        CHECK(close_to(seen.vertices[first].pos[0], base.vertices[A_GLASS].pos[0] - 10));
    }
    // A list that ends half way through one: nothing is read past it
    {
        Frame cut = base;
        cut.vertices.resize(first + 9);
        cam.reset();
        cam.pos[0] = 10;
        seen_from(cut, cam, seen);
        CHECK(seen.vertices.size() == first + 9 && close_to(seen.vertices[first + 6].pos[0], cut.vertices[first + 6].pos[0] - 10));
        const Vertex* q = &seen.vertices[first];
        CHECK(!close_to(q[0].pos[0], cut.vertices[first].pos[0] - 10));   // (the whole one before it is turned)
    }

    // Shown: as it is, in its own material with or without textures; no edges in wire frame
    Layout lay{496, 2, 1, 0, 0, 0};
    Options opt;
    Frame shown;
    to_show(base, opt, lay, shown);
    CHECK(shown.views[DUST].translucent.count == 12 && shown.views[DUST].opaque.count == 0);
    for (uint32_t i = 0; i < 12; i++) {
        const Vertex& x = shown.vertices[shown.views[DUST].translucent.first + i];
        CHECK(x.material == PUFF && x.source == first + i && memcmp(x.pos, base.vertices[first + i].pos, 12) == 0);
    }
    opt.mode = Shading::Flat;
    to_show(base, opt, lay, shown);
    CHECK(shown.views[DUST].translucent.count == 12);
    for (uint32_t i = 0; i < 12; i++) CHECK(shown.vertices[shown.views[DUST].translucent.first + i].material == PUFF);
    CHECK(shown.materials[PUFF] == base.materials[PUFF]);
    CHECK(!shown.material(shown.vertices[shown.views[WORLD].opaque.first]).is(Material::Textured));   // (the rest has lost its textures)
    opt.mode = Shading::Wire;
    to_show(base, opt, lay, shown);
    CHECK(shown.views[DUST].opaque.count == 0 && shown.views[DUST].translucent.count == 0 && shown.views[WORLD].opaque.count > 0);
    to_show(plain, opt, lay, shown);
    CHECK(shown.views[DUST].opaque.count > 0);   // (what is no particle has its edges)

    // A click on the one in front of model A picks the model behind it
    opt = Options{};
    float x, y;
    to_window(base, base.views[DUST], lay, centres[0], x, y);
    Pick pick = pick_at(base, opt, lay, x, y);
    CHECK(pick.hit() && pick.view == WORLD && pick.model == MODEL_A && close_to(pick.distance, 20));
    pick = pick_at(plain, opt, lay, x, y);
    CHECK(pick.hit() && pick.view == int(DUST) && pick.model == -1 && close_to(pick.distance, 10));
    // ... and one with nothing behind it picks nothing
    to_window(base, base.views[DUST], lay, centres[1], x, y);
    CHECK(!pick_at(base, opt, lay, x, y).hit() && pick_at(plain, opt, lay, x, y).hit());
}

static void test_pictures() {
    Frame base = test_frame();
    auto behind = std::make_shared<Picture>();
    behind->w = 4, behind->h = 2, behind->pixels.assign(8, 0xFF102030u);
    auto over = std::make_shared<Picture>();
    over->w = 2, over->h = 2, over->pixels.assign(4, 0x80FFFFFFu);
    auto texels = std::make_shared<Texels>();
    texels->w = 2, texels->h = 1, texels->data = {0x1234, 0x8000};
    base.behind = behind, base.over = over, base.texels = texels;
    auto skies = std::make_shared<Skies>();   // (the skies drawn anew in it: as the picture)
    skies->skies.resize(1), skies->w = 4, skies->h = 2, skies->at.assign(8, Skies::point(1, 2, 0, 1));
    base.skies = skies;
    base.bands = {{0, 128, 140, 300}, {264, 384, 250, 250}};   // (what of the screen goes out to its sides: as the pictures)
    auto same_bands = [&](const Frame& f) {
        return f.bands.size() == 2 && f.bands[0].y1 == 128 && f.bands[0].left == 140 && f.bands[0].right == 300 && f.bands[1].y0 == 264 &&
               f.bands[1].left == 250;
    };
    // What a pack draws sharp in the place of parts of them: as the pictures
    Letter letter;
    letter.x = 80, letter.y = 40, letter.glyph = 300, letter.top = 0xFFFF0000u, letter.bottom = 0xFF00FF00u, letter.edge = 0xFF0000FFu;
    base.letters = {letter, letter};
    base.letters[1].x = 88;
    Placed dial, sky;
    dial.x = 16, dial.y = 272, dial.w = dial.h = 96, dial.image = 7, dial.only = {1, 0, 1};
    sky.w = 496, sky.h = 384, sky.image = 9, sky.behind = true;
    base.placed = {dial, sky};
    base.fade = -0.25f;
    Camera cam;
    const float up[3] = {0, 1, 0};
    cam.turn(up, 0.4f, 0.1f);
    cam.lens = 1.5f;
    Frame seen, shown;
    seen_from(base, cam, seen);
    CHECK(seen.behind == behind && seen.over == over && seen.texels == texels && same_bands(seen) && seen.skies == skies);
    CHECK(seen.letters == base.letters && seen.placed == base.placed && seen.fade == -0.25f);
    Layout lay{496, 2, 1, 0, 0, 0};
    Options opt;
    to_show(seen, opt, lay, shown);
    CHECK(shown.behind == behind && shown.over == over && shown.texels == texels && same_bands(shown) && shown.skies == skies);
    CHECK(shown.letters == base.letters && shown.placed == base.placed && shown.fade == -0.25f);
    // The picture behind is an option of its own: the views stay
    opt.behind = false;
    to_show(seen, opt, lay, shown);
    CHECK(!shown.behind && !shown.skies && shown.over == over && shown.texels == texels && shown.vertices.size() == VERTICES);
    CHECK(shown.letters.size() == 2 && shown.placed.size() == 1 && shown.placed[0] == dial);   // (what is placed behind goes with it)
    // The picture over the views goes with the views that do not follow the camera
    opt.behind = true, opt.overlays = false;
    to_show(seen, opt, lay, shown);
    CHECK(shown.behind == behind && shown.skies == skies && !shown.over && shown.texels == texels && shown.views[HUD].opaque.count == 0);
    CHECK(shown.letters.empty() && shown.placed.size() == 1 && shown.placed[0] == sky);   // (the letters and what is placed over them too)
    to_show(seen, opt, lay, shown);   // (again, into a frame that had them)
    CHECK(shown.letters.empty() && shown.placed.size() == 1);
    // (the wire frame and a view by itself leave the pictures to those two options)
    opt.overlays = true, opt.mode = Shading::Wire, opt.solo = WORLD;
    to_show(seen, opt, lay, shown);
    CHECK(shown.behind == behind && shown.over == over && shown.texels == texels);
    // A frame with none of them: none
    to_show(test_frame(), Options{}, lay, shown);
    CHECK(!shown.behind && !shown.skies && !shown.over && !shown.texels && shown.bands.empty());
    CHECK(shown.letters.empty() && shown.placed.empty() && shown.fade == 0);
    seen_from(test_frame(), cam, seen);
    CHECK(seen.bands.empty() && !seen.skies && seen.letters.empty() && seen.placed.empty() && seen.fade == 0);

    // What a view is lit and fogged with is the view's own: it stays, only
    // the light's direction turns with the camera
    Frame lit = test_frame();
    View& w = lit.views[WORLD];
    w.light_strength = 0.75f, w.ambient = 0.25f, w.ground = -3, w.reach = 900;
    w.fog.color[1] = 0.5f, w.fog.density = 0.002f, w.fog.start = 40, w.fog.ambient = 0.1f, w.fog.behind = 0.3f, w.fog.behind_fade = 0.6f;
    w.lamp.color[0] = 1, w.lamp.centre[0] = 0.5f, w.lamp.radius[1] = 0.2f, w.lamp.start = 5, w.lamp.extent = 50, w.lamp.fog_strength = 0.4f;
    seen_from(lit, cam, seen);
    to_show(seen, Options{}, lay, shown);
    for (const Frame* f : {&seen, &shown}) {
        const View& v = f->views[WORLD];
        CHECK(v.light_strength == 0.75f && v.ambient == 0.25f && v.ground == -3 && v.reach == 900);
        CHECK(v.fog.color[1] == 0.5f && v.fog.density == 0.002f && v.fog.start == 40 && v.fog.ambient == 0.1f);
        CHECK(v.fog.behind == 0.3f && v.fog.behind_fade == 0.6f);
        CHECK(v.lamp.color[0] == 1 && v.lamp.centre[0] == 0.5f && v.lamp.radius[1] == 0.2f && v.lamp.start == 5 && v.lamp.extent == 50);
        CHECK(v.lamp.fog_strength == 0.4f);
        CHECK(!close_to(v.light[2], lit.views[WORLD].light[2]));
    }
}

// The view modes on a material with everything a material can have: without
// its texture it keeps what is not the texture's; marked, it keeps the texture
static void test_materials() {
    Frame base = test_frame();
    Material& m = base.materials[TEXTURED];
    m.flags |= Material::Cutout | Material::MirrorU | Material::MirrorV | Material::SmoothU | Material::SmoothV | Material::Negative |
               Material::Shiny | Material::Bright | Material::InWorld | Material::Bodywork | Material::Actor | Material::NoShadow;
    m.replacement = 12;
    m.fog = 0.5f, m.specular = 0.25f, m.shininess = 3;
    const Material full = m;
    Layout lay{496, 2, 1, 0, 0, 0};
    Options opt;
    Frame shown;
    to_show(base, opt, lay, shown);
    CHECK(shown.material(shown.vertices[B_QUAD]) == full);
    opt.mode = Shading::Flat;
    to_show(base, opt, lay, shown);
    const Material& flat = shown.material(shown.vertices[B_QUAD]);
    const uint32_t of_texture = Material::Textured | Material::Cutout | Material::SeeThrough | Material::MirrorU | Material::MirrorV |
                                Material::SmoothU | Material::SmoothV | Material::Negative;
    CHECK(flat.flags == (full.flags & ~of_texture) && flat.texture == 0 && flat.replacement == 0);
    CHECK(flat.fog == 0.5f && flat.specular == 0.25f && flat.shininess == 3);
    CHECK(flat.is(Material::Shiny) && flat.is(Material::Bodywork) && flat.is(Material::NoShadow));
    // (the frame's own material is as it was: the changed one is a new one)
    CHECK(shown.materials[TEXTURED] == full && shown.materials.size() > base.materials.size());
    opt.mode = Shading::Normal;
    opt.selected = MODEL_B;
    to_show(base, opt, lay, shown);
    const Material& marked = shown.material(shown.vertices[B_QUAD]);
    CHECK(marked.is(Material::Mark) && marked.is(Material::SelfLit) && marked.texture == full.texture && marked.replacement == 12);
    CHECK(marked.is(Material::Cutout) && marked.is(Material::MirrorU) && marked.is(Material::SmoothV));
    // Two materials that differ only in what the texture is replaced with, or
    // in how shiny they are, are two materials
    Material other = full;
    other.replacement = 13;
    CHECK(!(other == full));
    other = full, other.shininess = 2;
    CHECK(!(other == full));
    other = full, other.fog = 0.75f;
    CHECK(!(other == full));
}

// A frame with nothing drawn in it: what a game that runs shows before its
// first picture, and while it draws its 2D layers alone. The tools take it
// as any other, with a size or (nothing made yet) with none
static void test_empty() {
    for (int sized = 0; sized < 2; sized++) {
        Frame base;
        if (sized) {
            base.number = 5;
            base.screen_w = 496, base.screen_h = 384;
            auto over = std::make_shared<Picture>();
            over->w = 496, over->h = 384;
            over->pixels.assign(size_t(496) * 384, 0xFF112233u);
            base.over = over;
        }
        float up[3] = {9, 9, 9};
        world_up(base, up);
        CHECK(up[0] == 0 && up[1] == 1 && up[2] == 0);
        CHECK(main_view(base) == -1);
        Camera cam;
        cam.move(up, 1, 2, 3);
        cam.turn(up, 0.5f, 0.25f);
        Frame seen, shown;
        seen_from(base, cam, seen);
        CHECK(seen.views.empty() && seen.vertices.empty() && seen.number == base.number && seen.over == base.over);
        Layout lay{496, 2, 1, 0, 0, 0};
        for (Shading mode : {Shading::Normal, Shading::Flat, Shading::Wire}) {
            Options opt;
            opt.mode = mode;
            opt.culled = true;
            opt.selected = 3;   // (a model of the frame before: there is none here)
            opt.solo = 2;
            to_show(seen, opt, lay, shown);
            CHECK(shown.views.empty() && shown.vertices.empty() && shown.over == base.over);
            CHECK(!pick_at(seen, opt, lay, 100, 100).hit());
        }
    }
}

// A Mod: edits to models by what they are, laid over a frame
static void test_mod() {
    const Frame base = test_frame();
    Layout lay{496, 2, 1, 0, 0, 0};
    Options opt;
    const uint32_t MODEL = 0x400, GAUGE_ID = 0x500;

    // The edits: one a model, by id, and none that changes nothing
    Mod mod;
    CHECK(mod.empty() && !mod.find(MODEL));
    mod.hide(GAUGE_ID, true);
    const float by[3] = {1, 2, 3}, back[3] = {-1, -2, -3};
    mod.move(MODEL, by);
    mod.move(MODEL, by);
    CHECK(mod.edits().size() == 2 && mod.edits()[0].id == MODEL && mod.edits()[1].id == GAUGE_ID);
    CHECK(mod.find(MODEL) && !mod.find(MODEL)->hidden && mod.find(MODEL)->move[0] == 2 && mod.find(MODEL)->move[2] == 6);
    CHECK(mod.find(GAUGE_ID) && mod.find(GAUGE_ID)->hidden && !mod.find(GAUGE_ID)->moved() && !mod.find(0x450));
    mod.move(MODEL, back);
    mod.hide(GAUGE_ID, false);
    CHECK(mod.edits().size() == 1 && mod.find(MODEL)->move[1] == 2 && !mod.find(GAUGE_ID));
    mod.hide(MODEL, true);
    mod.restore(MODEL);
    mod.restore(0x777);
    CHECK(mod.empty());
    {
        Frame same = base;
        CHECK(apply(mod, same) == 0 && same.vertices.size() == VERTICES);
        for (size_t i = 0; i < VERTICES; i++) CHECK(memcmp(same.vertices[i].pos, base.vertices[i].pos, 12) == 0);
    }

    // Hidden: every copy of the model, all its lists. Each keeps its place in
    // them, and nothing of it is drawn or picked; the rest is as it was
    mod.hide(MODEL, true);
    {
        Frame f = base;
        CHECK(apply(mod, f) == 2);
        CHECK(f.vertices.size() == VERTICES && f.models[MODEL_A].opaque.first == A_QUAD && f.models[MODEL_A].opaque.count == 6);
        const View& w = f.views[WORLD];
        CHECK(count_drawn(f, w.opaque) == 0 && count_drawn(f, w.translucent) == 0 && count_drawn(f, w.culled) == 0);
        CHECK(count_drawn(f, f.views[HUD].opaque) == 1 && count_drawn(f, f.views[BACKDROP].opaque) == 1);
        for (uint32_t i = GAUGE; i < VERTICES; i++) CHECK(memcmp(f.vertices[i].pos, base.vertices[i].pos, 12) == 0);
        float x, y;
        to_window(base, base.views[WORLD], lay, base.models[MODEL_A].origin, x, y);
        CHECK(pick_at(base, opt, lay, x, y).model == MODEL_A && !pick_at(f, opt, lay, x, y).hit());
        // (from the far side and in wire frame too)
        Frame behind, shown;
        seen_from(f, camera_behind(), behind);
        to_show(behind, opt, lay, shown);
        CHECK(count_drawn(shown, shown.views[WORLD].opaque) == 0 && count_drawn(shown, shown.views[WORLD].translucent) == 0);
        opt.mode = Shading::Wire;
        to_show(f, opt, lay, shown);
        CHECK(shown.views[WORLD].opaque.count == 0 && shown.views[HUD].opaque.count == 3 * 6);
        opt.mode = Shading::Normal;
        // The gauge alone
        Mod other;
        other.hide(GAUGE_ID, true);
        f = base;
        CHECK(apply(other, f) == 1 && count_drawn(f, f.views[HUD].opaque) == 0 && count_drawn(f, w.opaque) == 4);
    }

    // Moved: each copy along its own axes. A is turned a quarter about the
    // world's up (its x points away from the camera, its z to the right)
    mod.clear();
    mod.move(MODEL, by);
    Frame turned = base;
    const float quarter[9] = {0, 0, -1, 0, 1, 0, 1, 0, 0};
    memcpy(turned.models[MODEL_A].axes, quarter, sizeof(quarter));
    {
        Frame f = turned;
        CHECK(apply(mod, f) == 2);
        const float b_step[3] = {1, 2, 3}, a_step[3] = {3, 2, -1};
        for (uint32_t i = 0; i < VERTICES; i++) {
            const bool of_b = base.models[MODEL_B].opaque.has(i) || base.models[MODEL_B].culled.has(i);
            const bool of_a = base.models[MODEL_A].opaque.has(i) || base.models[MODEL_A].translucent.has(i) || base.models[MODEL_A].culled.has(i);
            for (int c = 0; c < 3; c++)
                CHECK(close_to(f.vertices[i].pos[c] - base.vertices[i].pos[c], of_b ? b_step[c] : of_a ? a_step[c] : 0.0f, 1e-5f));
            CHECK(f.vertices[i].color == base.vertices[i].color && f.vertices[i].source == base.vertices[i].source);
        }
        for (int c = 0; c < 3; c++) {
            CHECK(close_to(f.models[MODEL_B].origin[c] - base.models[MODEL_B].origin[c], b_step[c], 1e-5f));
            CHECK(close_to(f.models[MODEL_A].origin[c] - base.models[MODEL_A].origin[c], a_step[c], 1e-5f));
            CHECK(close_to(f.models[MODEL_A].moved[c], a_step[c], 1e-5f) && f.models[MODEL_GAUGE].moved[c] == 0);
        }
        // It is picked where it is now, and no longer where it was
        float x, y;
        to_window(f, f.views[WORLD], lay, f.models[MODEL_A].origin, x, y);
        CHECK(pick_at(f, opt, lay, x, y).model == MODEL_A);
        to_window(base, base.views[WORLD], lay, base.models[MODEL_A].origin, x, y);
        CHECK(!pick_at(f, opt, lay, x, y).hit());
        // Hidden as well: moved or not, nothing of it
        Mod both = mod;
        both.hide(MODEL, true);
        f = turned;
        CHECK(apply(both, f) == 2 && count_drawn(f, f.views[WORLD].opaque) == 0);
        CHECK(close_to(f.models[MODEL_A].origin[0], 3, 1e-5f));
    }
    {
        // Laid over the frame before the free camera takes it or after: the same
        const float up[3] = {0, 1, 0};
        Camera cam;
        cam.turn(up, 0.7f, -0.3f);
        cam.move(up, 3, 1, -4);
        Frame first = turned, then, after;
        apply(mod, first);
        seen_from(first, cam, then);
        seen_from(turned, cam, after);
        apply(mod, after);
        for (uint32_t i = 0; i < VERTICES; i++)
            for (int c = 0; c < 3; c++) CHECK(close_to(then.vertices[i].pos[c], after.vertices[i].pos[c], 1e-3f));
        for (int m : {MODEL_A, MODEL_B})
            for (int c = 0; c < 3; c++) {
                CHECK(close_to(then.models[size_t(m)].origin[c], after.models[size_t(m)].origin[c], 1e-3f));
                CHECK(close_to(then.models[size_t(m)].moved[c], after.models[size_t(m)].moved[c], 1e-3f));
            }
    }
    {
        // A step in the frame's space as a move along the model's axes, and back
        const float step[3] = {0.5f, -2, 7};
        float move[3], again[3];
        along_axes(turned.models[MODEL_A], step, move);
        CHECK(close_to(move[0], -7, 1e-5f) && close_to(move[1], -2, 1e-5f) && close_to(move[2], 0.5f, 1e-5f));
        in_frame(turned.models[MODEL_A], move, again);
        for (int c = 0; c < 3; c++) CHECK(close_to(again[c], step[c], 1e-5f));
        // (axes that are neither square nor of unit length)
        Model skew;
        const float axes[9] = {2, 0, 0, 1, 1, 0, 0, 0.5f, -3};
        memcpy(skew.axes, axes, sizeof(axes));
        along_axes(skew, step, move);
        in_frame(skew, move, again);
        for (int c = 0; c < 3; c++) CHECK(close_to(again[c], step[c], 1e-4f));
        // (and none at all: the frame's own)
        Model flat;
        memset(flat.axes, 0, sizeof(flat.axes));
        along_axes(flat, step, move);
        for (int c = 0; c < 3; c++) CHECK(move[c] == step[c]);
    }
    {
        // The culled faces of a model that was moved are told from where the
        // game's camera was for it. Brought past the camera, both copies'
        // show the side the camera is now on; a little nearer, neither does
        Mod past, nearer;
        const float far_step[3] = {0, 0, 30}, near_step[3] = {0, 0, 5};
        past.move(MODEL, far_step);
        nearer.move(MODEL, near_step);
        Frame f = base, shown;
        apply(past, f);
        to_show(f, opt, lay, shown);
        CHECK(count_drawn(shown, shown.views[WORLD].opaque) == 6);
        f = base;
        apply(nearer, f);
        to_show(f, opt, lay, shown);
        CHECK(count_drawn(shown, shown.views[WORLD].opaque) == 4);
        // (one copy alone: the other's are still told from the game's camera)
        f = base;
        f.models[MODEL_B].id = 0x401;
        apply(past, f);
        to_show(f, opt, lay, shown);
        CHECK(count_drawn(shown, shown.views[WORLD].opaque) == 5);
        // (pushed away instead, it shows none, and neither does the copy that stayed)
        Mod away;
        const float away_step[3] = {0, 0, -30};
        away.move(MODEL, away_step);
        f = base;
        f.models[MODEL_B].id = 0x401;
        apply(away, f);
        to_show(f, opt, lay, shown);
        CHECK(count_drawn(shown, shown.views[WORLD].opaque) == 4);
    }

    // Marked instead: the hidden model's triangles stay, and what is shown
    // leaves them out, or draws a trace of them that a click picks
    {
        Mod hide;
        hide.hide(MODEL, true);
        Frame f = base, shown;
        CHECK(apply(hide, f, Hidden::Marked) == 2 && f.models[MODEL_A].hidden && f.models[MODEL_B].hidden && !f.models[MODEL_GAUGE].hidden);
        for (uint32_t i = 0; i < VERTICES; i++) CHECK(memcmp(f.vertices[i].pos, base.vertices[i].pos, 12) == 0);
        float x, y;
        to_window(base, base.views[WORLD], lay, base.models[MODEL_A].origin, x, y);
        to_show(f, opt, lay, shown);
        CHECK(shown.vertices.size() == VERTICES && shown.views[WORLD].opaque.count == 18 && shown.views[WORLD].translucent.count == 3);
        CHECK(count_drawn(shown, shown.views[WORLD].opaque) == 0 && count_drawn(shown, shown.views[WORLD].translucent) == 0);
        CHECK(count_drawn(shown, shown.views[HUD].opaque) == 1 && count_material(shown, Material::Mark) == 0);
        CHECK(!pick_at(f, opt, lay, x, y).hit());
        // A hidden triangle keeps its own first corner, including motion.
        // The GPU reconstructs it using that triangle's resident mesh address.
        {
            Frame moved = f, collapsed;
            moved.vertices[A_QUAD + 3].pos[0] += 0.5f;
            moved.vertices[A_QUAD + 3].moved[1] = 2.f;
            to_show(moved, opt, lay, collapsed);
            for (uint32_t i = A_QUAD; i < A_QUAD + 6; ++i) {
                const auto& point = moved.vertices[i - i % 3];
                CHECK(collapsed.vertices[i].source == i);
                CHECK(memcmp(collapsed.vertices[i].pos, point.pos, sizeof(point.pos)) == 0);
                CHECK(memcmp(collapsed.vertices[i].moved, point.moved, sizeof(point.moved)) == 0);
            }
        }
        // The trace: the edges of all its triangles (two quads of 4, the pane and the two culled ones of 3)
        opt.traces = true;
        to_show(f, opt, lay, shown);
        const size_t edges = 4 + 4 + 3 + 3 + 3;
        CHECK(shown.vertices.size() == VERTICES + edges * 6 && count_material(shown, Material::Mark) == edges * 6);
        CHECK(count_drawn(shown, shown.views[WORLD].translucent) == 0 && shown.views[WORLD].opaque.count == 18 + edges * 6);
        Pick pick = pick_at(f, opt, lay, x, y);
        CHECK(pick.hit() && pick.model == MODEL_A && pick.list == 0);
        // (its culled face too, though the camera is behind it, and its pane)
        const float under_a[3] = {0, -2.3f, -20}, pane[3] = {0, 2.3f, -20};
        to_window(base, base.views[WORLD], lay, under_a, x, y);
        CHECK(pick_at(f, opt, lay, x, y).model == MODEL_A && pick_at(f, opt, lay, x, y).list == 2 && !pick_at(base, opt, lay, x, y).hit());
        to_window(base, base.views[WORLD], lay, pane, x, y);
        CHECK(pick_at(f, opt, lay, x, y).model == MODEL_A && pick_at(f, opt, lay, x, y).list == 1);
        // One copy alone hidden: the other is drawn as ever
        f.models[MODEL_B].hidden = false;
        to_show(f, opt, lay, shown);
        CHECK(count_drawn(shown, shown.views[WORLD].opaque) - (4 + 3 + 3) * 2 == 2 && count_drawn(shown, shown.views[WORLD].translucent) == 0);
        // In wire frame: the lines of what is not hidden, and the trace's (the same count: other colours)
        opt.mode = Shading::Wire;
        to_show(base, opt, lay, shown);
        const size_t all_lines = shown.vertices.size();
        to_show(f, opt, lay, shown);
        CHECK(shown.vertices.size() == all_lines);
        opt.traces = false;
        to_show(f, opt, lay, shown);
        CHECK(shown.vertices.size() == all_lines - (4 + 3 + 3) * 6);
        opt.mode = Shading::Normal;
    }

    // As text and back, to the last bit
    Mod wrote;
    wrote.game = "sr2";
    const float fine[3] = {0.1f, -1234.5678f, 1e-7f};
    wrote.move(0x123456, fine);
    wrote.hide(0x123456, true);
    wrote.hide(0xFFFFFFFFu, true);
    wrote.move(7, by);
    const std::string text = mod_text(wrote);
    CHECK(text.find("nico mod 1\n") != std::string::npos && text.find("game sr2\n") != std::string::npos);
    CHECK(text.find("hide 0x123456\n") != std::string::npos && text.find("move 0x000007 1 2 3\n") != std::string::npos);
    Mod read;
    std::string error;
    CHECK(mod_from_text(text, read, error) && read == wrote && error.empty());
    // (by hand: comments, blank lines, Windows' line ends, ids in decimal, a model named twice)
    CHECK(mod_from_text("# mine\r\n\r\nnico mod 1\r\n  hide 16 # the sign\r\nmove 0x10 1 0 0\r\nmove 16 0.5 0 0\r\n", read, error));
    CHECK(read.game.empty() && read.edits().size() == 1 && read.find(16)->hidden && read.find(16)->move[0] == 1.5f);
    // What is not understood is refused whole, with the line, and the Mod in hand stays
    const Mod kept = read;
    CHECK(!mod_from_text("", read, error) && error.find("line 1") != std::string::npos);
    CHECK(!mod_from_text("hide 0x10\n", read, error) && error.find("line 1") != std::string::npos);
    CHECK(!mod_from_text("nico mod 4\nhide 0x10\n", read, error) && error.find("version 4") != std::string::npos);
    CHECK(!mod_from_text("nico mod 1\nhide 0x10\nturn 0x10 90\n", read, error) && error.find("line 3") != std::string::npos);
    CHECK(!mod_from_text("nico mod 1\nhide sign\n", read, error) && !mod_from_text("nico mod 1\nhide -4\n", read, error));
    CHECK(!mod_from_text("nico mod 1\nmove 0x10 1 2\n", read, error) && !mod_from_text("nico mod 1\nmove 0x10 1 2 nan\n", read, error));
    CHECK(!mod_from_text("nico mod 1\nmove 0x10 1 2 3x\n", read, error) && error.find("3x") != std::string::npos);
    CHECK(read == kept);

    // As a file
    const char* path = "frame_test_mod.txt";
    remove(path);
    CHECK(load_mod(path, read, error) == ModFile::Missing && read == kept);
    CHECK(save_mod(path, wrote) && load_mod(path, read, error) == ModFile::Read && read == wrote);
    CHECK(save_mod(path, kept) && load_mod(path, read, error) == ModFile::Read && read == kept);   // (over the one that was there)
    if (FILE* f = fopen(path, "wb")) {
        fputs("nico mod 1\nhide\n", f);
        fclose(f);
    }
    CHECK(load_mod(path, read, error) == ModFile::Bad && read == kept && error.find("line 2") != std::string::npos);
    remove(path);
    CHECK(!save_mod("no_such_folder/of/mods/edits.txt", wrote));

    // Back and forth through the changes
    History history;
    Mod now;
    CHECK(!history.undo(now) && !history.redo(now));
    history.before(now);
    now.hide(1, true);
    history.before(now);
    now.move(2, by);
    history.before(now);   // (a change that was begun and changed nothing)
    const Mod last = now;
    CHECK(history.undo(now) && now.edits().size() == 1 && now.find(1));
    CHECK(history.undo(now) && now.empty() && !history.undo(now));
    CHECK(history.redo(now) && now.find(1) && !now.find(2));
    CHECK(history.redo(now) && now == last && !history.redo(now));
    CHECK(history.undo(now) && now.edits().size() == 1);
    history.before(now);   // a new change: what was undone is gone
    now.hide(3, true);
    CHECK(!history.redo(now) && history.undo(now) && now.edits().size() == 1 && now.find(1));
    // (forget: a change begun that changed nothing leaves no step; one that did is kept)
    history.before(now);
    CHECK(history.forget(now) && !history.forget(now) && now.edits().size() == 1);
    history.before(now);
    now.hide(4, true);
    CHECK(!history.forget(now) && history.undo(now) && !now.find(4) && now.find(1));
    history.clear();
    CHECK(!history.undo(now) && !history.redo(now));
}

// An edit to one copy of a model: the copy is told, in any frame, by where
// the models around it are. A stretch of roadside: three of one sign among a
// dozen other things, none of them spaced like another
static Frame roadside(const float* turn, const float* shift, size_t without = size_t(-1)) {
    Frame f;
    f.screen_w = 496, f.screen_h = 384;
    f.materials = {{}};
    View world;
    world.role = View::Role::World;
    world.w = 496, world.h = 384;
    world.lens[0] = 1, world.lens[1] = -496.0f / 384.0f;
    // (the world's axes as the camera sees them: the rows of `turn`)
    memcpy(world.world_axes, turn, sizeof(world.world_axes));
    View hud;
    hud.w = 96, hud.h = 96;
    f.views = {world, hud};
    struct Thing {
        uint32_t id;
        float at[3];   // in the world
    };
    const Thing things[] = {
        {7, {0, 0, 0}}, {7, {14, 0, 3}}, {7, {31, 0.5f, -2}},   // the sign, three times
        {20, {2.5f, 0, 1}}, {21, {-3, 0, 4.5f}}, {22, {6, 0, -5}}, {23, {9.5f, 1, 2}}, {24, {12, 0, 7}},
        {25, {17, 0, -1.5f}}, {26, {19.5f, 0, 6}}, {27, {24, 2, 0.5f}}, {28, {28.5f, 0, 3.5f}}, {29, {33, 0, 1}},
        {20, {36, 0, -4}}, {21, {40, 0, 2}}, {30, {-8, 0, -1}}, {31, {-12, 0.5f, 3}}, {32, {45, 0, 5}},
        {50, {14, 0, 3}}, {51, {9.5f, 1, 2}},   // (two models at one place: the second sign's post, and something with number 23)
    };
    size_t n = 0;
    for (const Thing& t : things) {
        if (n++ == without) continue;
        Model m;
        m.view = 0;
        m.id = t.id, m.key = uint32_t(n);
        // Where the camera sees it: the world's point, along the world's axes, moved
        for (int c = 0; c < 3; c++) m.origin[c] = shift[c] + t.at[0] * turn[c] + t.at[1] * turn[3 + c] + t.at[2] * turn[6 + c];
        memcpy(m.axes, turn, sizeof(m.axes));
        m.opaque = {uint32_t(f.vertices.size()), 3};
        for (int k = 0; k < 3; k++) {
            Vertex x;
            for (int c = 0; c < 3; c++) x.pos[c] = m.origin[c] + (c == k ? 0.5f : 0.0f);
            f.vertices.push_back(x);
        }
        f.models.push_back(m);
    }
    f.views[0].opaque = {0, uint32_t(f.vertices.size())};
    Model gauge;
    gauge.view = 1, gauge.id = 0x500;
    gauge.origin[2] = -5;
    f.models.push_back(gauge);
    return f;
}

static void test_one_copy() {
    const float level[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, here[3] = {-10, -2, -30};
    // (another camera of the game's: turned about the world's up and tilted, elsewhere)
    const float c = std::cos(0.7f), s = std::sin(0.7f), ct = std::cos(0.2f), st = std::sin(0.2f);
    const float turned[9] = {c, s * st, -s * ct, 0, ct, st, s, -c * st, c * ct}, there[3] = {4, -3, -55};
    const Frame f = roadside(level, here);
    const size_t SIGN = 1, GAUGE_AT = f.models.size() - 1;   // (the second sign)

    // What names it: places of the models around it, enough of them, and no
    // other sign has as many of them around
    CHECK(placed(f, SIGN) && !placed(f, GAUGE_AT) && !placed(f, 999));
    const std::vector<Spot> spots = around(f, SIGN);
    CHECK(spots.size() == 12 && around(f, GAUGE_AT).empty() && around(f, 999).empty());
    // (each a place away from the copy, and no place twice)
    for (size_t i = 0; i < spots.size(); i++) {
        CHECK(std::sqrt(spots[i].at[0] * spots[i].at[0] + spots[i].at[1] * spots[i].at[1] + spots[i].at[2] * spots[i].at[2]) >= 0.1f);
        for (size_t j = 0; j < i; j++)
            CHECK(std::fabs(spots[i].at[0] - spots[j].at[0]) + std::fabs(spots[i].at[1] - spots[j].at[1]) + std::fabs(spots[i].at[2] - spots[j].at[2]) > 0.05f);
    }
    {
        // (only what is in the world: a car in a view of its own moves with it, and is not told this way)
        Frame apart = f;
        apart.views[0].role = View::Role::WithWorld;
        CHECK(!placed(apart, SIGN) && around(apart, SIGN).empty());
    }
    CHECK(around(roadside(turned, there), SIGN).size() == 12);
    {
        // (the same ones from any camera of the game's, give or take its arithmetic)
        const std::vector<Spot> other = around(roadside(turned, there), SIGN);
        for (size_t i = 0; i < spots.size() && i < other.size(); i++)
            for (int k = 0; k < 3; k++) CHECK(close_to(spots[i].at[k], other[i].at[k], 1e-3f));
    }

    Mod mod;
    const float by[3] = {0, 2, 0};
    const Which sign(7, spots);
    mod.move(sign, by);
    CHECK(mod.copies() && mod.edits().size() == 1 && mod.find(sign) && !mod.find(7) && mod.find(sign)->one());
    auto moved = [&](const Frame& before, const Frame& after) {   // which models are not where they were
        std::vector<size_t> list;
        for (size_t i = 0; i < before.models.size(); i++)
            if (memcmp(before.models[i].origin, after.models[i].origin, 12) != 0) list.push_back(i);
        return list;
    };
    {
        // That copy alone, in the frame it was made in...
        Frame g = f;
        std::vector<int> own;
        CHECK(apply(mod, g, Hidden::Gone, &own) == 1 && moved(f, g) == std::vector<size_t>{SIGN});
        CHECK(own.size() == f.models.size() && own[SIGN] == 0 && own[0] == -1 && own[2] == -1);
        CHECK(close_to(g.models[SIGN].origin[1] - f.models[SIGN].origin[1], 2) && close_to(g.vertices[SIGN * 3].pos[1] - f.vertices[SIGN * 3].pos[1], 2));
        // ...from another camera of the game's, along the model's own axes there...
        const Frame far = roadside(turned, there);
        g = far;
        CHECK(apply(mod, g, Hidden::Gone, &own) == 1 && moved(far, g) == std::vector<size_t>{SIGN} && own[SIGN] == 0);
        for (int k = 0; k < 3; k++) CHECK(close_to(g.models[SIGN].origin[k] - far.models[SIGN].origin[k], 2 * turned[3 + k]));
        // ...from a free camera...
        Camera cam;
        const float up[3] = {0, 1, 0};
        cam.pos[0] = 3, cam.pos[1] = 6, cam.pos[2] = -9, cam.turn(up, 2.1f, -0.4f);
        Frame seen;
        seen_from(f, cam, seen);
        g = seen;
        CHECK(apply(mod, g) == 1 && moved(seen, g) == std::vector<size_t>{SIGN});
        // ...and with some of what was around it gone (the game sends what is near its camera)
        for (size_t gone : {size_t(6), size_t(8), size_t(9)}) {
            const Frame less = roadside(turned, there, gone);
            g = less;
            CHECK(apply(mod, g) == 1 && moved(less, g) == std::vector<size_t>{SIGN});
        }
        // Where that sign is not, no other is taken for it
        const Frame without = roadside(level, here, SIGN);
        g = without;
        CHECK(apply(mod, g, Hidden::Gone, &own) == 0 && moved(without, g).empty() && own[SIGN] == -1);
        // ...not with a few of the places around it taken too (the first sign: two of the twelve)...
        auto put = [](Frame& frame, const float* from, const Spot& spot, float off) {
            Model m;
            m.id = 60;
            for (int k = 0; k < 3; k++) m.origin[k] = from[k] + spot.at[k];
            m.origin[1] += off;
            frame.models.push_back(m);
        };
        Frame few = without;
        put(few, few.models[0].origin, spots[0], 0), put(few, few.models[0].origin, spots[1], 0);
        g = few;
        CHECK(apply(mod, g) == 0);
        // ...nor with something near every one of them, but not at it
        Frame nearly = without;
        for (const Spot& spot : spots) put(nearly, nearly.models[0].origin, spot, 0.3f);
        g = nearly;
        CHECK(apply(mod, g) == 0);
        Frame at = without;
        for (const Spot& spot : spots) put(at, at.models[0].origin, spot, 0.01f);
        g = at;
        CHECK(apply(mod, g) == 1 && g.models[0].origin[1] != at.models[0].origin[1]);   // (at them: that one is it)
        // Two that could each be it (the same stretch of scenery twice in a frame): neither
        Frame twice = f;
        for (size_t i = 0; i + 1 < f.models.size(); i++) {
            Model m = f.models[i];
            m.origin[0] += 500;
            twice.models.push_back(m);
        }
        g = twice;
        CHECK(apply(mod, g) == 0);
        // Two edits that name the one copy: the first is its own
        Mod two = mod;
        two.hide(Which(7, std::vector<Spot>(spots.begin(), spots.begin() + 6)), true);
        g = f;
        CHECK(two.edits().size() == 2 && apply(two, g, Hidden::Marked, &own) == 1 && own[SIGN] == 0 && !g.models[SIGN].hidden);
    }
    {
        // With an edit to every copy too: hidden by either, moved by both
        Mod both = mod;
        const float all_by[3] = {1, 0, 0};
        both.move(7, all_by);
        both.hide(Which(7, around(f, 2)), true);
        CHECK(both.edits().size() == 3 && !both.edits()[0].one() && both.edits()[1].one() && both.edits()[2].hidden);
        Frame g = f;
        std::vector<int> own;
        CHECK(apply(both, g, Hidden::Marked, &own) == 3 && own[0] == -1 && own[SIGN] == 1 && own[2] == 2);
        CHECK(close_to(g.models[0].origin[0] - f.models[0].origin[0], 1) && g.models[0].origin[1] == f.models[0].origin[1]);
        CHECK(close_to(g.models[SIGN].origin[0] - f.models[SIGN].origin[0], 1) && close_to(g.models[SIGN].origin[1] - f.models[SIGN].origin[1], 2));
        CHECK(g.models[2].hidden && !g.models[SIGN].hidden && !g.models[0].hidden);
        // Each by itself: the edit to one copy changed or taken away, the others as they were
        const float back[3] = {0, -2, 0};
        both.move(sign, back);
        CHECK(both.edits().size() == 2 && !both.find(sign) && both.find(7));
        both.restore(Which(7, around(f, 2)));
        both.restore(7);
        CHECK(both.empty());
    }
    {
        // Copies that stand all alike cannot be told apart: a row of posts
        // and nothing else. With other things about, they can
        Frame row;
        row.materials = {{}};
        View world;
        world.role = View::Role::World;
        row.views = {world};
        for (int i = 0; i < 9; i++) {
            Model m;
            m.id = 7;
            m.origin[0] = 4.0f * float(i), m.origin[2] = -20;
            row.models.push_back(m);
        }
        CHECK(around(row, 4).empty() && around(row, 0).empty());
        for (int i = 0; i < 6; i++) {
            Model m;
            m.id = 40 + uint32_t(i);
            m.origin[0] = 1.5f + 5.3f * float(i) + 0.4f * float(i * i), m.origin[1] = 0.3f * float(i), m.origin[2] = -17 - 1.7f * float(i % 3);
            row.models.push_back(m);
        }
        const std::vector<Spot> told = around(row, 4);
        CHECK(told.size() >= 3);
        Mod posts;
        posts.hide(Which(7, told), true);
        Frame g = row;
        std::vector<int> own;
        CHECK(apply(posts, g, Hidden::Marked, &own) == 1 && g.models[4].hidden && !g.models[3].hidden && !g.models[5].hidden && own[4] == 0);
        // Too little about it, or a world whose axes are not known: not told
        Frame bare = row;
        bare.models.resize(2);
        CHECK(around(bare, 0).empty());
        Frame lost = row;
        memset(lost.views[0].world_axes, 0, sizeof(lost.views[0].world_axes));
        g = lost;
        CHECK(!placed(lost, 4) && around(lost, 4).empty() && apply(posts, g) == 0);
    }

    // As text and back, to the last bit; a Mod with no such edit is written as before
    mod.hide(sign, true);
    mod.hide(0x30, true);
    mod.game = "sr2";
    const std::string text = mod_text(mod);
    CHECK(text.find("nico mod 2\n") != std::string::npos && text.find("hide 0x000030\n") != std::string::npos);
    CHECK(text.find("one 0x000007\nby ") != std::string::npos && text.find("\nhide\nmove 0 2 0\n") != std::string::npos);
    Mod read;
    std::string error;
    CHECK(mod_from_text(text, read, error) && read == mod && read.find(sign) && read.find(sign)->around.size() == 12);
    // (by hand: two copies of one model, one of them named in two blocks)
    CHECK(mod_from_text("nico mod 2\none 7\nby 1 0 0\nby 0 0 2\nhide\none 7\nby 3 0 0\nmove 1 0 0\none 0x7\nby 1 0 0\nby 0 0 2\nmove 0 1 0\nhide 9\n", read, error));
    CHECK(read.edits().size() == 3 && read.edits()[0].one() && read.edits()[0].hidden && read.edits()[0].move[1] == 1 && read.edits()[1].move[0] == 1 && read.find(9));
    const Mod kept = read;
    // A model with an edit to every copy and one to a copy alone: written, and read as it was written
    {
        Mod both, back;
        both.game = "sr2";
        both.hide(0x30, true);
        Which copy(0x30);
        copy.around = {Spot{{1.5f, 0, -2.25f}}, Spot{{-3, 0.125f, 4}}, Spot{{6, 0, 0.5f}}};
        const float step[3] = {0.5f, 0, -2};
        both.move(copy, step);
        both.hide(copy, true);
        CHECK(both.edits().size() == 2);
        CHECK(mod_from_text(mod_text(both), back, error) && back == both);
        CHECK(mod_from_text("nico mod 2\nmove 7 1 0 0\none 7\nby 1 0 0\nby 0 0 2\nhide\n", back, error) && back.edits().size() == 2);
        // Any Mod the tools can make is read as it was written: a few models, each with either kind of edit or both
        uint32_t seed = 12345;
        auto next = [&](uint32_t below) {
            seed = seed * 1664525u + 1013904223u;
            return (seed >> 8) % below;
        };
        for (int round = 0; round < 200; round++) {
            Mod made;
            made.game = "sr2";
            for (int n = int(next(8)); n > 0; n--) {
                Which which(0x30 + next(3));
                for (uint32_t k = next(4); k > 0; k--) which.around.push_back(Spot{{float(next(5)), 0.25f * float(next(3)), -float(next(5))}});
                const float step_by[3] = {float(next(3)), 0, 0.5f * float(next(3))};
                if (next(2)) made.hide(which, true);
                if (next(2)) made.move(which, step_by);
            }
            CHECK(mod_from_text(mod_text(made), back, error) && back == made);
        }
        // (and a copy told by the first places of another's)
        CHECK(mod_from_text("nico mod 2\none 7\nby 1 0 0\nhide\none 7\nby 1 0 0\nby 0 0 2\nhide\n", back, error) && back.edits().size() == 2);
    }
    CHECK(!mod_from_text("nico mod 2\nby 1 0 0\n", read, error) && error.find("line 2") != std::string::npos);
    CHECK(!mod_from_text("nico mod 2\nhide\n", read, error) && !mod_from_text("nico mod 2\none 7\nhide\n", read, error));
    CHECK(!mod_from_text("nico mod 2\none 7\nby 1 0 0\nhide\nby 2 0 0\n", read, error) && error.find("line 5") != std::string::npos);
    CHECK(!mod_from_text("nico mod 2\none sign\n", read, error) && !mod_from_text("nico mod 2\none 7\nby 1 0\n", read, error));
    CHECK(!mod_from_text("nico mod 2\none 7\nby 1 0 0\nmove 1 x 0\n", read, error) && read == kept);
}

// Where a frame's models are, as text: a line a model, a view told before
// the first of its models, all of them or the ones asked for
static void test_model_log() {
    Frame f = test_frame();
    f.models[MODEL_A].origin[1] = 0.1f;
    const float quarter[9] = {0, 0, -1, 0, 1, 0, 1, 0, 0};
    memcpy(f.models[MODEL_A].axes, quarter, sizeof(quarter));
    const std::string all = model_log(f, {});
    CHECK(all == "F 42\n"
                 "V 1 world 1 0 0 0 1 0 0 0 1\n"
                 "M 1 0x000400 0x00000001 2 6 0 -20 1 0 0 0 1 0 0 0 1\n"
                 "M 1 0x000400 0x00000002 3 0 0.100000001 -20 0 0 -1 0 1 0 1 0 0\n"
                 "V 2 overlay 1 0 0 0 1 0 0 0 1\n"
                 "M 2 0x000500 0x00000000 1 0 0 -5 1 0 0 0 1 0 0 0 1\n");
    CHECK(model_log(f, {0x500}) == "F 42\nV 2 overlay 1 0 0 0 1 0 0 0 1\nM 2 0x000500 0x00000000 1 0 0 -5 1 0 0 0 1 0 0 0 1\n");
    CHECK(model_log(f, {0x777}) == "F 42\n" && model_log(Frame{}, {}) == "F 0\n");
    CHECK(model_log_head().find("# M view id key polygons origin(3) axes(9)\n") != std::string::npos);
    std::vector<uint32_t> ids = {9};
    CHECK(model_log_ids("0x1A2B3C,0x4D5E6F", ids) && ids == std::vector<uint32_t>({0x1A2B3C, 0x4D5E6F}));
    CHECK(model_log_ids("16", ids) && ids == std::vector<uint32_t>{16});
    for (const char* bad : {"", "0x10,", ",5", "head", "0x10 0x20", "-4", "0x100000000", "1, 2"}) CHECK(!model_log_ids(bad, ids));
    CHECK(ids == std::vector<uint32_t>{16});
}

// The editor's list of the frame's Entities: its models by view, and the
// filter by id
static void test_entities() {
    const Frame f = test_frame();
    std::vector<EntityGroup> all = entity_groups(f, "");
    CHECK(all.size() == 2);
    if (all.size() == 2) {
        CHECK(all[0].view == 1 && all[0].models == std::vector<uint32_t>({0, 1}));
        CHECK(all[1].view == 2 && all[1].models == std::vector<uint32_t>{2});
    }
    CHECK(entity_groups(f, "  ").size() == 2);
    for (const char* only_500 : {"500", "0x500", "0X0005", " 5 00 "}) {
        std::vector<EntityGroup> g = entity_groups(f, only_500);
        CHECK(g.size() == 1 && g[0].view == 2 && g[0].models == std::vector<uint32_t>{2});
    }
    CHECK(entity_groups(f, "0004").size() == 1 && entity_groups(f, "0004")[0].models.size() == 2);
    CHECK(entity_groups(f, "00").size() == 2);
    for (const char* none : {"777", "head", "0x", "4-0", "0x0x4"}) CHECK(entity_groups(f, none).empty() == (std::string(none) != "0x"));
    std::string digits;
    CHECK(entity_filter("0xAb C", digits) && digits == "abc");
    CHECK(!entity_filter("x1", digits) && entity_filter("", digits) && digits.empty());
    Model big;
    big.id = 0x1A2B3C4;
    CHECK(entity_name(f.models[2]) == "0x000500" && entity_name(big) == "0x1A2B3C4");
    // A model whose view is not in the frame is in no group
    Frame odd = f;
    odd.models[1].view = 9;
    all = entity_groups(odd, "");
    CHECK(all.size() == 2 && all[0].models == std::vector<uint32_t>{0});
    CHECK(entity_groups(Frame{}, "").empty());
}

// A view whose models were moved after the game had culled their faces: how
// far, told from the faces. A stretched ball of two thousand faces below and
// ahead of the game's camera, as a car is, then set down by 25 cm
static void test_moved_along() {
    Frame f;
    f.screen_w = 496, f.screen_h = 384;
    f.materials = {{}};
    const float centre[3] = {0.4f, -1.6f, -6}, radius[3] = {0.9f, 0.6f, 2.1f};
    const int rings = 24, around = 40;
    auto at = [&](int ring, int k, float* p, float* n) {
        const float lat = -1.5707963f + 3.1415927f * float(ring) / rings, lon = 6.2831853f * float(k) / around;
        const float unit[3] = {std::cos(lat) * std::cos(lon), std::sin(lat), std::cos(lat) * std::sin(lon)};
        for (int i = 0; i < 3; i++) p[i] = centre[i] + radius[i] * unit[i], n[i] = unit[i] / radius[i];
    };
    // Its triangles, wound either way, with the smooth normals of a ball: the
    // ones that face the camera at the origin drawn, the others culled
    std::vector<Vertex> drawn, culled;
    std::vector<std::array<float, 3>> faces_out;   // (which way each culled one faces)
    for (int ring = 0; ring < rings; ring++)
        for (int k = 0; k < around; k++)
            for (int half = 0; half < 2; half++) {
                const int corner[2][3][2] = {{{0, 0}, {1, 0}, {1, 1}}, {{0, 0}, {1, 1}, {0, 1}}};
                Vertex tri[3];
                for (int c = 0; c < 3; c++) at(ring + corner[half][c][0], k + corner[half][c][1], tri[c].pos, tri[c].normal);
                float e1[3], e2[3], middle[3];
                for (int i = 0; i < 3; i++) {
                    e1[i] = tri[1].pos[i] - tri[0].pos[i], e2[i] = tri[2].pos[i] - tri[0].pos[i];
                    middle[i] = (tri[0].pos[i] + tri[1].pos[i] + tri[2].pos[i]) / 3 - centre[i];
                }
                float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
                if (n[0] * n[0] + n[1] * n[1] + n[2] * n[2] < 1e-12f) continue;   // (at a pole)
                if (n[0] * middle[0] + n[1] * middle[1] + n[2] * middle[2] < 0)
                    for (float& c : n) c = -c;
                if ((ring + k) % 3 == 0) std::swap(tri[1], tri[2]);
                const bool faces = n[0] * tri[0].pos[0] + n[1] * tri[0].pos[1] + n[2] * tri[0].pos[2] < 0;
                for (const Vertex& x : tri) (faces ? drawn : culled).push_back(x);
                if (!faces) faces_out.push_back({n[0], n[1], n[2]});
            }
    CHECK(drawn.size() > 1500 && culled.size() > 1500);
    f.vertices = drawn;
    f.vertices.insert(f.vertices.end(), culled.begin(), culled.end());
    View car;
    car.role = View::Role::WithWorld;
    car.w = 496, car.h = 384;
    car.lens[0] = 1, car.lens[1] = -496.0f / 384.0f;
    car.opaque = {0, uint32_t(drawn.size())};
    car.culled = {uint32_t(drawn.size()), uint32_t(culled.size())};
    f.views = {car};
    const float down[3] = {0, -1, 0};
    // As the game culled it: not moved
    CHECK(moved_along(f, f.views[0].culled, down, 0.5f) == 0);
    // Set down: the game's camera, as far down, is behind every culled face
    // again (from where it really is, it is in front of some of them)
    const float by = 0.25f;
    for (Vertex& x : f.vertices) x.pos[1] -= by;
    const float found = moved_along(f, f.views[0].culled, down, 0.5f);
    CHECK(found > 0.1f && found < 0.4f);
    CHECK(moved_along(f, f.views[0].culled, down, 0.1f) <= 0.1f);   // (never farther than it is told they can be)
    size_t wrong_before = 0, wrong_after = 0;
    for (size_t t = 0; t < faces_out.size(); t++) {
        const float* a = f.vertices[drawn.size() + t * 3].pos;
        const float* n = faces_out[t].data();
        wrong_before += n[0] * -a[0] + n[1] * -a[1] + n[2] * -a[2] > 0;
        wrong_after += n[0] * (found * down[0] - a[0]) + n[1] * (found * down[1] - a[1]) + n[2] * (found * down[2] - a[2]) > 0;
    }
    CHECK(wrong_before > 0 && wrong_after == 0);
    // (a few faces whose normals lie do not change it much)
    {
        Frame lies = f;
        for (size_t t = 0; t < 5; t++)
            for (int c = 0; c < 3; c++)
                for (float& n : lies.vertices[drawn.size() + t * 21 + size_t(c)].normal) n = -n;
        CHECK(close_to(moved_along(lies, lies.views[0].culled, down, 0.5f), found, 0.1f));
    }
    // Told the frame, each culled face is drawn from the cameras in front of it and from no other
    for (int k = 0; k < 3; k++) f.views[0].game_eye[k] = found * down[k];
    const float up[3] = {0, 1, 0};
    Layout lay{496, 2, 1, 0, 0, 0};
    Options opt;
    for (int shot = 0; shot < 4; shot++) {
        Camera cam;
        if (shot == 1) cam.pos[1] = 3, cam.pos[2] = -11, cam.turn(up, 3.1415927f, -0.5f);   // from ahead and above
        if (shot == 2) cam.pos[0] = 5, cam.pos[1] = -1, cam.pos[2] = -6, cam.turn(up, 1.5707963f, 0);
        if (shot == 3) cam.pos[1] = -4, cam.pos[2] = -6, cam.turn(up, 0, 1.4f);   // from below
        Frame seen, shown;
        seen_from(f, cam, seen);
        to_show(seen, opt, lay, shown);
        size_t mistaken = 0, facing = 0;
        for (size_t t = 0; t < faces_out.size(); t++) {
            const float* a = f.vertices[drawn.size() + t * 3].pos;
            const float* n = faces_out[t].data();
            const bool in_front = n[0] * (cam.pos[0] - a[0]) + n[1] * (cam.pos[1] - a[1]) + n[2] * (cam.pos[2] - a[2]) > 0;
            const Vertex* tri = &shown.vertices[drawn.size() + t * 3];
            const bool is_drawn = memcmp(tri[0].pos, tri[1].pos, 12) != 0 || memcmp(tri[0].pos, tri[2].pos, 12) != 0;
            mistaken += in_front != is_drawn;
            facing += in_front;
        }
        // (from the game's own camera: the few that face it now that the ball is lower)
        CHECK(mistaken == 0 && (shot == 0 ? facing == wrong_before : facing > 200));
    }
}

// Turned and scaled: an Entity's Transform beyond a move
// Motion Smooth: how far each vertex went since the frame before
// (Vertex::moved) goes with it where the tools move it
static void test_motion() {
    Frame base = test_frame();
    for (Vertex& v : base.vertices) v.moved[0] = 1, v.moved[1] = 0, v.moved[2] = 0;
    const float up[3] = {0, 1, 0};
    // Seen from the game's own camera: as it was. From another: the world
    // still (it went through the game's camera, not this one), the HUD as it was
    Frame seen;
    seen_from(base, Camera{}, seen);
    for (const Vertex& v : seen.vertices) CHECK(v.moved[0] == 1 && v.moved[1] == 0 && v.moved[2] == 0);
    Camera aside;
    aside.move(up, 6, 0, 0);
    seen_from(base, aside, seen);
    for (uint32_t i : {A_QUAD, B_QUAD, B_BACK, STAR_AT}) CHECK(seen.vertices[i].moved[0] == 0);
    CHECK(seen.vertices[GAUGE].moved[0] == 1);

    // A Mod's step leaves it; its scale and its turn do to it what they do to the model
    const uint32_t MODEL = 0x400;
    const float none[3] = {0, 0, 0}, unit[3] = {1, 1, 1}, twice[3] = {2, 2, 2}, quarter_y[3] = {0, 90, 0}, step[3] = {0, 3, 0};
    Mod mod;
    mod.place(MODEL, step, none, unit);
    {
        Frame f = base;
        apply(mod, f);
        for (uint32_t i = B_QUAD; i < B_QUAD + 6; i++) CHECK(f.vertices[i].moved[0] == 1 && f.vertices[i].moved[1] == 0);
    }
    mod.place(MODEL, none, none, twice);
    {
        Frame f = base;
        apply(mod, f);
        for (uint32_t i = B_QUAD; i < B_QUAD + 6; i++) CHECK(close_to(f.vertices[i].moved[0], 2, 1e-5f));
    }
    mod.place(MODEL, none, quarter_y, unit);   // (x to -z)
    {
        Frame f = base;
        apply(mod, f);
        for (uint32_t i = B_QUAD; i < B_QUAD + 6; i++)
            CHECK(close_to(f.vertices[i].moved[0], 0, 1e-5f) && close_to(f.vertices[i].moved[2], -1, 1e-5f));
    }
}

static void test_shapes() {
    Frame base = test_frame();
    for (Vertex& v : base.vertices) v.normal[0] = 0, v.normal[1] = 0, v.normal[2] = 2;
    const uint32_t MODEL = 0x400;
    const float none[3] = {0, 0, 0}, unit[3] = {1, 1, 1};
    auto offset = [](const Frame& f, size_t model, uint32_t i, int c) { return f.vertices[i].pos[c] - f.models[model].origin[c]; };

    // Scaled: about its origin, along its axes; the normals as they were
    Mod mod;
    const float twice[3] = {2, 2, 2};
    mod.place(MODEL, none, none, twice);
    CHECK(mod.edits().size() == 1 && mod.find(MODEL)->scaled() && !mod.find(MODEL)->turned() && !mod.find(MODEL)->moved());
    {
        Frame f = base;
        CHECK(apply(mod, f) == 2);
        for (uint32_t i = B_QUAD; i < B_QUAD + 6; i++)
            for (int c = 0; c < 3; c++) {
                CHECK(close_to(offset(f, MODEL_B, i, c), 2 * offset(base, MODEL_B, i, c), 1e-5f));
                CHECK(close_to(f.vertices[i].normal[c], base.vertices[i].normal[c], 1e-6f));
            }
        for (uint32_t i = GAUGE; i < VERTICES; i++) CHECK(memcmp(f.vertices[i].pos, base.vertices[i].pos, 12) == 0);
        for (int c = 0; c < 3; c++) CHECK(f.models[MODEL_B].origin[c] == base.models[MODEL_B].origin[c]);
    }

    // Turned a quarter about its y: x to -z, z to x. The same for A turned a
    // quarter about the world's up, as its y is the world's
    const float quarter_y[3] = {0, 90, 0};
    mod.place(MODEL, none, quarter_y, unit);
    CHECK(mod.find(MODEL)->turned() && !mod.find(MODEL)->scaled());
    Frame turned = base;
    const float quarter[9] = {0, 0, -1, 0, 1, 0, 1, 0, 0};
    memcpy(turned.models[MODEL_A].axes, quarter, sizeof(quarter));
    {
        Frame f = turned;
        CHECK(apply(mod, f) == 2);
        for (auto [model, first] : {std::pair<size_t, uint32_t>{MODEL_B, B_QUAD}, {MODEL_A, A_QUAD}})
            for (uint32_t i = first; i < first + 6; i++) {
                const float d[3] = {offset(turned, model, i, 0), offset(turned, model, i, 1), offset(turned, model, i, 2)};
                CHECK(close_to(offset(f, model, i, 0), d[2], 1e-5f) && close_to(offset(f, model, i, 1), d[1], 1e-5f) &&
                      close_to(offset(f, model, i, 2), -d[0], 1e-5f));
                CHECK(close_to(f.vertices[i].normal[0], 2, 1e-5f) && close_to(f.vertices[i].normal[2], 0, 1e-5f));
            }
    }
    // z first, then x: (x, y, z) to (-y, -z, x)
    const float z_then_x[3] = {90, 0, 90};
    mod.place(MODEL, none, z_then_x, unit);
    {
        Frame f = base;
        apply(mod, f);
        for (uint32_t i = B_QUAD; i < B_QUAD + 6; i++) {
            const float d[3] = {offset(base, MODEL_B, i, 0), offset(base, MODEL_B, i, 1), offset(base, MODEL_B, i, 2)};
            CHECK(close_to(offset(f, MODEL_B, i, 0), -d[1], 1e-5f) && close_to(offset(f, MODEL_B, i, 1), -d[2], 1e-5f) &&
                  close_to(offset(f, MODEL_B, i, 2), d[0], 1e-5f));
        }
    }
    // Scaled along one axis: a slanted normal leans away from it, its length kept
    const float wide[3] = {2, 1, 1};
    mod.place(MODEL, none, none, wide);
    {
        Frame f = base;
        const float slant = 3 / std::sqrt(2.0f);
        f.vertices[B_QUAD].normal[0] = slant, f.vertices[B_QUAD].normal[1] = slant, f.vertices[B_QUAD].normal[2] = 0;
        apply(mod, f);
        const float* n = f.vertices[B_QUAD].normal;
        CHECK(close_to(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 3, 1e-5f) && close_to(n[1], 2 * n[0], 1e-5f) && n[0] > 0);
        CHECK(close_to(offset(f, MODEL_B, B_QUAD, 0), 2 * offset(base, MODEL_B, B_QUAD, 0), 1e-5f));
    }
    // Turned and moved: shaped where it is, then moved along the game's axes
    const float right[3] = {1, 0, 0};
    mod.place(MODEL, right, quarter_y, unit);
    {
        Frame f = base;
        apply(mod, f);
        CHECK(close_to(f.models[MODEL_B].origin[0], base.models[MODEL_B].origin[0] + 1) && close_to(f.models[MODEL_B].moved[0], 1));
        for (uint32_t i = B_QUAD; i < B_QUAD + 6; i++) {
            CHECK(close_to(offset(f, MODEL_B, i, 0), offset(base, MODEL_B, i, 2), 1e-5f));
            CHECK(close_to(offset(f, MODEL_B, i, 2), -offset(base, MODEL_B, i, 0), 1e-5f));
        }
        // (and hidden: still not drawn, wherever it is)
        Mod both = mod;
        both.hide(MODEL, true);
        Frame g = base;
        apply(both, g);
        CHECK(count_drawn(g, g.views[WORLD].opaque) == 0);
    }

    // What is kept: a turn within a round, a scale neither 0 nor huge, a name
    // as one line holds it; and nothing when nothing is changed
    const float odd_turn[3] = {450, -90, 720}, odd_scale[3] = {0, 1e9f, NAN};
    mod.place(MODEL, none, odd_turn, odd_scale);
    const Edit* e = mod.find(MODEL);
    CHECK(e && e->turn[0] == 90 && e->turn[1] == -90 && e->turn[2] == 0);
    CHECK(e->scale[0] == 0.001f && e->scale[1] == 1000 && e->scale[2] == 1);
    mod.place(MODEL, none, none, unit);
    CHECK(mod.empty());
    mod.name(MODEL, "  Gate #2\tleft\r\n ");
    CHECK(mod.edits().size() == 1 && mod.find(MODEL)->name == "Gate 2 left" && !mod.find(MODEL)->none());
    mod.move(MODEL, right);
    mod.place(MODEL, none, none, unit);
    CHECK(mod.find(MODEL) && mod.find(MODEL)->name == "Gate 2 left");   // (named: an Entity still)
    mod.name(MODEL, " \t");
    CHECK(mod.empty());

    // In the file: version 3, every copy's and one copy's
    Mod wrote;
    wrote.game = "sr2";
    const float at[3] = {1, 2, 3}, some_turn[3] = {0, 45.5f, -90}, some_scale[3] = {1, 2, 0.5f};
    wrote.place(MODEL, at, some_turn, some_scale);
    wrote.name(MODEL, "Gate left");
    Spot spot;
    spot.at[0] = 4, spot.at[2] = -1.5f;
    const Which copy(0x500, {spot});
    wrote.place(copy, none, some_turn, unit);
    wrote.name(copy, "0x12 sign");
    wrote.hide(7, true);
    const std::string text = mod_text(wrote);
    CHECK(text.find("nico mod 3\n") != std::string::npos && text.find("turn 0x000400 0 45.5 -90\n") != std::string::npos);
    CHECK(text.find("scale 0x000400 1 2 0.5\n") != std::string::npos && text.find("name 0x000400 Gate left\n") != std::string::npos);
    CHECK(text.find("by 4 0 -1.5\nturn 0 45.5 -90\nname 0x12 sign\n") != std::string::npos);
    Mod read;
    std::string error;
    CHECK(mod_from_text(text, read, error) && read == wrote);
    // (by hand, a part a line: each keeps the others)
    CHECK(mod_from_text("nico mod 3\nscale 0x10 2 2 2\nturn 0x10 0 90 0\nmove 0x10 1 0 0\n", read, error));
    e = read.find(0x10);
    CHECK(e && e->scale[1] == 2 && e->turn[1] == 90 && e->move[0] == 1 && e->turn[0] == 0);
    const Mod kept = read;
    CHECK(!mod_from_text("nico mod 3\nscale 0x10 1 0 1\n", read, error) && error.find("line 2") != std::string::npos);
    CHECK(!mod_from_text("nico mod 3\none 0x10\nby 1 0 0\nscale 1 -1 1\n", read, error) && error.find("line 4") != std::string::npos);
    CHECK(!mod_from_text("nico mod 3\none 0x10\nturn 0 90 0\n", read, error) && error.find("line 3") != std::string::npos);
    CHECK(!mod_from_text("nico mod 3\nturn 0x10 0 90\n", read, error));
    CHECK(read == kept);
    // (a Mod with none of these is written as before)
    Mod plain;
    plain.move(MODEL, at);
    CHECK(mod_text(plain).find("nico mod 1\n") != std::string::npos);
}

// Turns as matrices and back, and the gizmo's handles and drags
static void test_gizmo() {
    auto same_turn = [](const float* a, const float* b) {
        double ra[9], rb[9];
        turn_matrix(a, ra);
        turn_matrix(b, rb);
        for (int i = 0; i < 9; i++)
            if (std::fabs(ra[i] - rb[i]) > 1e-4) return false;
        return true;
    };
    for (const auto& d : {std::array<float, 3>{30, -50, 120}, {0, 0, 0}, {-80, 170, -10}, {89.5f, 10, 20}}) {
        double r[9];
        float back[3];
        turn_matrix(d.data(), r);
        turn_degrees(r, back);
        for (int i = 0; i < 3; i++) CHECK(close_to(back[i], d[i], 1e-3f));
    }
    {   // (a quarter round about x: y and z are the same turn, told as y)
        const float d[3] = {90, 40, 25};
        double r[9];
        float back[3];
        turn_matrix(d, r);
        turn_degrees(r, back);
        CHECK(close_to(back[0], 90, 1e-3f) && back[2] == 0 && same_turn(back, d));
    }
    {   // More about its own axis as it is turned: the turn's matrix, then that
        float out[3];
        const float none[3] = {0, 0, 0}, y_quarter[3] = {0, 90, 0}, start[3] = {20, -35, 60};
        turn_more(none, 1, 90, out);
        CHECK(close_to(out[0], 0, 1e-3f) && close_to(out[1], 90, 1e-3f) && close_to(out[2], 0, 1e-3f));
        turn_more(y_quarter, 2, 0, out);
        CHECK(same_turn(out, y_quarter));
        for (int axis = 0; axis < 3; axis++) {
            turn_more(start, axis, 25, out);
            double r[9], q[9], want[9], got[9];
            float about[3] = {0, 0, 0};
            about[axis] = 25;
            turn_matrix(start, r);
            turn_matrix(about, q);
            turn_matrix(out, got);
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++) want[i * 3 + j] = r[i * 3] * q[j] + r[i * 3 + 1] * q[3 + j] + r[i * 3 + 2] * q[6 + j];
            for (int i = 0; i < 9; i++) CHECK(std::fabs(want[i] - got[i]) < 1e-4);
        }
    }

    // A ahead and B to the right of it, turned as the camera: x right, y up, z at the camera
    const Frame base = test_frame();
    const Layout lay{496, 2, 1, 0, 0, 0};
    const Edit plain;
    float move[3], turn[3], scale[3];
    {
        const Gizmo g = gizmo_of(base, MODEL_A, nullptr, Tool::Move, lay, 100);
        float cx, cy;
        CHECK(g.shown && to_window(base, base.views[WORLD], lay, base.models[MODEL_A].origin, cx, cy) && close_to(g.centre[0], cx) && close_to(g.centre[1], cy));
        CHECK(g.usable[0] && g.usable[1] && !g.usable[2] && g.toward[2] && !g.toward[0]);
        CHECK(g.tip[0][0] > g.centre[0] + 50 && close_to(g.tip[0][1], g.centre[1], 1e-3f));
        CHECK(close_to(g.centre[1] - g.tip[1][1], 100, 0.5f) && close_to(g.tip[1][0], g.centre[0], 1e-3f));
        CHECK(gizmo_handle(g, g.tip[0][0] - 3, g.tip[0][1] + 4, 6) == 0 && gizmo_handle(g, g.tip[1][0], g.tip[1][1] + 30, 6) == 1);
        CHECK(gizmo_handle(g, g.centre[0], g.centre[1], 6) == -1 && gizmo_handle(g, g.centre[0] - 60, g.centre[1] + 60, 6) == -1);
        // A handle's length to the right: as far along x as the handle is long (sideways is nothing)
        gizmo_drag(g, 0, g.tip[0][0], g.tip[0][1], 2 * g.tip[0][0] - g.centre[0], g.tip[0][1] + 40, plain, false, move, turn, scale);
        CHECK(close_to(move[0], g.length, 1e-4f) && move[1] == 0 && move[2] == 0 && scale[0] == 1 && turn[0] == 0);
        Edit moved;
        moved.move[0] = 0.5f;
        gizmo_drag(g, 0, g.tip[0][0], g.tip[0][1], g.tip[0][0] + (g.tip[0][0] - g.centre[0]) * 0.333f, g.tip[0][1], moved, true, move, turn, scale);
        CHECK(close_to(move[0], std::round((0.5f + 0.333f * g.length) * 10) / 10, 1e-5f));
        // (behind the camera: none)
        Frame behind = base;
        behind.models[MODEL_B].origin[2] = 5;
        CHECK(!gizmo_of(behind, MODEL_B, nullptr, Tool::Move, lay, 100).shown && !gizmo_of(base, MODEL_B, nullptr, Tool::Select, lay, 100).shown);
    }
    {   // Scale: an axis, a handle's length out is twice; the centre, all three
        const Gizmo g = gizmo_of(base, MODEL_B, nullptr, Tool::Scale, lay, 100);
        CHECK(gizmo_handle(g, g.centre[0] + 2, g.centre[1] - 3, 6) == 3 && gizmo_handle(g, g.tip[1][0], g.tip[1][1], 6) == 1);
        gizmo_drag(g, 1, g.tip[1][0], g.tip[1][1], g.tip[1][0], 2 * g.tip[1][1] - g.centre[1], plain, false, move, turn, scale);
        CHECK(close_to(scale[1], 2, 1e-4f) && scale[0] == 1 && scale[2] == 1 && move[1] == 0);
        gizmo_drag(g, 3, 100, 100, 250, 100, plain, false, move, turn, scale);
        for (int i = 0; i < 3; i++) CHECK(close_to(scale[i], 2.7182818f, 1e-4f));
        // Turned a quarter about z: its x handle points up
        Edit turned;
        turned.turn[2] = 90;
        const Gizmo t = gizmo_of(base, MODEL_B, &turned, Tool::Scale, lay, 100);
        CHECK(close_to(t.centre[1] - t.tip[0][1], 100, 0.5f) && close_to(t.tip[0][0], t.centre[0], 1e-3f) && t.tip[1][0] < t.centre[0] - 50);
        // (moving is along the game's axes still)
        const Gizmo m = gizmo_of(base, MODEL_B, &turned, Tool::Move, lay, 100);
        CHECK(m.tip[0][0] > m.centre[0] + 50);
    }
    {   // Turn: the ring about z faces the camera; from its right to its top is a quarter round about z
        const Gizmo g = gizmo_of(base, MODEL_B, nullptr, Tool::Turn, lay, 100);
        CHECK(g.usable[2] && g.ring[2].size() > 32);
        const auto& right = g.ring[2][0];
        CHECK(right[0] > g.centre[0] + 50 && gizmo_handle(g, right[0] + 2, right[1], 6) == 2);
        CHECK(gizmo_handle(g, g.centre[0], g.centre[1], 6) == -1);
        gizmo_drag(g, 2, right[0], right[1], g.centre[0], g.centre[1] - 100, plain, false, move, turn, scale);
        CHECK(close_to(turn[0], 0, 1e-3f) && close_to(turn[1], 0, 1e-3f) && close_to(turn[2], 90, 1e-3f));
        gizmo_drag(g, 2, right[0], right[1], g.centre[0] + 100, g.centre[1] - 30, plain, true, move, turn, scale);
        CHECK(close_to(turn[2], 15, 1e-3f));   // (16.7 degrees, to the nearest 15)
        // And so the Mod has it: what was to its right is above it
        Mod mod;
        const float none[3] = {0, 0, 0}, unit[3] = {1, 1, 1};
        const float quarter[3] = {0, 0, 90};
        mod.place(Which(0x400), none, quarter, unit);
        Frame f = base;
        apply(mod, f);
        const uint32_t corner = B_QUAD + 1;   // (x + 1, y - 1 from its origin)
        CHECK(close_to(f.vertices[corner].pos[0] - 6, 1, 1e-4f) && close_to(f.vertices[corner].pos[1], 1, 1e-4f));
    }
    {   // The same with axes of a mirror's (its x to the left, as the game's models often are): what is to
        // the right of it still goes up when the pointer goes round from the right to the top
        Frame mirror = base;
        const float left_x[9] = {-1, 0, 0, 0, 1, 0, 0, 0, 1};
        memcpy(mirror.models[MODEL_B].axes, left_x, sizeof(left_x));
        const Gizmo g = gizmo_of(mirror, MODEL_B, nullptr, Tool::Turn, lay, 100);
        CHECK(g.mirrored && !gizmo_of(base, MODEL_B, nullptr, Tool::Turn, lay, 100).mirrored && g.usable[2]);
        gizmo_drag(g, 2, g.centre[0] + 100, g.centre[1], g.centre[0], g.centre[1] - 100, plain, false, move, turn, scale);
        Mod mod;
        const float none[3] = {0, 0, 0}, unit[3] = {1, 1, 1};
        mod.place(Which(0x400), none, turn, unit);
        Frame f = mirror;
        apply(mod, f);
        const uint32_t corner = B_QUAD + 1;
        CHECK(close_to(f.vertices[corner].pos[0] - 6, 1, 1e-4f) && close_to(f.vertices[corner].pos[1], 1, 1e-4f));
        // (and the other way round, down)
        gizmo_drag(g, 2, g.centre[0] + 100, g.centre[1], g.centre[0], g.centre[1] + 100, plain, false, move, turn, scale);
        mod.place(Which(0x400), none, turn, unit);
        f = mirror;
        apply(mod, f);
        CHECK(close_to(f.vertices[corner].pos[0] - 6, -1, 1e-4f) && close_to(f.vertices[corner].pos[1], -1, 1e-4f));
    }
    {   // In the middle of it (Pivot::Centre, as Unity's Center): a model whose
        // origin the game puts away from it has its handles on it all the same,
        // and it turns and scales about that middle (its move makes up for it)
        Frame off = base;
        off.models[MODEL_B].origin[0] -= 10;
        off.models[MODEL_B].origin[1] += 3;
        auto middle = [](const Frame& f, size_t n, float out[3]) {
            float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
            const Model& m = f.models[n];
            for (Range r : {m.opaque, m.translucent, m.culled})
                for (size_t i = r.first; i < size_t(r.first) + r.count && i < f.vertices.size(); i++)
                    for (int c = 0; c < 3; c++) lo[c] = std::min(lo[c], f.vertices[i].pos[c]), hi[c] = std::max(hi[c], f.vertices[i].pos[c]);
            for (int c = 0; c < 3; c++) out[c] = (lo[c] + hi[c]) / 2;
        };
        float mid[3], cx, cy;
        middle(off, MODEL_B, mid);
        CHECK(to_window(off, off.views[WORLD], lay, mid, cx, cy));
        const Gizmo o = gizmo_of(off, MODEL_B, nullptr, Tool::Turn, lay, 100);
        const Gizmo g = gizmo_of(off, MODEL_B, nullptr, Tool::Turn, lay, 100, Pivot::Centre);
        CHECK(!o.centred && !close_to(o.centre[0], cx, 1));
        CHECK(g.shown && g.centred && close_to(g.centre[0], cx, 1e-2f) && close_to(g.centre[1], cy, 1e-2f) && g.usable[2]);
        // A quarter round about z: the middle stays where it was
        const auto right = g.ring[2][0];
        gizmo_drag(g, 2, right[0], right[1], g.centre[0], g.centre[1] - 100, plain, false, move, turn, scale);
        CHECK(close_to(turn[2], 90, 1e-3f) && (std::fabs(move[0]) > 1 || std::fabs(move[1]) > 1));
        Mod mod;
        mod.place(Which(0x400), move, turn, scale);
        Frame f = off;
        apply(mod, f);
        float after[3];
        middle(f, MODEL_B, after);
        for (int c = 0; c < 3; c++) CHECK(close_to(after[c], mid[c], 1e-3f));
        // ...and from there, all three twice as large: still there
        const Edit e = *mod.find(Which(0x400));
        const Gizmo s = gizmo_of(f, MODEL_B, &e, Tool::Scale, lay, 100, Pivot::Centre);
        CHECK(s.shown && close_to(s.centre[0], cx, 1e-2f) && close_to(s.centre[1], cy, 1e-2f));
        gizmo_drag(s, 3, 100, 100, 100 + 150 * std::log(2.0f), 100, e, false, move, turn, scale);
        CHECK(close_to(scale[0], 2, 1e-3f) && close_to(scale[2], 2, 1e-3f) && close_to(turn[2], 90, 1e-3f));
        mod.place(Which(0x400), move, turn, scale);
        f = off;
        apply(mod, f);
        middle(f, MODEL_B, after);
        for (int c = 0; c < 3; c++) CHECK(close_to(after[c], mid[c], 1e-3f));
        // Moving is the same wherever the handles stand: nothing made up for
        const Gizmo m = gizmo_of(off, MODEL_B, nullptr, Tool::Move, lay, 100, Pivot::Centre);
        gizmo_drag(m, 0, m.tip[0][0], m.tip[0][1], 2 * m.tip[0][0] - m.centre[0], m.tip[0][1], plain, false, move, turn, scale);
        CHECK(close_to(move[0], m.length, 1e-4f) && move[1] == 0 && move[2] == 0);
        // (a model of no triangles: on its origin)
        Frame empty = off;
        empty.models[MODEL_B].opaque = empty.models[MODEL_B].translucent = empty.models[MODEL_B].culled = Range{};
        CHECK(!gizmo_of(empty, MODEL_B, nullptr, Tool::Turn, lay, 100, Pivot::Centre).centred);
    }
}

// A long list grows once to where a heavy scene fits, not with each frame
static void test_room() {
    std::vector<int> list{1, 2, 3};
    nico::make_room(list, 3);
    CHECK(list.size() == 3);   // (there was room: nothing is touched)
    nico::make_room(list, 1000);
    CHECK(list.empty() && list.capacity() >= 2000 && list.capacity() < 10000);
    nico::make_room(list, 40000, 200000);
    const int* at = list.data();
    for (size_t need = 40000; need <= 200000; need += 999) {
        nico::make_room(list, need, 200000);
        list.resize(need);
        CHECK(list.data() == at);
    }
    nico::make_room(list, list.capacity() + 1, 200000);
    CHECK(list.empty() && list.capacity() >= 300000);
}

// A sky that is a model of the world: its polygons, and nobody else's, get
// the sky's rule, each of its materials once
static void test_sky_model() {
    Frame f;
    for (uint32_t t : {0x11u, 0x22u, 0x33u}) {
        Material m;
        m.flags = Material::Textured | Material::InWorld | Material::OwnShade, m.texture = t, m.fog = 0.5f;
        f.materials.push_back(m);
    }
    f.materials[2].flags |= Material::with(Material::Surface::Water);   // (a rule of its own)
    const uint32_t of[] = {0, 1, 0, 1, 2, 0, 1};                        // a triangle each: five the sky's, then two that share its materials
    for (uint32_t m : of)
        for (int k = 0; k < 3; k++) {
            Vertex v;
            v.material = m;
            f.vertices.push_back(v);
        }
    Model sky, house;
    sky.id = 7, sky.opaque = {0, 12}, sky.culled = {12, 3};
    house.id = 8, house.opaque = {15, 6};
    f.models = {house, sky};
    const Frame was = f;
    mark_sky(f, 0), mark_sky(f, 9);   // (none, and one that is not there)
    CHECK(f.materials.size() == 3 && f.vertices[0].material == 0);
    mark_sky(f, 7);
    CHECK(f.materials.size() == 5);
    for (size_t i = 0; i < f.vertices.size(); i++) {
        const Material &a = f.material(f.vertices[i]), &b = was.material(was.vertices[i]);
        const bool marked = i < 12;
        CHECK(a.texture == b.texture && a.fog == b.fog && a.surface() == (marked ? Material::Surface::Sky : b.surface()));
        CHECK((a.flags & ~Material::SurfaceBits) == (b.flags & ~Material::SurfaceBits));
    }
    mark_sky(f, 7);   // (again: as it was)
    CHECK(f.materials.size() == 5);
}

int main() {
    test_sky_model();
    test_room();
    test_empty();
    test_camera();
    test_views();
    test_seen_from();
    test_pick();
    test_to_show();
    test_vehicle();
    test_particles();
    test_pictures();
    test_materials();
    test_mod();
    test_one_copy();
    test_shapes();
    test_motion();
    test_gizmo();
    test_model_log();
    test_moved_along();
    test_entities();
    if (g_failed) return 1;
    printf("frame: an empty one, camera, views, picking, view modes, a vehicle's far side, particles, pictures, materials, a Mod's edits (turned and scaled too), the gizmo, models set down, the models' log and the editor's list of them all as expected\n");
    return 0;
}
