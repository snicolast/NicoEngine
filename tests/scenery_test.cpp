#include "frame/scenery.h"
#include "frame/rigid_mesh.h"
#include <cstdio>
#include <limits>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED %d %s\n", __LINE__, #x); return 1; } } while (0)
using namespace nico;

static constexpr uint32_t quad = 1u << 30, flip = 1u << 31;
static constexpr uint32_t model = 0x123456;

struct Sample {
    Frame f;
    std::shared_ptr<FrameInstances> ids = std::make_shared<FrameInstances>();
    std::shared_ptr<MeshFrame> mesh = std::make_shared<MeshFrame>();

    Sample(std::shared_ptr<const MeshStore> bank, uint64_t number, uint64_t world = 1) {
        f.number = number;
        f.views.emplace_back().role = View::Role::World;
        ids->world = world;
        ids->display[0] = ids->display[4] = 0;
        ids->display[1] = 1;
        ids->display[3] = -1;
        ids->display[9] = 10;
        mesh->store = bank;
        mesh->count = 12;
    }

    void add(uint64_t id, bool present = true) {
        auto& e = ids->entries.emplace_back();
        e.id = id;
        e.last = f.number - !present;
        e.model = model;
        e.model_index = NO_INDEX;
        e.transform[0] = 2;
        e.transform[4] = e.transform[8] = 1;
        e.transform[9] = float(id);
        e.transform[10] = 3;
        if (!present) return;
        const auto slot = uint32_t(f.models.size());
        e.model_index = slot;
        auto& m = f.models.emplace_back();
        m.id = model;
        m.opaque = {slot*12, 6};
        m.translucent = {slot*12+6, 3};
        m.culled = {slot*12+9, 3};
        f.vertices.resize(f.vertices.size() + 12);
        mesh->poses.emplace_back().current[9] = float(id + f.number);
        mesh->triangles.insert(mesh->triangles.end(), {
            {0, slot, ~0u}, {quad, slot, 7}, {0, slot, 0}, {8 | flip, slot, 0}});
    }
    bool send(Scenery& scene) {
        if (!ids->bind(f)) return false;
        f.mesh = mesh;
        f.instances = ids;
        scene.update(f);
        return true;
    }
};

