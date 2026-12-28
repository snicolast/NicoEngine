// What walks or drives, set down on the ground under it. A Model 3 game often
// leaves its people and cars a little over the road (a run that leaps, a car
// whose wheels do not reach it): the black patch it draws under them hides
// it, and a shadow cast by the sun shows it. Here each thing that moves goes
// down by the gap between its lowest point and the highest ground under it.
//
// A thing is all the models that touch each other (a person's limbs, a bike
// and its rider): they go down together. The ground is the scenery's level
// polygons. What is higher than a step over it flies, and is left where it
// is: between the two it goes down less and less, so that a jump has no
// jerk. Nothing is ever lifted.
//
// Both ends of a frame's motion are set down (Vertex::moved): the pictures
// drawn between two frames keep to the ground as well.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "nico_frame.h"

namespace nico {

class GroundSnap {
public:
    // `metre`: the world's units in one. Called with every frame, in order
    void apply(Frame& f, float metre) {
        const View* world = nullptr;
        for (const View& v : f.views)
            if (v.role == View::Role::World) world = &v;
        if (!world || !(metre > 0)) {
            known_ = false;
            return;
        }
        // (the axes the vertices' places in the frame before are told in: that frame's)
        if (!known_ || f.number != number_) {
            memcpy(before_, known_ && f.number > number_ ? now_ : world->world_axes, sizeof(before_));
            memcpy(now_, world->world_axes, sizeof(now_));
            number_ = f.number, known_ = true;
        }
        find_things(f, *world, metre);
        if (things_.empty()) return;
        find_ground(f, *world, metre);
        for (Thing& t : things_) t.down[0] = drop(t.low[0], t.ground[0], metre), t.down[1] = drop(t.low[1], t.ground[1], metre);
        for (const Part& p : parts_) {
            const Thing& t = things_[p.thing];
            if (t.down[0] == 0 && t.down[1] == 0) continue;
            const Model& m = f.models[p.model];
            for (const Range* r : {&m.opaque, &m.translucent, &m.culled})
                for (uint32_t i = r->first; i < r->first + r->count && i < f.vertices.size(); i++) {
                    Vertex& v = f.vertices[i];
                    if (is(f, v, Material::DrawnShadow)) continue;   // (it is on the ground)
                    for (int k = 0; k < 3; k++) {
                        const float now = now_[3 + k] * t.down[0];
                        v.pos[k] -= now;
                        v.moved[k] -= now - before_[3 + k] * t.down[1];
                    }
                }
        }
    }

    // How far a thing goes down with its lowest point `gap` over the ground
    static float drop(float low, float ground, float metre) {
        const float gap = low - ground, step = 0.45f * metre, flies = 1.2f * metre;
        if (ground <= NOWHERE || gap <= 0 || gap >= flies) return 0;
        return gap <= step ? gap : step * (flies - gap) / (flies - step);
    }

    // The things of the last frame, for tests and tools
    struct Thing {
        float lo[3], hi[3];         // its box now, along the world's axes
        float low[2], ground[2];    // its lowest point and the ground under it: now, and in the frame before
        float down[2];
    };
    const std::vector<Thing>& things() const { return things_; }

private:
    static constexpr float NOWHERE = -1e29f;
    struct Part {
        uint32_t model, thing;
        float lo[3], hi[3], low_before;
        bool beside;   // in a view of its own over the world
    };

    static bool is(const Frame& f, const Vertex& v, uint32_t what) {
        return v.material < f.materials.size() && f.materials[v.material].is(what);
    }
    static float along(const float* p, const float* axis) { return p[0] * axis[0] + p[1] * axis[1] + p[2] * axis[2]; }

    // The models that move, joined where their boxes touch
    void find_things(const Frame& f, const View& world, float metre) {
        parts_.clear(), things_.clear();
        ground_models_.clear();
        for (uint32_t i = 0; i < f.models.size(); i++) {
            const Model& m = f.models[i];
            if (m.view >= f.views.size() || !m.opaque.count) continue;
            const View& v = f.views[m.view];
            const bool in_world = v.role == View::Role::World;
            if (!in_world && (v.role != View::Role::WithWorld || v.layer != world.layer)) continue;
            const uint32_t end = std::min<uint32_t>(m.opaque.first + m.opaque.count, uint32_t(f.vertices.size()));
            Part p{i, 0, {1e30f, 1e30f, 1e30f}, {-1e30f, -1e30f, -1e30f}, 1e30f, !in_world};
            bool moves = false, lit = false;
            for (uint32_t k = m.opaque.first; k < end; k++) {
                const Vertex& x = f.vertices[k];
                if (is(f, x, Material::DrawnShadow)) continue;
                moves = moves || (is(f, x, Material::Actor) && is(f, x, Material::InWorld));
                lit = lit || !is(f, x, Material::SelfLit);
                for (int a = 0; a < 3; a++) {
                    const float at = along(x.pos, now_ + 3 * a);
                    p.lo[a] = std::min(p.lo[a], at), p.hi[a] = std::max(p.hi[a], at);
                }
                const float was[3] = {x.pos[0] - x.moved[0], x.pos[1] - x.moved[1], x.pos[2] - x.moved[2]};
                p.low_before = std::min(p.low_before, along(was, before_ + 3));
            }
            if (p.hi[0] < p.lo[0] || !lit) continue;   // (light alone: a flash, a shot)
            const float size = std::max({p.hi[0] - p.lo[0], p.hi[1] - p.lo[1], p.hi[2] - p.lo[2]});
            // (what is as long as a lorry is scenery, whatever moves it)
            if (moves && size < 14 * metre) parts_.push_back(p);
            else ground_models_.push_back(i);
        }
        // Union by the boxes: a few dozen people of fifteen pieces, a pass over the pairs
        std::vector<uint32_t>& root = root_;
        root.resize(parts_.size());
        for (uint32_t i = 0; i < root.size(); i++) root[i] = i;
        auto top = [&](uint32_t i) {
            while (root[i] != i) i = root[i] = root[root[i]];
            return i;
        };
        const float near = 0.05f * metre;
        for (uint32_t i = 0; i < parts_.size(); i++)
            for (uint32_t k = i + 1; k < parts_.size(); k++) {
                const Part &a = parts_[i], &b = parts_[k];
                bool touch = true;
                for (int c = 0; c < 3 && touch; c++) touch = a.lo[c] <= b.hi[c] + near && b.lo[c] <= a.hi[c] + near;
                if (!touch) continue;
                // (a splinter of the scenery that flies by a person is not a part of them)
                if (a.beside != b.beside) {
                    const Part& w = a.beside ? b : a;
                    if (std::max({w.hi[0] - w.lo[0], w.hi[1] - w.lo[1], w.hi[2] - w.lo[2]}) < 1.5f * metre) continue;
                }
                root[top(i)] = top(k);
            }
        index_.assign(parts_.size(), NO_INDEX);
        for (uint32_t i = 0; i < parts_.size(); i++) {
            Part& p = parts_[i];
            uint32_t& at = index_[top(i)];
            if (at == NO_INDEX) {
                at = uint32_t(things_.size());
                things_.push_back({{p.lo[0], p.lo[1], p.lo[2]}, {p.hi[0], p.hi[1], p.hi[2]}, {p.lo[1], p.low_before}, {2 * NOWHERE, 2 * NOWHERE}, {}});
            }
            Thing& t = things_[p.thing = at];
            for (int a = 0; a < 3; a++) t.lo[a] = std::min(t.lo[a], p.lo[a]), t.hi[a] = std::max(t.hi[a], p.hi[a]);
            t.low[0] = std::min(t.low[0], p.lo[1]), t.low[1] = std::min(t.low[1], p.low_before);
        }
    }

