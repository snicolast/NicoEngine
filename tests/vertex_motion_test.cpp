// Exercise both Model 3 corner layouts without a renderer or game.
#include "vertex_motion.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #x); return 1; } } while (0)

struct Vertex { float pos[3], prev[3]{}; bool scenery = true; };
struct Scene { std::vector<Vertex> vertices, backs; };
struct Instance { uint32_t key; float axes[9]; };
using Instances = std::vector<std::vector<Instance>>;
constexpr Instance straight{0, {1,0,0, 0,1,0, 0,0,1}};
constexpr Instance turned{0, {0,1,0, -1,0,0, 0,0,1}};
static bool world(const Vertex& v) { return v.scenery; }

static int check_pairs(bool polygons) {
    model3_motion::VertexMotion motion;
    Scene scene;
    Instances instances{{straight}};
    std::vector<uint64_t> keys, backs;
    uint64_t frame = 0;
    auto build = [&] {
        motion.rigid.begin_frame(++frame, true);
        if (!polygons) return motion.link_vertices(scene, instances, keys, backs, world);
        keys.insert(keys.end(), backs.begin(), backs.end());
        return motion.link_polygons(scene, instances, keys, world);
    };
    auto face = [](float x) { return std::vector<Vertex>(3, Vertex{{x,0,-20}}); };
    scene.vertices = face(1);
    scene.backs = face(2);
    keys = {0,1,2};
    backs = {8,9,10};
    CHECK(build().total == 0);
    // Both faces turn around. One triangle becomes a quad. Its extra
    // corners must not borrow the next polygon's positions.
    scene.vertices = face(3);
    scene.backs = std::vector<Vertex>(6, Vertex{{4,0,-20}});
    keys = {8,9,10};
    backs = {0,1,2,3,4,5};
    const auto moved = build();
    CHECK(moved.visible == 3 && moved.total == 6);
    CHECK(scene.vertices[2].prev[0] == 2 && scene.backs[1].prev[0] == 1);
    CHECK(scene.backs[3].prev[0] == 4 && scene.backs[5].prev[0] == 4);

    instances[0][0] = turned;
    scene.vertices = face(4);
    scene.backs.clear();
    keys = {8,9,10};
    backs.clear();
    CHECK(build().total == 0 && scene.vertices[0].prev[0] == 4);
    scene.vertices = face(12);
    keys = {8,9,10};
    CHECK(build().total == 0 && scene.vertices[0].prev[0] == 12);
    scene.vertices.clear();
    keys.clear();
    CHECK(build().total == 0);
    scene.vertices = face(13);
    keys = {8,9,10};
    CHECK(build().total == 0 && scene.vertices[0].prev[0] == 13);
    // A partial list must not read missing keys or leave stale partners.
    scene.vertices = face(14);
    keys = {8,9};
    CHECK(build().total == 0 && scene.vertices[2].prev[0] == 14);
    scene.vertices = face(15);
    keys = {8,9,10};
    CHECK(build().total == 0 && scene.vertices[0].prev[0] == 15);
    return 0;
}

