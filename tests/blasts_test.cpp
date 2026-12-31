// frame/blasts.h: a game's pages of fire, hits, smoke and embers out of a
// frame and the engine's own in their place. No window, no game.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "blasts.h"

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x), failures++; \
    } while (0)

using nico::Blast;
using nico::Frame;
using nico::Material;
using nico::View;

namespace {
// A page's texture word: 0x55, its kind, its page, its book's pages
Blast page_of(uint32_t t) { return t >> 24 == 0x55 ? Blast{Blast::Kind(t >> 16 & 255), uint8_t(t >> 8), uint8_t(t)} : Blast{}; }
uint32_t word(Blast::Kind k, int page, int pages) { return 0x55000000u | uint32_t(k) << 16 | uint32_t(page) << 8 | uint32_t(pages); }
constexpr uint32_t PAGE = Material::Textured | Material::SeeThrough | Material::SelfLit;

struct Scene {
    Frame f;
    std::vector<uint8_t> changed;

    explicit Scene(uint64_t number, float eye_x = 0) {
        f.number = number;
        View world{}, beside{}, over{};
        world.role = View::Role::World, beside.role = View::Role::WithWorld, over.role = View::Role::WithWorld;
        const float axes[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        for (View* v : {&world, &beside, &over}) memcpy(v->world_axes, axes, sizeof(axes)), v->eye[0] = eye_x;
        over.layer = world.layer + 1;
        f.views = {world, beside, over};
        // Something of the world that stays
        model(0, 0, 0, 3, 0x123, Material::Textured | Material::InWorld, 0, 0, -20, 1);
    }
    // `opaque` and `see_through` triangles about a point (in the view)
    void model(uint32_t view, int layer_view, uint32_t opaque, uint32_t see_through, uint32_t texture, uint32_t flags, float x, float y, float z, float r) {
        (void)layer_view;
        Material m;
        m.flags = flags, m.texture = texture, m.fog = 0.5f;
        f.materials.push_back(m);
        nico::Model o{};
        o.view = view;
        for (nico::Range* part : {&o.opaque, &o.translucent}) {
            part->first = uint32_t(f.vertices.size());
            const uint32_t n = part == &o.opaque ? opaque : see_through;
            for (uint32_t i = 0; i < n * 3; i++) {
                nico::Vertex v{};
                const float a = 2.3999632f * float(i), c = 1 - 2 * (float(i) + 0.5f) / float(n * 3), s = std::sqrt(1 - c * c);
                v.pos[0] = x + r * s * std::cos(a), v.pos[1] = y + r * c, v.pos[2] = z + r * s * std::sin(a);
                v.material = uint32_t(f.materials.size() - 1), v.color = ~0u;
                f.vertices.push_back(v);
            }
            part->count = uint32_t(f.vertices.size()) - part->first;
        }
        f.models.push_back(o);
    }
    void page(Blast::Kind k, int page, int pages, float x, float y, float z, float r = 1, uint32_t view = 1, uint32_t triangles = 12) {
        model(view, 0, k == Blast::Kind::Smoke ? 4 : 0, triangles, word(k, page, pages), PAGE, x, y, z, r);
    }
    void run(nico::Blasts& b, bool on = true) {
        nico::BlastRule rule;
        rule.of = on ? page_of : nullptr, rule.metre = 1, rule.rate = 60;
        changed.assign(f.vertices.size() / 3, 0);
        b.take(f, rule, changed);
        b.give(f);
    }
    int particles() const {
        int n = 0;
        for (const nico::Vertex& v : f.vertices) n += f.materials[v.material].is(Material::Particle);
        return n;
    }
};
bool point(const Frame& f, uint32_t corner) {
    return !memcmp(f.vertices[corner].pos, f.vertices[corner + 1].pos, 12) && !memcmp(f.vertices[corner].pos, f.vertices[corner + 2].pos, 12);
}
bool same(const Frame& a, const Frame& b) {
    if (a.vertices.size() != b.vertices.size() || a.views.size() != b.views.size() || a.materials.size() != b.materials.size() || a.glows != b.glows) return false;
    for (size_t i = 0; i < a.vertices.size(); i++)
        if (memcmp(a.vertices[i].pos, b.vertices[i].pos, 12) || memcmp(a.vertices[i].moved, b.vertices[i].moved, 12) || a.vertices[i].shade != b.vertices[i].shade) return false;
    return true;
}
}   // namespace

static void test_off() {
    nico::Blasts b;
    Scene s(10), as_made(10);
    s.page(Blast::Kind::Fire, 3, 60, 0, 0, -30), as_made.page(Blast::Kind::Fire, 3, 60, 0, 0, -30);
    s.run(b, false);
    CHECK(same(s.f, as_made.f) && b.tracks().empty());
    // No world: nothing to tell places by
    Scene alone(11);
    alone.f.views[0].role = View::Role::Overlay;
    alone.page(Blast::Kind::Fire, 3, 60, 0, 0, -30);
    const size_t before = alone.f.vertices.size();
    alone.run(b);
    CHECK(alone.f.vertices.size() == before && !point(alone.f, 9));
}

static void test_replaced() {
    nico::Blasts b;
    Scene s(10);
    const uint32_t fire = uint32_t(s.f.vertices.size());
    s.page(Blast::Kind::Fire, 3, 60, 0, 0, -30, 2);
    const uint32_t smoke = uint32_t(s.f.vertices.size());
    s.page(Blast::Kind::Smoke, 5, 40, 8, 0, -30, 1.5f);   // (with a copy of its solid texels among the opaque)
    const uint32_t elsewhere = uint32_t(s.f.vertices.size());
    s.page(Blast::Kind::Fire, 3, 60, 0, 0, -30, 2, 2);   // (on a layer that is not the world's)
    s.model(1, 0, 0, 4, 0x999, PAGE, 3, 0, -30, 1);       // (another thing that shines)
    const size_t made = s.f.vertices.size();
    s.f.starfield = 3;   // (the third view: 1 more than its place)
    s.run(b);
    // The game's own are points, and said to have changed; the rest is as it was
    for (uint32_t i = 0; i < made; i += 3) {
        const bool gone = i >= fire && i < elsewhere;
        CHECK(point(s.f, i) == gone && (s.changed[i / 3] != 0) == gone);
    }
    CHECK(smoke > fire && b.tracks().size() == 2);
    // The new ones: at the end, in a view of their own after the world's, seen from where it is
    CHECK(s.f.views.size() == 4 && s.f.views[2].role == View::Role::WithWorld && s.f.views[2].layer == s.f.views[0].layer);
    CHECK(s.f.views[2].translucent.first == made && s.f.views[2].translucent.end() == s.f.vertices.size() && !s.f.views[2].opaque.count);
    CHECK(s.particles() == int(s.f.vertices.size() - made) && s.particles() % 6 == 0 && s.particles() > 60);
    // What came after it is still each model's
    CHECK(s.f.models[3].view == 3 && s.f.models[4].view == 1 && s.f.models[1].view == 1 && s.f.starfield == 4);
    // Far to near
    float last = -1e9f;
    for (size_t i = made; i < s.f.vertices.size(); i += 6) {
        const float z = (s.f.vertices[i].pos[2] + s.f.vertices[i + 1].pos[2] + s.f.vertices[i + 2].pos[2] + s.f.vertices[i + 5].pos[2]) / 4;
        CHECK(z >= last - 1e-3f);
        last = z;
    }
    for (size_t i = made; i < s.f.vertices.size(); i++) {
        const nico::Vertex& v = s.f.vertices[i];
        for (int k = 0; k < 3; k++) CHECK(std::isfinite(v.pos[k]) && std::isfinite(v.moved[k]) && std::isfinite(v.normal[k]));
        CHECK(v.shade >= 0 && v.shade <= 1 && s.f.materials[v.material].fog == 0.5f);
    }
    // Its light, where the fire is
    CHECK(s.f.glows.size() == 1 && std::fabs(s.f.glows[0].a[2] + 30) < 0.5f && s.f.glows[0].strength > 0.3f);
}

// The same frame made again is the same, whatever was made before it; and a
// blast goes on by its own numbers from one frame to the next
static void test_goes_on() {
    nico::Blasts b;
    auto at = [&](uint64_t n, float eye) {
        Scene s(n, eye);
        s.page(Blast::Kind::Fire, int(n) - 10, 60, 5 - eye, 0, -30, 2);
        s.page(Blast::Kind::Fire, int(n) - 10, 60, 12 - eye, 0, -30, 2);
        for (int i = 0; i < 2 && n < 29; i++) s.page(Blast::Kind::Hit, int(n) - 10, 19, -5 - eye, 0, -20, 0.5f, 1, 2);   // (drawn over itself: one)
        s.run(b);
        return s;
    };
    at(10, 0);
    CHECK(b.tracks().size() == 3);
    const uint32_t seed = b.tracks()[0].seed, other = b.tracks()[1].seed;
    CHECK(seed != other);
    const Scene first = at(12, 1), again = at(12, 1);
    CHECK(same(first.f, again.f));
    CHECK(b.tracks().size() == 3 && b.tracks()[0].seed == seed && b.tracks()[1].seed == other && b.tracks()[0].began == 10);
    // The camera went one to the right and the fires stay where they are: so say their pictures
    int fires = 0;
    for (const nico::Vertex& v : first.f.vertices) {
        const Material& m = first.f.materials[v.material];
        if (!m.is(Material::Particle) || (m.texture & 3)) continue;
        fires++;
        CHECK(std::fabs(v.moved[0] + 1) < 0.05f && std::fabs(v.moved[1]) < 0.05f);
    }
    CHECK(fires == 3 * 6);
    // The game's last page is gone: its smoke and its pieces stay a moment, then nothing
    Scene after(75, 1);
    for (uint64_t n = 13; n < 70; n++) at(n, 1);
    after.run(b);
    CHECK(b.tracks().size() == 2 && after.particles() > 0 && after.f.glows.empty());
    Scene later(260, 1);
    later.run(b);
    CHECK(b.tracks().empty() && later.particles() == 0 && later.f.views.size() == 3);
}

static void test_embers() {
    nico::Blasts b;
    Scene s(20);
    const size_t from = s.f.vertices.size();
    // Eight specks, each two triangles, about their model's middle
    Material m;
    m.flags = PAGE, m.texture = word(Blast::Kind::Embers, 0, 1);
    s.f.materials.push_back(m);
    nico::Model o{};
    o.view = 1, o.translucent.first = uint32_t(from), o.translucent.count = 48;
    for (int i = 0; i < 8; i++)
        for (int k : {0, 1, 2, 0, 2, 3}) {
            nico::Vertex v{};
            v.pos[0] = float(i & 1 ? 3 : -3) + (k == 1 || k == 2 ? 0.1f : 0), v.pos[1] = float(i & 2 ? 3 : -3) + (k > 1 ? 0.1f : 0), v.pos[2] = i & 4 ? -20.f : -26.f;
            v.material = uint32_t(s.f.materials.size() - 1);
            s.f.vertices.push_back(v);
        }
    s.f.models.push_back(o);
    s.run(b);
    CHECK(b.tracks().empty() && s.particles() == 8 * 6 && point(s.f, uint32_t(from)));
}

int main() {
    test_off();
    test_replaced();
    test_goes_on();
    test_embers();
    if (failures) std::printf("%d failed\n", failures);
    else std::printf("blasts: ok\n");
    return failures != 0;
}