    // The highest ground under each thing, at its middle and about it
    void find_ground(const Frame& f, const View&, float metre) {
        const float over = 0.3f * metre;   // (feet that go into it)
        for (uint32_t i : ground_models_) {
            const Model& m = f.models[i];
            const uint32_t end = std::min<uint32_t>(m.opaque.first + m.opaque.count, uint32_t(f.vertices.size()));
            for (uint32_t k = m.opaque.first; k + 2 < end; k += 3) {
                const Vertex* x = &f.vertices[k];
                if (is(f, x[0], Material::DrawnShadow)) continue;
                float p[3][3];
                for (int c = 0; c < 3; c++)
                    for (int a = 0; a < 3; a++) p[c][a] = along(x[c].pos, now_ + 3 * a);
                const float x0 = std::min({p[0][0], p[1][0], p[2][0]}), x1 = std::max({p[0][0], p[1][0], p[2][0]});
                const float z0 = std::min({p[0][2], p[1][2], p[2][2]}), z1 = std::max({p[0][2], p[1][2], p[2][2]});
                bool level = false, known = false;
                float was[3][3];
                for (Thing& t : things_) {
                    if (x0 > t.hi[0] || x1 < t.lo[0] || z0 > t.hi[2] || z1 < t.lo[2]) continue;
                    if (!known) {
                        known = true;
                        // (steeper than 45 degrees: a wall, a kerb's side)
                        const float a[3] = {p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]};
                        const float b[3] = {p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]};
                        const float n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
                        level = n[1] * n[1] > n[0] * n[0] + n[2] * n[2];
                        if (level)
                            for (int c = 0; c < 3; c++) {
                                const float w[3] = {x[c].pos[0] - x[c].moved[0], x[c].pos[1] - x[c].moved[1], x[c].pos[2] - x[c].moved[2]};
                                was[c][1] = along(w, before_ + 3);
                            }
                    }
                    if (!level) break;
                    const float cx = 0.5f * (t.lo[0] + t.hi[0]), cz = 0.5f * (t.lo[2] + t.hi[2]);
                    const float dx = 0.3f * (t.hi[0] - t.lo[0]), dz = 0.3f * (t.hi[2] - t.lo[2]);
                    for (int s = 0; s < 5; s++) {
                        const float px = cx + (s == 1 ? dx : s == 2 ? -dx : 0), pz = cz + (s == 3 ? dz : s == 4 ? -dz : 0);
                        const float d = (p[1][0] - p[0][0]) * (p[2][2] - p[0][2]) - (p[2][0] - p[0][0]) * (p[1][2] - p[0][2]);
                        const float u = ((px - p[0][0]) * (p[2][2] - p[0][2]) - (p[2][0] - p[0][0]) * (pz - p[0][2])) / d;
                        const float w = ((p[1][0] - p[0][0]) * (pz - p[0][2]) - (px - p[0][0]) * (p[1][2] - p[0][2])) / d;
                        if (!(u >= 0 && w >= 0 && u + w <= 1)) continue;
                        const float now = p[0][1] + u * (p[1][1] - p[0][1]) + w * (p[2][1] - p[0][1]);
                        if (now > t.low[0] + over || now <= t.ground[0]) continue;
                        // (the same place of the ground, where it was)
                        t.ground[0] = now, t.ground[1] = was[0][1] + u * (was[1][1] - was[0][1]) + w * (was[2][1] - was[0][1]);
                    }
                }
            }
        }
    }

    std::vector<Part> parts_;
    std::vector<Thing> things_;
    std::vector<uint32_t> ground_models_, root_, index_;
    float now_[9] = {}, before_[9] = {};
    uint64_t number_ = 0;
    bool known_ = false;
};

}   // namespace nico