int main() {
    auto bank = std::make_shared<MeshStore>();
    for (int i = 0; i < 12; ++i) bank->corners[i] = {};
    bank->corners[3].pos[1] = 12;
    // Join the original scene, before the host receives it. The second
    // copy is independent even if the first needs literal vertices.
    Sample live(bank, 10);
    live.add(7);
    live.add(9);
    live.add(11, false);
    live.f.mesh = live.mesh;
    auto& entries = live.ids->entries;
    entries[0].flags = NICO_INSTANCE_RETURNED;
    auto linked = [&] {
        link_rigid(live.f, *live.ids);
        return entries[0].flags;
    };
    CHECK(linked() == (NICO_INSTANCE_RETURNED | NICO_INSTANCE_RIGID));
    CHECK(entries[1].flags == NICO_INSTANCE_RIGID && !entries[2].flags);
    CHECK(entries[0].transform[9] == 7 && live.mesh->poses[0].current[9] == 17);
    CHECK(live.ids->bind(live.f));
    unsigned parts = 0;
    live.ids->for_each_part([&](const NicoSceneryInstance& e, Range o, Range t, Range b) {
        if ((e.flags & NICO_INSTANCE_RIGID) && o.count == 6 && t.count == 3 && b.count == 3) ++parts;
    });
    CHECK(parts == 2);
    for (const auto& bad : {NicoMeshTriangle{NO_INDEX, 0, 0}, {12, 0, 0}, {1, 0, 0}, {8, 1, 0},
                            {8, 2, 0}, {8, 0, 8}}) {
        live.mesh->triangles[3] = bad;
        CHECK(linked() == NICO_INSTANCE_RETURNED && entries[1].flags == NICO_INSTANCE_RIGID);
    }
    live.mesh->triangles[3] = {8 | flip, 0, 0};
    live.mesh->poses[0].current[9] = std::numeric_limits<float>::infinity();
    CHECK(linked() == NICO_INSTANCE_RETURNED);
    live.mesh->poses[0].current[9] = 17;
    live.f.models[0].opaque.first = NO_INDEX - 2;
    CHECK(linked() == NICO_INSTANCE_RETURNED);
    live.f.models[0].opaque.first = 0;
    CHECK(linked() & NICO_INSTANCE_RIGID);
    ++live.f.number;
    CHECK(linked() == NICO_INSTANCE_RETURNED && !entries[1].flags);
    --live.f.number;
    CHECK(linked() & NICO_INSTANCE_RIGID);
    live.f.mesh.reset();
    CHECK(linked() == NICO_INSTANCE_RETURNED && !entries[1].flags);

    Scenery s;
    Sample a(bank, 10);
    a.add(7);
    a.add(9);
    CHECK(a.send(s));
    CHECK(s.objects().size() == 2 && s.mesh_count() == 1);
    CHECK(s.find(7) && s.find(9) && s.find(7)->mesh == s.find(9)->mesh);
    CHECK(s.find(7)->world[0] == 0 && s.find(7)->world[1] == 2 && s.find(7)->world[3] == -1);
    CHECK(s.find(7)->world[9] == 7 && s.find(7)->world[10] == 7 && s.find(9)->world[10] == 9);
    const auto box = s.find(7)->bounds();
    CHECK(box.centre[0] == 1 && box.half[0] == 6 && box.centre[1] == 7 && box.half[1] == 0);
    CHECK(s.find(7)->view[9] == 17 && s.find(9)->view[9] == 19);
    const auto* shape = s.find(7)->mesh.get();
    CHECK(s.find(7)->submitted == 4 && shape->triangles == 3 && shape->end() == 12);
    int count = 0;
    shape->for_each_polygon([&](const NicoMeshCorner* p, int n) {
        if (n == 4 && p[3].pos[1] == 12) ++count;
        if (n == 3 && p == bank->corners.get()+8) ++count;
    });
    CHECK(count == 2);

    Sample b(bank, 11);
    b.add(9);
    b.add(7, false);
    b.ids->display[9] = 23;
    std::swap(b.mesh->triangles.front(), b.mesh->triangles.back());
    b.mesh->triangles.front().corner ^= flip;
    CHECK(b.send(s) && s.mesh_count() == 1 && s.find(7) && s.find(9));
    CHECK(!s.find(7)->in_scene() && s.find(7)->world[9] == 20 && s.find(7)->view[9] == 0);
    CHECK(s.find(9)->slot == 0 && s.find(9)->view[9] == 20 && s.find(9)->mesh.get() == shape);
    b.mesh->triangles.back().corner = 4;
    CHECK(b.send(s) && s.mesh_count() == 2 && s.find(7)->mesh != s.find(9)->mesh);

    Sample c(bank, 12);
    c.add(7);
    CHECK(c.send(s) && s.find(7) && s.find(7)->mesh.get() == shape && !s.find(9) && s.mesh_count() == 1);
    Sample uncertain(bank, 13);
    uncertain.add(7, false);
    uncertain.f.models.emplace_back().id = model;
    CHECK(uncertain.send(s) && s.find(7) && s.find(7)->ambiguous && !s.find(7)->in_scene());
    // The two retained copies are at (7,7,0) and (7,9,0). One unassigned
    // instance near only the first. Measure through a rotated view and eye.
    Scenery sites;
    CHECK(a.send(sites));
    Sample two(bank, 11);
    two.add(7, false);
    two.add(9, false);
    two.add(11);
    auto& view = two.f.views[0];
    view.eye[0] = 9;
    view.world_axes[0] = view.world_axes[4] = 0;
    view.world_axes[1] = -1;
    view.world_axes[3] = 1;
    auto& loose = two.f.models.emplace_back();
    loose.id = model;
    loose.origin[0] = 7.09f;
    loose.origin[1] = 2;
    CHECK(two.send(sites));
    auto check_sites = [&](float scale, bool first, bool second) {
        sites.update(two.f, scale);
        return sites.find(7) && sites.find(9) && sites.uncertain(7) == first && sites.uncertain(9) == second &&
               sites.find(7)->ambiguous == first && sites.find(9)->ambiguous == second &&
               !sites.find(11)->ambiguous && two.ids->unresolved(model);
    };
    CHECK(check_sites(1, true, false));
    loose.origin[0] = 8;
    CHECK(check_sites(1, false, false));
    CHECK(check_sites(10, true, true));  // on both boundaries
    CHECK(check_sites(0, true, true));    // unknown scale
    loose.origin[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(check_sites(1, true, true));
    loose.origin[0] = 20;
    two.f.views.emplace_back().role = View::Role::World;
    loose.view = 1;
    CHECK(check_sites(1, true, true));
    loose.view = 0;
    two.f.views[0].world_axes[1] = 0;
    CHECK(check_sites(1, true, true));
    sites.clear();
    CHECK(!sites.uncertain(7) && sites.world_view() == NO_INDEX);
    // The editor's choice gives way to the user's
    auto option = [](const char* value) {
#ifdef _WIN32
        _putenv_s(PlacementViews::OPTION, value);
#else
        *value ? setenv(PlacementViews::OPTION, value, 1) : unsetenv(PlacementViews::OPTION);
#endif
    };
    option("0");
    PlacementViews::prefer();
    CHECK(!PlacementViews::requested());
    option("");
    CHECK(!PlacementViews::requested());
    PlacementViews::prefer();
    CHECK(PlacementViews::requested());
    option("");
    // A companion can precede the world. Its own eye and axes do
    // not describe the world, but its slots and draw ranges are real.
    Scenery joint;
    CHECK(a.send(joint));
    Sample companion(bank, 11);
    companion.add(7, false);
    companion.add(9);
    companion.f.views.resize(4);
    auto& side = companion.f.views[0];
    side.role = View::Role::WithWorld;
    side.eye[0] = -1000;
    companion.f.views[1].role = View::Role::World;
    companion.f.views[1].eye[0] = 2;
    companion.f.views[2].role = View::Role::Overlay;
    companion.f.views[3].role = View::Role::Backdrop;
    auto& unassigned = companion.f.models.emplace_back();
    unassigned.id = model;
    unassigned.origin[0] = 5;
    unassigned.origin[1] = 7;
    companion.f.mesh = companion.mesh;
    companion.f.instances = companion.ids;
    CHECK(companion.ids->bind(companion.f));
    auto inspect = [&] { joint.update(companion.f, 1, true); };
    inspect();
    CHECK(joint.world_view() == 1 && joint.find(9) && joint.find(9)->slot == 0);
    CHECK(joint.find(7) && joint.find(7)->ambiguous && !companion.ids->unresolved(model));
    unassigned.origin[0] = 15;
    inspect();
    CHECK(!joint.uncertain(7));
    unassigned.origin[0] = 5;
    for (uint32_t i : {2u, 3u}) {
        unassigned.view = i;
        inspect();
        CHECK(!joint.uncertain(7));
    }
    unassigned.view = 0;
    companion.f.models.front().view = 1;
    side.layer = 2;
    inspect();
    CHECK(!joint.uncertain(7));
    side.layer = 0;
    inspect();
    CHECK(joint.uncertain(7));
    CHECK(!PlacementViews(companion.f, false).includes(0));
    companion.f.views[1].role = View::Role::Overlay;
    inspect();
    CHECK(!joint.find(9) && joint.world_view() == NO_INDEX);
    Sample gap(bank, 15);
    gap.add(7, false);
    CHECK(gap.send(s) && !s.find(7) && !s.mesh_count());
    Sample old(bank, 9);
    old.add(7, false);
    CHECK(c.send(s) && old.send(s) && !s.find(7));
    Sample reset(bank, 13, 2);
    reset.add(7, false);
    CHECK(c.send(s) && reset.send(s) && !s.find(7));
    Sample other(std::make_shared<MeshStore>(), 13);
    other.add(7, false);
    CHECK(c.send(s) && other.send(s) && !s.find(7));

    Sample smaller(bank, 13);
    smaller.add(7, false);
    smaller.mesh->count = 8;
    CHECK(c.send(s) && smaller.send(s) && !s.find(7));
    Sample no_draw(bank, 13);
    no_draw.add(7, false);
    no_draw.mesh.reset();
    CHECK(c.send(s) && no_draw.send(s) && s.find(7) && !s.find(7)->in_scene());
    Sample literal(bank, 14);
    literal.add(7);
    literal.mesh.reset();
    CHECK(literal.send(s) && !s.find(7));
    for (const auto& bad : {NicoMeshTriangle{NO_INDEX, 0, 0}, {12, 0, 0}, {1, 0, 0}, {8 | quad, 0, 0},
                            {8, 1, 0}, {8, 0, 8}}) {
        CHECK(a.send(s) && s.find(7));
        Sample invalid(bank, 11);
        invalid.add(7);
        invalid.add(9);
        invalid.mesh->triangles[3] = bad;
        CHECK(invalid.send(s) && !s.find(7) && s.find(9) && s.find(9)->mesh->triangles == 3);
    }
    c.mesh->poses[0].current[0] = std::numeric_limits<float>::infinity();
    CHECK(c.send(s) && !s.find(7));
    c.mesh->poses[0].current[0] = 1;
    c.f.models[0].opaque.first = NO_INDEX - 2;
    CHECK(c.send(s) && !s.find(7));
    Sample nan(bank, 13);
    nan.add(7);
    nan.ids->display[1] = std::numeric_limits<float>::quiet_NaN();
    CHECK(nan.send(s) && !s.find(7));
    CHECK(a.send(s) && s.find(9));
    Sample duplicate(bank, 11);
    duplicate.add(7);
    duplicate.add(7);
    CHECK(duplicate.send(s) && !s.find(7) && s.objects().empty());
    CHECK(a.send(s) && s.find(9));
    s.update(Frame{});
    CHECK(!s.world() && s.objects().empty() && !s.mesh_count());
    std::puts("Scenery OK");
}
