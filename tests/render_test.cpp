// What the engine's renderer is given of a Nico Frame, without a window or a
// game: the scene made of its triangles, the 2D layers made of its pictures
// (render/frame_scene.h) and its textures read back (render/real3d_textures.h).
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "extras.h"
#include "frame_scene.h"
#include "free_view.h"
#include "mesh_frame.h"
#include "frame_instances.h"
#include "lamp_turns.h"
#include "ground_snap.h"
#include "steady_casters.h"
#include "model_shadows.h"
#include "nico_frame.h"
#include "pipeline_build.h"
#include "real3d_textures.h"
#include "rt_gate.h"
#include "switches.h"
#include "shadow_map.h"

using namespace nico;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

// A world of one triangle and one see-through one, with a culled face, and a gauge over it
static Frame test_frame() {
    Frame f;
    f.number = 77;
    f.screen_w = 496, f.screen_h = 384;
    f.polygons = 5;
    Material rock;
    rock.flags = Material::Textured | Material::MirrorU | Material::Shiny | Material::SmoothV | Material::InWorld | Material::Actor;
    rock.texture = 0x12345678;
    rock.replacement = 9 | 4u << 16;
    rock.fog = 0.5f;
    rock.specular = 0.25f;
    rock.shininess = 3;
    Material glass;
    glass.flags = Material::Textured | Material::SeeThrough | Material::Cutout | Material::MirrorV | Material::SmoothU | Material::Negative |
                  Material::Bright | Material::Bodywork | Material::NoShadow;
    glass.flags |= Material::with(Material::Surface::UnclippedCaster);
    glass.texture = 0x0ABCDEF0;
    Material lamp;
    lamp.flags = Material::SelfLit | Material::OwnShade | Material::CastsNoShadow | Material::Rain;
    Material mark;
    mark.flags = Material::Mark | Material::OwnShade | Material::InWorld;
    f.materials = {rock, glass, lamp, mark};
    auto triangle = [&](uint32_t material, float z) {
        for (int k = 0; k < 3; k++) {
            Vertex v;
            v.pos[0] = float(k), v.pos[1] = float(k * k), v.pos[2] = z;
            v.normal[0] = 0.5f, v.normal[1] = 0.25f, v.normal[2] = 2;
            v.uv[0] = 0.125f * float(k), v.uv[1] = 0.75f;
            v.color = 0x80112233u + uint32_t(k);
            v.material = material;
            v.shade = 0.1f * float(k + 1);
            f.vertices.push_back(v);
        }
    };
    triangle(0, -10);   // the world's
    triangle(1, -11);   // its see-through one
    triangle(0, -12);   // its culled face
    triangle(2, -3);    // the gauge's
    triangle(3, -4);    // ... and a tool's mark in it
    View world;
    world.role = View::Role::World;
    world.layer = 2;
    world.x = 0, world.y = 0, world.w = 496, world.h = 384;
    world.lens[0] = 1.5f, world.lens[1] = -2, world.lens[2] = 0.1f, world.lens[3] = -0.2f;
    world.light[0] = 0.6f, world.light[1] = 0.8f;
    world.light_strength = 0.9f;
    world.ambient = 0.3f;
    world.fog = {{0.1f, 0.2f, 0.3f}, 0.01f, 0.05f, 0.6f, 0.7f, 0.8f};
    world.lamp.color[1] = 1;
    world.lamp.centre[0] = 0.2f, world.lamp.centre[1] = -0.1f, world.lamp.radius[0] = 0.5f, world.lamp.radius[1] = 0.25f;
    world.lamp.start = 0.04f, world.lamp.extent = 30;
    world.lamp.fog_color[2] = 1, world.lamp.fog_strength = 0.45f;
    const float axes[9] = {0, 0, 1, 0, 1, 0, -1, 0, 0};
    memcpy(world.world_axes, axes, sizeof(axes));
    world.eye[0] = 100, world.eye[1] = 2, world.eye[2] = -50;
    world.ground = 1.5f, world.reach = 400;
    world.opaque = {0, 3}, world.translucent = {3, 3}, world.culled = {6, 3};
    View gauge;
    gauge.role = View::Role::Overlay;
    gauge.layer = 3;
    gauge.x = 16, gauge.y = 300, gauge.w = 96, gauge.h = 64;
    gauge.opaque = {9, 6};
    f.views = {world, gauge};
    return f;
}

static void test_play_scene() {
    Frame f = test_frame();
    Options opt;
    opt.world_backs = true;
    R3DScene direct, regular;
    for (uint32_t i = 0; i < f.vertices.size(); ++i) {
        f.vertices[i].source = i;
        f.vertices[i].moved[0] = 0.25f * float(i);
    }
    Frame shown;
    // Test all four combinations. Placements alone still need source
    // order, but only the mesh path supplies a GPU shadow reference.
    for (bool mesh : {false, true}) for (bool instances : {false, true}) {
        f.mesh = mesh ? std::make_shared<MeshFrame>() : nullptr;
        f.instances = instances ? std::make_shared<FrameInstances>() : nullptr;
        to_show(f, opt, {}, shown);
        shown.mesh = f.mesh;
        for (bool shadows : {false, true}) {
            frame_to_scene(shown, regular, !shadows, shadows);
            CHECK(play_to_scene(f, opt, direct, !shadows, shadows));
            CHECK(same_play_geometry(regular, direct));
            CHECK(direct.mesh_order.size() == (mesh || instances ? 7u : 0u));
            CHECK(!direct.viewports.empty() && direct.viewports[0].back_source == (mesh ? 9u : ~0u));
        }
    }
    // The visible copy collapses position and motion, never UVs. The
    // corresponding shadow copy still has all its original corners.
    CHECK(direct.vertices.size() == 18 && direct.backs.size() == 3);
    if (direct.vertices.size() != 18 || direct.backs.size() != 3) return;
    CHECK(direct.vertices[4].pos[0] == direct.vertices[3].pos[0]);
    CHECK(direct.vertices[4].prev[0] == direct.vertices[3].prev[0]);
    CHECK(direct.vertices[4].uv[0] == f.vertices[7].uv[0] && direct.backs[1].pos[0] == f.vertices[7].pos[0]);
    direct.backs[1].pos[0] += 1;
    CHECK(!same_play_geometry(regular, direct));
    auto refused = [&] { return !play_to_scene(f, opt, direct, false, false); };
    opt.solo = 1;
    CHECK(refused());
    opt.solo = -1;
    opt.mode = Shading::Flat;
    CHECK(refused());
    opt.mode = Shading::Normal;
    f.models.emplace_back().hidden = true;
    CHECK(refused());
    f.models.clear();
    f.views[0].game_eye[2] = 1;
    CHECK(refused());
    f.views[0].game_eye[2] = 0;
    f.views[0].culled.first = 7;
    CHECK(refused());
    f.views[0].culled.first = 6;
    f.views[0].culled.count = 99;
    CHECK(refused());
}

static void test_scene() {
    Frame f = test_frame();
    R3DScene s;
    s.backs.resize(4);   // (whatever it held)
    s.moving = 3;
    frame_to_scene(f, s);
    CHECK(s.frame == 77 && s.polygons == 5 && s.moving == 0 && s.backs.size() == 3);   // (the world's culled face, for its shadow)
    CHECK(s.vertices.size() == 15 && s.viewports.size() == 2);
    if (s.vertices.size() != 15 || s.viewports.size() != 2) return;
    {
        Frame resident = f;
        resident.mesh = std::make_shared<MeshFrame>();
        for (uint32_t i = 0; i < resident.vertices.size(); ++i) resident.vertices[i].source = i;
        R3DScene copy;
        frame_to_scene(resident, copy);
        CHECK(copy.mesh && copy.viewports[0].back_source == 6 && copy.backs.size() == 3);
        CHECK(!std::memcmp(copy.backs.data(), s.backs.data(), 3 * sizeof(R3DVertex)));
        CHECK(!std::memcmp(copy.backs.data(), copy.vertices.data() + 6, 3 * sizeof(R3DVertex)));
        resident.views[0].culled.first = 5;
        frame_to_scene(resident, copy);
        CHECK(!copy.mesh && copy.viewports[0].back_source == ~0u);
        frame_to_scene(f, copy);
        CHECK(!copy.mesh && copy.viewports[0].back_source == ~0u);
    }
    // Every vertex where it is in the frame, with its material's all
    for (size_t i = 0; i < 15; i++) {
        const Vertex& v = f.vertices[i];
        const R3DVertex& x = s.vertices[i];
        CHECK(memcmp(x.pos, v.pos, 12) == 0 && memcmp(x.prev, v.pos, 12) == 0 && memcmp(x.nrm, v.normal, 12) == 0);
        CHECK(memcmp(x.uv, v.uv, 8) == 0 && x.color == v.color && x.shade == v.shade);
    }
    {   // Motion Smooth: where a vertex was in the frame before is where it is less how far it went
        Frame g = f;
        g.vertices[1].moved[0] = 2, g.vertices[1].moved[2] = -0.5f;
        R3DScene t;
        frame_to_scene(g, t);
        CHECK(t.moving == 1 && t.vertices.size() == 15);
        if (t.vertices.size() == 15)
            CHECK(t.vertices[1].prev[0] == g.vertices[1].pos[0] - 2 && t.vertices[1].prev[1] == g.vertices[1].pos[1] &&
                  t.vertices[1].prev[2] == g.vertices[1].pos[2] + 0.5f && memcmp(t.vertices[1].pos, g.vertices[1].pos, 12) == 0);
    }
    const R3DVertex &rock = s.vertices[0], &glass = s.vertices[3], &lamp = s.vertices[9], &mark = s.vertices[12];
    CHECK(rock.flags == (R3D_TEXTURED | R3D_MIRROR_U | R3D_SPECULAR | R3D_SMOOTH_V | R3D_WORLD | R3D_ACTOR | 3u << R3D_SHININESS_SHIFT));
    CHECK(rock.tex == 0x12345678 && rock.replace == (9 | 4u << 16) && rock.fog == 0.5f && rock.spec == 0.25f);
    CHECK(glass.flags == (R3D_TEXTURED | R3D_TEX_ALPHA | R3D_ALPHA_TEST | R3D_MIRROR_V | R3D_SMOOTH_U | R3D_INVERT_RGB | R3D_TRANSLATOR |
                          R3D_CAR | R3D_NO_SHADOW));
    CHECK(glass.surface == R3D_SURFACE_UNCLIPPED_CASTER);
    CHECK(glass.tex == 0x0ABCDEF0 && glass.replace == 0 && glass.fog == 0 && glass.spec == 0);
    CHECK(lamp.flags == (R3D_LUMINOUS | R3D_FIXED_SHADE | R3D_CASTS_NO_SHADOW | R3D_GAME_RAIN));
    // A tool's mark: self-lit whatever shading it asks for, and still in the world
    CHECK(mark.flags == (R3D_LUMINOUS | R3D_MARK | R3D_WORLD));
    CHECK(s.vertices[6].flags == rock.flags);   // (the culled face: there, in no viewport's lists, and among the backs)

    {   // Scenery that has just come into the distance: how much, from 15 steps to the renderer's 63
        Frame h = f;
        h.materials[0].flags |= Material::appearing(1), h.materials[1].flags |= Material::appearing(0.4f), h.materials[2].flags |= Material::appearing(0.01f);
        R3DScene t;
        frame_to_scene(h, t);
        CHECK(h.materials[1].surface() == Material::Surface::UnclippedCaster && h.materials[1].appears() == 6 && t.vertices.size() == 15);
        if (t.vertices.size() == 15) {
            CHECK(t.vertices[0].flags == (rock.flags | R3D_APPEARS | 63u << R3D_APPEARS_SHIFT));
            CHECK(t.vertices[3].flags == (glass.flags | R3D_APPEARS | 25u << R3D_APPEARS_SHIFT) && t.vertices[3].surface == glass.surface);
            CHECK(t.vertices[9].flags == lamp.flags);
        }
    }

    const R3DViewport &w = s.viewports[0], &g = s.viewports[1];
    const View& view = f.views[0];
    CHECK(w.priority == 2 && w.x == 0 && w.y == 0 && w.w == 496 && w.h == 384 && w.world && !g.world);
    const float proj[16] = {1.5f, 0, 0, 0, 0, -2, 0, 0, 0.1f, -0.2f, 0, -1, 0, 0, 1e-3f, 0};
    CHECK(memcmp(w.proj, proj, sizeof(proj)) == 0);
    CHECK(memcmp(w.sun, view.light, 12) == 0 && w.sun_intensity == 0.9f && w.ambient == 0.3f);
    CHECK(memcmp(w.fog_color, view.fog.color, 12) == 0 && w.fog_density == 0.01f && w.fog_start == 0.05f && w.fog_ambient == 0.6f);
    CHECK(w.scroll_fog == 0.7f && w.scroll_attenuation == 0.8f && w.fog_attenuation == 0.45f && w.spot_fog_color[2] == 1);
    CHECK(w.spot_color[1] == 1 && w.spot_color[0] == 0 && w.spot_center[0] == 0.2f && w.spot_center[1] == -0.1f);
    CHECK(w.spot_radius[0] == 0.5f && w.spot_radius[1] == 0.25f && w.spot_start == 0.04f && w.spot_extent == 30);
    CHECK(memcmp(w.world_axes, view.world_axes, 36) == 0 && memcmp(w.camera, view.eye, 12) == 0 && w.ground == 1.5f && w.scenery_far == 400);
    CHECK(w.opaque_first == 0 && w.opaque_count == 3 && w.trans_first == 3 && w.trans_count == 3 && w.back_first == 0 && w.back_count == 3);
    CHECK(g.priority == 3 && g.x == 16 && g.y == 300 && g.w == 96 && g.h == 64 && g.opaque_first == 9 && g.opaque_count == 6);
    CHECK(g.trans_count == 0 && g.sun_intensity == 0 && g.fog_density == 0 && g.spot_radius[0] == 1 && g.proj[0] == 1 && g.proj[5] == -1);

    {   // A sun held to the camera stands in the world while its shadows are on, and goes back
        Look held;
        for (int k = 0; k < 3; k++) held.sun_held[k] = view.light[k];
        held.sun_round = 90, held.sun_height = 0;   // along the world's z
        R3DScene t;
        frame_to_scene(f, t);
        CHECK(!stand_sun(t, Look{}, true) && !stand_sun(t, held, false) && memcmp(t.viewports[0].sun, view.light, 12) == 0);
        CHECK(stand_sun(t, held, true) && !stand_sun(t, held, true) && memcmp(t.viewports[1].sun, s.viewports[1].sun, 12) == 0);
        for (int k = 0; k < 3; k++) CHECK(std::fabs(t.viewports[0].sun[k] - view.world_axes[6 + k]) < 1e-3f);
        CHECK(stand_sun(t, held, false) && memcmp(t.viewports[0].sun, view.light, 12) == 0);
        t.viewports[1].casts = t.viewports[1].with_world = true;   // (people in a view of their own: under the world's sun)
        CHECK(stand_sun(t, held, true) && !stand_sun(t, held, true) && memcmp(t.viewports[1].sun, t.viewports[0].sun, 12) == 0);
        CHECK(stand_sun(t, held, false) && memcmp(t.viewports[1].sun, t.viewports[1].sun_given, 12) == 0);
        t.viewports[1].casts = t.viewports[1].with_world = false;
        held.sun_held[0] = 1, held.sun_held[1] = held.sun_held[2] = 0;   // (another light of the game's: left as it is)
        CHECK(!stand_sun(t, held, true));
    }

    // Only the world's own view is the world: what moves with it, or is
    // behind it, is drawn as any other view
    for (View::Role role : {View::Role::WithWorld, View::Role::Backdrop}) {
        f.views[1].role = role;
        frame_to_scene(f, s);
        CHECK(s.viewports[0].world && !s.viewports[1].world);
        // (what moves with it is told apart: the occlusion may leave it out)
        CHECK(!s.viewports[0].with_world && s.viewports[1].with_world == (role == View::Role::WithWorld));
    }
    f.views[1].role = View::Role::Overlay;

    // A frame that is wrong in places is still a scene the renderer can draw:
    // a vertex of no material is plain, a range past the end is cut
    f.vertices[1].material = 99;
    f.views[1].opaque = {12, 300};
    f.views[1].translucent = {4000, 3};
    frame_to_scene(f, s);
    CHECK(s.vertices[1].flags == 0 && s.vertices[1].tex == 0 && s.vertices[1].replace == 0 && s.vertices[1].color == f.vertices[1].color);
    CHECK(s.viewports[1].opaque_first == 12 && s.viewports[1].opaque_count == 3);
    CHECK(s.viewports[1].trans_first == 15 && s.viewports[1].trans_count == 0);
    // No frame at all
    frame_to_scene(Frame{}, s);
    CHECK(s.vertices.empty() && s.viewports.empty() && s.frame == 0);
}

