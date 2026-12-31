// Session-only instance selection. Never write to the game's frame or a Mod.
#pragma once
#include "../frame/frame_instances.h"
#include "../frame/mesh_frame.h"
#include "../frame/scenery.h"
#include "../frame/free_view.h"
#include "../frame/viewport_pick.h"
#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

namespace viewer {
struct InstanceInspector {
    bool active = false, resume = false, highlight = true;
    uint64_t world = 0, number = 0, id = 0;
    int local = -1, index = -1;
    bool lost = false;
    std::vector<uint64_t> hidden;   // sorted, also read by the shadow pass
    std::vector<int> local_hidden;
    char search[32]{};
    int tab = 0;
    bool reveal = false;
    float yaw = -0.55f, pitch = 0.32f;
    nico::Options looks;   // how the picture was looked at when it opened: given back when it closes

    // CameraControl takes a target in the original frame's coordinates.
    // The view axes can be quantised or reflected. Solve A*x = centre-eye
    // instead of treating the transpose as the inverse.
    static bool last_site(const nico::Scenery::Object& o, const nico::View& v, nico::Bounds& target) {
        if (o.in_scene() || o.ambiguous || !o.mesh || v.role != nico::View::Role::World) return false;
        const auto box = o.bounds();
        double inverse[9];
        for (int j = 0; j < 3; ++j) {
            const auto* a = v.world_axes + 3*((j+1)%3);
            const auto* b = v.world_axes + 3*((j+2)%3);
            for (int k = 0; k < 3; ++k)
                inverse[3*j+k] = double(a[(k+1)%3])*b[(k+2)%3] - double(a[(k+2)%3])*b[(k+1)%3];
        }
        double det = 0;
        for (int k = 0; k < 3; ++k) det += v.world_axes[k]*inverse[k];
        if (!(std::abs(std::abs(det)-1.) < .01)) return false;
        nico::Bounds result{};
        double radius2 = 0;
        for (int k = 0; k < 3; ++k) {
            double x = 0, half = 0;
            for (int j = 0; j < 3; ++j) {
                const double c = inverse[3*j+k]/det;
                x += c * (box.centre[j]-v.eye[j]);
                half += std::abs(c)*box.half[j];
            }
            result.centre[k] = float(x);
            if (!std::isfinite(result.centre[k])) return false;
            radius2 += half*half;
        }
        result.radius = float(std::sqrt(radius2));
        if (!std::isfinite(result.radius) || result.radius <= 0) return false;
        target = result;
        return true;
    }

    // A weak reference to the last observation. A retained placement is not
    // itself proof that its geometry was uploaded or that its bank is current.
    struct Backing {
        std::weak_ptr<const nico::MeshStore> bank;
        uint32_t end = 0, linked = 0, triangles = 0;
        bool resident(uint32_t prefix) const { return linked && end <= prefix && !bank.expired(); }
    } backing;

    static Backing mesh_of(const nico::Frame& f, uint32_t model) {
        Backing b;
        if (model >= f.models.size()) return b;
        const auto& m = f.models[model];
        if (f.mesh) b.bank = f.mesh->store;
        for (auto r : {m.opaque, m.translucent, m.culled}) {
            if (r.first % 3 || r.count % 3 || uint64_t(r.first) + r.count > f.vertices.size()) continue;
            b.triangles += r.count / 3;
            if (!f.mesh) continue;
            for (uint32_t i = r.first / 3; i < r.end() / 3 && i < f.mesh->triangles.size(); ++i) {
                const auto& t = f.mesh->triangles[i];
                const auto end = (t.corner & 0x3fffffffu) + 4;
                if (end <= f.mesh->count && t.pose < f.mesh->poses.size() && (t.previous == ~0u || t.previous < 8)) {
                    b.end = (std::max)(b.end, end);
                    ++b.linked;
                }
            }
        }
        return b;
    }

