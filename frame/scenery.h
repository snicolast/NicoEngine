// Geometry of the placements in one live world. The frame supplies observations,
// the bank owns the local vertices. No pointers into a frame survive update().
#pragma once
#include "frame_instances.h"
#include "mesh_frame.h"
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace nico {
class Scenery {
public:
    // One byte per four-corner polygon. Zero is a gap, 1 is a triangle,
    // 3 is the pair (0,1,2),(0,2,3). Winding and alpha passes belong to
    // the draw, not to the shape. Never infer faces from unused bank slots.
    struct Mesh {
        std::shared_ptr<const MeshStore> bank;
        uint32_t first = 0, triangles = 0;
        std::vector<uint8_t> faces;
        float lo[3]{}, hi[3]{};
        uint32_t end() const { return first + 4 * uint32_t(faces.size()); }

        template<class F> void for_each_polygon(F visit) const {
            for (size_t i = 0; i < faces.size(); ++i)
                if (faces[i]) visit(bank->corners.get() + first + 4 * i, faces[i] == 3 ? 4 : 3);
        }
    };

    struct Object {
        std::shared_ptr<const Mesh> mesh;
        uint64_t last = 0;
        uint32_t model = 0, slot = NO_INDEX, submitted = 0;
        float world[12]{};  // local to displayed world, even when retained
        float view[12]{};   // exact current draw, only when in_scene()
        bool ambiguous = false;  // an unassigned copy could occupy this site
        bool in_scene() const { return slot != NO_INDEX; }

        // Conservative bounds of the observed geometry, independent of the
        // camera. Transform the local box once, even for a reflected copy.
        struct Box { double centre[3]{}, half[3]{}; };
        Box bounds() const {
            Box box;
            for (int k = 0; k < 3; ++k) {
                box.centre[k] = world[9+k];
                for (int j = 0; j < 3; ++j) {
                    const double lo = mesh->lo[j], hi = mesh->hi[j], x = world[3*j+k];
                    box.centre[k] += x * (lo + hi) * 0.5;
                    box.half[k] += std::abs(x) * (hi - lo) * 0.5;
                }
            }
            return box;
        }
    private:
        friend class Scenery;
        bool listed = false;
    };

    uint64_t world() const { return world_; }
    size_t mesh_count() const { return meshes_.size(); }
    const auto& objects() const { return objects_; }
    const Object* find(uint64_t id) const {
        const auto it = objects_.find(id);
        return it == objects_.end() ? nullptr : &it->second;
    }

    uint32_t world_view() const { return world_view_; }
    bool uncertain(uint64_t id) const { return uncertain_.contains(id); }

    void update(const Frame& f, float units_per_metre = 0, bool companions = PlacementViews::requested()) {
        try {
            const auto* ids = f.instances.get();
            const auto* data = f.mesh.get();
            if (!ids || !ids->world || (data && (!data->store || data->count > MeshStore::capacity ||
                data->count % 4 || data->triangles.size() != f.vertices.size() / 3 || f.vertices.size() % 3))) {
                clear();
                return;
            }
            if (world_ != ids->world || f.number < number_ ||
                (data && (bank_.lock() != data->store || data->count < prefix_))) clear();
            world_ = ids->world;
            number_ = f.number;
            if (data) {
                bank_ = data->store;
                prefix_ = data->count;
                masks_.resize(prefix_ / 4);
            }

            const PlacementViews views(f, companions);
            const Sites sites(views, *ids, units_per_metre);
            world_view_ = sites.comparable;
            uncertain_.clear();
            for (auto& [id, object] : objects_) object.listed = false;
            for (const auto& e : ids->entries) {
                if (e.model_index == NO_INDEX && sites.conflicts(*ids, e))
                    uncertain_.insert(e.id);
                auto it = objects_.find(e.id);
                if (it == objects_.end()) {
                    if (e.model_index == NO_INDEX) continue;
                    it = objects_.try_emplace(e.id).first;
                }
                auto& o = it->second;
                if (o.listed) {  // two placements claim the same handle
                    clear();
                    return;
                }
                if (e.model_index != NO_INDEX) {
                    if (!data || e.model_index >= f.models.size() || ids->at_model(e.model_index) != e.id) continue;
                    const auto& m = f.models[e.model_index];
                    if (m.id != e.model || !views.includes(m.view)) continue;
                    o.mesh = observe(*data, m, o.view);
                    if (!o.mesh) continue;
                    o.submitted = m.opaque.count/3 + m.translucent.count/3 + m.culled.count/3;
                    o.model = e.model;
                    o.last = e.last;
                } else {
                    // A missed delivery can include a different shape. Do not
                    // label an older observation as the last one we never saw.
                    if (!o.mesh || e.model != o.model || e.last != o.last) continue;
                    std::fill_n(o.view, 12, 0.f);
                }
                o.slot = e.model_index;
                o.ambiguous = uncertain(e.id);
                for (int j = 0; j < 4; ++j) {
                    const float* p = e.transform + 3*j;
                    for (int k = 0; k < 3; ++k)
                        o.world[3*j+k] = ids->display[k]*p[0] + ids->display[3+k]*p[1] +
                                         ids->display[6+k]*p[2] + (j == 3 ? ids->display[9+k] : 0.f);
                }
                o.listed = finite(o.world, 12);
            }
            std::erase_if(objects_, [](const auto& pair) { return !pair.second.listed; });
            std::erase_if(meshes_, [&](const auto& pair) {
                if (pair.second.use_count() > 1) return false;
                bytes_ -= pair.second->faces.size();
                return true;
            });
        } catch (const std::bad_alloc&) {
            clear();  // optional, never take down the ordinary view
        }
    }

    void clear() {
        world_ = number_ = 0;
        world_view_ = NO_INDEX;
        prefix_ = 0;
        bytes_ = 0;
        bank_.reset();
        masks_.clear();
        objects_.clear();
        uncertain_.clear();
        meshes_.clear();
    }

private:
    // Inspection only. Shadow history keeps FrameInstances::unresolved.
    // Compare the measured origins in the displayed world. Allow one 5 cm
    // placement error on each side. Without a comparable view keep the doubt.
    struct Sites {
        struct Point { float xyz[3]{}; bool known = false; };
        std::unordered_multimap<uint32_t, Point> loose;
        uint32_t comparable = NO_INDEX;
        float radius2 = 0;
        Sites(const PlacementViews& views, const FrameInstances& ids, float metre) {
            const auto& f = views.frame;
            if (views.world == NO_INDEX) return;
            const auto& v = f.views[views.world];
            const float radius = 0.1f * metre;
            radius2 = radius * radius;
            bool valid = metre > 0 && std::isfinite(radius2), measured = false;
            for (const auto& e : ids.entries) {
                if (e.model_index == NO_INDEX) continue;
                measured = true;
                if (e.model_index >= f.models.size() || ids.at_model(e.model_index) != e.id ||
                    !views.includes(f.models[e.model_index].view)) valid = false;
            }
            for (int k = 0; k < 3; ++k) {
                const auto* a = v.world_axes + 3*k;
                const float length2 = a[0]*a[0] + a[1]*a[1] + a[2]*a[2];
                if (!(std::abs(length2 - 1.f) < .01f)) valid = false;
            }
            if (valid && measured) comparable = views.world;
            for (size_t i = 0; i < f.models.size(); ++i) {
                const auto& m = f.models[i];
                if (ids.at_model(uint32_t(i)) || m.id < 0x100000u || m.view >= f.views.size() ||
                    (!views.includes(m.view) && f.views[m.view].role != View::Role::World)) continue;
                Point p;
                p.known = comparable != NO_INDEX && views.includes(m.view);
                for (int k = 0; k < 3; ++k) {
                    float x = 0;
                    for (int j = 0; j < 3; ++j) x += m.origin[j] * v.world_axes[3*k+j];
                    p.xyz[k] = v.eye[k] + x;
                }
                loose.emplace(m.id, p);
            }
        }
        bool conflicts(const FrameInstances& ids, const NicoSceneryInstance& e) const {
            auto [it, end] = loose.equal_range(e.model);
            if (it == end) return ids.unresolved(e.model);
            for (; it != end; ++it) {
                const auto& p = it->second;
                if (!p.known) return true;
                float d2 = 0;
                for (int k = 0; k < 3; ++k) {
                    const float d = p.xyz[k] - ids.position(e, k);
                    d2 += d*d;
                }
                if (!std::isfinite(d2) || d2 <= radius2) return true;
            }
            return false;
        }
    };
    uint32_t world_view_ = NO_INDEX;
    std::unordered_set<uint64_t> uncertain_;
    uint64_t world_ = 0, number_ = 0;
    uint32_t prefix_ = 0;
    size_t bytes_ = 0;
    std::weak_ptr<const MeshStore> bank_;
    std::unordered_map<uint64_t, Object> objects_;
    std::unordered_multimap<uint32_t, std::shared_ptr<const Mesh>> meshes_;
    std::vector<uint8_t> masks_;

    static bool finite(const float* p, size_t count) {
        return std::all_of(p, p + count, [](float x) { return std::isfinite(x); });
    }

    struct Marked {
        std::vector<uint8_t>& masks;
        uint32_t first = NO_INDEX, end = 0;
        ~Marked() { if (end) std::fill(masks.begin() + first, masks.begin() + end, uint8_t(0)); }
    };

    std::shared_ptr<const Mesh> observe(const MeshFrame& data, const Model& m, float* view) {
        Marked marked{masks_};
        uint32_t pose = NO_INDEX;
        for (auto r : {m.opaque, m.translucent, m.culled}) {
            if (!r.count) continue;
            if (r.first % 3 || r.count % 3 || uint64_t(r.first) + r.count > data.triangles.size() * 3) return {};
            for (uint32_t i = r.first / 3; i < r.end() / 3; ++i) {
                const auto& t = data.triangles[i];
                const uint32_t base = t.corner & 0x3fffffffu;
                if (base % 4 || base >= prefix_ || t.pose >= data.poses.size() ||
                    (t.previous != NO_INDEX && t.previous > 7)) return {};
                if (pose == NO_INDEX) pose = t.pose;
                if (pose != t.pose) return {};
                const uint32_t poly = base / 4;
                marked.first = (std::min)(marked.first, poly);
                marked.end = (std::max)(marked.end, poly + 1);
                masks_[poly] |= uint8_t(1u << ((t.corner >> 30) & 1));
            }
        }
        if (pose == NO_INDEX || !finite(data.poses[pose].current, 12)) return {};
        std::copy_n(data.poses[pose].current, 12, view);
        const uint32_t first = 4 * marked.first, count = marked.end - marked.first;
        const auto begin = masks_.begin() + marked.first;
        auto [it, stop] = meshes_.equal_range(first);
        for (; it != stop; ++it) {
            const auto& other = it->second->faces;
            if (other.size() == count && std::equal(other.begin(), other.end(), begin)) return it->second;
        }
        // Bound even adversarial combinations of subsets to four times
        // the number of polygons in a full bank, with no new corner data.
        if (bytes_ + count > MeshStore::capacity || std::find(begin, begin + count, 2) != begin + count) return {};
        auto shape = std::make_shared<Mesh>();
        shape->bank = data.store;
        shape->first = first;
        shape->faces.assign(begin, begin + count);
        std::copy_n(data.store->corners[first].pos, 3, shape->lo);
        std::copy_n(shape->lo, 3, shape->hi);
        bool valid = true;
        shape->for_each_polygon([&](const NicoMeshCorner* p, int n) {
            for (int i = 0; i < n; ++i) {
                for (int k = 0; k < 3; ++k) {
                    const float x = p[i].pos[k];
                    valid &= std::isfinite(x);
                    if (x < shape->lo[k]) shape->lo[k] = x;
                    if (x > shape->hi[k]) shape->hi[k] = x;
                }
            }
            shape->triangles += n - 2;
        });
        if (!valid) return {};
        meshes_.emplace(first, shape);
        bytes_ += count;
        return shape;
    }
};
} // namespace nico