// A car in a view of its own, its far side culled, over the patch the game
// draws for its shadow in the world
static Frame car_frame() {
    Frame f;
    f.screen_w = 496, f.screen_h = 384;
    Material road, patch, paint, glow;
    road.flags = Material::InWorld | Material::Textured;
    patch.flags = Material::InWorld | Material::SelfLit | Material::DrawnShadow;
    paint.flags = Material::Bodywork | Material::Textured;
    glow.flags = Material::InWorld | Material::SelfLit;   // (dark and see-through too, and no shadow's patch: smoke)
    f.materials = {road, patch, paint, glow};
    auto triangle = [&](uint32_t material, float z, uint32_t color) {
        for (int k = 0; k < 3; k++) {
            Vertex v;
            v.pos[0] = float(k), v.pos[1] = float(k * k), v.pos[2] = z;
            v.uv[0] = 0.25f * float(k);
            v.color = color;
            v.material = material;
            f.vertices.push_back(v);
        }
    };
    triangle(0, -20, 0xFF808080u);   // 0: the road
    triangle(1, -9, 0xB3102030u);    // 3: the patch (black in the game that has one: the colour is not looked at)
    triangle(3, -8, 0x60000000u);    // 6: smoke
    triangle(0, -30, 0xFF808080u);   // 9: the road's culled face
    triangle(2, -10, 0xFF2040C0u);   // 12: the car's near side
    triangle(2, -11, 0xFF2040C1u);   // 15, 18: its far side, culled
    triangle(2, -12, 0xFF2040C2u);
    f.vertices.push_back(f.vertices.back());   // 21: (a vertex of no triangle at the end of them)
    View world, car;
    world.role = View::Role::World;
    world.w = 496, world.h = 384;
    world.opaque = {0, 3}, world.translucent = {3, 6}, world.culled = {9, 3};
    car = world;
    car.role = View::Role::WithWorld;
    car.opaque = {12, 3}, car.translucent = {}, car.culled = {15, 7};
    f.views = {world, car};
    return f;
}

static void test_shadows() {
    const Frame f = car_frame();
    R3DScene s;
    // As the game drew it: the patch is there
    frame_to_scene(f, s);
    CHECK(s.vertices.size() == f.vertices.size());
    for (size_t i = 0; i < s.vertices.size() && i < f.vertices.size(); i++) CHECK(s.vertices[i].color == f.vertices[i].color);
    // A renderer that casts the shadow itself: the patch is in its place in
    // the lists with nothing of it to see, and it alone
    R3DScene bare;
    frame_to_scene(f, bare, false);
    CHECK(bare.vertices.size() == f.vertices.size() && bare.viewports.size() == 2);
    for (size_t i = 0; i < bare.vertices.size() && i < f.vertices.size(); i++) {
        const bool patch = i >= 3 && i < 6;
        CHECK(bare.vertices[i].color == (patch ? 0x00102030u : f.vertices[i].color));
        CHECK(bare.vertices[i].flags == s.vertices[i].flags && memcmp(bare.vertices[i].pos, s.vertices[i].pos, 12) == 0);
    }
    CHECK(bare.viewports[0].trans_first == 3 && bare.viewports[0].trans_count == 6);

    // A game with places without daylight: the patch as it was, marked for the
    // renderer, which leaves it out where the sun's shadows are
    R3DScene marked;
    frame_to_scene(f, marked, false, true);
    for (size_t i = 0; i < marked.vertices.size() && i < f.vertices.size(); i++) {
        CHECK(marked.vertices[i].color == f.vertices[i].color);
        CHECK(marked.vertices[i].surface == (i >= 3 && i < 6 ? uint32_t(R3D_SURFACE_DRAWN_SHADOW) : 0u));
    }

    // The world's culled faces and the car's far side beside the scene, whole
    // triangles of them, as their vertices are in the frame: what the world's
    // far side and the car's cast of shadow
    for (const R3DScene* scene : {&s, &bare}) {
        const R3DViewport &w = scene->viewports[0], &c = scene->viewports[1];
        CHECK(w.back_first == 0 && w.back_count == 3);
        CHECK(c.back_first == 3 && c.back_count == 6 && scene->backs.size() == 9);
        for (size_t k = 0; k < scene->backs.size() && k < 9; k++) {
            const R3DVertex& x = scene->backs[k];
            const Vertex& v = f.vertices[k < 3 ? 9 + k : 12 + k];
            CHECK(memcmp(x.pos, v.pos, 12) == 0 && memcmp(x.prev, v.pos, 12) == 0 && x.color == v.color && memcmp(x.uv, v.uv, 8) == 0);
            CHECK(x.flags == (k < 3 ? (R3D_WORLD | R3D_TEXTURED) : (R3D_CAR | R3D_TEXTURED)));
        }
    }
    // A scene made again has the backs of the frame it is made of, no others
    frame_to_scene(f, s);
    CHECK(s.backs.size() == 9);
    // Two cars: each its own part of them
    Frame two = f;
    two.views.push_back(two.views[1]);
    two.views[2].culled = {18, 3};
    frame_to_scene(two, s);
    CHECK(s.backs.size() == 12 && s.viewports[1].back_first == 3 && s.viewports[1].back_count == 6);
    CHECK(s.viewports[2].back_first == 9 && s.viewports[2].back_count == 3 && s.backs[9].color == 0xFF2040C2u);
    // A range of them past the frame's end is cut
    two.views[2].culled = {21, 300};
    frame_to_scene(two, s);
    CHECK(s.viewports[2].back_count == 0 && s.backs.size() == 9);
    two.views[2].culled = {4000, 3};
    frame_to_scene(two, s);
    CHECK(s.viewports[2].back_count == 0 && s.backs.size() == 9);
    // The world casts; the car does not as the world does (the shadow map and
    // the rays know it by R3D_CAR)
    frame_to_scene(f, s);
    CHECK(s.viewports[0].casts && !s.viewports[1].casts);
    // A view drawn with the world's camera that begins with something of the
    // world casts as the world does, its far side too (Star Wars Trilogy's
    // walkers and ships)
    Frame other = f;
    other.views[1].opaque = {0, 3};
    frame_to_scene(other, s);
    CHECK(s.viewports[1].with_world && !s.viewports[1].world && s.viewports[1].casts);
    CHECK(s.viewports[1].back_first == 3 && s.viewports[1].back_count == 6 && s.backs.size() == 9);
    // ... and the game's patch is marked, for the renderer to leave out where
    // the sun's shadows are, instead of being left out here
    for (bool drawn : {true, false}) {
        frame_to_scene(other, s, drawn);
        for (size_t i = 0; i < s.vertices.size() && i < other.vertices.size(); i++) {
            CHECK(s.vertices[i].color == other.vertices[i].color);
            CHECK(s.vertices[i].surface == (i >= 3 && i < 6 ? uint32_t(R3D_SURFACE_DRAWN_SHADOW) : 0u));
        }
    }
    frame_to_scene(f, s);
    CHECK(s.vertices[3].surface == 0);   // (a car's: left out or not, never marked)
    // Not one that is behind the world or over it, nor one of nothing solid
    for (View::Role role : {View::Role::Backdrop, View::Role::Overlay}) {
        other.views[1].role = role;
        frame_to_scene(other, s);
        CHECK(!s.viewports[1].casts && s.viewports[1].back_count == 0 && s.backs.size() == 3);   // (the world's alone)
    }
    other.views[1].role = View::Role::WithWorld;
    other.views[1].opaque = {};
    frame_to_scene(other, s);
    CHECK(!s.viewports[1].casts && s.backs.size() == 3);
    // Nor one whose game does not say it is part of the world
    other.views[1].opaque = {0, 3};
    other.materials.push_back(other.materials[0]);
    other.materials.back().flags &= ~uint32_t(Material::InWorld);
    for (int k = 0; k < 3; k++) other.vertices[size_t(k)].material = uint32_t(other.materials.size() - 1);
    frame_to_scene(other, s);
    CHECK(s.viewports[1].with_world && !s.viewports[1].casts && s.backs.size() == 3);
}

