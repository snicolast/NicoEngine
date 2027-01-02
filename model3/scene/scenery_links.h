// Find where a model was a frame ago when a new scene-graph path changes its
// key. The public instance key and the history written for next frame stay
// intact. A frame ago is the one built before this: where a heavy scene made
// the worker miss some of the game's (up to `most_gap`), what moves had that
// much longer to do it in.
//
// The models beside the world are looked at too: a game may draw a crate or a
// parked car in the viewport of its people, over the world's own and with the
// same camera. Copies of a model are told apart by where they stand in the
// world. A model of the board's own memory (a tile of the ground, laid out as
// the camera advances) also has to keep its number of polygons.
#pragma once
#include "r3d_world.h"
#include "adapter_scene.h"
#include <algorithm>
#include <cmath>
#include <vector>

class SceneryLinks {
    static constexpr uint32_t none = ~0u;
    static constexpr float still = 0.1f;   // in the game's units, as all of these
    static constexpr uint64_t most_gap = 4;
    struct Placement {
        uint32_t model, key, polygons;
        uint32_t next;   // the model's previous copy in the list, or none
        bool taken;      // (of a frame ago) its copy of this one is known
        float position[3], axes[9];
    };
    struct Frame {
        std::vector<Placement> placed;
        model3_world::FrameTable<uint32_t> last;   // by model: its last copy in the list
        void clear() { placed.clear(), last.clear(); }
    };
    Frame previous_, current_;
    std::vector<uint32_t> lost_;
    model3_world::FrameTable<uint32_t> aliases_;
    uint64_t frame_ = 0;
    uint32_t node_ = 0;
    float reach_ = 1, last_axes_[9]{};

    static float distance(const Placement& a, const Placement& b) {
        float d = 0;
        for (int j = 0; j < 3; ++j) d += std::fabs(a.position[j] - b.position[j]);
        return d;
    }
    // How much of a turn there is from one to the other: 3 for none
    static float facing(const Placement& a, const Placement& b) {
        float t = 0;
        for (int j = 0; j < 9; ++j) t += a.axes[j] * b.axes[j];
        return t;
    }
    static constexpr float turned = 1.0f + 2.0f * 0.866f;   // 30 degrees

    void add(const R3DInstance& in, const R3DViewport& world) {
        // Express both the origin and orientation in world space.
        // A parked car can face any direction relative to the street.
        Placement p{in.start, in.key, in.polygons, none, false, {}, {}};
        for (int j = 0; j < 3; ++j) {
            p.position[j] = world.camera[j];
            for (int k = 0; k < 3; ++k) {
                float axis = world.world_axes[3*j + k];
                p.position[j] += axis * in.origin[k];
                for (int c = 0; c < 3; ++c) p.axes[3*c + j] += axis * in.axes[3*c + k];
            }
        }
        uint32_t& last = current_.last[in.start];
        if (last) p.next = last - 1;
        current_.placed.push_back(p);
        last = uint32_t(current_.placed.size());
    }

    void link(const Placement& now, Placement& old) {
        old.taken = true;
        if (old.key != now.key) aliases_[now.key] = old.key;
    }

    // What stands still is the copy that stood there. What does not but kept
    // its key is taken at its word. False if neither is known
    bool same(const Placement& now, uint32_t copies) {
        uint32_t here = none, kept = none;
        float best = turned;
        for (uint32_t i = copies; i != none; i = previous_.placed[i].next) {
            const Placement& old = previous_.placed[i];
            if (old.polygons != now.polygons) continue;
            const bool key = old.key == now.key;
            if (key) kept = i;
            if (!(distance(now, old) < still)) continue;
            const float f = facing(now, old);
            if (!(f >= best)) continue;
            here = i, best = f;
            if (key && f >= turned) break;
        }
        if (here == none) here = kept;
        if (here != none) link(now, previous_.placed[here]);
        return here != none;
    }

    // One that moves and changed its key at once is the nearest copy nobody
    // else is known to be, if no other is about as near
    void moved(const Placement& now, uint32_t copies, float reach) {
        uint32_t nearest = none;
        float d1 = reach, d2 = 2 * reach;
        for (uint32_t i = copies; i != none; i = previous_.placed[i].next) {
            const Placement& old = previous_.placed[i];
            if (old.taken || old.polygons != now.polygons || !(facing(now, old) >= turned)) continue;
            const float d = distance(now, old);
            if (d < d1) d2 = d1, d1 = d, nearest = i;
            else d2 = std::min(d2, d);
        }
        if (nearest != none && d2 >= 2 * d1) link(now, previous_.placed[nearest]);
    }

public:
    // The units of the game that a model may move in a frame
    void set_reach(float units) { reach_ = units; }

    void update(const R3DScene& scene, const std::vector<std::vector<R3DInstance>>& instances, bool tracked) {
        aliases_.clear();
        current_.clear();
        const R3DViewport* world = nullptr;
        for (const auto& v : scene.viewports)
            if (v.world && v.build_index < instances.size()) {
                world = &v;
                break;
            }
        if (world) {
            for (const auto& v : scene.viewports)
                if (v.priority == world->priority && v.build_index < instances.size())
                    for (const auto& in : instances[v.build_index]) add(in, *world);
            float turn = 0;
            for (int i = 0; i < 9; ++i) turn += world->world_axes[i] * last_axes_[i];
            const uint64_t gap = frame_ && scene.frame > frame_ ? scene.frame - frame_ : 0;
            if (tracked && gap && gap <= most_gap && world->node == node_ && turn >= turned) {
                lost_.clear();
                auto copies = [&](const Placement& p) {
                    const auto it = previous_.last.find(p.model);
                    return it == previous_.last.end() ? none : it->second - 1;
                };
                for (uint32_t i = 0; i < current_.placed.size(); ++i) {
                    const uint32_t first = copies(current_.placed[i]);
                    if (first != none && !same(current_.placed[i], first)) lost_.push_back(i);
                }
                for (uint32_t i : lost_) moved(current_.placed[i], copies(current_.placed[i]), reach_ * float(gap));
            }
            node_ = world->node;
            std::copy_n(world->world_axes, 9, last_axes_);
        }
        frame_ = scene.frame;
        std::swap(previous_, current_);
    }
    uint32_t operator()(uint32_t id) const {
        auto it = aliases_.find(id);
        return it == aliases_.end() ? id : it->second;
    }
};
