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
// Both ends of a frame's motion are set down (Vertex::moved), so the pictures
// drawn between two frames keep to the ground as well: a thing is known by
// where it was, and goes on from how far it was set down then, a hand's
// breadth a frame at most (a kerb under its feet is no jolt).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include "nico_frame.h"

namespace nico {

class GroundSnap {
public:
    // `metre`: the world's units in one. Called with every frame, in order
    // Optionally flag triangles whose positions or motion need rechecking.
    void apply(Frame& f, float metre, std::span<uint8_t> changed = {}) {
        const View* world = nullptr;
        for (const View& v : f.views)
            if (v.role == View::Role::World) world = &v;
        if (!world || !(metre > 0)) {
            known_ = false;
            return;
        }
        // (told a frame again, made another way: from the same one before)
        if (!known_ || f.number != number_) {
            const uint64_t gone = known_ && f.number > number_ ? f.number - number_ : 0;
            memcpy(before_, gone ? now_ : world->world_axes, sizeof(before_));
            memcpy(now_, world->world_axes, sizeof(now_));
            if (gone && gone < 8) last_.swap(things_);
            else last_.clear();
            frames_ = float(gone);
            number_ = f.number, known_ = true;
        }
        find_things(f, *world, metre);
        if (things_.empty()) return;
        find_ground(f, metre);
        for (Thing& t : things_) {
            const Thing* same = nullptr;
            float nearest = 1.5f * metre;
            for (const Thing& o : last_) {
                const float d = std::hypot(o.at[0] - t.was[0], o.at[1] - t.was[1], o.at[2] - t.was[2]);
                if (d < nearest) nearest = d, same = &o;
            }
            tell_flight(t, same, metre);
            t.down[0] = t.down[1] = !t.flies && t.hi[1] - t.lo[1] < 7 * metre ? drop(t.low, t.ground, metre) : 0;
            if (!same) continue;
            const float most = 0.08f * metre * frames_;
            t.down[1] = same->down[0];
            t.down[0] = std::clamp(t.down[0], t.down[1] - most, t.down[1] + most);
        }
        for (const Part& p : parts_) {
            const Thing& t = things_[p.thing];
            if (t.down[0] == 0 && t.down[1] == 0) continue;
            const Model& m = f.models[p.model];
            for (const Range* r : {&m.opaque, &m.translucent, &m.culled})
                for (uint32_t i = r->first; i < r->first + r->count && i < f.vertices.size(); i++) {
                    Vertex& v = f.vertices[i];
                    if (is(f, v, Material::DrawnShadow)) continue;   // (it is on the ground)
                    if (i / 3 < changed.size()) changed[i / 3] = 1;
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
        float lo[3], hi[3];     // its box, along the world's axes
        float at[3], was[3];    // its middle, now and in the frame before
        float low, ground;      // its lowest point, and the ground under it
        float down[2];          // how far it is set down, now and in the frame before
        float count;
        bool flies;             // it came from the air, and has not landed
        int rests;              // how long it has looked landed
    };
    const std::vector<Thing>& things() const { return things_; }

private:
    static constexpr float NOWHERE = -1e29f;
    struct Part {
        uint32_t model, thing;
        float lo[3], hi[3], was[3];
        bool beside;   // in a view of its own over the world
    };

    static bool is(const Frame& f, const Vertex& v, uint32_t what) {
        return v.material < f.materials.size() && f.materials[v.material].is(what);
    }
    static float along(const float* p, const float* axis) { return p[0] * axis[0] + p[1] * axis[1] + p[2] * axis[2]; }

    // Whether a thing flies: once it is seen well over the ground it does,
    // until it stands on it for a moment, or keeps to a small gap over it as a
    // car does. A machine that hovers low has no feet: its lowest point is a
    // blade of its rotor, elsewhere each frame, and following it shook the
    // whole machine. So does what turns over itself (a wheel that rolls down)
    static void tell_flight(Thing& t, const Thing* before, float metre) {
        t.flies = before && before->flies, t.rests = before ? before->rests : 0;
        const float gap = t.low - t.ground;
        const bool known = t.ground > NOWHERE;
        const bool blade = before && std::fabs((t.at[1] - t.low) - (before->at[1] - before->low)) > 0.3f * metre;
        if (blade || (known && gap >= 1.2f * metre)) t.flies = true, t.rests = 0;
        else if (!known) return;
        else if (gap <= 0.1f * metre) t.rests += 5;
        else if (gap < 0.45f * metre && before && std::fabs(gap - (before->low - before->ground)) < 0.02f * metre) t.rests += 1;
        else t.rests = 0;
        if (t.rests >= 15) t.flies = false, t.rests = 15;
    }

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
            bool moves = false, lit = false;
            for (uint32_t k = m.opaque.first; k < end && !(moves && lit); k++) {
                const Vertex& x = f.vertices[k];
                moves = moves || (is(f, x, Material::Actor) && is(f, x, Material::InWorld));
                lit = lit || !is(f, x, Material::SelfLit);
            }
            if (!lit && !in_world) continue;   // (light alone: a flash, a shot)
            if (!moves) {
                ground_models_.push_back(i);
                continue;
            }
            Part p{i, 0, {1e30f, 1e30f, 1e30f}, {-1e30f, -1e30f, -1e30f}, {0, 0, 0}, !in_world};
            float moved[3] = {0, 0, 0};
            uint32_t count = 0;
            for (uint32_t k = m.opaque.first; k < end; k++) {
                const Vertex& x = f.vertices[k];
                if (is(f, x, Material::DrawnShadow)) continue;
                count++;
                for (int a = 0; a < 3; a++) {
                    const float at = along(x.pos, now_ + 3 * a);
                    p.lo[a] = std::min(p.lo[a], at), p.hi[a] = std::max(p.hi[a], at);
                    moved[a] += x.moved[a];
                }
            }
            if (!count) continue;
            // (its middle, told in the axes of the frame before)
            float middle[3];
            for (int k = 0; k < 3; k++) {
                middle[k] = -moved[k] / float(count);
                for (int a = 0; a < 3; a++) middle[k] += 0.5f * (p.lo[a] + p.hi[a]) * now_[3 * a + k];
            }
            for (int a = 0; a < 3; a++) p.was[a] = along(middle, before_ + 3 * a);
            const float size = std::max({p.hi[0] - p.lo[0], p.hi[1] - p.lo[1], p.hi[2] - p.lo[2]});
            // (what is as long as a lorry is scenery, whatever moves it)
            if (size < 14 * metre) parts_.push_back(p);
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
                things_.push_back({{p.lo[0], p.lo[1], p.lo[2]}, {p.hi[0], p.hi[1], p.hi[2]}, {}, {}, p.lo[1], 2 * NOWHERE, {}, 0, false, 0});
            }
            Thing& t = things_[p.thing = at];
            t.count += 1;
            for (int a = 0; a < 3; a++) {
                t.lo[a] = std::min(t.lo[a], p.lo[a]), t.hi[a] = std::max(t.hi[a], p.hi[a]);
                t.at[a] += 0.5f * (p.lo[a] + p.hi[a]), t.was[a] += p.was[a];
            }
            t.low = std::min(t.low, p.lo[1]);
        }
        for (Thing& t : things_)
            for (int a = 0; a < 3; a++) t.at[a] /= t.count, t.was[a] /= t.count;
    }

