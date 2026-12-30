// A draw is eligible only in the frame that supplied its complete pose.
// The catalogue used by the editor is deliberately not an input here.
#pragma once
#include "frame_instances.h"
#include "mesh_frame.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace nico {
inline bool rigid_requested() {
    const char* value = std::getenv("NICO_R3D_RIGID");
    return value && !std::strcmp(value, "1");
}

// Called by the live builder before publication. A world anchor can be
// approximate. The mesh pose is the original draw's exact view transform.
inline void link_rigid(const Frame& f, FrameInstances& placements) {
    for (auto& e : placements.entries) e.flags &= ~NICO_INSTANCE_RIGID;
    if (!f.mesh || !f.mesh->store || !f.mesh->count || f.mesh->count > MeshStore::capacity ||
        f.mesh->count % 4 || f.vertices.size() % 3 || f.mesh->triangles.size() != f.vertices.size() / 3) return;
    const MeshFrame& bank = *f.mesh;
    for (auto& e : placements.entries) {
        if (!e.id || e.model_index >= f.models.size() || e.last != f.number) continue;
        const Model& m = f.models[e.model_index];
        if (m.id != e.model || m.view >= f.views.size() || f.views[m.view].role != View::Role::World) continue;
        uint32_t pose = NO_INDEX;
        auto valid = [&](Range r) {
            if (!r.count) return true;
            if (r.first % 3 || r.count % 3 || uint64_t(r.first) + r.count > f.vertices.size()) return false;
            for (uint32_t i = r.first / 3; i < r.end() / 3; ++i) {
                const auto& t = bank.triangles[i];
                const auto base = t.corner & 0x3fffffffu;
                if (base % 4 || base >= bank.count || t.pose >= bank.poses.size() ||
                    (t.previous != NO_INDEX && t.previous > 7)) return false;
                if (pose == NO_INDEX) pose = t.pose;
                if (pose != t.pose) return false;
            }
            return true;
        };
        if (!valid(m.opaque) || !valid(m.translucent) || !valid(m.culled) || pose == NO_INDEX) continue;
        const auto& p = bank.poses[pose];
        if (std::isfinite(p.inv_scale) && std::all_of(p.current, p.current + 12, [](float x){ return std::isfinite(x); }))
            e.flags |= NICO_INSTANCE_RIGID;
    }
}
} // namespace nico
