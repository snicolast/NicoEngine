// frame/water.h: a game's sea out of a frame and the engine's own in its
// place. No window, no game.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

#include "water.h"

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x), failures++; \
    } while (0)

using nico::Frame;
using nico::Material;
using nico::Range;
using nico::Vertex;
using nico::View;
using nico::Water;

namespace {
constexpr uint32_t SEA = 0x5EA, PLANE = 77, ROCK = 0x123;

struct Eye {
    float at[3] = {100, 60, -40}, turn = 0, down = 0;
};
struct Scene {
    Frame f;
    std::vector<uint8_t> changed;
    View world;

    Scene(uint64_t number, const Eye& e, float level, bool plane = true) {
        f.number = number;
        world.role = View::Role::World;
        const float s = std::sin(e.turn), c = std::cos(e.turn), sd = std::sin(e.down), cd = std::cos(e.down);
        // (each of the world's axes in the view: turned about the upright, then the head down)
        const float axes[9] = {c, -s * sd, s * cd, 0, cd, sd, -s, -c * sd, c * cd};
        memcpy(world.world_axes, axes, sizeof(axes)), memcpy(world.eye, e.at, sizeof(e.at));
        world.lens[0] = 1.6f, world.lens[1] = -2.1f;
        View over{};
        over.role = View::Role::WithWorld, over.layer = world.layer + 1;
        f.views = {world, over};
        model(0, 5, ROCK, {{0, level + 30, -500}, {50, level, -500}, {-50, level, -500}}, false);
        if (plane) model(0, PLANE, SEA, {{-4000, level, -4000}, {-4000, level, 4000}, {4000, level, 4000}, {-4000, level, -4000}, {4000, level, 4000}, {4000, level, -4000}}, false);
        // the waves laid over it, and a band that rises at the horizon, in both lists as a board gives it
        model(0, 78, SEA, {{0, level + 9, -60}, {-20, level + 3, -90}, {20, level + 5, -90}}, true);
        for (bool through : {false, true}) model(0, 79, SEA, {{-9000, level - 300, -20000}, {9000, level - 300, -20000}, {0, level + 80, -20000}}, through);
        model(1, 80, ROCK, {{0, 0, -20}, {1, 0, -20}, {0, 1, -20}}, false);
        for (View& v : f.views) v.opaque.count = v.translucent.count = 0;
        changed.assign(f.vertices.size() / 3, 0);
    }
    void view_of(const float* w, float* p) const {
        for (int k = 0; k < 3; k++) p[k] = (w[0] - world.eye[0]) * world.world_axes[k] + (w[1] - world.eye[1]) * world.world_axes[3 + k] + (w[2] - world.eye[2]) * world.world_axes[6 + k];
    }
    void world_of(const float* p, float* w) const {
        for (int k = 0; k < 3; k++) w[k] = world.eye[k] + p[0] * world.world_axes[3 * k] + p[1] * world.world_axes[3 * k + 1] + p[2] * world.world_axes[3 * k + 2];
    }
    void model(uint32_t view, uint32_t id, uint32_t texture, const std::vector<std::vector<float>>& at, bool through) {
        Material m;
        m.flags = Material::Textured | Material::InWorld | (through ? uint32_t(Material::SeeThrough) : 0u), m.texture = texture, m.fog = 0.5f;
        f.materials.push_back(m);
        nico::Model o{};
        o.view = view, o.id = id;
        Range& r = through ? o.translucent : o.opaque;
        r = {uint32_t(f.vertices.size()), uint32_t(at.size())};
        for (const auto& w : at) {
            Vertex v{};
            view_of(w.data(), v.pos);
            v.material = uint32_t(f.materials.size() - 1), v.source = uint32_t(f.vertices.size());
            f.vertices.push_back(v);
        }
        f.models.push_back(o);
    }
};
nico::WaterRule rule() {
    nico::WaterRule r;
    r.texture = SEA, r.plane = PLANE, r.metre = 10, r.rate = 57.5f;
    return r;
}
const View* sea_view(const Frame& f) {
    for (const View& v : f.views)
        if (v.opaque.count && f.material(f.vertices[v.opaque.first]).surface() == Material::Surface::Water) return &v;
    return nullptr;
}
bool a_point(const Frame& f, uint32_t i) { return !memcmp(f.vertices[i].pos, f.vertices[i + 1].pos, 12) && !memcmp(f.vertices[i].pos, f.vertices[i + 2].pos, 12); }

// The game's own out, in place; the new one in a view of its own after the world's
void test_in_its_place() {
    Water w;
    Scene s(10, {}, 5);
    const size_t had = s.f.vertices.size();
    w.take(s.f, rule(), s.changed);
    CHECK(w.on() && std::fabs(w.level() - 5) < 0.01f);
    for (const nico::Model& m : s.f.models)
        for (const Range& r : {m.opaque, m.translucent})
            for (uint32_t i = r.first; i < r.end(); i += 3) {
                const bool sea = m.id >= PLANE && m.id <= 79;
                CHECK(a_point(s.f, i) == sea && (s.changed[i / 3] != 0) == sea);
            }
    w.give(s.f);
    const View* v = sea_view(s.f);
    CHECK(v && v == &s.f.views[1] && s.f.views.size() == 3 && v->layer == s.world.layer && v->role == View::Role::WithWorld);
    CHECK(s.f.models.back().view == 2);   // (the view that came after it goes on)
    if (!v) return;
    CHECK(v->opaque.first == had && v->opaque.end() == s.f.vertices.size() && !v->translucent.count && v->opaque.count % 3 == 0);
    const Material& m = s.f.material(s.f.vertices[v->opaque.first]);
    CHECK(m.is(Material::InWorld) && m.is(Material::CastsNoShadow) && !m.is(Material::Textured) && m.fog == 0.5f);
    // The band at the horizon is there once, as the new sea is; all else about the level
    int band = 0;
    float most = -1e9f, least = 1e9f;
    for (uint32_t i = v->opaque.first; i < v->opaque.end(); i += 3) {
        float p[3][3];
        for (uint32_t k = 0; k < 3; k++) s.world_of(s.f.vertices[i + k].pos, p[k]);
        if (p[0][1] < -250) {
            band++;
            continue;
        }
        for (const float* q : p) most = std::max(most, q[1]), least = std::min(least, q[1]);
    }
    CHECK(band == 1);
    // (never higher than the game's own waves rose, 1.8 m, nor under its flat sea by much)
    CHECK(most < 5 + 18 && most > 5 + 7 && least > 5 - 2);
}

// Without the flat sea, or with the switch off, a frame stays as it is
void test_left_alone() {
    Water w;
    for (int k = 0; k < 2; k++) {
        Scene s(3, {}, 5, k == 1);
        const auto was = s.f.vertices;
        w.take(s.f, k ? nico::WaterRule{} : rule(), s.changed);
        w.give(s.f);
        CHECK(!w.on() && was.size() == s.f.vertices.size() && s.f.views.size() == 2 && !memcmp(was.data(), s.f.vertices.data(), was.size() * sizeof(Vertex)));
    }
}

// All round: no hole in it, and no crack between its pieces: every edge of a
// triangle is another's too, but those at its far end and where a fine block
// meets a coarse one, which is out of the picture
void test_whole() {
    Water w;
    Scene s(10, {}, 5);
    w.take(s.f, rule(), s.changed), w.give(s.f, 1, true);
    const View* v = sea_view(s.f);
    CHECK(v != nullptr);
    if (!v) return;
    std::map<std::pair<std::pair<float, float>, std::pair<float, float>>, int> edges;
    float far = 0;
    for (uint32_t i = v->opaque.first; i + 3 < v->opaque.end(); i += 3) {   // (the last is the band)
        const Vertex* t = &s.f.vertices[i];
        for (int k = 0; k < 3; k++) {
            const Vertex &a = t[k], &b = t[(k + 1) % 3];
            std::pair<float, float> p{a.uv[0], a.uv[1]}, q{b.uv[0], b.uv[1]};
            edges[p < q ? std::pair{p, q} : std::pair{q, p}]++;
            far = std::max(far, std::hypot(a.uv[0] - 10, a.uv[1] + 4));
        }
    }
    CHECK(far > 2999);
    int alone = 0;
    for (const auto& [e, n] : edges) {
        alone += n == 1 && std::hypot(e.first.first - 10, e.first.second + 4) < 0.9f * far;
        CHECK(n <= 2);
    }
    CHECK(alone == 0);
}

// Each point says where it was: the frame before, by the frame's own camera
// then, has the water there
void test_between_frames() {
    Water w;
    Eye a, b;
    b.at[0] = 104, b.at[1] = 62, b.turn = 0.03f, b.down = 0.02f;
    Scene before(10, a, 5), now(11, b, 5);
    w.take(before.f, rule(), before.changed), w.give(before.f);
    w.take(now.f, rule(), now.changed), w.give(now.f);
    const View* v = sea_view(now.f);
    CHECK(v != nullptr);
    if (!v) return;
    float worst = 0, rose = 0;
    for (uint32_t i = v->opaque.first; i + 3 < v->opaque.end(); i++) {
        const Vertex& x = now.f.vertices[i];
        float p[3], was[3], here[3];
        for (int k = 0; k < 3; k++) p[k] = x.pos[k] - x.moved[k];
        before.world_of(p, was), now.world_of(x.pos, here);
        worst = std::max(worst, std::hypot(was[0] - here[0], was[2] - here[2]));   // (a place of the world, whatever the camera did)
        const float away = std::sqrt((was[0] - b.at[0]) * (was[0] - b.at[0]) + (was[2] - b.at[2]) * (was[2] - b.at[2]) + 57.0f * 57.0f) / 10;
        const float then = w.level() + (float(WATER_OVER) + Water::height(was[0] / 10, was[2] / 10, 10 / 57.5f, away)) * 10;
        CHECK(std::fabs(was[1] - then) < 0.3f);
        rose = std::max(rose, std::fabs(was[1] - here[1]));
    }
    CHECK(worst < 0.2f && rose > 0.05f && rose < 1.5f);
    // A cut of the camera: nothing to go on from
    Eye c;
    c.at[0] = 5000;
    Scene cut(12, c, 5);
    w.take(cut.f, rule(), cut.changed), w.give(cut.f);
    v = sea_view(cut.f);
    for (uint32_t i = v->opaque.first; i < v->opaque.end(); i++) {
        const float* m = cut.f.vertices[i].moved;
        CHECK(std::fabs(m[0]) + std::fabs(m[1]) + std::fabs(m[2]) < 1.5f);   // (but for the waves' own rise)
    }
}

// A frame made again (another width) is the same sea, moved from the same one
void test_made_again() {
    Water w;
    Eye e, g;
    g.at[2] = -44;
    Scene a(20, e, 5), b(21, g, 5), again(21, g, 5);
    w.take(a.f, rule(), a.changed), w.give(a.f);
    w.take(b.f, rule(), b.changed), w.give(b.f);
    w.take(again.f, rule(), again.changed), w.give(again.f);
    CHECK(b.f.vertices.size() == again.f.vertices.size());
    for (size_t i = 0; i < std::min(b.f.vertices.size(), again.f.vertices.size()); i++)
        CHECK(!memcmp(b.f.vertices[i].pos, again.f.vertices[i].pos, 12) && !memcmp(b.f.vertices[i].moved, again.f.vertices[i].moved, 12));
}

// The board's numbers for the level are not exact: it hardly moves; the world's own
// place may be told anew, and the sea goes with it at once
void test_level() {
    Water w;
    const float told[6] = {5, 5.3f, 4.8f, 5.2f, -200, -200.3f}, held[6] = {5, 5, 5, 5, -200, -200};
    for (int k = 0; k < 6; k++) {
        Eye e;
        e.at[1] = told[k] + 55;
        Scene s(30 + uint64_t(k), e, told[k]);
        w.take(s.f, rule(), s.changed);
        CHECK(std::fabs(w.level() - held[k]) < 0.05f);
    }
}

// The flat sea out of the picture, and the board draws none of it: the new one
// stays as high as it was. From a place that never showed it there is only
// the band at the horizon
void test_out_of_sight() {
    Water w;
    Scene a(40, {}, 5), b(41, {}, 5), c(50, {}, 5);
    for (Scene* s : {&b, &c})
        for (nico::Model& m : s->f.models)
            if (m.id == PLANE) m.opaque.count = 0;
    w.take(a.f, rule(), a.changed), w.give(a.f);
    w.take(b.f, rule(), b.changed), w.give(b.f);
    CHECK(w.on() && std::fabs(w.level() - 5) < 0.01f);
    CHECK(sea_view(a.f) && sea_view(b.f) && sea_view(a.f)->opaque.count == sea_view(b.f)->opaque.count);
    Water fresh;
    fresh.take(c.f, rule(), c.changed), fresh.give(c.f);
    CHECK(fresh.on() && sea_view(c.f) && sea_view(c.f)->opaque.count == 3);
    if (const View* v = sea_view(c.f)) CHECK(c.f.material(c.f.vertices[v->opaque.first]).fog == 0.5f);
}

// What the game leaves on its sea: foam on the new one's waves, a wake up
// and down with them, what flies high and what is no water's where they were
void test_afloat() {
    nico::WaterRule r = rule();
    r.lies[1] = 0xF0A, r.rises[0] = 0x5A4;
    auto scene = [&](uint64_t number, const Eye& e) {
        Scene s(number, e, 5);
        const uint32_t first = uint32_t(s.f.vertices.size());
        s.model(0, 90, 0xF0A, {{0, 14, -60}, {8, 14, -60}, {0, 14, -68}}, true);      // foam
        s.model(0, 91, 0xF0A, {{0, 60, -60}, {8, 60, -60}, {0, 60, -68}}, true);      // the same picture, up in the air
        s.model(0, 92, 0x5A4, {{0, 9, -60}, {8, 9, -60}, {0, 75, -68}}, true);        // a wake: its foot, and its top at 7 m
        s.model(0, 93, ROCK, {{0, 14, -60}, {8, 14, -60}, {0, 14, -68}}, true);
        s.f.views[0].translucent = {first, 12};
        s.changed.assign(s.f.vertices.size() / 3, 0);
        return s;
    };
    Water w;
    Eye e, g;
    g.at[0] += 4, g.turn = 0.02f;
    Scene before = scene(70, e), now = scene(71, g);
    const Scene told = now;
    w.take(before.f, r, before.changed), w.take(now.f, r, now.changed);
    const uint32_t first = now.f.views[0].translucent.first;
    for (uint32_t k = 0; k < 12; k++) {
        const Vertex& x = now.f.vertices[first + k];
        float here[3], p[3], was[3], game[3];
        now.world_of(x.pos, here), told.world_of(told.f.vertices[first + k].pos, game);
        for (int n = 0; n < 3; n++) p[n] = x.pos[n] - x.moved[n];
        before.world_of(p, was);
        const float told_y = game[1], away = std::hypot(x.pos[0], x.pos[1], x.pos[2]) / 10;
        const float water = w.level() + (float(WATER_OVER) + Water::height(here[0] / 10, here[2] / 10, 71 / 57.5f, away)) * 10;
        if (k < 3) CHECK(here[1] > water && here[1] < water + 2);
        else if (k == 6 || k == 7) CHECK(std::fabs(here[1] - water - (told_y - 5 - 4)) < 0.3f);
        else CHECK(std::fabs(here[1] - told_y) < 0.01f);
        CHECK((now.changed[(first + k) / 3] != 0) == (k < 3 || (k >= 6 && k < 9)));
        // (nobody told where these were: still in the view, and the waves' own rise on top)
        if (k < 3 || k == 6 || k == 7) CHECK(std::hypot(x.moved[0], x.moved[1], x.moved[2]) > 0.001f && std::hypot(x.moved[0], x.moved[1], x.moved[2]) < 1);
        else CHECK(x.moved[0] == 0 && x.moved[1] == 0 && x.moved[2] == 0);
    }
}

// It comes round without a jump, and a wave is as long as said
void test_waves() {
    for (int i = 0; i < 200; i++) {
        const float x = 13.7f * float(i), z = 1000 - 7.1f * float(i);
        CHECK(std::fabs(Water::height(x, z, 0, 10) - Water::height(x, z, float(WATER_LOOP), 10)) < 0.02f);
        CHECK(std::fabs(Water::height(x, z, 20, 10) - Water::height(x, z, 20 + 1 / 57.5f, 10)) < 0.1f);
        CHECK(std::fabs(Water::height(x, z, 20, 10)) < 1.2f && Water::height(x, z, 20, 1000) == 0);
    }
}
}   // namespace

int main() {
    test_in_its_place();
    test_left_alone();
    test_whole();
    test_between_frames();
    test_made_again();
    test_level();
    test_out_of_sight();
    test_afloat();
    test_waves();
    if (!failures) std::printf("ok\n");
    return failures != 0;
}