static int check_scenery() {
    model3_motion::VertexMotion motion;
    const Instances instances{{straight}};
    Scene scene;
    const float camera[] = {0,0,0}, old[] = {0,0,-26}, now[] = {0,0,-20}, next[] = {0,0,-19};
    motion.rigid.begin_frame(1, false);
    motion.rigid.observe(0, 42, old, straight.axes, straight.axes, camera);
    scene.vertices = {{{0,0,-26}}, {{0,0,-26}, {}, false}};
    CHECK(motion.link_vertices(scene, instances, {0,1}, {}, world).total == 0);
    motion.rigid.begin_frame(3, true);
    // Tracked scenery gets the two-tick allowance. An independent effect
    // sharing its instance must still obey the ordinary distance limit.
    scene.vertices = {{{0,0,-20}}, {{0,0,-20}, {}, false}};
    motion.rigid.observe(0, 42, now, straight.axes, straight.axes, camera);
    CHECK(motion.link_vertices(scene, instances, {0,1}, {}, world).total == 1);
    CHECK(scene.vertices[0].prev[2] == -26 && scene.vertices[1].prev[2] == -20);
    // A new mesh has no vertex matches. Only scenery uses the transform.
    const float moved_camera[] = {0,0,-1};
    motion.rigid.begin_frame(4, true);
    motion.rigid.observe(0, 42, next, straight.axes, straight.axes, moved_camera);
    scene.vertices = {{{0,0,-19}}, {{0,0,-19}, {}, false}};
    CHECK(motion.link_vertices(scene, instances, {2,3}, {}, world).total == 1);
    CHECK(scene.vertices[0].prev[2] == -20 && scene.vertices[1].prev[2] == -19);
    return 0;
}

static bool setting(const char* value, const char* name = "NICO_R3D_MOTION_TRIANGLES") {
#ifdef _WIN32
    return _putenv_s(name, value) == 0;
#else
    return setenv(name, value, 1) == 0;
#endif
}

// Same key, moving from the back list to the main pass. The first two
// corners move a little, the last is rejected. Capture must not alter motion.
static int check_mesh_links() {
    CHECK(setting("1"));
    CHECK(setting("1", "NICO_R3D_LINK_TRIPLES"));
    CHECK(setting("1", "NICO_R3D_FAST_LINKS"));
    model3_motion::VertexMotion motion;
    motion.keep_links = true;
    const Instances instances{{straight}};
    Scene s;
    s.vertices = {{{1,0,-200}}, {{2,0,-200}}, {{3,0,-200}}};
    s.backs = {{{4,0,-200}}, {{5,0,-200}}, {{6,0,-200}, {}, false}};
    motion.rigid.begin_frame(1, true);
    motion.link_vertices(s, instances, {8,9,10}, {16,17,18}, world);
    s.vertices = {{{5,0,-200}}, {{6,0,-200}}, {{60,0,-200}, {}, false}};
    s.backs.clear();
    motion.rigid.begin_frame(2, true);
    motion.link_vertices(s, instances, {16,17,18}, {}, world);
    CHECK(motion.links.size() == 1 && motion.links[0] == ((1u << 3) | 3u));
    CHECK(s.vertices[0].prev[0] == 4 && s.vertices[1].prev[0] == 5 && s.vertices[2].prev[0] == 60);
    motion.link_vertices(s, instances, {16,17}, {}, world);
    CHECK(motion.links.empty());
    motion.keep_links = false;
    motion.link_vertices(s, instances, {16,17,18}, {}, world);
    CHECK(motion.links.empty());
    CHECK(setting("") && setting("", "NICO_R3D_LINK_TRIPLES") && setting("", "NICO_R3D_FAST_LINKS"));
    return 0;
}