// The extras as values, as a menu's settings and as what the renderer is told
// A game's particles (Material::Particle) in a view of their own after the
// world's: the renderer is given each as its one kind of particle, with the
// adapter's words about it (which the material carries as they are) and how
// old it is
static void test_particles() {
    Frame f = car_frame();
    Material puff, stone;
    puff.flags = stone.flags = Material::Particle | Material::InWorld | Material::NoShadow;
    puff.texture = 4u | 0xBEEFu << 8, puff.specular = 1.75f, puff.fog = 1;
    stone.texture = 1u | 4u | 16u | 0x1234u << 8, stone.specular = 3.5f, stone.fog = 1;
    const uint32_t first_material = uint32_t(f.materials.size()), first = uint32_t(f.vertices.size());
    f.materials.push_back(puff), f.materials.push_back(stone);
    const float corner[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (uint32_t n = 0; n < 2; n++)
        for (int i : {0, 1, 2, 0, 2, 3}) {
            Vertex v;
            v.pos[0] = corner[i][0] + float(n) * 4, v.pos[1] = corner[i][1], v.pos[2] = -15;
            v.uv[0] = corner[i][0], v.uv[1] = corner[i][1];
            v.color = n ? 0xFF405060u : 0x66C8B4A0u;
            v.material = first_material + n;
            v.shade = n ? 0.9f : 0.125f;
            f.vertices.push_back(v);
        }
    View dust = f.views[0];
    dust.role = View::Role::WithWorld;
    dust.fog.behind = 0;
    dust.opaque = {first, 0}, dust.translucent = {first, 12}, dust.culled = {};
    f.views.push_back(dust);
    for (bool drawn_shadows : {true, false}) {
        R3DScene s;
        frame_to_scene(f, s, drawn_shadows);
        CHECK(s.viewports.size() == 3 && s.vertices.size() == f.vertices.size());
        if (s.viewports.size() != 3 || s.vertices.size() != f.vertices.size()) return;
        const R3DViewport& v = s.viewports[2];
        CHECK(!v.world && s.viewports[0].world && v.opaque_count == 0 && v.trans_first == first && v.trans_count == 12 && v.back_count == 0);
        CHECK(v.priority == s.viewports[0].priority && memcmp(v.proj, s.viewports[0].proj, sizeof(v.proj)) == 0);
        for (uint32_t i = 0; i < 12; i++) {
            const R3DVertex& x = s.vertices[first + i];
            const Vertex& from = f.vertices[first + i];
            const Material& m = i < 6 ? puff : stone;
            CHECK(x.flags == (R3D_DUST | R3D_WORLD | R3D_NO_SHADOW));
            CHECK(x.tex == m.texture && x.spec == m.specular && x.fog == 1 && x.replace == 0 && x.shade == from.shade && x.color == from.color);
            CHECK(memcmp(x.pos, from.pos, 12) == 0 && memcmp(x.uv, from.uv, 8) == 0 && memcmp(x.nrm, from.normal, 12) == 0);
            CHECK(x.surface == 0);   // (dust: the kind before there were kinds)
        }
        // (and nothing else of the frame is one)
        for (uint32_t i = 0; i < first; i++) CHECK(!(s.vertices[i].flags & R3D_DUST));
        CHECK(s.backs.size() == 9);   // (the world's culled faces and the car's far side, as without them)
    }
    // A particle of an explosion: the same particle, of its own kind (r3d.frag's explosion())
    f.materials[first_material + 1].flags |= Material::with(Material::ParticleKind::Fire);
    CHECK(f.materials[first_material + 1].particle_kind() == Material::ParticleKind::Fire && f.materials[first_material].particle_kind() == Material::ParticleKind::Dust);
    R3DScene s;
    frame_to_scene(f, s, true);
    for (uint32_t i = 0; i < 12 && first + i < s.vertices.size(); i++) {
        const R3DVertex& x = s.vertices[first + i];
        CHECK(x.flags == (R3D_DUST | R3D_WORLD | R3D_NO_SHADOW) && x.surface == (i < 6 ? 0u : R3D_PARTICLE_FIRE));
    }
    CHECK(s.glows.empty());
    // What glows: its lights given to the renderer as they are, MAX_GLOWS at most
    Frame::Glow blade;
    blade.a[2] = -3, blade.b[1] = 1, blade.b[2] = -3, blade.color[1] = 1, blade.radius = 0.4f, blade.strength = 0.45f;
    f.glows.assign(R3DScene::MAX_GLOWS + 2, blade);
    f.glows[0].radius = 2;
    frame_to_scene(f, s, true);
    CHECK(s.glows.size() == size_t(R3DScene::MAX_GLOWS) && s.glows[0].radius == 2 && s.glows[1].radius == 0.4f);
    CHECK(s.glows[1].b[1] == 1 && s.glows[1].a[2] == -3 && s.glows[1].color[1] == 1 && s.glows[1].strength == 0.45f);
    // A sky dome the game left out: the open sky's colours given as they are
    CHECK(!s.open_sky);
    f.open_sky.on = true;
    f.open_sky.top[2] = 0.8f, f.open_sky.horizon[0] = 0.74f, f.open_sky.haze[1] = 0.95f;
    frame_to_scene(f, s, true);
    CHECK(s.open_sky && s.open_sky_colours[2] == 0.8f && s.open_sky_colours[3] == 0.74f && s.open_sky_colours[7] == 0.95f);
}

static void test_extras() {
    const Extras none, all = Extras::all();
    // What a game starts with: each alone, and all but the global illumination together
    {
        CHECK(Extras::started(0) == none && Extras::started(ExtrasAll) == all);
        const Extras traced = Extras::started(ExtrasRayTracing);
        CHECK(traced.ray_tracing == 2 && !traced.shadows && !traced.occlusion && !traced.bounced);
        CHECK(Extras::started(ExtrasSoft).soft && Extras::started(ExtrasRim).rim && Extras::started(ExtrasSharpen).sharpen && Extras::started(ExtrasExplosions).explosions && Extras::started(ExtrasWater).water);
        const Extras most = Extras::started(ExtrasHaze | ExtrasBloom | ExtrasShadows | ExtrasOcclusion | ExtrasSun | ExtrasShafts | ExtrasHdr |
                                            ExtrasRayTracing | ExtrasSoft | ExtrasRim | ExtrasSharpen);
        CHECK(most.haze && most.bloom == 2 && most.shadows && most.occlusion && most.sun && most.shafts && most.hdr && most.ray_tracing == 2 &&
              most.soft && most.rim && most.sharpen && !most.bounced && !most.night_sky && !most.weather);
    }
    // A game's calibration: how strong Sun is when a player turns it on, kept in its folder
    {
        Extras sun;
        sun.sun = true;
        Look soft;
        soft.sun = 0.4f;
        soft.self_lit = 1.5f;
        soft.contrast = 0.0f;
        soft.hdr_knee = 0.8f, soft.hdr_least = 0.9f, soft.sky_glow = 1.0f;
        soft.shadow_depth = 0.75f, soft.shadow_range = 220.0f, soft.shadow_indoors = 0.0f;
        soft.ao_radius = 12.0f, soft.ao_low = 25.0f, soft.ao_high = 35.0f, soft.ao_traced = 2.0f;
        soft.ao_actors = true;
        soft.actors_solid = false;
        soft.alpha_dlaa = true;
        soft.lamp_turns = true;
        soft.ao_rays = 6, soft.shadow_rays = 4;
        soft.ao_share = 0.04f, soft.ao_most = 12.0f, soft.ao_traced_cap = true, soft.ao_with_world = false;
        soft.relief_reach = 300.0f, soft.saturation = 0.8f;
        soft.haze_most = 0.5f, soft.haze_start = 0.04f, soft.haze_reach = 0.0f, soft.haze_sky = 0.6f, soft.haze_backdrop = 0.35f, soft.haze_low = 0.9f, soft.smooth_2d = false;
        CHECK(levels_of(none).haze_most == 0.4f && levels_of(none).haze_start == 0.1f && levels_of(none).haze_reach == 0.5f && levels_of(none).haze_sky == 0.3f &&
              levels_of(none).haze_backdrop == 0 && levels_of(none).haze_low == 0);   // (as it was before a game could say)
        CHECK(levels_of(none, soft).haze_most == 0.5f && levels_of(none, soft).haze_reach == 0.05f && levels_of(none, soft).haze_backdrop == 0.35f && levels_of(none, soft).haze_low == 0.9f && levels_of(none, soft).haze == 0);
        CHECK(levels_of(sun).sun == 1 && levels_of(sun, soft).sun == 0.4f && levels_of(none, soft).sun == 0);
        // (the size of its world: what a distance may be goes with it)
        Look big = soft;
        big.metre = 10, big.shadow_range = 3000, big.ao_radius = 120, big.painted_shadow = 0.35f, big.shadow_daylight = 0.45f;
        CHECK(levels_of(none, big).metre == 10 && levels_of(none, big).shadow_range == 3000 && levels_of(none, big).ao_radius == 120 &&
              levels_of(none, big).painted_shadow == 0.35f && levels_of(none, big).shadow_daylight == 0.45f);
        big.metre = 1;
        CHECK(levels_of(none, big).shadow_range == 1000 && levels_of(none, big).ao_radius == 50);
        CHECK(levels_of(none).metre == 1 && levels_of(none).painted_shadow == 0 && levels_of(none).shadow_daylight == 0);
        // (how bright the game draws its self-lit polygons: whatever is on)
        CHECK(levels_of(none).self_lit == 1 && levels_of(none, soft).self_lit == 1.5f && levels_of(sun, soft).self_lit == 1.5f);
        // (and its contrast curve: Sega Rally 2's where a game has no look.h)
        CHECK(levels_of(none).contrast == 0.22f && levels_of(none, soft).contrast == 0 && levels_of(sun, soft).contrast == 0);
        CHECK(levels_of(none).hdr_knee == 0.9f && levels_of(none).hdr_least == 1.0f && levels_of(none).sky_glow == 0.2f);
        CHECK(levels_of(none, soft).hdr_knee == 0.8f && levels_of(none, soft).hdr_least == 0.9f && levels_of(none, soft).sky_glow == 1.0f);
        CHECK(levels_of(none).shadow_depth == 1 && levels_of(none).shadow_range == 100 && levels_of(none).shadow_indoors == 120);
        CHECK(levels_of(none, soft).shadow_depth == 0.75f && levels_of(none, soft).shadow_range == 220 && levels_of(none, soft).shadow_indoors == 0);
        CHECK(levels_of(none).ao_radius == 0 && levels_of(none).ao_high == 0 && levels_of(none).ao_traced == 1.3f);
        CHECK(levels_of(none, soft).ao_radius == 12 && levels_of(none, soft).ao_low == 25 && levels_of(none, soft).ao_high == 35 &&
              levels_of(none, soft).ao_traced == 2);
        CHECK(!levels_of(none).ao_actors && levels_of(none, soft).ao_actors);
        CHECK(levels_of(none).actors_solid && !levels_of(none, soft).actors_solid);
        CHECK(!levels_of(none).alpha_dlaa && levels_of(none, soft).alpha_dlaa);
        CHECK(!levels_of(none).lamp_turns && levels_of(none, soft).lamp_turns);
        // (the rays: the engine's own counts where a game says nothing, and
        // never none: a count of 0 would divide by it in the shaders)
        CHECK(levels_of(none).ao_rays == 20 && levels_of(none).shadow_rays == 24);
        CHECK(levels_of(none, soft).ao_rays == 6 && levels_of(none, soft).shadow_rays == 4);
        // (the occlusion by the size of the world, as before where a game says nothing)
        CHECK(levels_of(none).ao_share == 0.01f && levels_of(none).ao_most == 6 && !levels_of(none).ao_traced_cap && levels_of(none).ao_with_world);
        CHECK(levels_of(none, soft).ao_share == 0.04f && levels_of(none, soft).ao_most == 12 && levels_of(none, soft).ao_traced_cap &&
              !levels_of(none, soft).ao_with_world);
        // (the relief's reach whatever is on; the relief itself only when on)
        CHECK(levels_of(none).relief == 0 && levels_of(none).relief_reach == 120 && levels_of(none, soft).relief_reach == 300);
        {
            Look none_rays;
            none_rays.ao_rays = 0, none_rays.shadow_rays = 0;
            CHECK(levels_of(none, none_rays).ao_rays == 1 && levels_of(none, none_rays).shadow_rays == 4);
        }
        const char* path = "render_test_look.h";
        CHECK(save_look(path, soft));
        std::string text;
        if (FILE* f = fopen(path, "r")) {
            char buf[8192];
            text.assign(buf, fread(buf, 1, sizeof buf, f));
            fclose(f);
        }
        CHECK(text.find("constexpr float SUN = 0.40f;") != std::string::npos && text.find("namespace look") != std::string::npos);
        CHECK(text.find("constexpr float SELF_LIT = 1.50f;") != std::string::npos);
        CHECK(text.find("constexpr float CONTRAST = 0.00f;") != std::string::npos);
        CHECK(text.find("constexpr float HDR_KNEE = 0.80f;") != std::string::npos && text.find("constexpr float HDR_LEAST = 0.90f;") != std::string::npos &&
              text.find("constexpr float SKY_GLOW = 1.00f;") != std::string::npos);
        CHECK(text.find("constexpr float SHADOW_DEPTH = 0.75f;") != std::string::npos && text.find("constexpr float SHADOW_RANGE = 220.0f;") != std::string::npos &&
              text.find("constexpr float SHADOW_INDOORS = 0.0f;") != std::string::npos);
        CHECK(text.find("constexpr float AO_RADIUS = 12.0f;") != std::string::npos && text.find("constexpr float AO_LOW = 25.0f;") != std::string::npos &&
              text.find("constexpr float AO_HIGH = 35.0f;") != std::string::npos && text.find("constexpr float AO_TRACED = 2.00f;") != std::string::npos);
        CHECK(text.find("constexpr bool AO_ACTORS = true;") != std::string::npos);
        CHECK(text.find("constexpr bool ACTORS_SOLID = false;") != std::string::npos);
        CHECK(text.find("constexpr bool ALPHA_DLAA = true;") != std::string::npos);
        CHECK(text.find("constexpr bool LAMP_TURNS = true;") != std::string::npos);
        CHECK(text.find("constexpr float AO_SHARE = 0.040f;") != std::string::npos && text.find("constexpr float AO_MOST = 12.0f;") != std::string::npos &&
              text.find("constexpr bool AO_TRACED_CAP = true;") != std::string::npos && text.find("constexpr bool AO_WITH_WORLD = false;") != std::string::npos);
        CHECK(text.find("constexpr float RELIEF_REACH = 300.0f;") != std::string::npos && text.find("constexpr float SATURATION = 0.80f;") != std::string::npos);
        CHECK(text.find("constexpr float HAZE_MOST = 0.50f;") != std::string::npos && text.find("constexpr float HAZE_START = 0.04f;") != std::string::npos &&
              text.find("constexpr float HAZE_SKY = 0.60f;") != std::string::npos && text.find("constexpr float HAZE_BACKDROP = 0.35f;") != std::string::npos &&
              text.find("constexpr float HAZE_LOW = 0.90f;") != std::string::npos && text.find("constexpr bool SMOOTH_2D = false;") != std::string::npos);
        CHECK(text.find("constexpr int AO_RAYS = 6;") != std::string::npos && text.find("constexpr int SHADOW_RAYS = 4;") != std::string::npos);
        // (every float a value a compiler takes: "220f" is not one)
        for (size_t at = text.find("constexpr float "); at != std::string::npos; at = text.find("constexpr float ", at + 1))
            CHECK(text.find('.', at) < text.find("f;", at) && text.find("f;", at) < text.find('\n', at));
        remove(path);
    }
    // None of them: the picture as the board's
    const ExtraLevels off = levels_of(none);
    CHECK(off == ExtraLevels{});
    CHECK(off.haze == 0 && off.bloom == 0 && off.occlusion == 0 && off.shadows == 0 && off.sharpen == 0 && off.saturation == 1 && off.gamma == 1);
    CHECK(off.ray_tracing == 0 && off.bounced == 0 && off.sun == 0 && !off.soft && !off.hdr && !off.reflections && !off.fxaa && !off.car_probes && !off.car_shadows && !off.rim && !off.torch && !off.night_sky && !off.shafts);
    // All of them, at the strengths the game's own program gives them
    const ExtraLevels on = levels_of(all);
    CHECK(on.haze == 1 && on.bloom == 1 && on.occlusion == 1 && on.shadows == 1 && on.sharpen == 0.5f && on.saturation == 1 && on.gamma == 1);
    CHECK(on.ray_tracing == 2 && on.bounced == 1 && on.sun == 1 && on.soft && on.hdr && on.reflections && !on.fxaa && on.car_probes && on.car_shadows && !on.rim && !on.torch && !on.night_sky && !on.shafts);
    CHECK(on.weather == 0 && on.rain == 0 && !on.lightning);   // (nor the weather)
    // Each one by itself: its setting sets it and nothing else, and the
    // renderer is told of it and of nothing else
    {
        struct Case {
            const char* id;
            int value;
            Extras extras;
            ExtraLevels levels;
        };
        auto ex = [](void (*change)(Extras&)) {
            Extras x;
            change(x);
            return x;
        };
        auto lv = [](void (*change)(ExtraLevels&)) {
            ExtraLevels l;
            change(l);
            return l;
        };
        const Case cases[] = {
            {"fx_haze", 1, ex([](Extras& x) { x.haze = true; }), lv([](ExtraLevels& l) { l.haze = 1; })},
            {"fx_bloom", 1, ex([](Extras& x) { x.bloom = 1; }), lv([](ExtraLevels& l) { l.bloom = 0.6f; })},
            {"fx_bloom", 3, ex([](Extras& x) { x.bloom = 3; }), lv([](ExtraLevels& l) { l.bloom = 1.6f; })},
            {"fx_occlusion", 1, ex([](Extras& x) { x.occlusion = true; }), lv([](ExtraLevels& l) { l.occlusion = 1; })},
            {"fx_sun", 1, ex([](Extras& x) { x.sun = true; }), lv([](ExtraLevels& l) { l.sun = 1; })},
            {"fx_shadows", 1, ex([](Extras& x) { x.shadows = true; }), lv([](ExtraLevels& l) { l.shadows = 1; })},
            {"fx_car_probes", 1, ex([](Extras& x) { x.car_probes = true; }), lv([](ExtraLevels& l) { l.car_probes = true; })},
            {"fx_car_shadows", 1, ex([](Extras& x) { x.car_shadows = true; }), lv([](ExtraLevels& l) { l.car_shadows = true; })},
            {"fx_ray_tracing", 1, ex([](Extras& x) { x.ray_tracing = 1; }), lv([](ExtraLevels& l) { l.ray_tracing = 1; })},
            {"fx_ray_tracing", 2, ex([](Extras& x) { x.ray_tracing = 2; }), lv([](ExtraLevels& l) { l.ray_tracing = 2; })},
            {"fx_soft_particles", 1, ex([](Extras& x) { x.soft = true; }), lv([](ExtraLevels& l) { l.soft = true; })},
            {"fx_rim", 1, ex([](Extras& x) { x.rim = true; }), lv([](ExtraLevels& l) { l.rim = true; })},
            {"fx_torch", 1, ex([](Extras& x) { x.torch = true; }), lv([](ExtraLevels& l) { l.torch = true; })},
            {"fx_night_sky", 1, ex([](Extras& x) { x.night_sky = true; }), lv([](ExtraLevels& l) { l.night_sky = true; })},
            {"fx_shafts", 1, ex([](Extras& x) { x.shafts = true; }), lv([](ExtraLevels& l) { l.shafts = true; })},
            {"fx_weather", 1, ex([](Extras& x) { x.weather = 1; }), lv([](ExtraLevels& l) { l.weather = 1; })},
            {"fx_weather", 5, ex([](Extras& x) { x.weather = 5; }), lv([](ExtraLevels& l) { l.weather = 5; })},
            {"fx_rain", 1, ex([](Extras& x) { x.rain = 1; }), lv([](ExtraLevels& l) { l.rain = 1; })},
            {"fx_rain", 2, ex([](Extras& x) { x.rain = 2; }), lv([](ExtraLevels& l) { l.rain = 2; })},
            {"fx_lightning", 1, ex([](Extras& x) { x.lightning = true; }), lv([](ExtraLevels& l) { l.lightning = true; })},
            {"fx_night_lights", 1, ex([](Extras& x) { x.night_lights = true; }), lv([](ExtraLevels& l) { l.night_lights = true; })},
            {"fx_dark_ahead", 1, ex([](Extras& x) { x.dark_ahead = true; }), lv([](ExtraLevels& l) { l.dark_ahead = true; })},
            {"fx_space_backdrop", 1, ex([](Extras& x) { x.space_backdrop = true; }), lv([](ExtraLevels& l) { l.space_backdrop = true; })},
            {"fx_space_look", 1, ex([](Extras& x) { x.space_look = true; }), lv([](ExtraLevels& l) { l.space_look = true; })},
            // (the game draws them, while the player has them on: nothing for the renderer to be told)
            {"fx_explosions", 1, ex([](Extras& x) { x.explosions = true; }), lv([](ExtraLevels&) {})},
            {"fx_water", 1, ex([](Extras& x) { x.water = true; }), lv([](ExtraLevels&) {})},
            {"fx_glow_light", 1, ex([](Extras& x) { x.glow_light = true; }), lv([](ExtraLevels& l) { l.glow_light = true; })},
            {"fx_glossy_black", 1, ex([](Extras& x) { x.glossy_black = true; }), lv([](ExtraLevels& l) { l.glossy_black = true; })},
            {"fx_sand", 1, ex([](Extras& x) { x.sand = true; }), lv([](ExtraLevels& l) { l.sand = true; })},
            {"fx_fill_gaps", 1, ex([](Extras& x) { x.fill_gaps = true; }), lv([](ExtraLevels& l) { l.fill_gaps = true; })},
            {"fx_relief", 1, ex([](Extras& x) { x.relief = true; }), lv([](ExtraLevels& l) { l.relief = 2.5f; })},
            {"fx_hdr", 1, ex([](Extras& x) { x.hdr = true; }), lv([](ExtraLevels& l) { l.hdr = true; })},
            {"fx_reflections", 1, ex([](Extras& x) { x.reflections = true; }), lv([](ExtraLevels& l) { l.reflections = true; })},
            {"fx_bounced_light", 1, ex([](Extras& x) { x.bounced = true; }), lv([](ExtraLevels& l) { l.bounced = 1; })},
            {"fx_saturation", 0, ex([](Extras& x) { x.saturation = 0; }), lv([](ExtraLevels& l) { l.saturation = 0; })},
            {"fx_saturation", 200, ex([](Extras& x) { x.saturation = 200; }), lv([](ExtraLevels& l) { l.saturation = 2; })},
            {"fx_gamma", 50, ex([](Extras& x) { x.gamma = 50; }), lv([](ExtraLevels& l) { l.gamma = 0.5f; })},
            {"fx_gamma", 150, ex([](Extras& x) { x.gamma = 150; }), lv([](ExtraLevels& l) { l.gamma = 1.5f; })},
            {"fx_fxaa", 1, ex([](Extras& x) { x.fxaa = true; }), lv([](ExtraLevels& l) { l.fxaa = true; })},
            {"fx_filter_2d", 0, ex([](Extras& x) { x.smooth_2d = false; }), lv([](ExtraLevels& l) { l.smooth_2d = false; })},
            {"fx_sharpen", 1, ex([](Extras& x) { x.sharpen = true; }), lv([](ExtraLevels& l) { l.sharpen = 0.5f; })},
        };
        std::set<std::string> met;
        for (const Case& c : cases) {
            Extras x;
            CHECK(set_extra(x, c.id, c.value));
            CHECK(x == c.extras);
            CHECK(levels_of(x) == c.levels);
            // (and back: a switch off again, a level at its first value)
            const std::string id = c.id;
            CHECK(set_extra(x, c.id, id == "fx_saturation" || id == "fx_gamma" ? 100 : id == "fx_filter_2d" ? 1 : 0) && x == none);
            met.insert(c.id);
        }
        CHECK(met.size() == extras_settings(none, none, true).size());   // (every one of the page)
    }
    Extras e;
    const float bloom[4] = {0, 0.6f, 1, 1.6f};
    for (int k = 0; k < 4; k++) {
        e.bloom = k;
        CHECK(levels_of(e).bloom == bloom[k]);
    }
    e.bloom = 9, e.ray_tracing = 7, e.saturation = 1000, e.gamma = 1, e.weather = 40, e.rain = -3;   // (values no menu gives)
    CHECK(levels_of(e).bloom == 1.6f && levels_of(e).ray_tracing == 2 && levels_of(e).saturation == 2 && levels_of(e).gamma == 0.5f);
    CHECK(levels_of(e).weather == 5 && levels_of(e).rain == 0);
    e = none;
    e.saturation = 150, e.gamma = 85;
    CHECK(levels_of(e).saturation == 1.5f && std::fabs(levels_of(e).gamma - 0.85f) < 1e-6f);

    // (all of them on: FXAA, the rim light and the modern torch are not among
    // what the game starts with)
    Extras most = all;
    most.fxaa = most.rim = most.torch = most.night_sky = most.shafts = most.lightning = true;
    most.weather = 4, most.rain = 2;
    most.smooth_2d = false;   // (what is on at first, off)
    CHECK(!all.fxaa && !all.rim && !all.torch && !all.night_sky && !all.shafts && !all.lightning && all.smooth_2d && all.weather == 0 && all.rain == 0);
    // The page: every setting once, with a name a file can keep, the value
    // it has and the one it had at first
    const std::vector<Setting> page = extras_settings(most, none, true);
    CHECK(page.size() == 35);
    // What only a game that asks for it uses: listed for that game alone, at
    // the end under a heading of its own
    {
        const std::vector<Setting> plain = extras_settings(most, none, true, 0);
        CHECK(plain.size() == 24);
        for (const Setting& s : plain) CHECK(s.section.empty() && s.id != "fx_night_lights" && s.id != "fx_dark_ahead");
        const std::vector<Setting> lights = extras_settings(most, none, true, TouchNightLights);
        CHECK(lights.size() == 25 && lights.back().id == "fx_night_lights" && lights.back().section == "For this game");
        CHECK(page[24].id == "fx_night_lights" && page[25].id == "fx_dark_ahead" && page[27].id == "fx_space_look" && page[28].id == "fx_explosions" && page[29].id == "fx_water" && page[32].id == "fx_sand" && page[33].id == "fx_fill_gaps" && page[34].id == "fx_relief" && page[34].section == "For this game");
        // What the game is told the player has on (NicoHost::touches_on): its touches alone
        CHECK(touches_of(none) == 0 && touches_of(most) == (TouchNightLights | TouchDarkAhead | TouchSpaceBackdrop | TouchSpaceLook | TouchExplosions | TouchWater | TouchGlowLight |
                                                         TouchGlossyBlack | TouchSand | TouchFillGaps | TouchRelief));
        Extras blasts = none;
        blasts.explosions = true, blasts.haze = true;
        CHECK(touches_of(blasts) == TouchExplosions);
        blasts.water = true;
        CHECK(touches_of(blasts) == (TouchExplosions | TouchWater));
    }
    std::set<std::string> ids;
    for (const Setting& s : page) {
        CHECK(ids.insert(s.id).second && s.id.rfind("fx_", 0) == 0);
        CHECK(s.group == EXTRAS_PAGE && !s.label.empty() && !s.hint.empty() && s.hint.size() <= 86 && !s.fixed);
        CHECK(s.takes(s.value) && s.takes(s.initial));
        const bool level = s.kind == Setting::Kind::Level;
        CHECK(level ? s.value == 100 && s.initial == 100 : s.id == "fx_filter_2d" ? s.value == 0 && s.initial == 1 : s.value > 0 && s.initial == 0);
        // Each one set by itself is that one and no other
        Extras one = none;
        CHECK(set_extra(one, s.id, level ? s.least : s.value));
        CHECK(!(one == none));
        int differ = 0;
        const std::vector<Setting> now = extras_settings(one, none, true);
        for (size_t k = 0; k < now.size() && k < page.size(); k++) {
            const Setting first = extras_settings(none, none, true)[k];
            differ += now[k].value != first.value;
            CHECK(now[k].id != s.id || now[k].value == (level ? s.least : s.value));
        }
        CHECK(differ == 1);
        // ...and what it does not take leaves them as they were
        Extras kept = most;
        CHECK(!set_extra(kept, s.id, -1) && !set_extra(kept, s.id, level ? s.most + s.step : 9) && kept == most);
        if (level) {
            CHECK(!set_extra(kept, s.id, s.least + 1) && kept == most);
        }
    }
    // Set one by one from the page, they are the values the page was made of
    Extras made;
    for (const Setting& s : page) CHECK(set_extra(made, s.id, s.value));
    CHECK(made == most);
    for (const Setting& s : extras_settings(none, most, true)) CHECK(set_extra(made, s.id, s.value));
    CHECK(made == none);
    Extras same = most;
    CHECK(!set_extra(same, "fx_nothing", 1) && !set_extra(same, "hd_textures", 0) && !set_extra(same, "", 0) && same == most);
    // What they are: the game's own menu's
    auto find = [&](const char* id) -> const Setting* {
        for (const Setting& s : page)
            if (s.id == id) return &s;
        return nullptr;
    };
    const Setting *bl = find("fx_bloom"), *rt = find("fx_ray_tracing"), *sat = find("fx_saturation"), *gamma = find("fx_gamma"), *sh = find("fx_shadows");
    CHECK(bl && rt && sat && gamma && sh);
    if (!bl || !rt || !sat || !gamma || !sh) return;
    CHECK(bl->kind == Setting::Kind::Choice && bl->choices.size() == 4 && bl->value == 2 && bl->text() == "Medium");
    CHECK(rt->kind == Setting::Kind::Choice && rt->choices.size() == 3 && rt->value == 2 && rt->text() == "Shadows + occlusion");
    CHECK(sat->least == 0 && sat->most == 200 && sat->step == 10 && sat->text() == "100%");
    CHECK(gamma->least == 50 && gamma->most == 150 && gamma->step == 5 && gamma->text() == "100%");
    CHECK(sh->kind == Setting::Kind::Switch && sh->text() == "on");
    const Setting *weather = find("fx_weather"), *rain = find("fx_rain");
    CHECK(weather && rain);
    if (!weather || !rain) return;
    CHECK(weather->choices.size() == 6 && weather->choices[0] == "Game's own" && weather->text() == "Rain");
    CHECK(rain->choices.size() == 3 && rain->text() == "Heavy");

    // A graphics card that traces no rays: what needs them is listed, off,
    // and cannot be changed; the values a player had are still theirs
    int fixed = 0;
    for (const Setting& s : extras_settings(most, most, false)) {
        const bool rays = s.id == "fx_ray_tracing" || s.id == "fx_reflections" || s.id == "fx_bounced_light";
        CHECK(s.fixed == rays);
        fixed += s.fixed;
        if (s.fixed) {
            CHECK(s.value == 0 && s.hint.find("ray tracing") != std::string::npos && s.hint.size() <= 86);
        } else {
            CHECK(s.value == find(s.id.c_str())->value);
        }
    }
    CHECK(fixed == 3);

    // The sun's shadows are traced with shadows on, ray tracing on and a card that can
    CHECK(traces_shadows(all, true) && !traces_shadows(all, false) && !traces_shadows(none, true));
    e = all;
    e.shadows = false;
    CHECK(!traces_shadows(e, true));
    e = all;
    e.ray_tracing = 0;
    CHECK(!traces_shadows(e, true));
    e.ray_tracing = 1;
    CHECK(traces_shadows(e, true));

    // The occlusion is drawn by its own switch, or by "Shadows + occlusion" on a card that can
    e = none;
    CHECK(!draws_occlusion(e, true));
    e.ray_tracing = 1;
    CHECK(!draws_occlusion(e, true));
    e.ray_tracing = 2;
    CHECK(draws_occlusion(e, true) && !draws_occlusion(e, false));
    e.ray_tracing = 0, e.occlusion = true;
    CHECK(draws_occlusion(e, true) && draws_occlusion(e, false));
}

static void test_layers() {
    const uint32_t EMPTY = 0xFF102030u;
    std::vector<uint32_t> out;
    fit_behind(nullptr, EMPTY, out);
    CHECK(out.size() == size_t(BACK_W) * SCREEN_H && out.front() == EMPTY && out.back() == EMPTY);
    // A picture as wide as the renderer's own: as it is
    auto picture = [](uint32_t w, uint32_t h) {
        Picture p;
        p.w = w, p.h = h;
        p.pixels.resize(size_t(w) * h);
        for (uint32_t y = 0; y < h; y++)
            for (uint32_t x = 0; x < w; x++) p.pixels[size_t(y) * w + x] = 0xFF000000u | y << 12 | x;
        return p;
    };
    Picture same = picture(BACK_W, SCREEN_H);
    fit_behind(&same, EMPTY, out);
    CHECK(out == same.pixels);
    // A narrower one (Star Wars Trilogy's: 200 more on each side): the screen
    // stays in the middle, and past its sides it goes on 512 pixels away
    const int margin = 200;
    Picture narrow = picture(SCREEN_W + 2 * margin, SCREEN_H);
    fit_behind(&narrow, EMPTY, out);
    auto at = [&](int x, int y) { return out[size_t(y) * BACK_W + size_t(x)]; };
    auto src = [&](int x, int y) { return 0xFF000000u | uint32_t(y) << 12 | uint32_t(x); };
    CHECK(at(BACK_MARGIN, 0) == src(margin, 0) && at(BACK_MARGIN + SCREEN_W - 1, 383) == src(margin + SCREEN_W - 1, 383));
    CHECK(at(BACK_MARGIN - margin, 7) == src(0, 7) && at(BACK_MARGIN + SCREEN_W + margin - 1, 7) == src(SCREEN_W + 2 * margin - 1, 7));
    CHECK(at(BACK_MARGIN - margin - 1, 7) == src(511, 7) && at(0, 7) == src(margin - BACK_MARGIN + 512, 7));
    CHECK(at(BACK_MARGIN + SCREEN_W + margin, 7) == src(SCREEN_W + 2 * margin - 512, 7) && at(BACK_W - 1, 7) == src(BACK_W - 1 - BACK_MARGIN + margin - 512, 7));
    // One as wide as the screen and no more: round every 512 pixels too, and
    // its edge in the 16 columns it has nothing for
    Picture bare = picture(SCREEN_W, SCREEN_H);
    fit_behind(&bare, EMPTY, out);
    CHECK(at(BACK_MARGIN, 5) == src(0, 5) && at(BACK_MARGIN + 100, 5) == src(100, 5) && at(0, 5) == src(512 - BACK_MARGIN, 5));
    CHECK(at(BACK_MARGIN - 10, 5) == src(0, 5) && at(BACK_MARGIN + SCREEN_W + 10, 5) == src(SCREEN_W - 1, 5));
    CHECK(at(BACK_MARGIN - 17, 5) == src(512 - 17, 5) && at(BACK_W - 1, 5) == src(BACK_W - 1 - BACK_MARGIN - 512, 5));
    // One of another height, or with fewer pixels than it says: not a layer
    Picture low = picture(BACK_W, 100);
    fit_behind(&low, EMPTY, out);
    CHECK(out.size() == size_t(BACK_W) * SCREEN_H && at(BACK_MARGIN, 50) == EMPTY);
    Picture cut = picture(BACK_W, SCREEN_H);
    cut.pixels.resize(100);
    fit_behind(&cut, EMPTY, out);
    CHECK(at(0, 0) == EMPTY);

    fit_over(nullptr, out);
    CHECK(out.size() == size_t(SCREEN_W) * SCREEN_H && out[0] == 0 && out.back() == 0);
    fit_over(&bare, out);
    CHECK(out == bare.pixels);
    fit_over(&narrow, out);   // (the middle of a wider one)
    CHECK(out[0] == src(margin, 0) && out[size_t(SCREEN_W) * 9 + 5] == src(margin + 5, 9) && out.back() == src(margin + SCREEN_W - 1, 383));
    Picture thin = picture(100, SCREEN_H);
    fit_over(&thin, out);
    CHECK(out.size() == size_t(SCREEN_W) * SCREEN_H && out[0] == 0);
}

static void test_textures() {
    using namespace nico::real3d;
    auto memory = std::make_shared<Texels>();
    memory->w = memory->h = 2048;
    memory->data.resize(2048 * 2048);
    for (size_t i = 0; i < memory->data.size(); i++) memory->data[i] = uint16_t(i * 2654435761u >> 13);
    // A 64 x 32 texture of format 7 (4 bits each of R, G, B, A) at 2016, 1008:
    // it goes round the right edge, and round the bottom of its page of 1024 rows
    const uint32_t tex = 2016u | 1008u << 11 | 1u << 22 | 0u << 25 | 7u << 28;
    TextureWord w = texture_word(tex);
    CHECK(w.x == 2016 && w.y == 1008 && w.w == 64 && w.h == 32 && w.format == 7);
    std::vector<uint8_t> rgba;
    uint64_t hash = decode_texture(tex, *memory, rgba);
    CHECK(rgba.size() == 64 * 32 * 4 && hash != 0);
    auto texel = [&](int x, int y) { return memory->data[size_t(y) * 2048 + size_t(x)]; };
    auto check = [&](int px, int py, uint16_t t) {
        const uint8_t* o = &rgba[(size_t(py) * 64 + size_t(px)) * 4];
        CHECK(o[0] == ((t >> 12) & 15) * 17 && o[1] == ((t >> 8) & 15) * 17 && o[2] == ((t >> 4) & 15) * 17 && o[3] == (t & 15) * 17);
    };
    check(0, 0, texel(2016, 1008));
    check(31, 15, texel(2047, 1023));
    check(32, 15, texel(0, 1023));     // (round the right edge)
    check(5, 16, texel(2021, 0));      // (round the bottom of the page: its own first row, not the next page's)
    check(63, 31, texel(31, 15));
    // The second page's textures stay in the second page
    std::vector<uint8_t> second;
    decode_texture(tex | 1024u << 11, *memory, second);
    CHECK(second.size() == rgba.size() && second != rgba);
    {
        const uint16_t t = texel(2021, 1024);
        const uint8_t* o = &second[(16 * 64 + 5) * 4];
        CHECK(o[0] == ((t >> 12) & 15) * 17 && o[3] == (t & 15) * 17);
    }
    // The name: of the picture and its size, the same every time, another for another picture
    std::vector<uint8_t> again;
    CHECK(decode_texture(tex, *memory, again) == hash && again == rgba);
    memory->data[size_t(1010) * 2048 + 2020] ^= 0x0100;
    CHECK(decode_texture(tex, *memory, again) != hash);
    CHECK(texture_file_name(0x0123456789ABCDEFull) == "0123456789abcdef.png");
    // Format 0: 5 bits each of R, G, B, and the top bit for nothing there
    uint8_t o[4];
    decode_texel(0x7FFF, 0, o);
    CHECK(o[0] == 255 && o[1] == 255 && o[2] == 255 && o[3] == 255);
    decode_texel(0x8000 | 31 << 10, 0, o);
    CHECK(o[0] == 255 && o[1] == 0 && o[2] == 0 && o[3] == 0);
    // Texture memory of another board: no picture, no name
    Texels other;
    other.w = other.h = 256;
    other.data.resize(256 * 256);
    CHECK(decode_texture(tex, other, again) == 0 && again.empty());

    // A model's textures: those of its triangles, its culled faces too, the most used first
    Frame f = test_frame();
    f.texels = memory;
    Model m;
    m.opaque = {0, 3}, m.translucent = {3, 3}, m.culled = {6, 3};
    std::vector<TextureUse> uses = model_textures(f, m);
    CHECK(uses.size() == 2);
    if (uses.size() == 2) {
        CHECK(uses[0].tex == 0x12345678 && uses[0].triangles == 2 && uses[1].tex == 0x0ABCDEF0 && uses[1].triangles == 1);
        CHECK(uses[0].word.w == 32 << ((0x12345678 >> 22) & 7) && uses[0].rgba.size() == size_t(uses[0].word.w) * uses[0].word.h * 4);
        CHECK(uses[0].hash != 0 && uses[0].hash != uses[1].hash && !uses[0].in_pack);
    }
    Model gauge;
    gauge.opaque = {9, 6};
    CHECK(model_textures(f, gauge).empty());   // (not textured)
}

// A frame with nothing drawn in it (a game that runs, before its first
// picture): a scene with nothing in it, and layers that show nothing
static void test_empty() {
    Frame f;
    R3DScene scene;
    scene.vertices.resize(3);
    scene.viewports.resize(1);
    scene.polygons = 9;
    frame_to_scene(f, scene);
    CHECK(scene.vertices.empty() && scene.viewports.empty() && scene.backs.empty() && scene.polygons == 0 && scene.frame == 0);
    std::vector<uint32_t> back, front;
    fit_behind(nullptr, 0xFF010203u, back);
    fit_over(nullptr, front);
    CHECK(back.size() == size_t(BACK_W) * SCREEN_H && back.front() == 0xFF010203u && back.back() == 0xFF010203u);
    CHECK(front.size() == size_t(SCREEN_W) * SCREEN_H && front.front() == 0 && front.back() == 0);
}

// A frame's drawn skies as the sky coordinates the shader reads: which sky
// and which point of it each pixel of the back layer shows, the fades and
// each sky's colours
static void test_skies() {
    std::vector<uint32_t> out(3, 7u);
    const size_t SIZE = size_t(SKY_COORDS_W) * SKY_COORDS_H;
    auto none = [&] { return out.size() == SIZE && std::all_of(out.begin(), out.end(), [](uint32_t c) { return c == 0; }); };
    fit_skies(nullptr, nullptr, out);
    CHECK(none());
    Skies skies;
    fit_skies(&skies, nullptr, out);
    CHECK(none());

    // Two skies, the lower one with a picture of its own, over a picture
    // behind as wide as the renderer's
    skies.w = BACK_W, skies.h = SCREEN_H;
    skies.at.assign(size_t(BACK_W) * SCREEN_H, 0u);
    skies.skies.resize(2);
    skies.skies[0].image = 77;
    skies.skies[1].upper = true;
    for (int b = 0; b < DrawnSky::BANDS; b++) {
        skies.skies[0].clear[b] = 0xFF102030u + uint32_t(b), skies.skies[0].lit[b] = 0x00C0D0E0u + uint32_t(b);
        skies.skies[1].clear[b] = 0xFF405060u + uint32_t(b), skies.skies[1].lit[b] = 0xFFF0E0D0u - uint32_t(b);
    }
    skies.fade[0][0] = -1, skies.fade[0][1] = 0, skies.fade[0][2] = 1;
    skies.fade[1][0] = 0.5f, skies.fade[1][1] = -0.25f, skies.fade[1][2] = 2;   // (beyond a fade: as far as one goes)
    auto at = [&](int x, int y) -> uint32_t& { return skies.at[size_t(y) * BACK_W + size_t(x)]; };
    at(0, 0) = Skies::point(511, 300, 0, 0);
    at(BACK_W - 1, SCREEN_H - 1) = Skies::point(256, 511, 1, 1);
    at(700, 100) = Skies::point(3, 4, 0, 1);
    at(701, 100) = Skies::point(3, 4, 5, 0);   // (a sky the frame has not: nothing there)
    CHECK(Skies::x_of(at(0, 0)) == 511 && Skies::y_of(at(0, 0)) == 300 && Skies::sky_of(at(0, 0)) == 0 && Skies::pair_of(at(0, 0)) == 0);
    CHECK(Skies::sky_of(at(BACK_W - 1, SCREEN_H - 1)) == 1 && Skies::pair_of(at(BACK_W - 1, SCREEN_H - 1)) == 1 && Skies::sky_of(0) == -1);
    int asked = 0;
    fit_skies(&skies, [&](int k) { asked |= 1 << k; return k == 0; }, out);
    CHECK(out.size() == SIZE && asked == 1);   // (asked of the sky that has a picture only)
    auto texel = [&](int x, int y) { return out[size_t(y) * SKY_COORDS_W + size_t(x)]; };
    // (BGRA: x's low bits in R, y's in G; in B the ninth bits, the sky << 2, the fade << 5, upper 64, drawn 128)
    CHECK(texel(0, 0) == (0xFF000000u | 0xFFu << 16 | (300u & 0xFF) << 8 | 0x80u | 1u << 1 | 1u));
    CHECK(texel(BACK_W - 1, SCREEN_H - 1) == (0xFF000000u | 0u << 16 | 0xFFu << 8 | 0x80u | 0x40u | 1u << 5 | 1u << 2 | 1u << 1 | 1u));
    CHECK(texel(700, 100) == (0xFF000000u | 3u << 16 | 4u << 8 | 0x80u | 1u << 5));
    CHECK(texel(701, 100) == 0 && texel(1, 0) == 0 && texel(699, 100) == 0);
    size_t shown = 0;
    for (int y = 0; y < SCREEN_H; y++)
        for (int x = 0; x < SKY_COORDS_W; x++) shown += texel(x, y) != 0;
    CHECK(shown == 3);
    // The row after: the fades, then the colours, 64 texels a sky from the eighth
    CHECK(texel(0, SCREEN_H) == 0xFF0080FFu && texel(1, SCREEN_H) == (0xFF000000u | 192u << 16 | 96u << 8 | 255u));
    CHECK(texel(2, SCREEN_H) == 0 && texel(7, SCREEN_H) == 0);
    for (int b = 0; b < DrawnSky::BANDS; b++) {
        CHECK(texel(8 + b * 2, SCREEN_H) == 0xFF102030u + uint32_t(b));           // (A: its picture is on the card)
        CHECK(texel(8 + b * 2 + 1, SCREEN_H) == 0xFFC0D0E0u + uint32_t(b));
        CHECK(texel(8 + 64 + b * 2, SCREEN_H) == 0x00405060u + uint32_t(b));      // (no picture)
        CHECK(texel(8 + 64 + b * 2 + 1, SCREEN_H) == 0xFFF0E0D0u - uint32_t(b));
    }
    CHECK(texel(8 + 128, SCREEN_H) == 0);
    for (int x = 0; x < SKY_COORDS_W; x++) CHECK(texel(x, SCREEN_H + 1) == 0);   // (the renderer's own row)
    // Its picture not on the card yet: said so
    fit_skies(&skies, [](int) { return false; }, out);
    CHECK(texel(8, SCREEN_H) == 0x00102030u);
    fit_skies(&skies, nullptr, out);
    CHECK(texel(8, SCREEN_H) == 0x00102030u && texel(700, 100) != 0);
    // A sky that is a pack's picture (not drawn anew): its points without
    // the 128, no colours, and only once the card has the picture
    {
        Skies pack = skies;
        pack.skies[0].picture = true;
        fit_skies(&pack, [](int k) { return k == 0; }, out);
        CHECK(texel(0, 0) == (0xFF000000u | 0xFFu << 16 | (300u & 0xFF) << 8 | 1u << 1 | 1u));
        CHECK(texel(700, 100) == (0xFF000000u | 3u << 16 | 4u << 8 | 1u << 5));
        CHECK(texel(BACK_W - 1, SCREEN_H - 1) != 0 && (texel(BACK_W - 1, SCREEN_H - 1) & 0x80u));   // (the other is drawn anew still)
        CHECK(texel(8, SCREEN_H) == 0 && texel(9, SCREEN_H) == 0 && texel(8 + 64, SCREEN_H) == 0x00405060u);
        fit_skies(&pack, [](int) { return false; }, out);
        CHECK(texel(0, 0) == 0 && texel(700, 100) == 0 && texel(BACK_W - 1, SCREEN_H - 1) != 0);
        fit_skies(&pack, nullptr, out);
        CHECK(texel(0, 0) == 0 && texel(BACK_W - 1, SCREEN_H - 1) != 0);
        pack.skies[0].image = 0;   // (a picture the frame has not)
        fit_skies(&pack, [](int) { return true; }, out);
        CHECK(texel(0, 0) == 0);
    }

    // Over a narrower picture behind (200 more than the screen on each
    // side): the screen in the middle, and past its sides it goes on 512
    // pixels away, as the picture does
    Skies narrow = skies;
    const int margin = 200;
    narrow.w = SCREEN_W + 2 * margin;
    narrow.at.assign(size_t(narrow.w) * SCREEN_H, 0u);
    narrow.at[0] = Skies::point(1, 2, 0, 0);
    narrow.at[size_t(5) * narrow.w + margin + 10] = Skies::point(9, 8, 1, 0);
    narrow.at[size_t(6) * narrow.w + narrow.w - 1] = Skies::point(7, 6, 0, 0);
    fit_skies(&narrow, nullptr, out);
    CHECK(texel(BACK_MARGIN - margin, 0) == (0xFF000000u | 1u << 16 | 2u << 8 | 0x80u));
    CHECK(texel(BACK_MARGIN + 10, 5) == (0xFF000000u | 9u << 16 | 8u << 8 | 0x80u | 0x40u | 1u << 2));
    CHECK(texel(BACK_MARGIN + SCREEN_W + margin - 1, 6) == (0xFF000000u | 7u << 16 | 6u << 8 | 0x80u));
    CHECK(texel(BACK_MARGIN - margin - 1, 0) == 0 && texel(BACK_MARGIN + SCREEN_W + margin, 6) == 0);
    narrow.at[511] = Skies::point(11, 12, 0, 1);
    narrow.at[size_t(6) * narrow.w + narrow.w - 512] = Skies::point(13, 14, 0, 0);
    fit_skies(&narrow, nullptr, out);
    CHECK(texel(BACK_MARGIN - margin - 1, 0) == (0xFF000000u | 11u << 16 | 12u << 8 | 0x80u | 1u << 5));
    CHECK(texel(BACK_MARGIN - margin + 511, 0) == texel(BACK_MARGIN - margin - 1, 0));   // (where it is, too)
    CHECK(texel(BACK_MARGIN + SCREEN_W + margin, 6) == (0xFF000000u | 13u << 16 | 14u << 8 | 0x80u));
    CHECK(texel(0, 0) == 0 && texel(BACK_W - 1, 6) == 0);

    // What it cannot show: more skies than slots, another height, points missing
    Skies many = skies;
    many.skies.resize(SKY_SLOTS + 1);
    fit_skies(&many, nullptr, out);
    CHECK(none());
    many.skies.resize(SKY_SLOTS);
    at(5, 5) = Skies::point(1, 1, SKY_SLOTS - 1, 0);
    many.at = skies.at;
    fit_skies(&many, nullptr, out);
    CHECK(texel(5, 5) == (0xFF000000u | 1u << 16 | 1u << 8 | 0x80u | uint32_t(SKY_SLOTS - 1) << 2));
    Skies tall = skies;
    tall.h = SCREEN_H + 1;
    tall.at.resize(size_t(BACK_W) * (SCREEN_H + 1));
    fit_skies(&tall, nullptr, out);
    CHECK(none());
    Skies cut = skies;
    cut.at.resize(cut.at.size() - 1);
    fit_skies(&cut, nullptr, out);
    CHECK(none());
    CHECK(SKY_FIRST_SLOT + SKY_SLOTS == PICTURE_SLOTS && SKY_FIRST_SLOT > PLACED_SLOTS && Skies::MOST == int(SKY_SLOTS));
}

// A frame's bands of the screen as the shader's three bands of rows and their splits, and the views that go out with them
static void test_bands() {
    Frame f = test_frame();
    int s[3] = {7, 7, 7}, r[3] = {7, 7, 7};
    auto none = [&] { return s[0] == 0 && s[1] == 0 && s[2] == 0 && r[0] == 0 && r[1] == 0 && r[2] == SCREEN_H; };
    auto rows = [&](int top_right, int top_left, int bottom) { return r[0] == top_right && r[1] == top_left && r[2] == bottom; };
    CHECK(!bands_to_splits(f, s, r) && none());
    R3DScene scene;
    frame_to_scene(f, scene);
    CHECK(scene.viewports[0].side == 0 && scene.viewports[1].side == 0);

    // A race's HUD: both ends on top, the left one further down, the bottom in two halves
    f.bands = {{0, 128, 150, 300}, {128, 200, 150, 496}, {264, 384, 240, 240}};
    CHECK(bands_to_splits(f, s, r) && s[0] == 150 && s[1] == 300 && s[2] == 240 && rows(128, 200, 264));
    frame_to_scene(f, scene);
    CHECK(scene.viewports[0].side == 0 && scene.viewports[1].side == -1);   // (the gauge: 16, 300, 96 x 64)
    f.views[1].x = 380;
    frame_to_scene(f, scene);
    CHECK(scene.viewports[1].side == 1);
    f.views[1].x = 200;
    frame_to_scene(f, scene);
    CHECK(scene.viewports[1].side == 0);
    f.views[1].x = 16;
    // (in any order; a band with nothing to part is none)
    f.bands = {{264, 384, 240, 240}, {128, 200, 150, 496}, {0, 128, 150, 496}};
    CHECK(bands_to_splits(f, s, r) && s[0] == 150 && s[1] == 0 && s[2] == 240 && rows(128, 200, 264));
    f.bands = {{264, 384, 240, 240}};
    CHECK(bands_to_splits(f, s, r) && s[0] == 0 && s[1] == 0 && s[2] == 240 && rows(0, 0, 264));
    f.bands = {{0, 128, 0, 300}};
    CHECK(bands_to_splits(f, s, r) && s[0] == 0 && s[1] == 300 && s[2] == 0 && rows(128, 128, 384));
    f.bands = {{0, 128, 0, 496}};
    CHECK(!bands_to_splits(f, s, r) && none());
    f.bands = {{0, 128, 0, 496}, {128, 200, 0, 496}, {264, 384, 240, 240}};
    CHECK(bands_to_splits(f, s, r) && s[0] == 0 && s[1] == 0 && s[2] == 240 && rows(0, 0, 264));

    // Other rows: scores across the top, each half to its side, and nothing
    // else (The Lost World); a left end that stops where the right one does;
    // one down to the bottom; a bottom band right under the top one
    f.bands = {{0, 32, 248, 248}};
    CHECK(bands_to_splits(f, s, r) && s[0] == 248 && s[1] == 248 && s[2] == 0 && rows(32, 32, 384));
    frame_to_scene(f, scene);
    CHECK(scene.viewports[1].side == 0);   // (the gauge is not in those rows)
    f.views[1].y = 0, f.views[1].h = 30;
    frame_to_scene(f, scene);
    CHECK(scene.viewports[1].side == -1);
    f.views[1].y = 300, f.views[1].h = 64;
    f.bands = {{0, 128, 150, 300}};
    CHECK(bands_to_splits(f, s, r) && s[0] == 150 && s[1] == 300 && s[2] == 0 && rows(128, 128, 384));
    f.bands = {{0, 100, 150, 300}, {100, 384, 150, 496}};
    CHECK(bands_to_splits(f, s, r) && s[0] == 150 && s[1] == 300 && s[2] == 0 && rows(100, 384, 384));
    f.bands = {{0, 64, 150, 300}, {64, 384, 200, 200}};
    CHECK(bands_to_splits(f, s, r) && s[0] == 150 && s[1] == 300 && s[2] == 200 && rows(64, 64, 64));
    f.bands = {{0, 384, 100, 400}};
    CHECK(bands_to_splits(f, s, r) && s[0] == 100 && s[1] == 400 && s[2] == 0 && rows(384, 384, 384));

    // What the three bands cannot be: the bands as they are instead, where
    // they are in the screen with their ends in order (R3DScene::hud_bands);
    // nothing goes out otherwise, the views neither
    const std::vector<Band> not_these[] = {
        {{0, 128, 150, 300}, {128, 200, 160, 496}},              // the left end parts elsewhere below the top band
        {{128, 200, 150, 496}},                                  // ... or is only below
        {{0, 128, 150, 300}, {128, 200, 150, 400}},              // a right end below the top band
        {{0, 100, 150, 300}, {128, 200, 150, 496}},              // rows between the top band and the one under it
        {{264, 384, 200, 300}},                                  // a bottom band with a middle
        {{200, 264, 100, 400}},                                  // a band the shader has none for
        {{0, 128, 300, 150}, {128, 200, 300, 496}},              // ends that cross
        {{0, 33, 248, 248}},                                     // a row the shader cannot be told (they go two by two)
        {{0, 32.5f, 248, 248}},
        {{0, 32, 248, 248}, {33, 384, 240, 240}},
        {{0, 32, 248, 248}, {0, 64, 100, 400}},                  // two top bands
        {{0, 64, 100, 400}, {0, 32, 248, 248}},
        {{0, 0, 100, 400}},                                      // a band of no rows
        {{0, 128, 150, 300}, {128, 200, 150, 496}, {128, 300, 150, 496}},   // two under the top one
        {{200, 264, 240, 240}},                                  // two halves that are not at the bottom
        {{0, 128, 150, 300}, {128, 200, 150, 496}, {200, 300, 150, 496}},   // a fourth kind of band
        {{264, 384, 240, 240}, {300, 384, 200, 200}},            // two bottom ones
        {{0, 400, 100, 400}},                                    // rows the screen has not
        {{64, 32, 100, 400}},
        {{0, 32, -1, 400}},
        {{0, 32, 100, 497}},
    };
    for (const auto& bands : not_these) {
        f.bands = bands;
        s[0] = s[1] = s[2] = r[0] = r[1] = r[2] = 7;
        CHECK(!bands_to_splits(f, s, r) && none());
        frame_to_scene(f, scene);
        std::vector<R3DScene::HudBand> as_they_are;
        const bool kept = hud_bands(f, as_they_are);
        CHECK(scene.hud_bands.size() == as_they_are.size() && (kept ? as_they_are.size() == bands.size() : as_they_are.empty()));
        CHECK(scene.viewports[1].side == (kept ? f.side_of(f.views[1]) : 0));
    }
    // (ends that cross, rows the screen has not: none)
    f.bands = {{0, 128, 300, 150}, {128, 200, 300, 496}};
    CHECK(!hud_bands(f, scene.hud_bands) && scene.hud_bands.empty());
    f.bands = {{0, 400, 100, 400}};
    CHECK(!hud_bands(f, scene.hud_bands) && scene.hud_bands.empty());
    // A HUD whose right end goes lower (a dialogue box at the bottom left, a
    // shield gauge under it at the right): the bands as they are, the three
    // never, even for bands they could be
    f.bands = {{0, 52, 311, 311}, {52, 278, 48, 496}, {278, 321, 48, 48}, {321, 384, 380, 380}};
    f.band_right_down = {0, 0, 24, 24};
    f.views[1].x = 16, f.views[1].y = 320, f.views[1].w = 48, f.views[1].h = 32;
    CHECK(!bands_to_splits(f, s, r) && none());
    frame_to_scene(f, scene);
    CHECK(scene.hud_bands.size() == 4 && scene.hud_bands[2].down == 24 && scene.hud_bands[0].down == 0 && scene.hud_bands[3].left == 380);
    CHECK(scene.viewports[1].side == -1);   // (the emblem beside the dialogue box goes with it)
    f.bands = {{264, 384, 240, 240}};
    f.band_right_down = {24};
    CHECK(!bands_to_splits(f, s, r) && none());
    f.band_right_down = {0};
    CHECK(bands_to_splits(f, s, r));
    frame_to_scene(f, scene);
    CHECK(scene.hud_bands.empty());
    f.band_right_down.clear();
    f.views[1].x = 16, f.views[1].y = 300, f.views[1].w = 96, f.views[1].h = 64;
    // (a screen that is not the renderer's)
    f.bands = {{264, 384, 240, 240}};
    f.screen_w = 640;
    CHECK(!bands_to_splits(f, s, r) && none());
}

// A frame's letters and placed pictures as the cells the shader reads, and
// the slots the graphics card keeps the pictures in
static void test_sharp() {
    const size_t SIZE = size_t(TEXT_ROW_TEXELS) * TEXT_ROWS;
    auto same = [](uint32_t image) { return image; };
    Frame f;
    f.screen_w = SCREEN_W, f.screen_h = SCREEN_H;
    std::vector<uint32_t> cells(3, 7u);
    sharp_to_cells(f, same, cells);
    CHECK(cells == std::vector<uint32_t>(SIZE, 0u));
    auto cell = [&](int cx, int cy) { return &cells[(size_t(cy) * TEXT_CELLS_X + size_t(cx)) * TEXT_CELL_TEXELS]; };
    const uint32_t* list = nullptr;
    auto make = [&](const std::function<uint32_t(uint32_t)>& slot_of) {
        sharp_to_cells(f, slot_of, cells);
        list = &cells[size_t(TEXT_CELLS_Y) * TEXT_ROW_TEXELS];
    };

    // A letter: its cell's four texels
    Letter l;
    l.x = 80, l.y = 40, l.glyph = 0x1A5, l.top = 0xFF112233u, l.bottom = 0xFF445566u, l.edge = 0x00000000u;
    f.letters = {l};
    make(same);
    CHECK(cells.size() == SIZE && cell(10, 5)[0] == (0xFF000000u | 0xA5u << 16 | 0x01u << 8) && cell(10, 5)[1] == l.top && cell(10, 5)[2] == l.bottom &&
          cell(10, 5)[3] == 0);
    size_t set = 0;
    for (uint32_t c : cells) set += c != 0;
    CHECK(set == 3 && list[0] == 0);
    // (the last cell of the screen; one that is off the grid or off the screen is left out, a second one in a cell too)
    Letter last = l, off = l, out = l, twice = l;
    last.x = 488, last.y = 376;
    Letter low = l;
    off.x = 163;                // (in cells no other letter is in)
    low.x = 240, low.y = 45;
    out.x = 496;
    twice.glyph = 9;
    f.letters = {l, last, off, low, out, twice};
    make(same);
    CHECK(cell(61, 47)[0] == cell(10, 5)[0] && cell(10, 5)[0] == (0xFF000000u | 0xA5u << 16 | 0x01u << 8));
    set = 0;
    for (size_t i = 0; i < SIZE; i += TEXT_CELL_TEXELS) set += cells[i] != 0;
    CHECK(set == 2 && cell(20, 5)[0] == 0 && cell(30, 5)[0] == 0);

    // Placed pictures: listed in the row after the cells, in their order
    Placed dial, lit, sky;
    dial.x = 16, dial.y = 272, dial.w = dial.h = 96, dial.image = 40;
    lit = dial, lit.image = 41;
    lit.only.assign(144, 0);
    lit.only[0] = lit.only[13] = lit.only[143] = 1;
    sky.w = 496, sky.h = 384, sky.image = 42, sky.behind = true;
    f.letters = {l};
    f.letters[0].x = 24, f.letters[0].y = 280;   // (in the second cell of the dial's second row: only[13])
    f.placed = {dial, lit, sky};
    auto slots = [](uint32_t image) { return image == 40 ? 3u : image == 41 ? 200u : image == 42 ? 1u : 0u; };
    make(slots);
    CHECK(list[0] == 3u << 16);
    CHECK(list[1] == (46u << 24 | 2u << 16 | 34u << 8 | 14u) && list[2] == 3u << 16);
    CHECK(list[3] == list[1] && list[4] == (200u << 16 | 1u));
    CHECK(list[5] == (48u << 24 | 0u << 16 | 0u << 8 | 62u) && list[6] == (1u << 16 | 1u << 8));
    // (the lit state's cells name its slot, but a letter's cell is the letter's)
    CHECK(cell(2, 34)[0] == 0 && cell(2, 34)[1] == (0xFF000000u | 200u << 16) && cell(13, 45)[1] == (0xFF000000u | 200u << 16));
    CHECK(cell(3, 35)[0] >> 24 == 0xFF && cell(3, 35)[1] == l.top && cell(3, 34)[1] == 0);
    // A bar graph's cell caught between its states: its 2x2-pixel blocks in G
    // and B; one drawn by a segment map: the map's slot and the last lit segment
    lit.blocks.assign(144, 0);
    lit.blocks[0] = 0x00F0;
    lit.numbered.assign(144, 0);
    lit.numbered[143] = 1;
    lit.segments = 43, lit.lit_to = 5;
    f.placed = {dial, lit, sky};
    make([&](uint32_t image) { return image == 43 ? 7u : slots(image); });
    CHECK(cell(2, 34)[1] == (0xFF000000u | 200u << 16 | 0x00F0u) && cell(2, 34)[2] == 0);
    CHECK(cell(13, 45)[1] == (0xFF000000u | 200u << 16) && cell(13, 45)[2] == (0xFF000000u | 7u << 16 | 5u));
    // (a segment map the card has not: the cell is drawn whole)
    make(slots);
    CHECK(cell(13, 45)[1] == (0xFF000000u | 200u << 16) && cell(13, 45)[2] == 0);
    // What is left out: a picture the card has not (slot 0), one in a slot
    // the list cannot name, one off the grid or off the screen, an empty
    // one, a lit state behind the views or with other than a cell each
    Placed none = dial, far = dial, off_grid = dial, off_screen = dial, empty = dial, behind_lit = lit, short_lit = lit;
    none.image = 77, far.image = 78;
    off_grid.x = 20;
    off_screen.x = 440;
    empty.w = 0;
    behind_lit.behind = true;
    short_lit.only.resize(100);
    f.letters.clear();
    f.placed = {none, far, off_grid, off_screen, empty, behind_lit, short_lit, sky};
    make([](uint32_t image) { return image == 77 ? 0u : image == 78 ? 256u : 5u; });
    CHECK(list[0] == 1u << 16 && list[2] == (5u << 16 | 1u << 8));
    for (size_t i = 0; i < size_t(TEXT_CELLS_Y) * TEXT_ROW_TEXELS; i++) CHECK(cells[i] == 0);
    // More than the row has room for: the first 123
    f.placed.assign(200, dial);
    make(same);
    CHECK(list[0] == 123u << 16 && list[1 + 2 * 122] == list[1] && list[2 + 2 * 122] == 40u << 16);
    // A screen that is not the renderer's: nothing
    f.screen_w = 640;
    make(same);
    CHECK(cells == std::vector<uint32_t>(SIZE, 0u));

    // The slots: a picture keeps its slot while it is placed, a new one
    // takes a free slot, then the slot of the one unplaced the longest
    ScreenSlots three(3);
    std::vector<std::pair<uint32_t, uint32_t>> fresh;
    three.place({10, 11, 10, 0}, fresh);
    CHECK(fresh.size() == 2 && fresh[0] == std::make_pair(10u, 1u) && fresh[1] == std::make_pair(11u, 2u));
    CHECK(three.slot_of(10) == 1 && three.slot_of(11) == 2 && three.slot_of(12) == 0 && three.slot_of(0) == 0);
    three.place({11}, fresh);
    CHECK(fresh.empty());
    three.place({12, 11}, fresh);
    CHECK(fresh.size() == 1 && fresh[0] == std::make_pair(12u, 3u));
    three.place({13, 11}, fresh);   // (10 was placed longest ago: its slot)
    CHECK(fresh.size() == 1 && fresh[0] == std::make_pair(13u, 1u) && three.slot_of(10) == 0 && three.slot_of(12) == 3);
    three.place({10, 11, 13}, fresh);   // (12's)
    CHECK(fresh.size() == 1 && fresh[0] == std::make_pair(10u, 3u) && three.slot_of(12) == 0);
    // A frame with more pictures than slots: none of its own is put out for another
    three.place({20, 10, 21, 22, 23}, fresh);
    CHECK(fresh.size() == 2 && three.slot_of(10) == 3 && three.slot_of(20) && three.slot_of(21) && !three.slot_of(22) && !three.slot_of(23));
    // A picture that is another from now on is sent again
    three.forget(10);
    CHECK(three.slot_of(10) == 0);
    three.place({10}, fresh);
    CHECK(fresh.size() == 1 && fresh[0] == std::make_pair(10u, 3u));
    three.forget(99);   // (not in a slot)
    // (a slot whose picture was forgotten is free: taken before any other's)
    three.place({10, 20, 21}, fresh);
    three.forget(20);
    const uint32_t freed = three.slot_of(20) ? 0 : 1;
    three.place({10, 21}, fresh);
    three.place({30}, fresh);
    CHECK(freed && fresh.size() == 1 && three.slot_of(10) && three.slot_of(21) && three.slot_of(30));
    ScreenSlots all;
    std::vector<uint32_t> many;
    for (uint32_t i = 1; i <= 60; i++) many.push_back(i);
    all.place(many, fresh);
    CHECK(fresh.size() == PLACED_SLOTS && all.slot_of(PLACED_SLOTS) == PLACED_SLOTS && all.slot_of(PLACED_SLOTS + 1) == 0);
}

// The renderer's switches (render/switches.h): each once, named NICO_ and
// after no game; the new name wins over the old, the old is still read
// Two players' torches taking turns with the one spotlight (lamp_turns.h):
// one player's lamp on even frames, the other's on odd ones
static void test_lamp_turns() {
    const float r[2] = {0.16f, 0.15f}, mid[2] = {0, 0}, aim[2] = {-0.37f, 0.02f}, away[2] = {-6.7f, 0.03f}, beside[2] = {-0.36f, 0.02f};
    LampTurns::Lamp out[2];
    auto at = [](const LampTurns::Lamp& l, const float c[2]) { return std::fabs(l.centre[0] - c[0]) < 1e-6f && std::fabs(l.centre[1] - c[1]) < 1e-6f; };
    {
        // Two players: both lamps in every picture, this frame's first
        LampTurns t;
        CHECK(t.lamps(out) == 0);
        const float other[2] = {0.30f, -0.10f};
        t.feed(100, true, aim, r);
        CHECK(t.lamps(out) == 1 && at(out[0], aim));
        t.feed(101, true, other, r);
        CHECK(t.lamps(out) == 2 && at(out[0], other) && at(out[1], aim));
        t.feed(101, true, aim, r);   // (the same frame again changes nothing)
        CHECK(t.lamps(out) == 2 && at(out[0], other));
        t.feed(102, true, beside, r);
        CHECK(t.lamps(out) == 2 && at(out[0], beside) && at(out[1], other));
        // A frame the game skipped: the other lamp still counts, then no longer
        t.feed(104, true, aim, r);
        CHECK(t.lamps(out) == 2 && at(out[1], other));
        t.feed(106, true, aim, r);
        CHECK(t.lamps(out) == 1 && at(out[0], aim));
        // The two lamps together: drawn once
        t.feed(107, true, beside, r);
        CHECK(t.lamps(out) == 1 && at(out[0], beside));
        // Lamps off (daylight): none of them
        t.feed(108, false, aim, r);
        t.feed(109, false, aim, r);
        CHECK(t.lamps(out) == 0);
        // Back to an earlier frame (the fight again): nothing left of the later ones
        t.feed(50, true, aim, r);
        CHECK(t.lamps(out) == 1 && at(out[0], aim));
    }
    {
        // One player: the other's lamp left at the exact middle is no one's,
        // whichever frame is the latest
        LampTurns t;
        for (uint64_t f = 200; f < 210; f++) {
            t.feed(f, true, f & 1 ? mid : aim, r);
            CHECK(t.lamps(out) == 1 && at(out[0], aim));
        }
        // ... also with the player's lamp out of sight
        t.feed(210, true, away, r);
        CHECK(t.lamps(out) == 1 && at(out[0], away));
        t.feed(211, true, mid, r);
        CHECK(t.lamps(out) == 1 && at(out[0], away));
        // ... but a player aiming at the middle keeps the light there
        t.feed(212, true, mid, r);
        CHECK(t.lamps(out) == 1 && at(out[0], mid));
        // ... and so does the middle's lamp alone
        LampTurns alone;
        alone.feed(300, true, mid, r);
        CHECK(alone.lamps(out) == 1 && at(out[0], mid));
    }
}

static void set_env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value ? value : "");
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

