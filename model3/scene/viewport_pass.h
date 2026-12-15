// Viewport output shared by the kit and custom scene builders.
#pragma once
#include <cstdint>
#include "../builder_option.h"
#include <vector>

namespace model3_mesh {

// Keep the original helper available to custom builders.
inline bool direct_emit_enabled() {
    return model3::BuilderOption("NICO_R3D_DIRECT_EMIT").enabled();
}

// Opaque and back faces are emitted in their final order. For direct output
// lend the model walker the scene's vectors instead of appending a copy.
// Translucent vertices still wait for the opaque range to be complete.
template<class Vertex>
struct ViewportPass {
    std::vector<Vertex>& vertices;
    std::vector<uint64_t>& keys;
    std::vector<Vertex>& out;
    std::vector<uint64_t>& ids;
    bool direct;

    uint32_t begin() {
        vertices.clear();
        keys.clear();
        const auto first = uint32_t(out.size());
        if (direct) {
            vertices.swap(out);
            keys.swap(ids);
        }
        return first;
    }

    uint32_t finish(uint32_t first) {
        if (direct) {
            vertices.swap(out);
            keys.swap(ids);
        } else {
            out.insert(out.end(), vertices.begin(), vertices.end());
            ids.insert(ids.end(), keys.begin(), keys.end());
        }
        return uint32_t(out.size()) - first;
    }
};

// In direct mode only the first viewport starts at zero. World tracking
// and motion always consume ranges relative to the start of each pass.
template<class Instance>
void localize_ranges(std::vector<Instance>& instances, uint32_t opaque, uint32_t back) {
    if (!opaque && !back) return;
    for (auto& in : instances) {
        for (auto& i : in.opaque) i -= opaque;
        for (auto& i : in.back) i -= back;
    }
}

}   // namespace model3_mesh
