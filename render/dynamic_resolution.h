// GPU time feedback and the subrectangle drawn into a DLSS or DLAA input.
// Each renderer owns the timing queries and decides when a sample is available.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace nico {

class DynamicResolution {
public:
    struct Extent {
        std::uint32_t width, height;
    };

    void set_budget(float ms) { budget_ms_ = ms; }
    float share() const { return scale_; }

    // Both sizes are nonzero. Full is the allocated input at the selected
    // quality setting. Output is the size after upscaling. NGX needs at least
    // half the output on each axis, or the whole input if it is smaller.
    Extent extent(Extent full, Extent output, bool enabled, float forced = 0.0f) {
        const auto min_w = std::min(full.width, (output.width + 1) / 2);
        const auto min_h = std::min(full.height, (output.height + 1) / 2);
        const float floor = float(min_w) / float(full.width);
        minimum_ = std::max(floor, 0.7f);
        // Cost that depends on output size, independent of the area drawn.
        fixed_ms_ = std::max(1.0, 2.0 * double(output.width) * double(output.height) / (2560.0 * 1440.0));

        // Fixed captures may go below the automatic 70% floor, even without a budget.
        if (enabled && forced > 0.0f) scale_ = std::clamp(forced, floor, 1.0f);
        else if (!enabled || !(budget_ms_ > 0.0f)) scale_ = 1.0f;
        else scale_ = std::clamp(scale_, minimum_, 1.0f);

        // Derive height from the rounded width. Both axes use one scale in the shaders.
        const auto w = std::clamp(std::uint32_t(float(full.width) * scale_ + 0.5f), min_w, full.width);
        const auto h = std::clamp(std::uint32_t(float(full.height) * float(w) / float(full.width) + 0.5f), min_h, full.height);
        return {w, h};
    }

    // Called only for automatic scaling. Ignore a missing sample or a long stall.
    void observe(double gpu_ms) {
        if (!(budget_ms_ > 0.0f) || !(gpu_ms > 0.0 && gpu_ms <= 200.0)) return;
        const double budget = budget_ms_;
        const double variable = std::max(gpu_ms - fixed_ms_, 0.5) / (double(scale_) * scale_);
        if (gpu_ms > 0.9 * budget) {
            // Aim for 80% of the budget, limiting the response to a single slow frame.
            const float target = float(std::sqrt(std::max(0.8 * budget - fixed_ms_, 0.1) / variable));
            scale_ = std::clamp(std::clamp(target, scale_ - 0.08f, scale_ - 0.02f), minimum_, 1.0f);
            calm_ = 0;
        } else if (gpu_ms > 0.8 * budget) {
            calm_ = 0;
        } else if (scale_ < 1.0f && ++calm_ >= 15) {
            const float next = std::min(scale_ + 0.01f, 1.0f);
            if (fixed_ms_ + variable * next * next < 0.85 * budget) scale_ = next;
        }
    }

private:
    float budget_ms_ = 0.0f;
    float scale_ = 1.0f;
    float minimum_ = 0.7f;
    double fixed_ms_ = 2.0;
    int calm_ = 0;
};

} // namespace nico