static void test_switches() {
    std::set<std::string> names, olds;
    for (const Switch& s : switches()) {
        CHECK(names.insert(s.name).second);
        CHECK(strncmp(s.name, "NICO_", 5) == 0);
        CHECK(!strstr(s.name, "SR2") && !strstr(s.name, "SWT") && !strstr(s.name, "LW_"));
        CHECK(s.about && *s.about);
        std::string was = s.was;
        for (size_t at = 0; !was.empty();) {
            const size_t comma = was.find(',', at);
            CHECK(olds.insert(was.substr(at, comma == std::string::npos ? std::string::npos : comma - at)).second);
            if (comma == std::string::npos) break;
            at = comma + 1;
        }
    }
    CHECK(names.count("NICO_GPU_TIME") && olds.count("SR2_GPUTIME") && olds.count("LW_GPUTIME"));
    set_env("NICO_RT_SEAL", nullptr);
    set_env("SR2_RT_SEAL", nullptr);
    CHECK(names.count("NICO_SHADOW_MAP_SIZE") == 1);
    CHECK(shadow_map_size(ShadowMapQuality::High) == 4096);
    CHECK(shadow_map_size(ShadowMapQuality::Performance) == 2048);
    CHECK(shadow_map_default(nullptr) == ShadowMapQuality::High);
    for (const char* value : {"", "4096", "0", "-1", "2048x", "20480", "1024", " 2048", "21474836480"})
        CHECK(shadow_map_default(value) == ShadowMapQuality::High);
    set_env("NICO_SHADOW_MAP_SIZE", "2048");
    CHECK(shadow_map_default(env("NICO_SHADOW_MAP_SIZE")) == ShadowMapQuality::Performance);
    set_env("NICO_SHADOW_MAP_SIZE", nullptr);
    CHECK(env("NICO_RT_SEAL") == nullptr);
    set_env("SR2_RT_SEAL", "0.5");
    CHECK(env("NICO_RT_SEAL") && strcmp(env("NICO_RT_SEAL"), "0.5") == 0);   // (the old name, still read)
    set_env("NICO_RT_SEAL", "2");
    CHECK(env("NICO_RT_SEAL") && strcmp(env("NICO_RT_SEAL"), "2") == 0);     // (the new one wins)
    set_env("LW_GPUTIME", "1");                                              // (the second old name of one)
    CHECK(env("NICO_GPU_TIME") != nullptr);
    set_env("NICO_RT_SEAL", nullptr);
    set_env("SR2_RT_SEAL", nullptr);
    set_env("LW_GPUTIME", nullptr);
}

