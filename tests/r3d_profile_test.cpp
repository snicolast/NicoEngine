// Counters and image attribution without a Vulkan device.
#include "model3/scene/r3d_scene_profile.h"
#include "model3/scene/r3d_world.h"
#include "render/r3d_profile.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #x); return 1; } } while (0)

static int runs() {
    using namespace model3_mesh;
    DrawList list;
    std::vector<std::vector<R3DInstance>> views(2);
    auto add = [&](uint32_t id, uint32_t view = 0) -> Draw& {
        auto& d = list.draws.emplace_back();
        d.mesh = id;
        d.viewport = view;
        d.instance = uint32_t(views[view].size());
        views[view].emplace_back().opaque[1] = 6;
        return d;
    };
    CHECK(measure_reuse(list, views).runs == 0);
    for (auto id : {0,0,0,0,1,2,2,2,3,0,0}) add(id);
    auto r = measure_reuse(list, views);
    CHECK(r.cached == 11 && r.unique == 4 && r.opaque == 11);
    CHECK(r.runs == 3 && r.grouped == 9 && r.longest == 4);

    add(0, 1);
    add(0, 1).tex_x = 32;
    add(0, 1).page = 1;
    add(0, 1).color_table = 7;
    add(0, 1).alpha = 0.5f;
    add(0, 1);
    add(no_mesh, 1);
    add(0, 1);
    add(0, 1);
    views[1].back().trans[1] = 3;   // also in the translucent pass
    add(0, 1);
    add(0, 1);
    views[1].back().opaque[1] = 0;   // invisible
    add(0, 1);
    r = measure_reuse(list, views);
    CHECK(r.cached == 22 && r.unique == 4 && r.opaque == 20);
    CHECK(r.runs == 3 && r.grouped == 9 && r.longest == 4);
    return 0;
}

static int images() {
    using namespace nico::profile;
    CHECK(elapsed_ticks(0xfffffff0, 3, 32) == 19);
    CHECK(elapsed_ticks(~uint64_t(0), 1, 64) == 2);
    CHECK(elapsed_ticks(1, 2, 0) == 0);

    RenderProfile log;
    CHECK(log.enabled());
    log.resolve();   // no previous image
    auto* image = log.begin(42, 7, 800, 600);
    image->vertices = 2048;
    image->count(Pass::Opaque);
    image->count(Pass::Trans);
    image->count(Pass::Trans);
    log.end();
    ++image->repeats;
    log.resolve({1234, 1, 2, 3, 4, 5, true});
    log.resolve();
    image = log.begin(42, 7, 640, 480);   // another image of the same game frame
    image->count(Pass::Compose);
    log.end();
    log.resolve();   // no timestamps available
    std::ifstream input("r3d_profile_test.render.csv");
    std::string line;
    CHECK(std::getline(input, line));
    auto fields = [](std::string row) {
        std::istringstream in(row);
        std::vector<std::string> v;
        for (std::string item; std::getline(in, item, ',');) v.push_back(item);
        return v;
    };
    auto names = fields(line);
    for (int i = 0; i < 2; ++i) {
        CHECK(std::getline(input, line));
        auto values = fields(line);
        CHECK(values.size() == names.size());
        auto column = [&](const char* name) {
            for (size_t j = 0; j < names.size(); ++j)
                if (names[j] == name) return std::stoi(values[j]);
            return -1;
        };
        CHECK(column("frame") == 42 && column("width") == (i ? 640 : 800));
        CHECK(column("vertex_bytes") == (i ? 0 : 2048));
        CHECK(column("draws") == (i ? 1 : 3) && column("trans") == (i ? 0 : 2));
        CHECK(column("repeat_draws") == 1 - i && column("compose") == i);
        CHECK(column("gpu_valid") == 1 - i && column("gpu_ns") == (i ? 0 : 1234));
    }
    CHECK(!std::getline(input, line));
    return 0;
}

int main() {
    return runs() || images();
}
