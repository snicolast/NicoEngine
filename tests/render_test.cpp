// What the engine's renderer is given of a Nico Frame, without a window or a
// game: the scene made of its triangles, the 2D layers made of its pictures
// (render/frame_scene.h) and its textures read back (render/real3d_textures.h).
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

#include "frame_scene.h"
#include "nico_frame.h"
#include "real3d_textures.h"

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
    glass.texture = 0x0ABCDEF0;
    Material lamp;
    lamp.flags = Material::SelfLit | Material::OwnShade;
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

static void test_scene() {
    Frame f = test_frame();
    R3DScene s;
    s.backs.resize(4);   // (whatever it held)
    s.moving = 3;
    frame_to_scene(f, s);
    CHECK(s.frame == 77 && s.polygons == 5 && s.moving == 0 && s.backs.empty());
    CHECK(s.vertices.size() == 15 && s.viewports.size() == 2);
    if (s.vertices.size() != 15 || s.viewports.size() != 2) return;
    // Every vertex where it is in the frame, with its material's all
    for (size_t i = 0; i < 15; i++) {
        const Vertex& v = f.vertices[i];
        const R3DVertex& x = s.vertices[i];
        CHECK(memcmp(x.pos, v.pos, 12) == 0 && memcmp(x.prev, v.pos, 12) == 0 && memcmp(x.nrm, v.normal, 12) == 0);
        CHECK(memcmp(x.uv, v.uv, 8) == 0 && x.color == v.color && x.shade == v.shade);
    }
    const R3DVertex &rock = s.vertices[0], &glass = s.vertices[3], &lamp = s.vertices[9], &mark = s.vertices[12];
    CHECK(rock.flags == (R3D_TEXTURED | R3D_MIRROR_U | R3D_SPECULAR | R3D_SMOOTH_V | R3D_WORLD | R3D_ACTOR | 3u << R3D_SHININESS_SHIFT));
    CHECK(rock.tex == 0x12345678 && rock.replace == (9 | 4u << 16) && rock.fog == 0.5f && rock.spec == 0.25f);
    CHECK(glass.flags == (R3D_TEXTURED | R3D_TEX_ALPHA | R3D_ALPHA_TEST | R3D_MIRROR_V | R3D_SMOOTH_U | R3D_INVERT_RGB | R3D_TRANSLATOR |
                          R3D_CAR | R3D_NO_SHADOW));
    CHECK(glass.tex == 0x0ABCDEF0 && glass.replace == 0 && glass.fog == 0 && glass.spec == 0);
    CHECK(lamp.flags == (R3D_LUMINOUS | R3D_FIXED_SHADE));
    // A tool's mark: self-lit whatever shading it asks for, and still in the world
    CHECK(mark.flags == (R3D_LUMINOUS | R3D_WORLD));
    CHECK(s.vertices[6].flags == rock.flags);   // (the culled face: there, in no viewport's lists)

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
    CHECK(w.opaque_first == 0 && w.opaque_count == 3 && w.trans_first == 3 && w.trans_count == 3 && w.back_count == 0);
    CHECK(g.priority == 3 && g.x == 16 && g.y == 300 && g.w == 96 && g.h == 64 && g.opaque_first == 9 && g.opaque_count == 6);
    CHECK(g.trans_count == 0 && g.sun_intensity == 0 && g.fog_density == 0 && g.spot_radius[0] == 1 && g.proj[0] == 1 && g.proj[5] == -1);

    // Only the world's own view is the world: what moves with it, or is
    // behind it, is drawn as any other view
    for (View::Role role : {View::Role::WithWorld, View::Role::Backdrop}) {
        f.views[1].role = role;
        frame_to_scene(f, s);
        CHECK(s.viewports[0].world && !s.viewports[1].world);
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

// A frame's bands of the screen as the shader's three splits, and the views that go out with them
static void test_bands() {
    Frame f = test_frame();
    int s[3] = {7, 7, 7};
    CHECK(!bands_to_splits(f, s) && s[0] == 0 && s[1] == 0 && s[2] == 0);
    R3DScene scene;
    frame_to_scene(f, scene);
    CHECK(scene.viewports[0].side == 0 && scene.viewports[1].side == 0);

    // A race's HUD: both ends on top, the left one further down, the bottom in two halves
    f.bands = {{0, 128, 150, 300}, {128, 200, 150, 496}, {264, 384, 240, 240}};
    CHECK(bands_to_splits(f, s) && s[0] == 150 && s[1] == 300 && s[2] == 240);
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
    CHECK(bands_to_splits(f, s) && s[0] == 150 && s[1] == 0 && s[2] == 240);
    f.bands = {{264, 384, 240, 240}};
    CHECK(bands_to_splits(f, s) && s[0] == 0 && s[1] == 0 && s[2] == 240);
    f.bands = {{0, 128, 0, 300}};
    CHECK(bands_to_splits(f, s) && s[0] == 0 && s[1] == 300 && s[2] == 0);
    f.bands = {{0, 128, 0, 496}};
    CHECK(!bands_to_splits(f, s));

    // What the shader cannot do: nothing goes out, the views neither
    const std::vector<Band> not_these[] = {
        {{0, 128, 150, 300}},                                    // the left end stops at row 128
        {{0, 128, 150, 300}, {128, 200, 160, 496}},              // ... or parts elsewhere below it
        {{128, 200, 150, 496}},                                  // ... or is only below
        {{0, 128, 150, 300}, {128, 200, 150, 400}},              // a right end below the top band
        {{0, 100, 150, 300}, {128, 200, 150, 496}},              // other rows
        {{264, 384, 200, 300}},                                  // a bottom band with a middle
        {{200, 264, 100, 400}},                                  // a band the shader has none for
        {{0, 128, 300, 150}, {128, 200, 300, 496}},              // ends that cross
    };
    for (const auto& bands : not_these) {
        f.bands = bands;
        CHECK(!bands_to_splits(f, s) && s[0] == 0 && s[1] == 0 && s[2] == 0);
        frame_to_scene(f, scene);
        CHECK(scene.viewports[1].side == 0);
    }
    // (a screen that is not the renderer's)
    f.bands = {{264, 384, 240, 240}};
    f.screen_w = 640;
    CHECK(!bands_to_splits(f, s));
}

int main() {
    test_empty();
    test_scene();
    test_bands();
    test_layers();
    test_textures();
    if (g_failed) return 1;
    printf("render: a frame as the renderer's scene, its bands of the screen, its pictures as the 2D layers and its textures all as expected\n");
    return 0;
}
