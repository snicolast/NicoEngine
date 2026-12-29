#pragma once
#include "nico_frame.h"
#include "../api/nico_game_api.h"
#include <vector>
#include <algorithm>

namespace nico {

// Immutable after publication. Lookups are for individual picks and
// diagnostics, never a linear scan per vertex while drawing the scene.
struct FrameInstances {
    uint64_t world = 0;
    float display[12] = {1,0,0,0,1,0,0,0,1,0,0,0};   // anchor space to displayed world
    float position(const NicoSceneryInstance& e, unsigned axis) const {
        return position(e.transform + 9, axis);
    }
    float position(const float* origin, unsigned axis) const {
        return display[axis]*origin[0] + display[3+axis]*origin[1] +
               display[6+axis]*origin[2] + display[9+axis];
    }
    std::vector<NicoSceneryInstance> entries;

    const NicoSceneryInstance* find(uint64_t id) const {
        for (const auto& e : entries) if (e.id == id) return &e;
        return nullptr;
    }
    uint64_t at_model(uint32_t index) const {
        return index < ids.size() ? ids[index] : 0;
    }
    uint64_t at_source(uint32_t vertex) const {
        for (const auto& p : parts)
            if (p.opaque.has(vertex) || p.translucent.has(vertex) || p.culled.has(vertex)) return p.id;
        return 0;
    }

    // bind() records the ranges in active-entry order. Resolve them in
    // one walk even after the viewer has reordered the triangles.
    template<class F> void for_each_part(F visit) const {
        size_t i=0;
        for (const auto& e:entries) if (e.model_index!=NO_INDEX) {
            if (i>=parts.size() || parts[i].id!=e.id) return;
            const auto& p=parts[i++];
            visit(e,p.opaque,p.translucent,p.culled);
        }
    }

    bool unresolved(uint32_t model) const {
        return std::binary_search(unassigned.begin(),unassigned.end(),model);
    }
    bool bind(const Frame& base) {
        ids.assign(base.models.size(), 0);
        parts.clear();
        parts.reserve(base.models.size());
        for (const auto& e : entries) {
            if (!e.id || e.first > e.last || e.last > base.number) return false;
            if (e.model_index == NO_INDEX) continue;
            if (e.model_index >= ids.size() || ids[e.model_index] || e.last != base.number) return false;
            const auto& m = base.models[e.model_index];
            if (e.model != m.id) return false;
            ids[e.model_index] = e.id;
            parts.push_back({m.opaque, m.translucent, m.culled, e.id});
        }
        unassigned.clear();
        for (size_t i=0;i<ids.size();++i) {
            const auto& m=base.models[i];
            if (!ids[i] && m.id>=0x100000 && m.view<base.views.size() && base.views[m.view].role==View::Role::World)
                unassigned.push_back(m.id);
        }
        std::sort(unassigned.begin(),unassigned.end());
        return true;
    }
private:
    std::vector<uint32_t> unassigned;
    struct Part { Range opaque, translucent, culled; uint64_t id; };
    std::vector<Part> parts;
    std::vector<uint64_t> ids;
};
}   // namespace nico
