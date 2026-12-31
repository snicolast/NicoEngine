#pragma once
#include "scene/placement_index.h"
#include "placement_basis.h"
#include "scene/r3d_scene.h"
#include "../frame/rigid_mesh.h"
#include "../frame/profile_csv.h"
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace model3_world {

// One writer, on the live game's build thread. No dependency on the
// renderer consuming every frame or on GPU mesh expansion being enabled.
class InstanceStream {
    static bool recovery_requested() {
        const char* s = std::getenv("NICO_R3D_RECOVER_PLACEMENTS");
        return s && !std::strcmp(s, "1");
    }
    const bool recover_ = recovery_requested();
    PlacementIndex index_;
    const bool rigid_ = nico::rigid_requested();
    std::vector<PlacementSample> samples_;
    std::shared_ptr<const nico::FrameInstances> last_;
    uint64_t binding_ = 0, reference_ = 0;
    nico::profile::Csv csv_{".instances.csv",
        "frame,world,measured,samples,confirmed,active,returned,ambiguous,invalid,full,expired,tracks,ns,calibrated"};

    float display_[12] = {1,0,0,0,1,0,0,0,1,0,0,0};
    bool calibrated_ = false;

    bool collect(const R3DSceneBuilder& b, const R3DScene& s, const nico::Frame& frame) {
        samples_.clear();
        const auto& groups = b.instances();
        const auto& list = b.draw_list();
        if (list.frame != s.frame || s.frame != frame.number || list.mismatches || list.draws.empty()) return false;
        // real3d_to_frame emits each build group once, in display priority
        // order. Extra views may repeat a group. Check the exact destination.
        std::vector<bool> taken(groups.size());
        size_t first = 0;
        for (size_t i = 0; i < s.viewports.size(); ++i) {
            const auto& v = s.viewports[i];
            const auto group = v.build_index;
            if (group >= groups.size() || taken[group]) continue;
            taken[group] = true;
            const auto& items = groups[group];
            if (first + items.size() > frame.models.size()) return false;
            if (!v.world) { first += items.size(); continue; }
            if (i >= frame.views.size()) return false;
            const PlacementBasis basis(b, v, recover_);
            std::copy_n(basis.display,12,display_);
            calibrated_ = basis.calibrated;
            samples_.reserve(items.size());
            for (const auto& draw : list.draws) {
                if (draw.viewport != group || draw.mesh == model3_mesh::no_mesh ||
                    draw.mesh >= b.meshes().size() || draw.instance >= items.size()) continue;
                const auto& item = items[draw.instance];
                const uint32_t model = uint32_t(first + draw.instance);
                const auto& output = frame.models[model];
                if (output.view != i || output.key != item.key || output.id != item.start) return false;
                auto& p = samples_.emplace_back();
                p.model = item.start;
                p.end = item.model_end;
                p.index = model;
                basis.measure(draw,item,p);
            }
            return true;
        }
        return false;
    }

    void build(const R3DSceneBuilder& b, const R3DScene& s, const nico::Frame& frame) {
        const auto start = csv_ ? nico::profile::now() : 0;
        const bool reset = binding_ != b.instance_binding() || reference_ != b.world_reference();
        binding_ = b.instance_binding();
        reference_ = b.world_reference();
        last_.reset();
        if (!reference_) return;
        const bool measured = b.world_measured() && collect(b, s, frame);
        auto out = std::make_shared<nico::FrameInstances>();
        std::copy_n(display_, 12, out->display);
        // A quantised basis is not quite rigid. A match just inside the
        // radius in anchor space must also fit in the rendered world.
        auto fits = [&](const PlacementSample& anchor, const PlacementSample& p, float radius2) {
            const auto& m = frame.models[p.index];
            const auto& v = frame.views[m.view];
            float error2 = 0;
            for (int k = 0; k < 3; ++k) {
                float x = 0;
                for (int j = 0; j < 3; ++j) x += m.origin[j] * v.world_axes[3*k+j];
                const float delta = v.eye[k] + x - out->position(anchor.xyz, k);
                error2 += delta * delta;
            }
            return error2 <= radius2;
        };
        index_.update(s.frame, reset, measured, samples_, out->entries, fits);
        out->world = index_.world();
        if (rigid_) nico::link_rigid(frame, *out);
        if (!out->entries.empty()) last_ = std::move(out);
        if (csv_) {
            const auto& stats = index_.stats;
            csv_.row(s.frame, index_.world(), measured, stats.samples, last_ ? last_->entries.size() : 0,
                     stats.active, stats.returned, stats.ambiguous, stats.rejected, stats.full, stats.expired,
                     index_.size(), nico::profile::now() - start, calibrated_);
        }
    }

public:
    explicit InstanceStream(float units_per_metre) : index_(0.05f * units_per_metre) {}
    void attach(const R3DSceneBuilder& b, const R3DScene& s, nico::Frame& frame, bool rebuild) {
        if (rebuild) {
            try {
                build(b, s, frame);
            } catch (const std::bad_alloc&) {
                last_.reset();
                reference_ = 0;
            }
        }
        frame.instances = last_;
    }
};
}   // namespace model3_world
