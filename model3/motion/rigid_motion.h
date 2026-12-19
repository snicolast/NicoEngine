// Previous positions for rigid scenery in a Model 3 scene. No renderer,
// game or scene types: a custom builder can use this in its exe and DLL.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>

namespace model3_motion {

// Test the original column-major matrix before the builder normalises it.
// Using the transpose as the inverse requires an orthonormal basis.
inline bool rigid_basis(const float m[16]) {
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r <= c; ++r) {
            float dot = 0;
            for (int j = 0; j < 3; ++j) dot += m[4 * c + j] * m[4 * r + j];
            if (!(std::fabs(dot - (c == r ? 1.0f : 0.0f)) <= 0.001f)) return false;
        }
    return true;
}

struct Transform {
    float m[12];   // three rows of an affine transform
    void apply(const float p[3], float prev[3]) const {
        for (int i = 0; i < 3; ++i) {
            const float* row = m + 4 * i;
            prev[i] = row[0] * p[0] + row[1] * p[1] + row[2] * p[2] + row[3];
        }
    }
};

class RigidMotion {
public:
    // Once per build, even when the world was lost or there was no geometry.
    void begin_frame(uint64_t frame, bool tracked) {
        previous_.swap(current_);
        current_.clear();
        transforms_.clear();
        ticks_ = tracked && frame > frame_ ? frame - frame_ : 0;
        frame_ = frame;
    }

    // A skipped tick doubles the distance a tracked wall can move. Keep
    // the ordinary per-vertex guard for actors, overlays and longer gaps.
    float travel_limit(float z, bool scenery) const {
        // MSVC /fp:strict can call fabs for every matched corner. Keep this
        // in the loop. The clamp below maps both signs of zero to one.
        const float depth = z < 0.0f ? -z : z;
        return (scenery && ticks_ == 2 ? 0.5f : 0.25f) * std::max(1.0f, depth);
    }

    // The LOD key identifies the node across mesh changes. The instance
    // key identifies a particular mesh in the current vertex lists.
    void observe(uint32_t instance, uint32_t lod, const float origin[3], const float axes[9],
                 const float world_axes[9], const float camera[3]) {
        for (int k = 0; k < 9; ++k)
            if (!(std::fabs(axes[k] - world_axes[k]) <= 0.001f)) return;
        auto& now = current_[lod];
        std::memcpy(now.origin, origin, sizeof(now.origin));
        std::memcpy(now.axes, axes, sizeof(now.axes));
        for (int c = 0; c < 3; ++c) {
            now.world[c] = camera[c];
            for (int j = 0; j < 3; ++j) now.world[c] += axes[3 * c + j] * origin[j];
        }
        if (ticks_ != 1 && ticks_ != 2) return;
        auto it = previous_.find(lod);
        if (it == previous_.end()) return;
        const auto& old = it->second;
        // Reject recycled nodes and large turns. The node's world position
        // must agree with the camera tracked independently from the scene.
        float error = 0, trace = 0;
        for (int j = 0; j < 3; ++j) error += std::fabs(now.world[j] - old.world[j]);
        for (int j = 0; j < 9; ++j) trace += axes[j] * old.axes[j];
        if (!(error < 0.5f && trace >= 1.0f + 2.0f * 0.866f)) return;

        // Place the current mesh in the previous view, including corners
        // that did not exist at the old detail level. Preserve pure translations.
        auto& transform = transforms_[instance];
        const bool translation = std::memcmp(old.axes, axes, sizeof(now.axes)) == 0;
        for (int r = 0; r < 3; ++r) {
            float* row = transform.m + 4 * r;
            row[3] = old.origin[r];
            for (int c = 0; c < 3; ++c) {
                float x = 0;
                if (translation) x = c == r ? 1.0f : 0.0f;
                else
                    for (int k = 0; k < 3; ++k) x += old.axes[3 * k + r] * axes[3 * k + c];
                row[c] = x;
                row[3] -= x * origin[c];
            }
        }
    }

    const Transform* find(uint32_t instance) const {
        auto it = transforms_.find(instance);
        return it == transforms_.end() ? nullptr : &it->second;
    }

private:
    struct Placement { float origin[3], axes[9], world[3]; };
    std::unordered_map<uint32_t, Placement> previous_, current_;
    std::unordered_map<uint32_t, Transform> transforms_;
    uint64_t frame_ = 0, ticks_ = 0;
};

}   // namespace model3_motion