// Which cards are offered ray tracing: those with RT hardware, the first ones too
static void test_rays_gate() {
    CHECK(!rays_too_weak(0x10DE, 0x1F07, false, "NVIDIA GeForce RTX 2070"));         // LW issue #269
    CHECK(!rays_too_weak(0x10DE, 0x1E84, false, "NVIDIA GeForce RTX 2070 SUPER"));
    CHECK(!rays_too_weak(0x10DE, 0x1E07, false, "NVIDIA GeForce RTX 2080 Ti"));
    CHECK(!rays_too_weak(0x10DE, 0x1E02, false, "NVIDIA TITAN RTX"));
    CHECK(!rays_too_weak(0x10DE, 0x1E30, false, "Quadro RTX 6000"));
    CHECK(!rays_too_weak(0x10DE, 0x2204, false, "NVIDIA GeForce RTX 3090"));
    CHECK(!rays_too_weak(0x10DE, 0x2684, false, "NVIDIA GeForce RTX 4090"));
    CHECK(!rays_too_weak(0x1002, 0x73BF, false, "AMD Radeon RX 6800 XT"));
    CHECK(!rays_too_weak(0x1002, 0x744C, false, "AMD Radeon RX 7900 XTX"));
    CHECK(!rays_too_weak(0x8086, 0x56A0, false, "Intel(R) Arc(TM) A770 Graphics"));
    CHECK(rays_too_weak(0x10DE, 0x1B80, false, "NVIDIA GeForce GTX 1080"));          // SR2 issue #142
    CHECK(rays_too_weak(0x10DE, 0x2184, false, "NVIDIA GeForce GTX 1660"));
    CHECK(rays_too_weak(0x10DE, 0x1F82, false, "NVIDIA GeForce GTX 1650"));
    CHECK(rays_too_weak(0x10DE, 0x1D81, false, "NVIDIA TITAN V"));
    CHECK(rays_too_weak(0x10DE, 0x20B0, false, "NVIDIA A100-SXM4-40GB"));
    CHECK(rays_too_weak(0x1002, 0x1681, true, "AMD Radeon 680M"));
    CHECK(rays_too_weak(0x1002, 0x163F, true, "AMD Custom GPU 0405"));                // Steam Deck
    CHECK(rays_too_weak(0x8086, 0x7D55, true, "Intel(R) Arc(TM) Graphics"));
}