static int check_triangles() {
    CHECK(setting("0"));
    model3_motion::VertexMotion direct;
    CHECK(setting("1"));
    model3_motion::VertexMotion compact;
    Instances instances{{straight}};
    uint64_t frame = 0;
    auto compare = [&](std::vector<uint64_t> keys, std::vector<uint64_t> backs, bool grouped) -> int {
        Scene a;
        // Each occurrence has its own position, even for identical keys.
        ++frame;
        float x = float(frame);
        for (size_t i = 0; i < keys.size(); ++i) a.vertices.push_back({{x++, 0, -200}});
        for (size_t i = 0; i < backs.size(); ++i) a.backs.push_back({{x++, 0, -200}});
        Scene b = a;
        direct.rigid.begin_frame(frame, true);
        compact.rigid.begin_frame(frame, true);
        auto u = direct.link_vertices(a, instances, keys, backs, world);
        auto v = compact.link_vertices(b, instances, keys, backs, world);
        CHECK(!direct.indexed_triangles() && compact.indexed_triangles() == grouped);
        CHECK(u.visible == v.visible && u.total == v.total);
        for (size_t i = 0; i < keys.size(); ++i)
            CHECK(!std::memcmp(a.vertices[i].prev, b.vertices[i].prev, sizeof(Vertex::prev)));
        for (size_t i = 0; i < backs.size(); ++i)
            CHECK(!std::memcmp(a.backs[i].prev, b.backs[i].prev, sizeof(Vertex::prev)));
        return 0;
    };
    // The first triangle supplies 0..2, the first quad supplies 3..5.
    // These keys can cross the boundary between visible and hidden faces.
    CHECK(!compare({8,9,10}, {8,9,10,11,12,13,8,9,10,11,12,13}, true));
    CHECK(!compare({8,9,10,11,12,13}, {8,9,10}, true));
    // Break the sequence after one valid triple. Keep history in both
    // directions across the fallback, including arbitrary corner numbers.
    CHECK(!compare({8,9,10,13,11,12}, {14,15,9}, false));
    CHECK(!compare({14,15,8,9}, {12}, false));
    CHECK(!compare({8,9,10}, {11,12,13}, true));
    CHECK(!compare({9,10,8}, {13,14,15}, false));
    CHECK(!compare({8,9,10}, {11,12,13}, true));
    CHECK(!compare({8,9,10,16,17,18}, {}, true));
    // Valid triples split across lists must retain their exact corner
    // matches, including in the first regular frame after the split.
    CHECK(!compare({8,9}, {10,16,17,18}, true));
    CHECK(!compare({16,17,18}, {8,9,10}, true));
    CHECK(!compare({}, {8,9,10,16,17,18}, true));
    CHECK(!compare({8,9,10}, {}, true));
    CHECK(!compare({}, {}, false));
    CHECK(!compare({}, {8,9,10}, true));
    return 0;
}

static int check_mixed_triangle() {
    model3_motion::VertexMotion motion;
    const Instances instances{{straight}};
    const float camera[] = {0,0,0}, moved[] = {0,0,-1}, old[] = {0,0,-20}, now[] = {0,0,-19};
    Scene s;
    motion.rigid.begin_frame(1, true);
    motion.rigid.observe(0, 42, old, straight.axes, straight.axes, camera);
    s.vertices = {{{0,0,-20}}, {{2,0,-20}, {}, false}, {{12,0,-20}, {}, false}};
    CHECK(motion.link_vertices(s, instances, {0,1,2}, {}, world).total == 0);
    motion.rigid.begin_frame(2, true);
    motion.rigid.observe(0, 42, now, straight.axes, straight.axes, moved);
    s.vertices = {{{1,0,-19}}, {{1,0,-19}, {}, false}, {{1,0,-19}, {}, false}};
    auto moved_count = motion.link_vertices(s, instances, {0,1,2}, {}, world);
    CHECK(moved_count.visible == 2 && moved_count.total == 2);
    CHECK(s.vertices[0].prev[0] == 1 && s.vertices[0].prev[2] == -20); // rigid
    CHECK(s.vertices[1].prev[0] == 2 && s.vertices[1].prev[2] == -20); // exact key
    CHECK(s.vertices[2].prev[0] == 1 && s.vertices[2].prev[2] == -19); // too far
    return 0;
}

