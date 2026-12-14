// Observes the original Real3D list. The renderer may split or combine
// these objects later. A run is a candidate for testing, never a GPU draw.
#pragma once
#include "r3d_draw_list.h"
#include "../../frame/profile_csv.h"
#include <unordered_set>

namespace model3_mesh {

struct Reuse {
    size_t cached = 0, unique = 0, opaque = 0, runs = 0, grouped = 0, longest = 0;
};

template<class Views>
Reuse measure_reuse(const DrawList& list, const Views& views) {
    Reuse r;
    std::unordered_set<uint32_t> seen;
    const Draw* prev = nullptr;
    size_t length = 0;
    for (const auto& d : list.draws) {
        if (d.mesh == no_mesh) {
            prev = nullptr;
            continue;
        }
        ++r.cached;
        seen.insert(d.mesh);
        const auto& in = views[d.viewport][d.instance];
        // Skip invisible and mixed/transparent instances. Every skipped
        // record breaks adjacency, even if the same mesh appears later.
        if (in.opaque[0] == in.opaque[1] || in.trans[0] != in.trans[1]) {
            prev = nullptr;
            continue;
        }
        ++r.opaque;
        if (prev && prev->mesh == d.mesh && prev->viewport == d.viewport &&
            prev->instance + 1 == d.instance && prev->page == d.page &&
            prev->tex_x == d.tex_x && prev->tex_y == d.tex_y &&
            prev->color_table == d.color_table && prev->alpha == d.alpha) {
            if (++length == 2) { ++r.runs; ++r.grouped; }
            ++r.grouped;
            if (length > r.longest) r.longest = length;
        } else {
            length = 1;
        }
        prev = &d;
    }
    r.unique = seen.size();
    return r;
}

class SceneProfile {
    static nico::profile::Csv* output() {
        static nico::profile::Csv csv(".scene.csv",
            "frame,mode,instances,cached,unique_meshes,repeated,opaque_candidates,runs,grouped,longest,"
            "ram,fallback,checked,mismatches,cache_meshes,cache_hits,vertices,backs,build_ns,walk_ns,models_ns,"
            "vertex_blocks,vertex_ns");
        return csv ? &csv : nullptr;
    }
    nico::profile::Csv* csv_ = output();
    uint64_t start_ = 0, walk_ = 0, models_ = 0, vertex_ = 0, blocks_ = 0;
    static bool time_vertices() {
        const char* value = std::getenv("NICO_R3D_PROFILE_VERTICES");
        return value && !std::strcmp(value, "1");
    }
    bool detail_ = csv_ && time_vertices();
public:
    void begin() {
        if (!csv_) return;
        models_ = vertex_ = blocks_ = 0;
        start_ = nico::profile::now();
    }
    void walked() { if (csv_) walk_ = nico::profile::now() - start_; }
    uint64_t start_model() const { return csv_ ? nico::profile::now() : 0; }
    void end_model(uint64_t t) { if (csv_) models_ += nico::profile::now() - t; }
    uint64_t start_vertices() const { return detail_ ? nico::profile::now() : 0; }
    void end_vertices(uint64_t t) {
        if (detail_) {
            vertex_ += nico::profile::now() - t;
            ++blocks_;
        }
    }
    template<class Views, class Scene>
    void finish(Mode mode, const DrawList& list, const Cache& cache, const Views& views, const Scene& scene) {
        if (!csv_) return;
        const auto elapsed = nico::profile::now() - start_;
        size_t instances = 0, ram = list.ram;
        for (const auto& v : views) {
            instances += v.size();
            if (mode == Mode::Off)
                for (const auto& in : v) ram += in.start < first_vrom;
        }
        const auto r = measure_reuse(list, views);
        csv_->row(list.frame, mode, instances, r.cached, r.unique, r.cached - r.unique, r.opaque, r.runs,
                  r.grouped, r.longest, ram, list.fallback, list.checked, list.mismatches, cache.size(),
                  cache.hits(), scene.vertices.size(), scene.backs.size(), elapsed, walk_, models_, blocks_, vertex_);
    }
};

} // namespace model3_mesh