// Every output must be ready exactly once before its shader modules go away.
// Only the caller may touch the window during a slow build.
static void test_pipeline_build() {
    const auto owner = std::this_thread::get_id();
    for (unsigned limit : {1u, 2u, 0u, 99u}) {
        std::atomic<int> visits[19]{};
        std::atomic<bool> wrong_thread{false};
        size_t last = 0;
        unsigned threads = build_pipelines(19, limit, [&](size_t i) {
            if (limit == 1 && std::this_thread::get_id() != owner) wrong_thread = true;
            ++visits[i];
        }, [&](size_t done) {
            CHECK(std::this_thread::get_id() == owner);
            CHECK(done >= last && done <= 19);
            last = done;
        });
        CHECK(threads >= 1 && threads <= 4 && (!limit || threads <= limit));
        CHECK(!wrong_thread);
        for (auto& n : visits) CHECK(n == 1);
    }
    size_t progress = 0;
    build_pipelines(2, 1, [](size_t i) {
        if (!i) std::this_thread::sleep_for(std::chrono::milliseconds(110));
    }, [&](size_t done) {
        if (!progress) progress = done;
    });
    CHECK(progress == 1);
}

// The shadows a game draws as a part of its models: a model that is nothing
// else, and the sheet at the foot of a car. Not a dark window, nor the black
// bed of a long stretch of ground
static void test_model_shadows() {
    struct V {
        float pos[3];
        bool black;
    };
    const float up[3] = {0, 0.6f, 0.8f};   // (a camera that looks down)
    auto found = [&](float along, std::vector<std::pair<float, bool>> sheets) {   // {height, black}
        std::vector<V> list;
        for (const auto& [h, black] : sheets)
            for (int c = 0; c < 3; c++) {
                const float x = c == 1 ? along : 0.0f, z = c == 2 ? along / 2 : 0.0f;
                list.push_back({{x, h * up[1] - z * up[2], h * up[2] + z * up[1]}, black});
            }
        std::string s(sheets.size(), '.');
        size_t marks = 0;
        model_shadows::find(list.data(), list.size(), up, [](const V& v) { return v.black; }, [&](size_t i) { s[i / 3] = 'S', marks++; });
        return marks % 3 ? std::string("half a polygon") : s;
    };
    CHECK(found(40, {}) == "");
    CHECK(found(40, {{0, true}, {0.4f, true}}) == "SS");
    CHECK(found(40, {{0.1f, true}, {0, false}, {12, false}, {6, true}}) == "S...");
    CHECK(found(1400, {{0.1f, true}, {0, false}, {12, false}, {6, true}}) == "....");
    CHECK(found(40, {{0, false}, {12, false}}) == "..");
}

