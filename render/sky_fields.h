// The rows of the cloud panorama to draw this frame (sky_fields.frag).
#pragma once
#include <cstdint>

class SkyFieldsUpdate {
public:
    struct Rows { uint32_t first, count; };

    Rows next(uint32_t height, bool fixed, float drift) {
        if (valid_ && fixed && fixed_) return {0, 0};
        // Switching games must never mix old and new strips. For moving
        // clouds also refresh the whole image after a gap of one layer pixel.
        const bool full = !valid_ || fixed != fixed_ || drift - last_ > 1.0f / 64.0f;
        valid_ = true;
        fixed_ = fixed;
        last_ = drift;
        constexpr uint32_t strip = 64;
        const uint32_t first = full ? 0 : row_;
        const uint32_t count = full || height - first < strip ? height - first : strip;
        row_ = first + count == height ? 0 : first + count;
        return {first, count};
    }

private:
    uint32_t row_ = 0;
    float last_ = 0;
    bool valid_ = false, fixed_ = false;
};
