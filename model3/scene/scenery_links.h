// Match a stationary VROM model when a new scene-graph path changes its key.
// The public instance key and the history written for next frame stay intact.
#pragma once
#include "r3d_world.h"
#include "adapter_scene.h"
#include "r3d_mesh.h"
#include <cmath>

class SceneryLinks {
    struct Placement {
        uint32_t key;
        bool duplicate;
        float position[3], axes[9];
    };
    model3_world::FrameTable<Placement> previous_, current_;
    model3_world::FrameTable<uint32_t> aliases_;
    uint64_t frame_ = 0;
    uint32_t node_ = 0;
    float last_axes_[9]{};

public:
    void update(const R3DScene& scene, const std::vector<std::vector<R3DInstance>>& instances, bool tracked) {
        aliases_.clear();
        current_.clear();
        for (const auto& v : scene.viewports) {
            if (!v.world || v.build_index >= instances.size()) continue;
            float turn = 0;
            for (int i = 0; i < 9; ++i) turn += v.world_axes[i] * last_axes_[i];
            const bool continuous = tracked && frame_ && scene.frame == frame_ + 1 &&
                                    v.node == node_ && turn >= 1.0f + 2.0f * 0.866f;
            for (const auto& in : instances[v.build_index]) {
                if (in.start < model3_mesh::first_vrom) continue;
                if (current_.count(in.start)) {
                    current_[in.start].duplicate = true;
                    continue;
                }
                auto& p = current_[in.start];
                p.key = in.key;
                // Express both the origin and orientation in world space.
                // A parked car can face any direction relative to the street.
                for (int j = 0; j < 3; ++j) {
                    p.position[j] = v.camera[j];
                    for (int k = 0; k < 3; ++k) {
                        float axis = v.world_axes[3*j + k];
                        p.position[j] += axis * in.origin[k];
                        for (int c = 0; c < 3; ++c) p.axes[3*c + j] += axis * in.axes[3*c + k];
                    }
                }
            }
            if (continuous) for (const auto& [model, now] : current_) {
                if (now.duplicate) continue;
                auto it = previous_.find(model);
                if (it == previous_.end()) continue;
                const auto& old = it->second;
                if (old.duplicate || now.key == old.key) continue;
                float distance = 0, rotation = 0;
                for (int j = 0; j < 3; ++j) distance += std::fabs(now.position[j] - old.position[j]);
                for (int j = 0; j < 9; ++j) rotation += std::fabs(now.axes[j] - old.axes[j]);
                if (distance < 0.1f && rotation < 0.005f) aliases_[now.key] = old.key;
            }
            node_ = v.node;
            std::copy_n(v.world_axes, 9, last_axes_);
            break;
        }
        frame_ = scene.frame;
        std::swap(previous_, current_);
    }
    uint32_t operator()(uint32_t id) const {
        auto it = aliases_.find(id);
        return it == aliases_.end() ? id : it->second;
    }
};