static int check_rigid_history() {
    model3_motion::VertexMotion motion;
    const Instances instances{{straight}};
    const float camera[] = {0,0,0}, moved[] = {0,0,-1}, old[] = {0,0,-20}, now[] = {0,0,-19};
    Scene s;
    motion.rigid.begin_frame(1, true);
    motion.rigid.observe(0, 42, old, straight.axes, straight.axes, camera);
    s.vertices = {{{0,0,-20}}, {{1,0,-20}}, {{2,0,-20}}};
    CHECK(motion.link_vertices(s, instances, {0,1,2}, {}, world).total == 0);

    // A new hidden mesh has a transform but no keyed history.
    motion.rigid.begin_frame(2, true);
    motion.rigid.observe(0, 42, now, straight.axes, straight.axes, moved);
    s.vertices.clear();
    s.backs = {{{3,0,-19}}, {{4,0,-19}}, {{5,0,-19}}};
    auto hidden = motion.link_vertices(s, instances, {}, {8,9,10}, world);
    CHECK(hidden.visible == 0 && hidden.total == 3);
    for (const auto& v : s.backs) CHECK(v.prev[0] == v.pos[0] && v.prev[2] == -20);

    // With tracking lost, the visible mesh must find the positions just saved.
    motion.rigid.begin_frame(3, false);
    s.backs.clear();
    s.vertices = {{{4,0,-19}}, {{5,0,-19}}, {{20,0,-19}}};
    auto seen = motion.link_vertices(s, instances, {8,9,10}, {}, world);
    CHECK(seen.visible == 2 && seen.total == 2);
    CHECK(s.vertices[0].prev[0] == 3 && s.vertices[1].prev[0] == 4 && s.vertices[2].prev[0] == 20);

    motion.rigid.begin_frame(4, false);
    s.vertices[0].pos[0] = 5;
    CHECK(motion.link_vertices(s, Instances{{turned}}, {8,9,10}, {}, world).total == 0);
    for (const auto& v : s.vertices) CHECK(!std::memcmp(v.pos, v.prev, sizeof(v.pos)));
    return 0;
}

static int check_modes() {
    const char* key = "NICO_R3D_LINK_TRIPLES";
    CHECK(setting("unknown", key) && !model3_motion::VertexMotion{}.batch_triangles());
    CHECK(setting("", key));
    model3_motion::VertexMotion plain;
    for (const char* value : {"0", "1"}) {
        CHECK(setting(value, key));
        CHECK(!plain.batch_triangles() && model3_motion::VertexMotion{}.batch_triangles() == (*value == '1'));
        for (const char* index : {"0", "1"}) {
            CHECK(setting(index));
            CHECK(!check_pairs(false) && !check_pairs(true) && !check_scenery() && !check_mixed_triangle());
            CHECK(!check_rigid_history());
        }
        CHECK(!check_triangles());
    }
    return 0;
}

static int changed_path(bool triples, bool indexed) {
    model3_motion::VertexMotion motion;
    if (indexed) motion.prefer_triangle_index();
    if (triples) motion.prefer_batch_triangles();
    Scene scene;
    Instances instances{{straight}};
    std::vector<uint64_t> keys, backs;
    for (uint32_t frame = 1; frame <= 3; ++frame) {
        motion.rigid.begin_frame(frame, true);
        auto& id = instances[0][0].key;
        id = 40 + frame;
        uint64_t base = uint64_t(id) << 32;
        keys = {base, base+1, base+2};
        backs = {base+8, base+9, base+10};
        scene.vertices.assign(3, Vertex{{float(frame),0,-30}});
        scene.backs.assign(3, Vertex{{float(frame)+5,0,-30}});
        auto old = [](uint32_t now) { return now-1; };
        auto moved = motion.link_vertices(scene, instances, keys, backs, world, old);
        CHECK(moved.total == (frame == 1 ? 0 : 6));
        if (frame > 1) {
            CHECK(scene.vertices[1].prev[0] == float(frame)-1);
            CHECK(scene.backs[2].prev[0] == float(frame)+4);
        }
        CHECK(keys[0] == base && backs[0] == base+8);
    }
    return 0;
}

