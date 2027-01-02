// Optional sun casters from measured, stationary scenery placements.
// Cached positions stay in anchor space. They never enter the camera list.
#pragma once
#include "r3d_scene.h"
#include "../frame/frame_instances.h"
#include "../frame/profile_csv.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace nico::sun_history {
enum class Mode { Off, Measure, Cast };
inline Mode mode() {
    static const Mode m = [] {
        const auto* v = std::getenv("NICO_R3D_SHADOW_HISTORY");
        const auto* ids = std::getenv("NICO_R3D_INSTANCES");
        // (the placements it needs come with the frame, when the game sends them)
        if (!v || (ids && *ids && std::strcmp(ids, "1"))) return Mode::Off;
        if (!std::strcmp(v, "measure")) return Mode::Measure;
        return !std::strcmp(v, "1") ? Mode::Cast : Mode::Off;
    }();
    return m;
}

using Point = std::array<float, 3>;
inline float dot(const Point& a, const Point& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline Point cross(const Point& a, const Point& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
struct Transform {
    Point col[3]{}, offset{}, inverse[3]{};
    bool set(const R3DViewport& v, const FrameInstances& ids) {
        for (int j = 0; j < 3; ++j) {
            for (int k = 0; k < 3; ++k) {
                offset[k] += v.world_axes[3 * j + k] * (ids.display[9 + j] - v.camera[j]);
                for (int c = 0; c < 3; ++c) col[c][k] += v.world_axes[3 * j + k] * ids.display[3 * c + j];
            }
        }
        const float det = dot(col[0], cross(col[1], col[2]));
        if (!(std::abs(det) > 0.98f && std::abs(det) < 1.02f)) return false;
        for (int i = 0; i < 3; ++i) {
            inverse[i] = cross(col[(i + 1) % 3], col[(i + 2) % 3]);
            for (auto& x : inverse[i]) x /= det;
        }
        return true;
    }
    Point anchor(const float* v) const {
        Point d{v[0] - offset[0], v[1] - offset[1], v[2] - offset[2]};
        return {dot(inverse[0], d), dot(inverse[1], d), dot(inverse[2], d)};
    }
    Point view(const Point& p) const {
        Point v = offset;
        for (int k = 0; k < 3; ++k)
            for (int i = 0; i < 3; ++i) v[k] += col[i][k] * p[i];
        return v;
    }
};

struct Bounds {
    Point lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    void add(const Point& p) {
        for (int i = 0; i < 3; ++i) {
            lo[i] = (std::min)(p[i], lo[i]);
            hi[i] = (std::max)(p[i], hi[i]);
        }
    }
};
struct Frusta {
    struct Plane {
        Point n;
        float d;
    };
    Plane camera[6];
    Point sun;
    float reach, margin;
    Frusta(const float* lens, const float* light, float range, float metre)
        : camera{{{lens[0], 0, lens[2] - 1}, 0}, {{-lens[0], 0, -lens[2] - 1}, 0},
                 {{0, lens[1], lens[3] - 1}, 0}, {{0, -lens[1], -lens[3] - 1}, 0},
                 {{0, 0, -1}, -0.001f},          {{0, 0, 1}, range}},
          sun{light[0], light[1], light[2]}, reach(400.f * metre), margin(0.10f * metre) {}

    enum Result { Visible, Miss, Possible };
    Result test(const Bounds& b, const Transform& pose) const {
        Point centre{}, extent{};
        for (int i = 0; i < 3; ++i) {
            centre[i] = (b.lo[i] + b.hi[i]) * 0.5f;
            extent[i] = (b.hi[i] - b.lo[i]) * 0.5f;
        }
        const auto p = pose.view(centre);
        bool outside = false;
        float from = 0, to = reach;
        // Along -sun, intersect the times at which the swept box can
        // meet each receiver plane. The camera itself has no far plane.
        for (int k = 0; k < 6; ++k) {
            const auto& f = camera[k];
            float support = dot(p, f.n) + f.d;
            for (int j = 0; j < 3; ++j) support += extent[j] * std::abs(dot(pose.col[j], f.n));
            if (!std::isfinite(support)) return Visible;
            if (k < 5 && support < -margin * std::sqrt(dot(f.n, f.n))) outside = true;
            const float rate = dot(sun, f.n);
            if (rate > 1e-6f)
                to = (std::min)(to, support / rate);
            else if (rate < -1e-6f)
                from = (std::max)(from, support / rate);
            else if (support < 0)
                to = -1;
        }
        if (!outside) return Visible;
        return from <= to ? Possible : Miss;
    }
};

enum class Reason {
    Unknown, Ordinary, Ineligible, Unobserved, InView, Ambiguous, Outside, Above, Budget, Hidden, Candidate
};
struct Decision {
    Reason reason = Reason::Unknown;
    size_t cached = 0, submitted = 0;
};

class History {
    struct Triangle {
        Point p[3];
        uint32_t surface;
    };
    struct Record {
        Bounds box;
        std::vector<Triangle> faces;
        uint64_t seen = 0, visited = 0, first_cast = 0;
        bool blocked = false;
        Decision decision;
        Reason blocked_by = Reason::InView;
    };
    std::unordered_map<uint64_t, Record> records_;
    std::vector<uint32_t> order_;
    Transform current_{}, previous_{};
    uint64_t world_ = 0, frame_ = 0, serial_ = ~uint64_t(0);
    size_t stored_ = 0;
    static constexpr size_t max_faces = 160000;
    static constexpr uint32_t min_observations = 24;
    static constexpr uint64_t hold = 240, max_step = 12;
    profile::Csv log_{".sun.csv", "frame,world,active,stored,faces,absent,blocked,offscreen,miss,expired,possible,"
                                  "objects,triangles,returned,overflow,ns"};
    profile::Csv events_{".sun_events.csv", "frame,world,id,model,last,first,observations,triangles,status"};

    // Invert the renderer's source mapping once, only on a frame with
    // something new to cache. The extra copy of the back faces is last.
    void order(const R3DScene& s, const R3DViewport& w) {
        order_.assign(s.vertices.size() / 3, NO_INDEX);
        auto take = [&](size_t start, size_t count) {
            for (size_t i = start; i < start + count; i += 3) {
                const auto src = s.mesh_order[i / 3];
                if (src < order_.size()) order_[src] = uint32_t(i);
            }
        };
        take(w.opaque_first, w.opaque_count);
        take(s.vertices.size() + w.back_first, w.back_count);
    }
    bool capture(Record& r, const R3DScene& s, const R3DViewport& w, Range front, Range back, float metre) {
        if (order_.empty()) order(s, w);
        auto read = [&](Range part) {
            if (part.count % 3 ||
                (part.count && (part.first % 3 || uint64_t(part.first) + part.count > s.vertices.size())))
                return false;
            for (uint32_t j = 0; j < part.count; j += 3) {
                const auto i = order_[(part.first + j) / 3];
                if (i == NO_INDEX) return false;
                const auto* v = i < s.vertices.size() ? &s.vertices[i] : &s.backs[i - s.vertices.size()];
                const auto flags = v->flags;
                if (!(flags & R3D_WORLD) ||
                    (flags & (R3D_ACTOR | R3D_CAR | R3D_DUST | R3D_GAME_RAIN | R3D_RAIN | R3D_LOD_FADE | R3D_APPEARS)))
                    return false;
                Triangle t{};
                for (int k = 0; k < 3; ++k) {
                    t.p[k] = current_.anchor(v[k].pos);
                    for (float x : t.p[k])
                        if (!std::isfinite(x)) return false;
                    r.box.add(t.p[k]);
                }
                // Transparent and animated texture data can be replaced
                // while a model is absent. TRANSLATOR affects RGB only.
                if (flags & (R3D_CASTS_NO_SHADOW | R3D_ALPHA_TEST | R3D_TEX_ALPHA | R3D_LAYERED) ||
                    v->surface == R3D_SURFACE_DRAWN_SHADOW || v->surface == R3D_SURFACE_OVERHEAD || v->surface == R3D_SURFACE_SKY || (v->color >> 24) != 255)
                    continue;
                if (t.p[0] == t.p[1] || t.p[0] == t.p[2] || t.p[1] == t.p[2]) continue;
                t.surface = v->surface == R3D_SURFACE_UNCLIPPED_CASTER ? uint32_t(R3D_SURFACE_UNCLIPPED_CASTER) : 0u;
                r.faces.push_back(t);
            }
            return true;
        };
        if (!read(front) || !read(back) || r.faces.empty()) return false;
        // Exclude small props, flat road markings and isolated scraps.
        const auto& b = r.box;
        return b.hi[1] - b.lo[1] >= metre && (std::max)(b.hi[0] - b.lo[0], b.hi[2] - b.lo[2]) >= 2 * metre;
    }

public:
    static constexpr size_t max_vertices = 32766;
    std::vector<R3DVertex> vertices;
    struct Stats {
        size_t active = 0, absent = 0, blocked = 0, offscreen = 0, miss = 0, expired = 0, possible = 0, objects = 0,
               returned = 0, overflow = 0;
    } stats;
    uint64_t frame() const { return frame_; }
    uint64_t world() const { return world_; }
    Decision decision(uint64_t id) const {
        auto it = records_.find(id);
        return it == records_.end() ? Decision{} : it->second.decision;
    }
    void clear() {
        records_.clear();
        vertices.clear();
        world_ = frame_ = stored_ = 0;
        serial_ = ~uint64_t(0);
        stats = {};
    }
    void update(const R3DScene& s, const R3DViewport& w, uint64_t serial, const float* lens, const float* light,
                float range, float metre, bool cut) {
        if (serial_ == serial) return;
        const auto start = log_ ? profile::now() : 0;
        const auto* ids = s.instances.get();
        Transform now{};
        if (!ids || !ids->world || !w.world || !w.casts || w.space || !(metre > 0 && range > 0) || w.opaque_first % 3 ||
            w.opaque_count % 3 || w.back_first % 3 || w.back_count % 3 ||
            size_t(w.opaque_first) + w.opaque_count > s.vertices.size() ||
            size_t(w.back_first) + w.back_count > s.backs.size() || s.vertices.size() % 3 || s.backs.size() % 3 ||
            s.mesh_order.size() != (s.vertices.size() + s.backs.size()) / 3 || !now.set(w, *ids)) {
            clear();
            return;
        }
        if (world_ != ids->world || s.frame < frame_ || s.frame - frame_ > max_step || cut) clear();
        const bool repeated = world_ && frame_ == s.frame;
        serial_ = serial;
        stats = {};
        vertices.clear();
        order_.clear();
        world_ = ids->world;
        frame_ = s.frame;
        previous_ = records_.empty() || repeated ? now : current_;
        current_ = now;
        const Frusta tests(lens, light, range, metre);
        for (const auto& e : ids->entries)
            if (e.model_index != NO_INDEX) ++stats.active;
        // No measured world (or only isolated matches) cannot establish
        // that the game removed anything at all.
        if (stats.active < 8) {
            clear();
            return;
        }
        auto hidden = [&](uint64_t id) {
            return !s.muted_instances.empty() &&
                   std::binary_search(s.muted_instances.begin(), s.muted_instances.end(), id);
        };
        ids->for_each_part([&](const NicoSceneryInstance& instance, Range front, Range trans, Range back) {
            const auto* e = &instance;
            if (e->observations < min_observations) return;
            // A hidden model has collapsed triangles. Never cache that as its geometry.
            if (hidden(e->id) && !records_.count(e->id)) return;
            auto [it, fresh] = records_.try_emplace(e->id);
            Record& r = it->second;
            if (fresh) {
                if (trans.count || (uint64_t(front.count) + back.count) / 3 > max_vertices / 3 ||
                    !capture(r, s, w, front, back, metre) || stored_ + r.faces.size() > max_faces) {
                    if (stored_ + r.faces.size() > max_faces) ++stats.overflow;
                    std::vector<Triangle>().swap(r.faces);
                } else
                    stored_ += r.faces.size();
            }
            if (r.first_cast) {
                ++stats.returned;
                if (events_) events_.row(frame_, world_, e->id, e->model, r.seen, r.first_cast, e->observations, 0, 2);
            }
            r.first_cast = 0;
            r.decision = {hidden(e->id) ? Reason::Hidden :
                          r.faces.empty() ? Reason::Ineligible : Reason::Ordinary, r.faces.size(), 0};
            r.blocked = false;
            r.seen = frame_;
            r.visited = serial;
        });
        for (const auto& e : ids->entries) {
            if (e.model_index != NO_INDEX) continue;
            auto it = records_.find(e.id);
            if (it == records_.end()) continue;
            auto& r = it->second;
            r.visited = serial;
            r.decision = {Reason::Ineligible, r.faces.size(), 0};
            if (r.faces.empty()) continue;
            ++stats.absent;
            if (e.last != r.seen || frame_ <= e.last || frame_ - e.last > hold) {
                r.decision.reason = Reason::Unobserved;
                ++stats.expired;
                continue;
            }
            const auto result = tests.test(r.box, current_);
            // A missing object that ought to be visible may have been
            // removed by the game. Do not resurrect it on the next pan.
            if (!r.blocked && (result == Frusta::Visible || ids->unresolved(e.model))) {
                r.blocked = true;
                r.blocked_by = result == Frusta::Visible ? Reason::InView : Reason::Ambiguous;
            }
            // Keep testing the safety rules during a temporary hide.
            if (hidden(e.id)) {
                r.decision.reason = Reason::Hidden;
                continue;
            }
            if (r.blocked) {
                r.decision.reason = r.blocked_by;
                ++stats.blocked;
                continue;
            }
            ++stats.offscreen;
            if (result == Frusta::Miss) {
                r.decision.reason = Reason::Outside;
                ++stats.miss;
                continue;
            }
            ++stats.possible;
            if (vertices.size() + 3 * r.faces.size() > max_vertices) {
                r.decision.reason = Reason::Budget;
                ++stats.overflow;
                continue;
            }
            const size_t before = vertices.size();
            for (const auto& tri : r.faces) {
                if (!tri.surface && (std::min)({ids->position(tri.p[0].data(), 1), ids->position(tri.p[1].data(), 1),
                                                ids->position(tri.p[2].data(), 1)}) -
                                            w.ground >
                                        35.f * metre)
                    continue;
                for (const auto& p : tri.p) {
                    auto& v = vertices.emplace_back();
                    const auto to = current_.view(p), from = previous_.view(p);
                    std::copy_n(to.data(), 3, v.pos);
                    std::copy_n(from.data(), 3, v.prev);
                    v.nrm[1] = 1;
                    v.flags = R3D_WORLD;
                    v.color = ~0u;
                    v.surface = tri.surface;
                }
            }
            if (vertices.size() == before) {
                r.decision.reason = Reason::Above;
                continue;
            }
            r.decision = {Reason::Candidate, r.faces.size(), (vertices.size() - before) / 3};
            if (!r.first_cast) r.first_cast = frame_;
            ++stats.objects;
            if (events_)
                events_.row(frame_, world_, e.id, e.model, r.seen, r.first_cast, e.observations,
                            (vertices.size() - before) / 3, 1);
        }
        for (auto it = records_.begin(); it != records_.end();) {
            if (it->second.visited == serial)
                ++it;
            else {
                stored_ -= it->second.faces.size();
                it = records_.erase(it);
            }
        }
        if (log_)
            log_.row(frame_, world_, stats.active, records_.size(), stored_, stats.absent, stats.blocked,
                     stats.offscreen, stats.miss, stats.expired, stats.possible, stats.objects, vertices.size() / 3,
                     stats.returned, stats.overflow, profile::now() - start);
    }
};
} // namespace nico::sun_history
