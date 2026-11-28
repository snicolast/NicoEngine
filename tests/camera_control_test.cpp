// The viewer's free camera (viewer/camera_control.h) by itself: a made-up
// frame, a host that only writes down what it is told, the mouse and the keys
// as numbers. No window, no game
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "camera_control.h"

using namespace nico;
using Drag = viewer::CameraControl::Drag;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

static bool close_to(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

struct FakeHost : viewer::CameraControl::Host {
    Frame frame;
    Layout lay;
    float world_up[3] = {0, 1, 0};
    Options opt;
    Bounds selected;
    bool has_target = false;
    std::vector<std::string> said;

    const Frame& seen() const override { return frame; }
    Layout layout() const override { return lay; }
    const float* up() const override { return world_up; }
    Options options() const override { return opt; }
    const Bounds* target() const override { return has_target ? &selected : nullptr; }
    void say(const std::string& what) override { said.push_back(what); }
};

// The world seen through a lens `tall` (the tangent of half the angle from
// top to bottom), with a wall facing the camera `wall` ahead (none: 0)
static Frame world(float tall, float wall) {
    Frame f;
    f.screen_w = 496, f.screen_h = 384;
    f.materials = {{}};
    View v;
    v.role = View::Role::World;
    v.w = 496, v.h = 384;
    v.lens[1] = -1 / tall;
    v.lens[0] = -v.lens[1] * 384.0f / 496.0f;
    if (wall > 0) {
        const float corners[3][3] = {{-500, -500, -wall}, {500, -500, -wall}, {0, 500, -wall}};
        for (const auto& c : corners) {
            Vertex x;
            for (int i = 0; i < 3; i++) x.pos[i] = c[i];
            f.vertices.push_back(x);
        }
        Model m;
        m.view = 0, m.id = 1;
        m.opaque = {0, 3};
        f.models.push_back(m);
        v.opaque = {0, 3};
    }
    f.views = {v};
    return f;
}

static viewer::CameraControl::Mouse at(int x, int y, int button = -1, bool alt = false) {
    viewer::CameraControl::Mouse m;
    if (button >= 0) m.down[button] = true;
    m.alt = alt;
    m.over_picture = true;
    m.x = x, m.y = y;
    return m;
}

static void test_fly_and_wheel() {
    FakeHost host;
    host.frame = world(0.77f, 0);
    viewer::CameraControl cam(host);
    CHECK(!cam.free() && cam.speed() == 10.0f && cam.drag() == Drag::None && !cam.flying());

    // W for half a second: five metres ahead, along -z
    CHECK(!cam.fly(0, 0, 0, 1, 0.5f));
    CHECK(cam.fly(0, 0, 1, 1, 0.5f) && cam.free());
    CHECK(close_to(cam.camera().pos[2], -5) && close_to(cam.camera().pos[0], 0));
    CHECK(cam.fly(1, 1, 0, 4, 0.25f) && close_to(cam.camera().pos[0], 10) && close_to(cam.camera().pos[1], 10));   // (Shift: four times as fast)
    cam.reset();
    CHECK(!cam.free());

    // The wheel with nothing ahead: a part of the way to the centre of interest as it was (10)
    cam.wheel(1);
    viewer::CameraControl::Done d = cam.mouse(at(100, 100));
    CHECK(d.panel && d.scene && !d.began && !d.put_back);
    CHECK(close_to(cam.camera().pos[2], -1.5f) && close_to(cam.interest(), 8.5f));
    d = cam.mouse(at(100, 100));   // (turned once: once)
    CHECK(!d.panel && !d.scene);
    // ...and with a wall 30 ahead of where it is now
    host.frame = world(0.77f, 30);
    cam.reset();
    cam.wheel(2);
    cam.mouse(at(100, 100));
    const float step = 30 * (1 - 0.85f * 0.85f);
    CHECK(close_to(cam.camera().pos[2], -step) && close_to(cam.interest(), 30 - step));
}

static void test_drags() {
    FakeHost host;
    host.frame = world(0.77f, 30);
    viewer::CameraControl cam(host);

    // The right button looks around: the pointer hidden, put back after each move
    viewer::CameraControl::Done d = cam.mouse(at(200, 150, 2));
    CHECK(d.began && cam.flying() && !d.put_back);
    cam.wheel(1);   // (flying, the wheel is how fast)
    d = cam.mouse(at(200, 150, 2));
    CHECK(close_to(cam.speed(), 12.5f) && d.panel && !d.scene && !cam.free());
    d = cam.mouse(at(240, 150, 2));
    CHECK(d.put_back && d.anchor_x == 200 && d.anchor_y == 150 && d.scene && cam.free());
    CHECK(cam.camera().rot[0] < 0.999f);   // (turned about the up)
    d = cam.mouse(at(200, 150));
    CHECK(d.ended && cam.drag() == Drag::None);
    cam.reset();

    // Not over the picture, or on one of the editor's panels, or the left button alone: nothing
    viewer::CameraControl::Mouse m = at(10, 10, 2);
    m.over_picture = false;
    CHECK(!cam.mouse(m).began);
    cam.mouse(at(10, 10));
    m = at(10, 10, 2);
    m.taken = true;
    CHECK(!cam.mouse(m).began);
    cam.mouse(at(10, 10));
    CHECK(!cam.mouse(at(10, 10, 0)).began && cam.drag() == Drag::None);
    cam.mouse(at(10, 10));
    // A button held from before does not begin one
    cam.mouse(at(10, 10, 2));
    cam.mouse(at(10, 10));

    // Maya's three with Alt, about the centre of interest (the wall in the middle of the picture)
    CHECK(cam.mouse(at(10, 10, 0, true)).began && cam.drag() == Drag::Orbit && close_to(cam.interest(), 30, 0.01f));
    cam.mouse(at(10, 10));
    CHECK(cam.mouse(at(10, 10, 1, true)).began && cam.drag() == Drag::Track);
    d = cam.mouse(at(20, 10, 1, true));
    CHECK(d.put_back && cam.camera().pos[0] < 0 && close_to(cam.camera().pos[2], 0));   // (the view slides right: the camera left)
    cam.mouse(at(10, 10));
    cam.reset();
    CHECK(cam.mouse(at(10, 10, 2, true)).began && cam.drag() == Drag::Dolly);
    cam.mouse(at(110, 10, 2, true));   // (to the right: nearer)
    const float nearer = 30 * std::exp(-0.5f);
    CHECK(close_to(cam.interest(), nearer, 0.01f) && close_to(cam.camera().pos[2], -(30 - nearer), 0.01f));

    // The game goes on: the drag and the wheel forgotten
    cam.wheel(3);
    CHECK(cam.let_go() && cam.drag() == Drag::None && !cam.let_go());
    const float z = cam.camera().pos[2];
    cam.mouse(at(110, 10));
    CHECK(close_to(cam.camera().pos[2], z));
}

static void test_lens_and_focus() {
    FakeHost host;
    host.frame = world(0.1f, 40);   // (a long lens of the game's: 11 degrees)
    viewer::CameraControl cam(host);
    CHECK(cam.take() && cam.free());
    CHECK(close_to(cam.camera().lens, 5.206f) && host.said.size() == 1 && host.said[0].find("Long lens of the game (11 deg)") == 0);
    // (forward to where the wall is as large as it was: 40 / 5.206 away from it)
    CHECK(close_to(cam.camera().pos[2], -(40 - 40 / 5.206f), 0.01f) && close_to(cam.interest(), 40 / 5.206f, 0.01f));
    CHECK(!cam.take());   // (once: the camera is no longer the game's)
    cam.reset();
    host.frame = world(0.77f, 40);   // (a lens of the usual kind is kept)
    CHECK(!cam.take() && !cam.free());

    // Wider and narrower, within 5 and 140 degrees
    cam.widen(1.1f);
    CHECK(close_to(cam.camera().lens, 1.1f));
    cam.widen(100);   // (from the lens it has: the frame seen is the host's, made again by the viewer after each move)
    CHECK(close_to(cam.camera().lens, 1.1f * 2.747f / 0.77f, 0.01f));
    cam.reset();
    cam.widen(0.001f);
    CHECK(close_to(cam.camera().lens, 0.0437f / 0.77f, 0.001f));
    cam.reset();

    // F: in front of the selected model, as the camera is turned, at a distance its size asks
    Bounds b;
    b.centre[2] = -20, b.radius = 2;
    cam.go_to(b);
    CHECK(close_to(cam.camera().pos[0], 0) && close_to(cam.camera().pos[2], -15));
    b.radius = 0.1f;   // (two metres at the least)
    cam.go_to(b);
    CHECK(close_to(cam.camera().pos[2], -18));
    // ...and with the camera on it, the selected model is the centre of interest
    host.selected = b, host.has_target = true;
    CHECK(cam.find_interest() && close_to(cam.interest(), 2));
    host.has_target = false;
    CHECK(cam.find_interest() && close_to(cam.interest(), 40, 0.01f));   // (or else the wall, in the frame as it is seen)
    host.frame = world(0.77f, 0);
    CHECK(!cam.find_interest() && close_to(cam.interest(), 40, 0.01f));   // (the sky: as far as the last time)
    CHECK(cam.pixel_size() > 0);
}

int main() {
    test_fly_and_wheel();
    test_drags();
    test_lens_and_focus();
    if (g_failed) {
        printf("%d checks failed\n", g_failed);
        return 1;
    }
    printf("camera_control_test: all passed\n");
    return 0;
}
