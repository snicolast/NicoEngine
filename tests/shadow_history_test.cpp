#include "render/shadow_history.h"
#include <cstdio>
#include <cmath>

using namespace nico;
using namespace nico::sun_history;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::fprintf(stderr, "FAILED %d %s\n", __LINE__, #x);                                                      \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

struct Example {
    History history;
    R3DScene scene;
    R3DViewport world{};
    float lens[4] = {1, 1, 0, 0}, light[3] = {.8f, .6f, 0};
    uint64_t serial = 0, last = 100, reference = 1;
    bool ambiguous = false;
    uint32_t confidence = 30;
    Example() {
        world.world = world.casts = true;
        world.world_axes[0] = world.world_axes[4] = world.world_axes[8] = 1;
        world.opaque_count = 3;
        world.back_count = 3;
        scene.vertices.resize(6);
        scene.backs.resize(3);
        // Front and back deliberately change order in the viewer.
        scene.mesh_order = {1, 0, 0};
        for (auto* list : {&scene.vertices, &scene.backs}) {
            int i = 0;
            for (auto& p : *list) {
                p.flags = R3D_WORLD | R3D_TRANSLATOR;
                p.color = ~0u;
                p.pos[0] = i % 3 == 1 ? 16.f : 13.f;
                p.pos[1] = i % 3 == 2 ? 6.f : 3.f;
                p.pos[2] = list == &scene.vertices ? -10.f : -11.f;
                ++i;
            }
        }
    }
    void step(uint64_t n, bool present, bool cut = false, float shift = 0) {
        Frame base;
        base.number = scene.frame = n;
        base.views.emplace_back().role = View::Role::World;
        auto data = std::make_shared<FrameInstances>();
        data->world = reference;
        data->display[9] = shift;
        if (present) last = n;
        // Eight other measured placements establish a world.
        for (uint32_t j = 0; j < 9; ++j) {
            auto& e = data->entries.emplace_back();
            e.id = j + 1;
            e.first = 1;
            e.observations = confidence;
            e.model = 0x200000 + j;
            e.model_index = NO_INDEX;
            e.last = j ? n : last;
            if (!j && !present) continue;
            e.model_index = uint32_t(base.models.size());
            auto& m = base.models.emplace_back();
            m.id = e.model;
            if (!j) {
                m.opaque = {3, 3};
                m.culled = {0, 3};
            }
        }
        if (ambiguous) base.models.emplace_back().id = 0x200000;
        if (!data->bind(base)) std::abort();
        scene.instances = data;
        history.update(scene, world, ++serial, lens, light, 100, 1, cut);
    }
};

int main() {
    Example a;
    a.step(100, true);
    CHECK(a.history.vertices.empty());
    a.world.camera[0] = 2;
    a.step(101, false, false, 1);
    CHECK(a.history.vertices.size() == 6 && a.history.stats.objects == 1);
    CHECK(a.history.vertices[0].pos[0] == 12 && a.history.vertices[0].prev[0] == 13);
    CHECK(a.history.vertices[3].pos[2] == -11 && a.scene.vertices.size() == 6 && a.scene.backs.size() == 3);
    a.step(101, false, false, 1);
    CHECK(a.history.vertices.size() == 6 && a.history.vertices[0].prev[0] == 12);
    a.step(102, true);
    CHECK(a.history.vertices.empty() && a.history.stats.returned == 1);

    Example visible;
    visible.step(100, true);
    visible.world.camera[0] = 7;
    visible.step(101, false);
    CHECK(!visible.history.stats.objects && visible.history.stats.blocked == 1);
    visible.world.camera[0] = 0;
    visible.step(102, false);
    CHECK(visible.history.vertices.empty()); // cannot resurrect it with a pan

    Example shadow;
    shadow.step(100, true);
    shadow.light[0] = -.8f;
    shadow.step(101, false);
    CHECK(shadow.history.stats.miss == 1 && shadow.history.vertices.empty());
    shadow.light[0] = .8f;
    shadow.step(102, false);
    CHECK(shadow.history.vertices.size() == 6);
    shadow.step(103, false, true);
    CHECK(shadow.history.vertices.empty());

    for (auto flags :
         {R3D_ACTOR, R3D_CAR, R3D_ALPHA_TEST, R3D_CASTS_NO_SHADOW, R3D_DUST, R3D_TEX_ALPHA, R3D_LOD_FADE}) {
        Example x;
        for (auto* list : {&x.scene.vertices, &x.scene.backs})
            for (auto& v : *list) v.flags |= flags;
        x.step(100, true);
        x.step(101, false);
        CHECK(x.history.vertices.empty());
    }
    Example muted;
    muted.step(100, true);
    CHECK(muted.history.decision(1).reason == Reason::Ordinary);
    muted.step(101, false);
    CHECK(muted.history.decision(1).reason == Reason::Candidate && muted.history.decision(1).submitted == 2);
    muted.scene.muted_instances = {1};
    muted.step(101, false);
    CHECK(muted.history.decision(1).reason == Reason::Hidden && muted.history.vertices.empty());
    muted.scene.muted_instances.clear();
    muted.step(101, false);
    CHECK(muted.history.decision(1).submitted == 2 && muted.history.vertices.size() == 6);

    Example skip;
    skip.scene.muted_instances = {1};
    skip.step(100, true);
    skip.scene.muted_instances.clear();
    skip.step(101, false);
    CHECK(skip.history.vertices.empty());

    Example low;
    low.confidence = 23;
    low.step(100, true);
    low.step(101, false);
    CHECK(low.history.vertices.empty());
    Example unsafe;
    unsafe.step(100, true);
    unsafe.ambiguous = true;
    unsafe.step(101, false);
    unsafe.ambiguous = false;
    unsafe.step(102, false);
    CHECK(unsafe.history.vertices.empty());
    Example changed;
    changed.step(100, true);
    changed.reference++;
    changed.step(101, false);
    CHECK(changed.history.vertices.empty());
    Example gap;
    gap.step(100, true);
    gap.step(113, false);
    CHECK(gap.history.vertices.empty());
    Example age;
    age.step(100, true);
    for (int i = 101; i <= 340; ++i) age.step(i, false);
    CHECK(age.history.vertices.size() == 6);
    age.step(341, false);
    CHECK(age.history.vertices.empty());
    Example high;
    high.world.ground = -50;
    high.step(100, true);
    high.step(101, false);
    CHECK(high.history.vertices.empty());
    Example tower;
    tower.world.ground = -50;
    for (auto& v : tower.scene.vertices) v.surface = R3D_SURFACE_UNCLIPPED_CASTER;
    tower.step(100, true);
    tower.step(101, false);
    CHECK(tower.history.vertices.size() == 3);
    Example bad;
    bad.step(100, true);
    bad.scene.mesh_order.pop_back();
    bad.step(101, false);
    CHECK(bad.history.vertices.empty());
    std::puts("Shadow history OK");
}