static bool close_to(float a, float b) { return std::fabs(a - b) < 1e-3f; }

// What walks and drives set down on the ground (ground_snap.h)
static void test_ground_snap() {
    // (ten units to the metre; the world's axes are the view's, turned a quarter round its up)
    auto make = [](uint64_t number, float gap, float before, float along) {
        Frame f;
        f.number = number;
        f.materials.resize(3);
        f.materials[1].flags = Material::InWorld | Material::Actor;
        f.materials[2].flags = Material::InWorld | Material::Actor | Material::DrawnShadow;
        const float axes[9] = {0, 0, 1, 0, 1, 0, -1, 0, 0};
        View world;
        world.role = View::Role::World;
        View people = world;
        people.role = View::Role::WithWorld;
        memcpy(world.world_axes, axes, sizeof(axes)), memcpy(people.world_axes, axes, sizeof(axes));
        f.views = {world, people};
        auto model = [&](uint32_t view, uint32_t material, std::vector<std::array<float, 3>> at, float moved_up, float moved_on) {
            Model m;
            m.view = view;
            m.opaque = {uint32_t(f.vertices.size()), uint32_t(at.size())};
            for (const auto& p : at) {
                Vertex v{};
                memcpy(v.pos, p.data(), 12);
                v.moved[0] = moved_on, v.moved[1] = moved_up;
                v.material = material;
                f.vertices.push_back(v);
            }
            f.models.push_back(m);
        };
        model(0, 0, {{-500, -20, 0}, {500, -20, 0}, {0, -20, -500}}, 0, 0);
        const float x = along, y = -20 + gap;
        model(1, 1, {{x - 3, y, -100}, {x + 3, y, -100}, {x, y + 9, -103}}, gap - before, 1);         // legs
        model(1, 1, {{x - 3, y + 9, -100}, {x + 3, y + 9, -100}, {x, y + 18, -103}}, gap - before, 1);   // the rest
        model(1, 2, {{x - 3, -20, -100}, {x + 3, -20, -100}, {x, -20, -103}}, 0, 1);                    // its patch
        return f;
    };
    GroundSnap snap;
    Frame f = make(10, 3, 3, 0);
    std::array<uint8_t, 4> changed{};
    snap.apply(f, 10, changed);
    CHECK(!changed[0] && changed[1] && changed[2] && !changed[3]);
    CHECK(snap.things().size() == 1 && close_to(f.vertices[3].pos[1], -20) && close_to(f.vertices[6].pos[1], -11) && close_to(f.vertices[3].moved[1], 0));
    CHECK(close_to(f.vertices[9].pos[1], -20) && close_to(f.vertices[0].pos[1], -20));
    // It goes up from there in its leap: it stays, now and where it was
    f = make(11, 3.5f, 3, 1);
    snap.apply(f, 10);
    CHECK(close_to(f.vertices[3].pos[1], -20) && close_to(f.vertices[3].moved[1], 0));
    // The same frame again, made another way: the same
    f = make(11, 3.5f, 3, 1);
    snap.apply(f, 10);
    CHECK(close_to(f.vertices[3].pos[1], -20) && close_to(f.vertices[3].moved[1], 0));
    // A gap that comes at once is closed little by little (0.8 a frame)
    f = make(12, 0, 3.5f, 2);
    snap.apply(f, 10);
    CHECK(close_to(f.vertices[3].pos[1], -20 - 2.7f) && close_to(f.vertices[3].pos[1] - f.vertices[3].moved[1], -20));
    // One that flies, and a game that does not ask: as the game has them
    f = make(40, 13, 13, 0);
    snap.apply(f, 10);
    CHECK(close_to(f.vertices[3].pos[1], -7));
    f = make(41, 3, 3, 0);
    snap.apply(f, 0);
    CHECK(close_to(f.vertices[3].pos[1], -17));
    // A blade that turns under one that hovers: it is left alone, and once it stands it is set down again
    snap.apply(f = make(60, 3, 3, 0), 10);
    for (uint64_t n = 61; n < 65; n++) {
        const float gap = n % 2 ? 3.0f : 3.4f;
        f = make(n, gap, n == 61 ? 3 : n % 2 ? 3.4f : 3.0f, 0);
        for (int k = 3; k < 5; k++) f.vertices[k].pos[1] -= n % 2 ? 0 : 6;
        snap.apply(f, 10);
    }
    CHECK(snap.things().size() == 1 && snap.things()[0].flies);
    for (uint64_t n = 65; n < 90; n++) snap.apply(f = make(n, 2, n == 65 ? 3.4f : 2, 0), 10);
    CHECK(!snap.things()[0].flies && close_to(f.vertices[3].pos[1], -20) && close_to(f.vertices[3].moved[1], 0));
    // (no jerk between a step and flying)
    for (float gap = 0; gap < 14; gap += 0.1f) {
        const float a = gap - GroundSnap::drop(gap, 0, 10), b = gap + 0.1f - GroundSnap::drop(gap + 0.1f, 0, 10);
        CHECK(a >= -1e-4f && b >= a - 1e-4f && b - a < 0.2f);
    }
}