    // The highest ground under each thing, at its middle and about it
    void find_ground(const Frame& f, float metre) {
        float from[2] = {1e30f, 1e30f}, to[2] = {-1e30f, -1e30f};   // where there are things
        for (const Thing& t : things_)
            for (int a = 0; a < 2; a++) from[a] = std::min(from[a], t.lo[2 * a]), to[a] = std::max(to[a], t.hi[2 * a]);
        const float over = 0.3f * metre;   // (feet that go into it)
        for (uint32_t i : ground_models_) {
            const Model& m = f.models[i];
            const uint32_t end = std::min<uint32_t>(m.opaque.first + m.opaque.count, uint32_t(f.vertices.size()));
            for (uint32_t k = m.opaque.first; k + 2 < end; k += 3) {
                const Vertex* x = &f.vertices[k];
                if (is(f, x[0], Material::DrawnShadow)) continue;
                float p[3][3];
                for (int c = 0; c < 3; c++) p[c][0] = along(x[c].pos, now_);
                const float x0 = std::min({p[0][0], p[1][0], p[2][0]}), x1 = std::max({p[0][0], p[1][0], p[2][0]});
                if (x0 > to[0] || x1 < from[0]) continue;
                for (int c = 0; c < 3; c++) p[c][1] = along(x[c].pos, now_ + 3), p[c][2] = along(x[c].pos, now_ + 6);
                const float z0 = std::min({p[0][2], p[1][2], p[2][2]}), z1 = std::max({p[0][2], p[1][2], p[2][2]});
                if (z0 > to[1] || z1 < from[1]) continue;
                bool level = false, known = false;
                for (Thing& t : things_) {
                    if (x0 > t.hi[0] || x1 < t.lo[0] || z0 > t.hi[2] || z1 < t.lo[2]) continue;
                    if (!known) {
                        known = true;
                        // (steeper than 45 degrees: a wall, a kerb's side)
                        const float a[3] = {p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]};
                        const float b[3] = {p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]};
                        const float n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
                        level = n[1] * n[1] > n[0] * n[0] + n[2] * n[2];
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
                        if (now <= t.low + over && now > t.ground) t.ground = now;
                    }
                }
            }
        }
    }

    std::vector<Part> parts_;
    std::vector<Thing> things_, last_;
    std::vector<uint32_t> ground_models_, root_, index_;
    float now_[9] = {}, before_[9] = {};
    float frames_ = 0;   // since the one before
    uint64_t number_ = 0;
    bool known_ = false;
};

}   // namespace nico
