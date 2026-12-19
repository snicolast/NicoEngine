// Per-view history for interpolated 3D images. A repeat of the already
// composed image must not advance either the motion reference or the jitter.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace nico {

class TemporalSampling {
public:
    struct Sample {
        float before;
        float jitter_x, jitter_y;
        float alpha_seed;
    };

    // Use the selected DLSS mode's output/input ratio. Dynamic resolution
    // varies the part drawn within this input, not the length of the cycle.
    void set_upscale(float ratio) {
        upscale_ = std::max(1.0f, ratio);
        phases_ = std::uint32_t(8.0f * upscale_ * upscale_ + 0.5f);
    }
    float upscale() const { return upscale_; }
    std::uint32_t phases() const { return phases_; }
    std::uint32_t input_size(std::uint32_t output) const {
        return upscale_ > 1.0f ? std::max(1u, std::uint32_t(float(output) / upscale_ + 0.5f)) : output;
    }

    // Restart the sampling sequence on an AA change, keeping the last
    // displayed position for the next set of motion vectors.
    void reset_jitter() { index_ = 0; }

    // Shadow rays use the rotation before advance(). Alpha-tested edges
    // and the optional GI rotation use the next one. Neither wraps at phases_.
    float rotation() const {
        const float turn = float(index_) * 0.618034f;
        return turn - std::floor(turn);
    }

    Sample advance(std::uint64_t serial, float interpolation, bool temporal_aa) {
        // The previous position is relative to this scene. A new scene
        // moves the time origin by one, even if the frame number repeats.
        Sample sample{};
        sample.before = serial != drawn_serial_ ? drawn_interp_ - 1.0f : drawn_interp_;
        drawn_serial_ = serial;
        drawn_interp_ = interpolation;
        if (temporal_aa) {
            const auto phase = std::uint32_t(index_++ % phases_) + 1;
            sample.jitter_x = halton(phase, 2) - 0.5f;
            sample.jitter_y = halton(phase, 3) - 0.5f;
            sample.alpha_seed = 0.01f + 0.98f * rotation();
        }
        return sample;
    }

private:
    static float halton(std::uint32_t i, std::uint32_t base) {
        float digit = 1, value = 0;
        for (; i; i /= base) {
            digit /= float(base);
            value += digit * float(i % base);
        }
        return value;
    }

    std::uint64_t drawn_serial_ = 0, index_ = 0;
    float drawn_interp_ = 1.0f;
    float upscale_ = 1.0f;
    std::uint32_t phases_ = 8;
};

} // namespace nico