// Page hits, page misses, sparse fallback, malformed keys and transitions
// must all retain the same corners, including the resident triangle links.
static int check_face_pages() {
    const char* option = "NICO_R3D_FACE_PAGES";
    CHECK(setting("", "NICO_R3D_MOTION_TRIANGLES"));
    CHECK(setting("", "NICO_R3D_LINK_TRIPLES"));
    CHECK(setting("", "NICO_R3D_FAST_LINKS"));
    for (bool batch : {false, true}) {
        CHECK(setting("0", option));
        model3_motion::VertexMotion ordinary;
        CHECK(setting("1", option));
        model3_motion::VertexMotion paged;
        for (auto m : {&ordinary, &paged}) {
            m->prefer_triangle_index();
            if (batch) m->prefer_batch_triangles();
            m->prefer_fast_links();
            m->keep_links = true;
        }
        for (unsigned frame = 1; frame < 22; ++frame) {
            Scene scene;
            std::vector<uint64_t> keys, backs;
            auto tri = [&](uint64_t key, bool hidden, float x) {
                for (unsigned c = 0; c < 3; ++c) {
                    (hidden ? backs : keys).push_back(key + c);
                    (hidden ? scene.backs : scene.vertices).push_back(Vertex{{x, float(c), -400}});
                }
            };
            for (unsigned i = 0; i < 256; ++i) {
                uint32_t hi = frame % 7 == 0 ? i : (i < 128 ? 0u : ~0u);
                const uint64_t key = (uint64_t(hi) << 32) | ((i & 1) << 31) | (i << 3);
                bool hidden = (i + frame) % 4 == 1;
                if ((frame + i) % 13 == 0) continue;
                tri(key, hidden, float(frame));
                if ((frame + i) % 3) tri(key + 3, hidden, 5.f + frame);
                if (i % 5 == 0) tri(key, !hidden, 30.f);
            }
            tri(~uint64_t(7), false, 4.f);
            tri(~uint64_t(7) + 3, false, 6.f);
            if (frame == 5) keys[12] ^= 1;
            if (frame == 13) keys.pop_back();
            if (frame == 16) { scene = {}; keys.clear(); backs.clear(); }
            Scene reference = scene;
            ordinary.rigid.begin_frame(frame, true);
            paged.rigid.begin_frame(frame, true);
            auto a = ordinary.link_vertices(reference, Instances{}, keys, backs, world);
            auto b = paged.link_vertices(scene, Instances{}, keys, backs, world);
            CHECK(a.total == b.total && a.visible == b.visible);
            CHECK(ordinary.indexed_triangles() == paged.indexed_triangles());
            CHECK(ordinary.links == paged.links);
            for (size_t i = 0; i < scene.vertices.size(); ++i)
                CHECK(!std::memcmp(reference.vertices[i].prev, scene.vertices[i].prev, sizeof(Vertex::prev)));
            for (size_t i = 0; i < scene.backs.size(); ++i)
                CHECK(!std::memcmp(reference.backs[i].prev, scene.backs[i].prev, sizeof(Vertex::prev)));
        }
    }
    // A game's own choice, and the launch setting over it.
    for (const char* value : {"", "0", "1"}) {
        CHECK(setting(value, option));
        model3_motion::VertexMotion chosen;
        CHECK(chosen.face_pages() == (*value == '1'));
        chosen.prefer_face_pages();
        CHECK(chosen.face_pages() == (*value != '0'));
    }
    CHECK(setting("", option));
    return 0;
}

