#include "placement_index.h"
#include <array>
#include <cstdio>
#include <limits>
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #c); return 1; } } while (0)

using namespace model3_world;
int main() {
    PlacementIndex tracker(0.5f);
    const PlacementSample a{0x123400,0x123500,0,{2,3,4},{1,1,1},{1,0,0,0,1,0,0,0,1}};
    auto b = a;
    b.index = 1;
    b.xyz[0] = 5;
    std::array<PlacementSample,2> both{a,b};
    std::vector<NicoSceneryInstance> rows;
    for (int i = 1; i <= 7; ++i) {
        tracker.update(i, false, true, both, rows);
        tracker.update(i, false, true, both, rows);
        CHECK(rows.empty());
    }
    tracker.update(8, false, true, both, rows);
    CHECK(rows.size() == 2 && rows[0].id != rows[1].id && rows[1].observations == 8);
    const uint64_t id = rows[0].id, other = rows[1].id;
    CHECK(rows[0].transform[9] == 2 && rows[1].transform[9] == 5);
    std::swap(both[0], both[1]);
    both[0].index = 0;
    both[1].index = 1;
    both[1].xyz[0] += 0.25f;
    tracker.update(9, false, true, both, rows);
    CHECK(rows[0].id == id && rows[0].model_index == 1);
    CHECK(rows[1].id == other && rows[1].model_index == 0);
    CHECK(rows[0].transform[9] == 2);  // anchor has not drifted
    tracker.update(10, false, false, {}, rows);  // extrapolation
    tracker.update(13, false, true, both, rows); // missing builds
    CHECK(tracker.stats.returned == 0 && rows[0].previous == 9);
    tracker.update(14, false, true, {&a,1}, rows);
    CHECK(rows[1].model_index == UINT32_MAX && rows[1].last == 13);
    tracker.update(130, false, true, both, rows);
    CHECK(rows[1].id == other && rows[1].previous == 13 && rows[1].flags == NICO_INSTANCE_RETURNED);
    CHECK(rows[0].flags == 0 && tracker.stats.returned == 1);
    tracker.update(370, false, true, {}, rows);
    CHECK(rows.size() == 2 && !tracker.stats.active);
    tracker.update(371, false, true, both, rows);
    CHECK(rows.empty() && tracker.stats.expired == 2);

    // Two observations competing for one old anchor, even when they are
    // farther apart than the radius. Neither may claim its identity.
    for (int i = 400; i < 408; ++i) tracker.update(i, false, true, {&a,1}, rows);
    CHECK(rows.size() == 1 && rows[0].id != id);
    both = {a,a};
    both[1].index = 1;
    both[0].xyz[0] -= .4f;
    both[1].xyz[0] += .4f;
    tracker.update(408, false, true, both, rows);
    CHECK(!tracker.stats.active && tracker.stats.ambiguous == 2);
    both[0].xyz[0] = both[1].xyz[0];
    tracker.update(409, false, true, both, rows);
    CHECK(!tracker.stats.active && tracker.stats.ambiguous == 2);
    auto scene = tracker.world();
    tracker.update(410,true,true,{&a,1},rows);
    CHECK(rows.empty() && tracker.world() != scene);
    scene = tracker.world();
    tracker.update(1,false,true,{&a,1},rows);
    CHECK(tracker.world() != scene && rows.empty());

    // A match just inside the anchor radius can fall outside the same
    // radius in the displayed world. It must not refresh the old track.
    for (int i=1; i<=8; ++i) tracker.update(i,i==1,true,{&a,1},rows);
    CHECK(rows.size() == 1);
    const auto held = rows[0].id;
    tracker.update(9,false,true,{&a,1},rows,[](const auto&, const auto&, float){ return false; });
    CHECK(tracker.stats.rejected == 1 && !tracker.stats.active && tracker.size() == 1);
    CHECK(rows[0].last == 8 && rows[0].model_index == UINT32_MAX);
    tracker.update(10,false,true,{&a,1},rows);
    CHECK(rows[0].id == held && rows[0].observations == 9 && tracker.stats.returned == 1);

    // Distinct scale and rotation at the very same origin.
    auto scaled = a, turned = a;
    scaled.index = 1;
    scaled.scale[0] = 2;
    turned.index = 2;
    turned.axes[0] = turned.axes[8] = -1;
    PlacementSample variants[] = {a,scaled,turned};
    for (int i=1; i<10; ++i) tracker.update(i,i==1,true,variants,rows);
    CHECK(tracker.stats.active == 3 && rows.size() == 3);
    CHECK(rows[0].id != rows[1].id && rows[0].id != rows[2].id && rows[1].id != rows[2].id);
    CHECK(rows[1].transform[0] == 2 && rows[2].transform[8] == -1);
    auto ram = a, invalid = a;
    ram.model = 125;
    invalid.xyz[0] = std::numeric_limits<float>::quiet_NaN();
    PlacementSample bad[] = {ram, invalid};
    tracker.update(10,false,true,bad,rows);
    CHECK(!tracker.stats.active && tracker.stats.rejected == 2);
    PlacementIndex bounded(.5f,240,1);
    bounded.update(1,false,true,variants,rows);
    CHECK(bounded.size() == 1 && bounded.stats.full == 2);
    bounded.update(6,false,true,{},rows);
    CHECK(bounded.size() == 0);
    // The full history applies until the index is over half full.
    PlacementSample extra = a;
    extra.companion = true;
    PlacementIndex room(.5f,240,2);
    for (int i=1;i<=8;++i) room.update(i,i==1,true,{&extra,1},rows);
    room.update(100,false,true,{},rows);
    CHECK(rows.size()==1);
    // With pressure, retain as many frames as observations, unless
    // this copy has ever appeared in the primary world.
    PlacementIndex mixed(.5f,240,1);
    for (int i=1;i<=8;++i) mixed.update(i,i==1,true,{&extra,1},rows);
    CHECK(rows.size()==1);
    const auto transient = rows.front().id;
    mixed.update(16,false,true,{},rows);
    CHECK(rows.size()==1 && rows.front().id==transient);
    mixed.update(17,false,true,{},rows);
    CHECK(rows.empty());
    for (int i=18;i<=25;++i) mixed.update(i,false,true,{&extra,1},rows);
    CHECK(rows.size()==1 && rows.front().id!=transient);
    const auto promoted = rows.front().id;
    mixed.update(26,false,true,{&a,1},rows);
    CHECK(rows.size()==1 && rows.front().id==promoted && mixed.stats.active==1);
    mixed.update(27,false,true,{&extra,1},rows);
    CHECK(rows.front().id==promoted);
    mixed.update(28,false,true,{},rows);
    mixed.update(220,false,true,{&extra,1},rows);
    CHECK(rows.size()==1 && rows.front().id==promoted && mixed.stats.returned==1);
    // Two indistinguishable copies in separate views must not share an ID.
    extra.index=1;
    PlacementSample overlap_views[] = {a,extra};
    mixed.update(221,false,true,overlap_views,rows);
    CHECK(mixed.stats.active==0 && mixed.stats.ambiguous==2 && rows.size()==1);
    puts("Placement index OK");
}