// What casts the sun's shadow, told once for each thing (steady_casters.h)
static void test_steady_casters() {
    struct Thing {
        uint32_t id;
        float x, low, tall, wide;
        bool moves = false;
    };
    // (ten units to the metre; the camera at `x`, 40 m over the street, its axes the view's turned a quarter round)
    auto make = [](uint64_t number, float ground, float x, const std::vector<Thing>& things) {
        Frame f;
        f.number = number;
        f.materials.resize(4);
        f.materials[1].flags = Material::InWorld | Material::Actor;
        f.materials[2].flags = Material::with(Material::Surface::Sand);
        f.materials[3].flags = Material::InWorld | Material::Actor | Material::CastsNoShadow;
        View world;
        world.role = View::Role::World;
        world.ground = ground;
        const float axes[9] = {0, 0, 1, 0, 1, 0, -1, 0, 0}, eye[3] = {x, 400, 0};
        memcpy(world.world_axes, axes, sizeof(axes)), memcpy(world.eye, eye, sizeof(eye));
        f.views = {world};
        for (const Thing& t : things) {
            Model m;
            m.id = t.id;
            m.opaque = {uint32_t(f.vertices.size()), 6};
            const float at[3] = {t.x - x, t.low - 400, 0};   // the world's
            for (int k = 0; k < 3; k++) m.origin[k] = axes[k] * at[0] + axes[3 + k] * at[1] + axes[6 + k] * at[2];
            for (int i = 0; i < 6; i++) {   // (one triangle at its foot, one at its top)
                const float p[3] = {at[0] + (i % 3 == 1 ? t.wide : 0), at[1] + (i < 3 ? 0 : t.tall), i % 3 == 2 ? t.wide : 0};
                Vertex v{};
                for (int k = 0; k < 3; k++) v.pos[k] = axes[k] * p[0] + axes[3 + k] * p[1] + axes[6 + k] * p[2];
                v.material = t.moves ? 1 : 0;
                f.vertices.push_back(v);
            }
            f.models.push_back(m);
        }
        return f;
    };
    // What the renderer does with each thing's two triangles then: '#' both cast, '.' none, '/' one of them
    auto cast = [](const Frame& f) {
        std::string s;
        for (const Model& m : f.models) {
            int n = 0;
            for (uint32_t t = 0; t < 2; t++) {
                const Vertex& v = f.vertices[m.opaque.first + t * 3];
                const Material& of = f.materials[v.material];
                const float over = v.pos[1] + f.views[0].eye[1] - f.views[0].ground;
                n += !of.is(Material::CastsNoShadow) && of.surface() != Material::Surface::Overhead &&
                     (over <= 350 || of.surface() == Material::Surface::UnclippedCaster);
            }
            s += ".#/"[n == 2 ? 1 : n ? 2 : 0];
        }
        return s;
    };
    const std::vector<Thing> city = {{1, 0, 0, 340, 400}, {2, 0, 340, 600, 400}, {3, 0, 940, 400, 400}, {4, 500, 900, 20, 10, true}};
    CasterRule rule;
    rule.metre = 10, rule.under = 42;
    SteadyCasters steady;
    // By the height alone the upper part of the tower comes and goes with the ground the camera is judged to be over
    CHECK(cast(make(1, 0, 0, city)) == "#/.." && cast(make(1, -20, 0, city)) == "/..." && cast(make(1, 640, 0, city)) == "##/#");
    uint64_t n = 1;
    auto next = [&](float ground, const std::vector<Thing>& things, float x = 0) { n++; return make(n, ground, x, things); };
    for (float ground : {0.f, -20.f, 190.f, 640.f, 0.f, -60.f, 0.f}) {
        Frame f = next(ground, city);
        steady.apply(f, rule);
        CHECK(cast(f) == "##.#");
    }
    CHECK(steady.size() == 4);
    // One that comes while the camera is over a roof is judged by the street of a moment ago
    std::vector<Thing> more = city;
    more.push_back({3, 2000, 600, 400, 400});
    Frame f = next(190, more);
    steady.apply(f, rule);
    CHECK(cast(f) == "##.#." && close_to(steady.ground(), -60));
    // What stands on the roof the player comes to casts its shadow on it, seen from afar too
    rule.roof = 5;
    more.push_back({5, 2000, 800, 100, 300}), more.push_back({6, 2100, 900, 60, 300}), more.push_back({7, 2100, 1500, 400, 300});
    steady.apply(f = next(0, more), rule);
    CHECK(cast(f) == "##.####.");
    // A game's own rule for a surface stays, and light casts nothing
    f = next(640, {{8, 0, 1200, 40, 400}, {9, 0, 1200, 40, 40}});
    for (int i = 0; i < 6; i++) f.vertices[i].material = 2, f.vertices[6 + i].material = 3;
    steady.apply(f, rule);
    CHECK(f.vertices[0].material == 2 && f.vertices[6].material == 3 && f.materials.size() == 4);
    // Another place: judged anew. What has not been there for long is forgotten
    steady.apply(f = next(640, {{3, 90000, 940, 400, 400}}, 90000), rule);
    CHECK(cast(f) == "#" && steady.size() > 1);
    for (int i = 0; i < 700; i++) steady.apply(f = next(640, {{3, 90000, 940, 400, 400}}, 90000), rule);
    CHECK(steady.size() == 1 && cast(f) == "#");
    // A game that does not ask: as it was
    steady.apply(f = next(0, city), {});
    CHECK(cast(f) == "#/.." && f.materials.size() == 4 && steady.size() == 0);
}

// The sunlight of a game that painted its world's (r3d_sun_gains)
static void test_painted_sun() {
    R3DViewport w;
    w.sun_intensity = 1, w.ambient = 0.85f, w.scroll_fog = 0.5f, w.fog_density = 0.0001f;
    float sun, ambient;
    CHECK(r3d_sun_gains(w, 0.4f, sun, ambient) == 0 && sun == 1 && ambient == 1);
    CHECK(close_to(r3d_sun_gains(w, 0.4f, sun, ambient, 0, 0, 10, true, 1), 0.28f) && sun > 1.1f && ambient < 0.9f);
    CHECK(r3d_sun_gains(w, 0.4f, sun, ambient, 0, 0, 10, true, 0) == 0);
    Extras on;
    on.sun = true;
    Look look;
    CHECK(!stands_sun(on, look));
    look.painted_shadow = 0.5f;
    CHECK(stands_sun(on, look));
}

int main() {
    test_sharp();
    test_model_shadows();
    test_ground_snap();
    test_steady_casters();
    test_painted_sun();
    test_empty();
    test_scene();
    test_play_scene();
    test_shadows();
    test_particles();
    test_extras();
    test_bands();
    test_skies();
    test_layers();
    test_textures();
    test_switches();
    test_pipeline_build();
    test_lamp_turns();
    test_rays_gate();
    if (g_failed) return 1;
    printf("render: a frame as the renderer's scene, a drawn shadow left out and a car's far side kept, a game's particles, the extras as settings, its bands of the screen, its drawn skies, its pictures as the 2D layers, its letters and placed pictures, its textures, its switches and the lamps taking turns and the cards offered ray tracing all as expected\n");
    return 0;
}