// A heavy scene is linked in parts beside each other: the same corners as one
// by one, wherever an instance or the two lists are cut
static int check_heavy() {
    for (const char* option : {"NICO_R3D_MOTION_TRIANGLES", "NICO_R3D_LINK_TRIPLES", "NICO_R3D_FAST_LINKS", "NICO_R3D_FACE_PAGES"})
        CHECK(setting("", option));
    model3_motion::VertexMotion one, parts;
    parts.prefer_triangle_index(), parts.prefer_batch_triangles(), parts.prefer_fast_links(), parts.prefer_face_pages();
    parts.keep_links = true;
    const float camera[3] = {};
    for (unsigned frame = 1; frame <= 5; ++frame) {
        Scene a;
        std::vector<uint64_t> keys, backs;
        Instances instances(1);
        for (auto m : {&one, &parts}) m->rigid.begin_frame(frame, true);
        // (the lists' sizes, so where the parts begin, change with each frame)
        const unsigned drawn = 24001 + 400 * frame, total = drawn + 9000 - 100 * frame;
        for (unsigned t = 0; t < total; ++t) {
            const uint32_t id = t / 700 + 1;
            auto& list = t < drawn ? a.vertices : a.backs;
            auto& ids = t < drawn ? keys : backs;
            for (unsigned c = 0; c < 3; ++c) {
                const float x = float(t % 97) + float(c) + (t % 5 ? 0.25f * float(frame) : 0.0f) + (t % 501 == 7 ? 900.0f * float(frame) : 0.0f);
                list.push_back(Vertex{{x, float(c), -300 - float(t % 31)}, {}, t % 3 != 0 || c != 1});
                ids.push_back(uint64_t(id) << 32 | uint64_t(t % 700) << 3 | c);
            }
        }
        for (uint32_t id = 1; id <= total / 700 + 1; ++id) {
            Instance in = id % 11 == 3 && frame % 2 ? turned : straight;
            in.key = id;
            instances[0].push_back(in);
            const float origin[3] = {float(id), 0, -300};
            if (id % 4 == 1)
                for (auto m : {&one, &parts}) m->rigid.observe(id, 1000 + id, origin, straight.axes, straight.axes, camera);
        }
        Scene b = a;
        const auto u = one.link_vertices(a, instances, keys, backs, world);
        const auto v = parts.link_vertices(b, instances, keys, backs, world);
        CHECK(parts.indexed_triangles() && !one.indexed_triangles());
        CHECK(u.visible == v.visible && u.total == v.total && (frame == 1 || u.total > 1000));
        CHECK(parts.links.size() == (frame == 1 ? 0 : total));   // (the first has none to go by)
        for (size_t i = 0; i < 3 * size_t(total); ++i) {
            const Vertex& p = i < keys.size() ? a.vertices[i] : a.backs[i - keys.size()];
            const Vertex& q = i < keys.size() ? b.vertices[i] : b.backs[i - keys.size()];
            CHECK(!std::memcmp(p.prev, q.prev, sizeof(p.prev)));
            const uint32_t link = frame == 1 ? ~0u : parts.links[i / 3];
            CHECK(link == ~0u || (link >> i % 3 & 1) == unsigned(std::memcmp(q.prev, q.pos, sizeof(q.pos)) != 0));
        }
    }
    return 0;
}

int main() {
    CHECK(!check_face_pages());
    CHECK(!check_mesh_links());
    CHECK(!check_heavy());
    const char* key = "NICO_R3D_FAST_LINKS";
    CHECK(setting("", key));
    model3_motion::VertexMotion plain;
    CHECK(!plain.fast_links());
    model3_motion::VertexMotion preferred;
    // Each builder remembers its own launch setting, even if setup runs twice.
    CHECK(setting("0", key));
    preferred.prefer_fast_links();
    preferred.prefer_fast_links();
    CHECK(preferred.fast_links() && !preferred.batch_triangles() && !plain.fast_links());
    for (const char* value : {"unknown", "0", "1"}) {
        CHECK(setting(value, key));
        model3_motion::VertexMotion configured;
        CHECK(setting("", key));
        configured.prefer_fast_links();
        configured.prefer_fast_links();
        CHECK(configured.fast_links() == (*value == '1'));
    }
    CHECK(setting("unknown", key) && !model3_motion::VertexMotion{}.fast_links());
    for (const char* value : {"0", "1"}) {
        CHECK(setting(value, key));
        CHECK(!plain.fast_links() && model3_motion::VertexMotion{}.fast_links() == (*value == '1'));
        CHECK(!check_modes());
        CHECK(!changed_path(false, false) && !changed_path(false, true) && !changed_path(true, true));
    }
    return 0;
}
