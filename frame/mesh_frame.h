#pragma once
#include "../api/nico_game_api.h"
#include <memory>
#include <vector>

namespace nico {
// Single writer, immutable prefixes. Never move the backing allocation while
// an older frame can still be consumed, including on the other thread.
struct MeshStore {
    static constexpr uint32_t capacity = (64u << 20) / sizeof(NicoMeshCorner);
    std::unique_ptr<NicoMeshCorner[]> corners{new NicoMeshCorner[capacity]};
};

struct MeshFrame {
    std::shared_ptr<const MeshStore> store;
    uint32_t count = 0;
    std::vector<NicoMeshPose> poses;
    std::vector<NicoMeshTriangle> triangles;
};
static_assert(sizeof(NicoMeshCorner) == 36 && sizeof(NicoMeshPose) == 100);
} // namespace nico
