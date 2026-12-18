// The sun's square depth map. High keeps thin shadows at long range.
// Traced shadows have their own ray counts, independent of this choice.
#pragma once
#include <cstdint>
#include <cstring>

namespace nico {

enum class ShadowMapQuality { High, Performance };

constexpr uint32_t shadow_map_size(ShadowMapQuality quality) {
    return quality == ShadowMapQuality::Performance ? 2048u : 4096u;
}

inline ShadowMapQuality shadow_map_default(const char* value) {
    return value && std::strcmp(value, "2048") == 0 ? ShadowMapQuality::Performance : ShadowMapQuality::High;
}

}  // namespace nico
