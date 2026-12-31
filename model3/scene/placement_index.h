// Stable placements in one measured world. Addresses name reusable geometry,
// never the copy being drawn. A placement is anchored at its first observation.
#pragma once
#include "../../api/nico_game_api.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <unordered_map>
#include <vector>

namespace model3_world {
struct PlacementSample {
    uint32_t model = 0, end = 0, index = UINT32_MAX;
    float xyz[3]{}, scale[3]{}, axes[9]{};
    bool companion = false;
};

class PlacementIndex {
    static constexpr uint32_t confirmed = 8;
    static constexpr uint64_t grace = 4;
    struct Track {
        PlacementSample anchor;
        uint64_t id = 0, first = 0, last = 0, previous = 0;
        uint32_t count = 0, model_index = UINT32_MAX, flags = 0;
        bool world_seen = false;
    };
    struct Bucket {
        std::vector<Track> tracks;
        std::vector<size_t> candidates;
    };
    std::unordered_map<uint32_t, Bucket> by_model_;
    uint64_t world_ = 0, next_ = 1, frame_ = 0, measured_ = 0, before_ = 0;
    size_t size_ = 0, limit_;
    uint64_t retain_;
    float radius2_;

    static bool valid(const PlacementSample& p) {
        if (p.index == UINT32_MAX || p.model < 0x100000u || p.end <= p.model || p.end > 0x1000000u) return false;
        for (int k = 0; k < 3; ++k)
            if (!(p.scale[k] > 0) || !std::isfinite(p.scale[k]) || !std::isfinite(p.xyz[k])) return false;
        for (float x : p.axes) if (!std::isfinite(x)) return false;
        return true;
    }
    bool close(const PlacementSample& a, const PlacementSample& b) const {
        if (a.end != b.end) return false;
        float d2 = 0;
        for (int k = 0; k < 3; ++k) {
            const float d = a.xyz[k] - b.xyz[k];
            d2 += d*d;
        }
        if (d2 > radius2_) return false;
        for (int k = 0; k < 3; ++k)
            if (std::abs(a.scale[k] - b.scale[k]) > 0.001f) return false;
        for (int k = 0; k < 9; ++k)
            if (std::abs(a.axes[k] - b.axes[k]) > 0.01f) return false;
        return true;
    }
    static void publish(const Track& t, std::vector<NicoSceneryInstance>& entries) {
        const auto& p = t.anchor;
        auto& e = entries.emplace_back();
        e.id = t.id;
        e.first = t.first;
        e.last = t.last;
        e.previous = t.previous;
        e.observations = t.count;
        e.model = p.model;
        e.model_index = t.model_index;
        e.flags = t.model_index == UINT32_MAX ? 0 : t.flags;
        for (int k = 0; k < 3; ++k) {
            e.transform[9+k] = p.xyz[k];
            for (int j = 0; j < 3; ++j) e.transform[k*3+j] = p.axes[k*3+j]*p.scale[k];
        }
    }

public:
    struct Stats {
        size_t samples = 0, active = 0, returned = 0, ambiguous = 0, rejected = 0, full = 0, expired = 0;
    } stats;
    explicit PlacementIndex(float radius, uint64_t retain = 240, size_t limit = 8192)
        : limit_(limit), retain_(retain), radius2_(radius*radius) {}
    uint64_t world() const { return world_; }
    size_t size() const { return size_; }

    // An extrapolated camera cannot support a match or establish an absence.
    // A return requires an intervening measured scene, not a skipped vblank.
    void update(uint64_t frame, bool reset, bool measured, std::span<const PlacementSample> samples,
                std::vector<NicoSceneryInstance>& entries) {
        update(frame, reset, measured, samples, entries, [](const auto&, const auto&, float) { return true; });
    }

    template<class Check>
    void update(uint64_t frame, bool reset, bool measured, std::span<const PlacementSample> samples,
                std::vector<NicoSceneryInstance>& entries, Check accept) {
        if (!world_ || reset || frame < frame_) {
            by_model_.clear();
            size_ = measured_ = before_ = 0;
            ++world_;
        }
        frame_ = frame;
        stats = {};
        entries.clear();
        if (measured && frame != measured_) {
            before_ = measured_;
            measured_ = frame;
        }
        // Reserve headroom for new observations during a burst of actors.
        // Decide once, before expiration, independently of map iteration order.
        const bool trim = size_ > limit_ / 2;
        for (auto it = by_model_.begin(); it != by_model_.end();) {
            auto& b = it->second;
            b.candidates.clear();
            const auto dropped = std::erase_if(b.tracks, [&](const Track& t) {
                // An actor can stop briefly at many sites. Under pressure,
                // shorten only the history of companion-only observations.
                const uint64_t keep = t.count < confirmed ? grace :
                                      (trim && !t.world_seen ? t.count : retain_);
                return frame - t.last > (std::min)(keep, retain_);
            });
            size_ -= dropped;
            stats.expired += dropped;
            if (b.tracks.empty()) it = by_model_.erase(it);
            else ++it;
        }
        if (measured) for (size_t i = 0; i < samples.size(); ++i) {
            if (!valid(samples[i])) { ++stats.rejected; continue; }
            ++stats.samples;
            by_model_[samples[i].model].candidates.push_back(i);
        }
        entries.reserve(size_);
        for (auto& [model, bucket] : by_model_) {
            auto& tracks = bucket.tracks;
            for (auto& t : tracks) t.model_index = UINT32_MAX;
            for (size_t i : bucket.candidates) {
                const auto& p = samples[i];
                auto overlaps = [&](const PlacementSample& anchor) {
                    for (size_t j : bucket.candidates)
                        if (j != i && close(anchor, samples[j])) return true;
                    return false;
                };
                // Reject both copies if they overlap each other or compete
                // for one old anchor. Reject a sample near two old anchors.
                if (overlaps(p)) { ++stats.ambiguous; continue; }
                Track* hit = nullptr;
                bool collision = false;
                for (auto& t : tracks) if (close(t.anchor, p)) {
                    if (hit || overlaps(t.anchor)) { collision = true; break; }
                    hit = &t;
                }
                if (collision) { ++stats.ambiguous; continue; }
                if (!hit) {
                    if (size_ == limit_) { ++stats.full; continue; }
                    tracks.push_back({p, next_++, frame, frame, 0, 1, p.index, 0, !p.companion});
                    ++size_;
                    continue;
                }
                if (!accept(hit->anchor, p, radius2_)) {
                    ++stats.rejected;
                    continue;
                }
                if (hit->last != frame) {
                    hit->flags = hit->count >= confirmed && hit->last < before_ ? NICO_INSTANCE_RETURNED : 0u;
                    hit->previous = hit->last;
                    hit->last = frame;
                    if (hit->count < UINT32_MAX) ++hit->count;
                }
                hit->model_index = p.index;
                if (!p.companion) hit->world_seen = true;
            }
            for (const auto& t : tracks) if (t.count >= confirmed) {
                if (t.model_index != UINT32_MAX) {
                    ++stats.active;
                    if (t.flags & NICO_INSTANCE_RETURNED) ++stats.returned;
                }
                publish(t, entries);
            }
        }
    }
};
} // namespace model3_world