    template<class T> static void toggle(std::vector<T>& list, T value) {
        auto it = std::lower_bound(list.begin(), list.end(), value);
        if (it != list.end() && *it == value) list.erase(it);
        else list.insert(it, value);
    }
    const NicoSceneryInstance* current(const nico::Frame& f) const {
        return id && f.instances && f.instances->world == world ? f.instances->find(id) : nullptr;
    }
    bool muted(uint64_t handle) const {
        return handle && std::binary_search(hidden.begin(), hidden.end(), handle);
    }
    bool muted() const {
        return id ? muted(id) : local >= 0 && std::binary_search(local_hidden.begin(), local_hidden.end(), local);
    }
    void mute() {
        if (id) toggle(hidden, id);
        else if (local >= 0) toggle(local_hidden, local);
    }
    void clear_selection() {
        id = 0;
        index = local = -1;
        lost = reveal = false;
        backing = {};
    }
    void reset_hidden() {
        hidden.clear();
        local_hidden.clear();
    }
    void leave_frame() {
        local_hidden.clear();
        if (local >= 0) clear_selection();
    }
    // Resolve the slot again every frame. A Model::id names a mesh, not a
    // placement. Holding on to a slot could select another copy on return.
    void sync(const nico::Frame& f) {
        const auto* ids = f.instances.get();
        const uint64_t next = ids ? ids->world : 0;
        if (world != next || f.number < number) {
            const bool picked = id || local >= 0;
            clear_selection();
            reset_hidden();
            lost = picked;
        }
        if (number != f.number) leave_frame();
        world = next;
        number = f.number;
        if (ids) std::erase_if(hidden, [&](uint64_t i) { return !ids->find(i); });
        index = local;
        if (id) {
            const auto* e = current(f);
            if (!e) {
                clear_selection();
                lost = true;
            } else if (e->model_index < f.models.size() && ids->at_model(e->model_index) == id &&
                       f.models[e->model_index].id == e->model) {
                index = int(e->model_index);
            }
        }
        if (index >= 0 && size_t(index) >= f.models.size()) clear_selection();
        if (index >= 0) backing = mesh_of(f, uint32_t(index));
    }
    void select(const nico::Frame& f, uint64_t handle) {
        clear_selection();
        sync(f);
        id = handle;
        sync(f);
    }
    static nico::inspection::Hit hit(const nico::Frame& f, uint64_t session, int model) {
        const auto* ids = f.instances.get();
        return nico::inspection::from_slot(nico::inspection::Source::observations, session,
            ids ? ids->world : 0, model, f.models.size(), [&](size_t i) -> std::optional<uint64_t> {
                if (!ids || !ids->world) return {};
                const auto id = ids->at_model(uint32_t(i));
                const auto* e = id ? ids->find(id) : nullptr;
                if (!e || e->last != f.number || e->model_index != i || e->model != f.models[i].id) return {};
                return id;
            });
    }
    // This inspector itself lives for one session. Other clients pass
    // their own session generation to hit() when keeping keys outside it.
    void pick(const nico::Frame& f, int model) {
        clear_selection();
        sync(f);
        const auto selected = hit(f, 1, model);
        if (selected.slot < 0) return;
        if (selected.key) id = selected.key->item;
        else local = selected.slot;
        index = selected.slot;
        reveal = id != 0;
        backing = mesh_of(f, uint32_t(index));
    }
    void apply(nico::Frame& copy) const {
        if (copy.instances && copy.instances->world == world) {
            for (uint64_t handle : hidden) {
                const auto* e = copy.instances->find(handle);
                if (e && e->model_index < copy.models.size() && copy.instances->at_model(e->model_index) == handle)
                    copy.models[e->model_index].hidden = true;
            }
        }
        if (copy.number == number)
            for (int i : local_hidden)
                if (i >= 0 && size_t(i) < copy.models.size()) copy.models[size_t(i)].hidden = true;
    }
};
} // namespace viewer
