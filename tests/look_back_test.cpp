// The look back (viewer/look_back.h): what goes missing from a made-up
// street and comes back is told, and nothing else is
#include <cstdio>

#include "look_back.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

using viewer::LookBack;
using Event = LookBack::Event;

namespace {

constexpr float METRE = 10;

// A street along -z, the eye moving down it at half a metre a frame and
// looking a little to a side and back
struct Street {
    nico::Frame f;
    float eye[3] = {}, c = 1, s = 0;

    explicit Street(uint64_t number, float ground = 0, float from = 0) {
        f.number = number;
        f.screen_w = 496, f.screen_h = 384;
        const float angle = 0.1f * std::sin(float(number) * 0.05f);
        c = std::cos(angle), s = std::sin(angle);
        eye[0] = 0, eye[1] = 5 * METRE, eye[2] = from - float(number) * 0.5f * METRE;
        nico::View v;
        v.role = nico::View::Role::World;
        v.w = 496, v.h = 384;
        v.lens[0] = 1.5f, v.lens[1] = -2;
        const float axes[9] = {c, 0, -s, 0, 1, 0, s, 0, c};   // the world's x, y and z as the camera has them
        std::copy(axes, axes + 9, v.world_axes);
        std::copy(eye, eye + 3, v.eye);
        v.ground = ground;
        f.views.push_back(v);
        v = nico::View();   // the HUD's: never looked at
        f.views.push_back(v);
    }
    // A box of so many metres a side, standing on (x, y, z) in metres
    void box(uint32_t id, float x, float y, float z, float side = 4, uint32_t view = 0) {
        nico::Model m;
        m.id = id, m.key = id * 16, m.view = view;
        const nico::View& v = f.views[view];
        auto place = [&](float px, float py, float pz, float* out) {
            const float d[3] = {px * METRE - eye[0], py * METRE - eye[1], pz * METRE - eye[2]};
            for (int k = 0; k < 3; k++) out[k] = v.world_axes[k] * d[0] + v.world_axes[3 + k] * d[1] + v.world_axes[6 + k] * d[2];
        };
        place(x, y, z, m.origin);
        m.opaque.first = uint32_t(f.vertices.size());
        for (int i = 0; i < 9; i++) {
            nico::Vertex p{};
            place(x + (i & 1 ? side : -side) / 2, y + (i & 2 ? side : 0), z + (i & 4 ? side : -side) / 2, p.pos);
            f.vertices.push_back(p);
        }
        m.opaque.count = 9;
        f.models.push_back(m);
    }
    void houses(uint32_t but = 0) {
        for (uint32_t i = 0; i < 40; i++)
            if (0x100 + i != but) box(0x100 + i, i % 2 ? 12.f : -12.f, 0, -20.f * float(i / 2) - 30);
        for (int i = 0; i < 30; i++) box(0x200, 9, 0, -10.f * float(i) - 35, 1);   // lamp posts: one model, many places
    }
};

size_t count(const LookBack::Report& r, Event::Kind kind) {
    size_t n = 0;
    for (const Event& e : r.events) n += e.kind == kind;
    return n;
}

void test_quiet() {
    LookBack back(200);
    for (uint64_t n = 1; n <= 300; n++) {
        Street s(n);
        s.houses();
        s.box(0x300, 3, 0, -40 - float(n) * 0.7f, 2);   // a car ahead, faster
        back.take(s.f);
        back.take(s.f);   // (the same frame drawn again)
    }
    CHECK(back.size() == 200);
    const LookBack::Report r = back.report(METRE);
    CHECK(r.events.empty());
    CHECK(r.cuts == 0 && r.swaps == 0 && r.skipped == 0 && r.ground == 0);
    CHECK(back.shots().front()->number == 101);
}

void test_missing() {
    LookBack back(200);
    for (uint64_t n = 1; n <= 100; n++) {
        Street s(n);
        s.houses(n >= 40 && n < 43 ? 0x108 : 0);   // a house 110 metres down the street
        if (n < 60 || n > 64) s.box(0x300, 3, 0, -40 - float(n) * 0.7f, 2);   // the car, as it goes
        if (n < 50 || n > 55) s.box(0x400, 0, 0, 500, 4);   // behind the camera: the game may leave it out
        if (n < 50 || n > 55) s.box(0x500, 0, 0, 0, 4, 1);   // the HUD's
        back.take(s.f);
    }
    const LookBack::Report r = back.report(METRE);
    CHECK(r.events.size() == 2 && count(r, Event::Back) == 2);
    bool house = false, car = false;
    for (const Event& e : r.events) {
        if (e.id == 0x108) house = e.from == 40 && e.to == 43 && e.seen == 3 && e.distance > 80 && e.distance < 100 && e.size > 5;
        if (e.id == 0x300) car = e.from == 60 && e.to == 65 && e.seen == 5;
        CHECK(!e.side && e.x > 0 && e.x < 496 && e.y > 0 && e.y < 384);
    }
    CHECK(house && car);
    const std::string text = back.text(METRE);
    CHECK(text.find("0x000108") != std::string::npos && text.find("frames 40 to 42 (3)") != std::string::npos);
    CHECK(back.raw().size() > 100 * 100 && back.raw().substr(0, 4) == "NLB1");
}

void test_goes_and_comes() {
    LookBack back(200);
    for (uint64_t n = 1; n <= 100; n++) {
        Street s(n);
        s.houses(n >= 50 ? 0x108 : 0);                  // gone for good
        if (n >= 30) s.box(0x600, -4, 0, -120, 6);      // come from nowhere
        if (n >= 30 && n < 34) s.box(0x601, 4, 0, -120, 1);   // a spark
        s.box(n < 70 ? 0x700 : 0x701, 5, 0, -150, 6);   // nearer: another detail
        back.take(s.f);
    }
    const LookBack::Report r = back.report(METRE);
    CHECK(r.events.size() == 2 && r.swaps == 1);
    CHECK(count(r, Event::Gone) == 1 && count(r, Event::Came) == 1);
    for (const Event& e : r.events) CHECK(e.kind == Event::Gone ? e.id == 0x108 && e.from == 50 : e.id == 0x600 && e.to == 30);
}

// The ground's height jumps: what stood too high for a shadow has one again
void test_ground() {
    LookBack back(200);
    for (uint64_t n = 1; n <= 100; n++) {
        Street s(n, n >= 40 && n < 50 ? -40 * METRE : 0);
        s.houses();
        back.take(s.f);
    }
    const LookBack::Report r = back.report(METRE);
    CHECK(count(r, Event::Shadow) == r.events.size() && r.events.size() > 20 && r.events.size() < 70);   // (the ones in the picture)
    CHECK(r.ground == 40 && r.ground_at == 40);
    for (const Event& e : r.events) CHECK(e.from == 40 && e.to == 50 && e.size > 0);
}

// Over a cut nothing is followed; the sides of a wide picture are told
void test_cut_and_sides() {
    LookBack back(200);
    for (uint64_t n = 1; n <= 80; n++) {
        Street s(n, 0, n >= 40 ? -3000.f : 0.f);
        s.houses(n == 39 || n == 40 ? 0x10A : 0);
        if (n != 20) s.box(0x800, 30, 0, -45, 4);   // just outside the game's own picture
        back.take(s.f, 1.4f);
    }
    const LookBack::Report r = back.report(METRE);
    CHECK(r.cuts == 1);
    CHECK(count(r, Event::Back) == 1 && r.events[0].id == 0x800 && r.events[0].side);
}

}   // namespace

int main() {
    CHECK(LookBack().text(METRE) == "Nothing kept yet\n");
    test_quiet();
    test_missing();
    test_goes_and_comes();
    test_ground();
    test_cut_and_sides();
    if (g_failed) return printf("%d failed\n", g_failed), 1;
    printf("look back: all good\n");
}
