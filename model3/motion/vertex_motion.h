// Pair the corners of two Model 3 scenes after the builder has identified
// repeated models and tracked the camera. One history per builder.
#pragma once
#include "rigid_motion.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace model3_motion {

class VertexMotion {
public:
    RigidMotion rigid;
    struct Movement { size_t visible, total; };

    // Keep back faces in the same index so a face can turn into view.
    template<class Scene, class Instances, class Scenery>
    Movement link_vertices(Scene& scene, const Instances& instances, const std::vector<uint64_t>& keys,
                           const std::vector<uint64_t>& backs, Scenery scenery) {
        const size_t drawn = scene.vertices.size();
        if (keys.size() != drawn || backs.size() != scene.backs.size()) return unpaired(scene);
        index_.reset(drawn + scene.backs.size());
        return link<false>(scene, instances, [&](size_t i) {
            return i < drawn ? keys[i] : backs[i - drawn];
        }, scenery);
    }

    // For large scenes with consecutive polygon corners (low three bits,
    // starting at zero). Supply visible keys followed by back keys. Reuse
    // the buffer next frame. Only the first corner goes in the index.
    template<class Scene, class Instances, class Scenery>
    Movement link_polygons(Scene& scene, const Instances& instances, std::vector<uint64_t>& keys, Scenery scenery) {
        if (keys.size() != scene.vertices.size() + scene.backs.size()) return unpaired(scene);
        // Size for the actual number of faces, even for partial meshes.
        index_.reset(std::count_if(keys.begin(), keys.end(), [](uint64_t k) { return (k & 7) == 0; }));
        const auto moving = link<true>(scene, instances, [&](size_t i) { return keys[i]; }, scenery);
        previous_keys_.swap(keys);
        return moving;
    }

private:
    // Open addressing, keeping both tables' storage between builds. A key
    // used more than once always refers to the first vertex that had it.
    struct Index {
        static constexpr uint32_t empty = ~0u;
        std::vector<uint64_t> keys;
        std::vector<uint32_t> vertices;
        uint32_t mask = 0;

        void reset(size_t count) {
            size_t size = 1024;
            while (size < 2 * count) size *= 2;
            keys.resize(size);
            vertices.assign(size, empty);
            mask = uint32_t(size - 1);
        }

        uint32_t slot(uint64_t key) const {
            uint32_t at = uint32_t((key * 0x9E3779B97F4A7C15ull) >> 32) & mask;
            while (vertices[at] != empty && keys[at] != key) at = (at + 1) & mask;
            return at;
        }

        void insert(uint64_t key, uint32_t i) {
            const auto at = slot(key);
            if (vertices[at] == empty) {
                keys[at] = key;
                vertices[at] = i;
            }
        }

        uint32_t find(uint64_t key) const {
            return vertices.empty() ? empty : vertices[slot(key)];
        }
    };
    Index index_, previous_;
    bool polygons_ = false;
    std::vector<uint64_t> previous_keys_;
    std::vector<std::array<float, 3>> positions_;
    std::unordered_map<uint32_t, std::array<float, 9>> axes_, previous_axes_;
    std::unordered_set<uint32_t> spinning_;

    // A builder may have removed geometry without its matching keys.
    // Display this frame as-is and never pair through the broken history.
    template<class Scene>
    Movement unpaired(Scene& scene) {
        previous_.vertices.clear();
        previous_axes_.clear();
        rigid = {};
        for (auto* list : {&scene.vertices, &scene.backs})
            for (auto& v : *list) std::memcpy(v.prev, v.pos, sizeof(v.pos));
        return {};
    }

    template<class Instances>
    void check_turns(const Instances& instances) {
        axes_.clear();
        spinning_.clear();
        for (const auto& list : instances)
            for (const auto& in : list) {
                auto& a = axes_[in.key];
                std::memcpy(a.data(), in.axes, 9 * sizeof(float));
                const auto it = previous_axes_.find(in.key);
                if (it == previous_axes_.end()) continue;
                // Blending corners across a turn over 30 degrees folds faces.
                float trace = 0;
                for (int i = 0; i < 9; ++i) trace += a[i] * it->second[i];
                if (trace < 1.0f + 2.0f * 0.866f) spinning_.insert(in.key);
            }
        previous_axes_.swap(axes_);
    }

    template<bool Polygons, class Scene, class Instances, class KeyAt, class Scenery>
    Movement link(Scene& scene, const Instances& instances, KeyAt key_at, Scenery scenery) {
        check_turns(instances);
        const size_t drawn = scene.vertices.size(), total = drawn + scene.backs.size();
        if (polygons_ != Polygons) {
            previous_.vertices.clear();
            polygons_ = Polygons;
        }
        Movement moving{};
        uint32_t last = 0;
        bool spin = false;
        const Transform* transform = nullptr;
        for (size_t i = 0; i < total; ++i) {
            auto& v = i < drawn ? scene.vertices[i] : scene.backs[i - drawn];
            std::memcpy(v.prev, v.pos, sizeof(v.pos));
            const uint64_t key = key_at(i);
            const uint32_t corner = Polygons ? uint32_t(key & 7) : 0;
            if (corner == 0) index_.insert(key, uint32_t(i));
            const auto instance = uint32_t(key >> 32);
            if (i == 0 || instance != last) {
                last = instance;
                spin = spinning_.count(instance) != 0;
                transform = rigid.find(instance);
            }
            if (spin) continue;
            const bool world = scenery(v);
            auto moved = [&] {
                ++moving.total;
                if (i < drawn) ++moving.visible;
            };
            if (transform && world) {
                transform->apply(v.pos, v.prev);
                if (std::memcmp(v.pos, v.prev, sizeof(v.pos)) != 0) moved();
                continue;
            }
            const auto was = previous_.find(key - corner);
            if (was == Index::empty) continue;
            const size_t j = size_t(was) + corner;
            if constexpr (Polygons) {
                // A quad may now be a triangle, or be followed by another face.
                if (j >= previous_keys_.size() || previous_keys_[j] != key) continue;
            }
            const float* p = positions_[j].data();
            const float dx = p[0] - v.pos[0], dy = p[1] - v.pos[1], dz = p[2] - v.pos[2];
            const float limit = rigid.travel_limit(v.pos[2], world);
            if (dx * dx + dy * dy + dz * dz > limit * limit) continue;
            std::memcpy(v.prev, p, sizeof(v.prev));
            if (dx != 0 || dy != 0 || dz != 0) moved();
        }
        std::swap(previous_, index_);
        positions_.resize(total);
        for (size_t i = 0; i < drawn; ++i) std::memcpy(positions_[i].data(), scene.vertices[i].pos, 3 * sizeof(float));
        for (size_t i = 0; i < scene.backs.size(); ++i)
            std::memcpy(positions_[drawn + i].data(), scene.backs[i].pos, 3 * sizeof(float));
        return moving;
    }
};

}   // namespace model3_motion
