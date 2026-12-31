#include "viewer/instance_inspector.h"
#include <cstdio>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED %d %s\n", __LINE__, #x); return 1; } } while (0)

using namespace nico;

// Same mesh on both sides of the road. Slots are reordered and recycled.
static Frame scene(uint64_t world, uint64_t number, uint32_t slot, bool expired = false) {
    Frame f;
    f.number = number;
    f.models.resize(3);
    f.vertices.resize(9);
    for (uint32_t i = 0; i < 3; ++i) {
        f.models[i].id = 0x123456;
        f.models[i].opaque = {3 * i, 3};
    }
    auto ids = std::make_shared<FrameInstances>();
    ids->world = world;
    auto entry = [&](uint64_t id, uint32_t i) {
        auto& e = ids->entries.emplace_back();
        e.id = id;
        e.model = f.models[0].id;
        e.model_index = i;
        e.last = number - (i == NO_INDEX);
    };
    if (!expired) entry(27, slot);
    entry(34, slot == 0 ? 1 : 0);
    if (ids->bind(f)) f.instances = ids;
    return f;
}

int main() {
    viewer::InstanceInspector inspector;
    auto a = scene(5, 100, 0);
    CHECK(a.instances);
    const auto hit = inspector.hit(a, 7, 0);
    CHECK(hit.key && hit.key->source == nico::inspection::Source::observations);
    CHECK(hit.key->session == 7 && hit.key->world == 5 && hit.key->item == 27);
    CHECK(!inspector.hit(a, 0, 0).key && inspector.hit(a, 7, -1).slot == -1);
    CHECK(!inspector.hit(a, 7, 2).key && inspector.hit(a, 7, 2).slot == 2);
    auto stale = a;
    ++stale.number;
    CHECK(!inspector.hit(stale, 7, 0).key);
    auto mesh = std::make_shared<MeshFrame>();
    mesh->poses.resize(1);
    mesh->store = std::make_shared<MeshStore>();
    mesh->count = 8;
    mesh->triangles.push_back({4, 0, ~0u});
    a.mesh = mesh;
    inspector.pick(a, 0);
    CHECK(inspector.id == 27 && inspector.index == 0 && inspector.backing.linked == 1);
    CHECK(!inspector.backing.resident(7) && inspector.backing.resident(8));
    inspector.mute();
    auto b = scene(5, 101, 1);
    inspector.sync(b);
    auto preview = b;
    inspector.apply(preview);
    CHECK(inspector.id == 27 && inspector.index == 1 && inspector.muted());
    CHECK(!preview.models[0].hidden && preview.models[1].hidden && !b.models[1].hidden);
    auto absent = scene(5, 102, NO_INDEX);
    inspector.sync(absent);
    inspector.apply(absent);
    CHECK(inspector.index == -1 && inspector.id == 27 && inspector.muted() && !absent.models[0].hidden);
    inspector.select(absent, 34);
    CHECK(inspector.index == 0 && !inspector.muted());
    inspector.select(absent, 27);
    CHECK(inspector.muted() && inspector.index == -1);
    inspector.sync(scene(5, 103, 0));
    CHECK(inspector.index == 0 && inspector.muted());
    inspector.sync(scene(5, 104, NO_INDEX, true));
    CHECK(inspector.lost && !inspector.id && inspector.hidden.empty());

    inspector.pick(a, 2);
    CHECK(!inspector.id && inspector.index == 2);
    inspector.mute();
    inspector.sync(b);
    CHECK(inspector.local_hidden.empty() && inspector.index == -1);
    inspector.pick(b, 2);
    inspector.mute();
    inspector.leave_frame();
    CHECK(inspector.index == -1 && inspector.local_hidden.empty());
    inspector.pick(b, 1);
    inspector.mute();
    inspector.sync(a);
    CHECK(inspector.lost && !inspector.id && inspector.hidden.empty());
    inspector.pick(b, 1);
    inspector.mute();
    inspector.sync(scene(6, 102, 1));
    CHECK(inspector.lost && !inspector.id && inspector.hidden.empty());
    // A mirrored, slightly skewed world. Recover the box centre in
    // original frame space and refuse absent geometry or uncertain sites.
    Scenery::Object site;
    View v;
    v.role = View::Role::World;
    v.world_axes[0] = -1;
    v.world_axes[1] = .005f;
    v.eye[0] = 10;
    Bounds target{};
    CHECK(!inspector.last_site(site, v, target));
    auto shape = std::make_shared<Scenery::Mesh>();
    shape->hi[0] = 2;
    site.mesh = shape;
    site.world[0] = site.world[4] = site.world[8] = 1;
    site.world[9] = 6;
    site.world[10] = 200;
    CHECK(inspector.last_site(site, v, target));
    CHECK(std::abs(target.centre[0] - 4.f) < 1e-5f && target.centre[1] == 200 && target.radius == 1.f);
    site.ambiguous = true;
    CHECK(!inspector.last_site(site, v, target));
    site.ambiguous = false;
    site.slot = 0;
    CHECK(!inspector.last_site(site, v, target));
    site.slot = NO_INDEX;
    v.world_axes[0] = 0;
    CHECK(!inspector.last_site(site, v, target));
    std::puts("Instance inspector OK");
}
