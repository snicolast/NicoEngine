#pragma once
#include "../frame/mesh_frame.h"
#include "scene/r3d_scene.h"
#include "nico_frame.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <span>

namespace model3_mesh {

// Owned by one live builder, hence one VROM binding. Polygon RAM and
// unrecognised triangles remain literal. No game-specific addresses here.
class MeshStream {
    static constexpr uint32_t flip = 1u << 31;
    std::shared_ptr<nico::MeshStore> store_;
    std::shared_ptr<const nico::MeshFrame> last_;
    uint32_t count_ = 0;
    std::vector<uint32_t> offsets_;

    uint32_t add(const Cache& cache, uint32_t id) {
        if (id == no_mesh || id >= cache.size()) return ~0u;
        if (offsets_.size() <= id) offsets_.resize(id + 1, ~0u);
        if (offsets_[id] != ~0u) return offsets_[id];
        const auto& polys = cache[id].polygons;
        if (polys.size() > (nico::MeshStore::capacity - count_) / 4) return ~0u;
        offsets_[id] = count_;
        for (const auto& p : polys) {
            const uint32_t w = p.h[3] >> 3 & 7, h = p.h[3] & 7;
            const float scale = (p.h[1] & 0x40) ? 1.f : .125f;
            const float sx = scale / float(32 << (w > 5 ? 0 : w));
            const float sy = scale / float(32 << (h > 5 ? 0 : h));
            for (const auto& c : p.corners) {
                auto& l = store_->corners[count_++];
                std::copy_n(c.pos, 3, l.pos);
                std::copy_n(c.nrm, 3, l.nrm);
                l.u = c.u * sx;
                l.v = c.v * sy;
                l.shade = c.shade;
            }
        }
        return offsets_[id];
    }

    // Motion Smooth decides correspondence and which corners actually moved.
    // Reuse its earlier transform only for the identical local triangle.
    uint32_t previous(uint32_t link, uint32_t code, NicoMeshPose& pose, uint32_t& chosen) const {
        if (!link) return ~0u;
        if (!last_ || link == ~0u || (link >> 3) >= last_->triangles.size()) return 0;
        const auto& old = last_->triangles[link >> 3];
        if ((old.corner & ~flip) != code || old.pose >= last_->poses.size()) return 0;
        if (chosen == ~0u) {
            chosen = old.pose;
            std::copy_n(last_->poses[chosen].current, 12, pose.previous);
        }
        return chosen == old.pose ? (link & 7) : 0;
    }

    std::shared_ptr<const nico::MeshFrame> build(const R3DSceneBuilder& b, const R3DScene& scene,
                                                 const nico::Frame& out, std::span<const uint8_t> changed) {
        const auto& faces = b.face_codes();
        const auto& backs = b.back_codes();
        const auto& links = b.mesh_links();
        const auto& list = b.draw_list();
        if (list.draws.empty() || list.mismatches || list.frame != scene.frame ||
            faces.size() * 3 != scene.vertices.size() || backs.size() * 3 != scene.backs.size() ||
            scene.vertices.size() + scene.backs.size() != out.vertices.size())
            return {};
        if (!store_) store_ = std::make_shared<nico::MeshStore>();
        auto data = std::make_shared<nico::MeshFrame>();
        data->store = store_;
        data->triangles.assign(out.vertices.size() / 3, {~0u, 0, 0});
        data->poses.reserve(list.draws.size());
        std::vector<const R3DViewport*> views(b.instances().size());
        for (const auto& v : scene.viewports)
            if (v.build_index < views.size()) views[v.build_index] = &v;
        for (const auto& d : list.draws) {
            if (d.viewport >= views.size() || !views[d.viewport] || d.instance >= b.instances()[d.viewport].size())
                continue;
            const auto start = add(b.meshes(), d.mesh);
            if (start == ~0u) continue;
            const auto& item = b.instances()[d.viewport][d.instance];
            const auto& v = *views[d.viewport];
            const auto pose = uint32_t(data->poses.size());
            auto& matrix = data->poses.emplace_back();
            for (int k = 0; k < 4; ++k)
                std::copy_n(d.matrix + 4 * k, 3, matrix.current + 3 * k);
            matrix.inv_scale = d.model_scale != 0.f ? 1.f / d.model_scale : 1.f;
            // An invalid transform (seen in The Lost World) can yield different
            // NaN bits on CPU and GPU. Keep this draw literal, including its
            // motion links next frame. Other instances of the mesh stay usable.
            if (!std::isfinite(d.model_scale) || !std::isfinite(matrix.inv_scale) ||
                !std::all_of(matrix.current, matrix.current + 12, [](float x) { return std::isfinite(x); }))
                continue;
            uint32_t prior = ~0u;
            const auto corners = b.meshes()[d.mesh].polygons.size() * 4;
            auto submit = [&](const uint32_t* range, uint32_t offset, const auto& codes, size_t base) {
                const size_t first = size_t(offset) + range[0], end = size_t(offset) + range[1];
                if (first > end || end > codes.size() * 3 || first % 3 || end % 3) return;
                for (size_t j = first, tri = (base + first) / 3; j < end; j += 3, ++tri) {
                    const auto local = codes[j / 3];
                    if ((local & 0x3fffffffu) >= corners) continue;
                    const auto* raw = (base ? scene.backs : scene.vertices).data() + j;
                    const auto* vert = out.vertices.data() + base + j;
                    // A HUD offset, a different back list or a snapped actor
                    // cannot be reconstructed from the original matrix.
                    if (tri >= changed.size() || changed[tri]) {
                        bool match = true;
                        for (int c = 0; c < 3; ++c)
                            for (int k = 0; k < 3; ++k)
                                match &= raw[c].pos[k] == vert[c].pos[k] &&
                                         raw[c].pos[k] - raw[c].prev[k] == vert[c].moved[k];
                        if (!match) continue;
                    }
                    const uint32_t code = start + local;
                    const auto link = tri < links.size() ? links[tri] : ~0u;
                    data->triangles[tri] = {code, pose, previous(link, code & ~flip, matrix, prior)};
                }
            };
            submit(item.opaque, v.opaque_first, faces, 0);
            submit(item.trans, v.trans_first, faces, 0);
            submit(item.back, v.back_first, backs, scene.vertices.size());
        }
        data->count = count_;
        return data->poses.empty() ? nullptr : data;
    }

  public:
    static bool requested() {
        const auto* value = std::getenv("NICO_R3D_RESIDENT");
        return value && (!std::strcmp(value, "1") || !std::strcmp(value, "check"));
    }
    void attach(const R3DSceneBuilder& b, const R3DScene& s, nico::Frame& out, bool rebuild,
                std::span<const uint8_t> changed = {}) {
        if (rebuild) {
            try {
                last_ = build(b, s, out, changed);
            } catch (const std::bad_alloc&) {
                last_.reset();
            }
        }
        out.mesh = last_;
    }
};
} // namespace model3_mesh
