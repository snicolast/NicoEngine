#pragma once
#include "scene/r3d_scene.h"
#include "scene/placement_index.h"
#include <algorithm>
#include <cmath>
#include <span>
#include <unordered_map>

namespace model3_world {

// The atmospheric camera normalises each axis. A quantised camera matrix
// is neither perfectly unit length nor orthogonal. Its transpose alone can
// shift buildings by several world units when looking far into the distance.
class PlacementBasis {
    float inverse_[9]{};   // view vector to local world, one row per axis
    float camera_[3]{};

    static float dot(const float* a, const float* b) {
        return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
    }
    static bool close(const float* a, const float* b, float limit) {
        for (int k=0; k<9; ++k) if (!(std::abs(a[k]-b[k]) <= limit)) return false;
        return true;
    }

    // Use an unscaled copy's precise basis only if many align with the
    // world axes already chosen by the tracker and the same matrix wins a
    // majority among them. Never use the pose of a particular actor.
    static bool consensus(const R3DViewport& view, const model3_mesh::DrawList& list, float* basis) {
        auto scan = [&](auto take) {
            for (const auto& d : list.draws) {
                if (d.viewport != view.build_index || d.mesh == model3_mesh::no_mesh) continue;
                float m[9];
                for (int k=0;k<3;++k) std::copy_n(d.matrix+4*k,3,m+3*k);
                if (close(m, view.world_axes, 0.0005f)) take(m);
            }
        };
        size_t candidates = 0, votes = 0;
        scan([&](const float* m) {
            ++candidates;
            if (!votes) std::copy_n(m,9,basis);
            if (close(m,basis,0.000001f)) ++votes;
            else --votes;
        });
        if (!votes || candidates < 8) return false;
        size_t matches = 0;
        scan([&](const float* m) { matches += close(m,basis,0.000001f); });
        return matches >= 8 && matches > candidates/2;
    }

    // Retry only a failed calibration. The world tracker groups axes
    // within .01, but the recovered matrix still needs precise agreement.
    // A forest of identical trees gets one vote, as does a single house.
    static bool recover(const R3DViewport& view, const model3_mesh::DrawList& list,
                        std::span<const R3DInstance> items, float* basis) {
        struct Vote { float m[9]; bool split = false; };
        std::unordered_map<uint32_t, Vote> votes;
        for (const auto& d : list.draws) {
            if (d.viewport != view.build_index || d.mesh == model3_mesh::no_mesh || d.instance >= items.size()) continue;
            const auto& item = items[d.instance];
            if (item.start < 0x100000u || item.model_end <= item.start || item.model_end > 0x1000000u) continue;
            float m[9];
            for (int k=0;k<3;++k) std::copy_n(d.matrix+4*k,3,m+3*k);
            if (!close(m,view.world_axes,0.01f)) continue;
            auto [it,first] = votes.try_emplace(item.start);
            if (first) std::copy_n(m,9,it->second.m);
            else if (!close(m,it->second.m,0.000001f)) it->second.split = true;
        }
        size_t lead = 0;
        for (const auto& [id,v] : votes) if (!v.split) {
            if (!lead) std::copy_n(v.m,9,basis);
            if (close(v.m,basis,0.000001f)) ++lead;
            else --lead;
        }
        if (!lead) return false;
        size_t matches = 0;
        for (const auto& [id,v] : votes) matches += !v.split && close(v.m,basis,0.000001f);
        return matches >= 8 && matches > votes.size()/2;
    }

    bool invert(const float* m) {
        for (int k=0;k<3;++k) {
            const auto* a=m+3*((k+1)%3);
            const auto* b=m+3*((k+2)%3);
            auto* r=inverse_+3*k;
            r[0]=a[1]*b[2]-a[2]*b[1];
            r[1]=a[2]*b[0]-a[0]*b[2];
            r[2]=a[0]*b[1]-a[1]*b[0];
        }
        float det=dot(m,inverse_);
        if (!(std::abs(det) > 0.99f && std::abs(det) < 1.01f)) return false;
        for (auto& x:inverse_) x/=det;
        return true;
    }

public:
    // Canonical placement to the renderer's tracked world, column-major.
    float display[12] = {1,0,0,0,1,0,0,0,1,0,0,0};
    bool calibrated = false;

    PlacementBasis(const R3DSceneBuilder& b, const R3DViewport& view, bool retry = false)
        : PlacementBasis(b.draw_list(), b.tracker_camera(), view,
              retry && view.build_index < b.instances().size() ? std::span<const R3DInstance>(b.instances()[view.build_index])
                                                                : std::span<const R3DInstance>()) {}

    PlacementBasis(const model3_mesh::DrawList& list, const float* camera, const R3DViewport& view,
                   std::span<const R3DInstance> items = {}) {
        std::copy_n(camera,3,camera_);
        float basis[9];
        calibrated = consensus(view,list,basis) && invert(basis);
        if (!calibrated && !items.empty()) calibrated = recover(view,list,items,basis) && invert(basis);
        if (calibrated) {
            for(int j=0;j<3;++j)
                for(int k=0;k<3;++k)
                    display[3*j+k]=dot(view.world_axes+3*k,basis+3*j);
        } else {
            std::copy_n(view.world_axes,9,inverse_);
        }
        for(int k=0;k<3;++k)
            display[9+k]=view.camera[k] - (camera_[0]*display[k]+camera_[1]*display[3+k]+camera_[2]*display[6+k]);
    }

    void measure(const model3_mesh::Draw& draw, const R3DInstance& item, PlacementSample& p) const {
        for(int k=0;k<3;++k) {
            const auto* row = inverse_+3*k;
            p.xyz[k]=camera_[k]+dot(item.origin,row);
            for(int j=0;j<3;++j) p.axes[3*j+k]=dot(draw.matrix+4*j,row);
        }
        for(int j=0;j<3;++j) {
            auto* axis=p.axes+3*j;
            p.scale[j]=std::sqrt(dot(axis,axis));
            if (p.scale[j]>0) for(int k=0;k<3;++k) axis[k]/=p.scale[j];
        }
    }
};
} // namespace model3_world
