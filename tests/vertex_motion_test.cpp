// Exercise both Model 3 corner layouts without a renderer or game.
#include "vertex_motion.h"
#include <cstdio>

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

int main() {
    return check_pairs(false) || check_pairs(true) || check_scenery();
}
