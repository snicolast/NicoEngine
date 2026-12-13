#include "r3d_draw_list.h"

#include <cstdio>
#include <cstdlib>
#include <utility>

namespace model3_mesh {

Options environment_options(Mode game_default) {
    const char* value = std::getenv("NICO_R3D_MESH");
    if (!value || !*value) return {game_default, game_default == Mode::Check};
    if (!std::strcmp(value, "check")) return {Mode::Check, true};
    if (!std::strcmp(value, "replay")) return {Mode::Replay, true};
    return {Mode::Off, false};   // "off" or an unrecognised override
}

void DrawList::report(const Cache& cache) const {
    if (!mismatches && (draws.empty() || frame % 120 != 0)) return;
    std::fprintf(stderr, "Real3D meshes frame %llu: %zu meshes, %zu hits, %zu draws, %zu RAM, %zu fallback, %zu checked, %zu mismatches\n",
                 (unsigned long long)frame, cache.size(), cache.hits(), draws.size(), ram, fallback, checked, mismatches);
}

void Cache::bind(const uint8_t* data, size_t bytes) {
    ids_.clear();
    meshes_.clear();
    hits_ = bytes_ = 0;
    data_ = data;
    words_ = data ? bytes / 4 : 0;
}

uint32_t Cache::find_or_decode(uint32_t address) {
    if (address < first_vrom || address >= past_vrom || !words_) return no_mesh;
    const auto found = ids_.find(address);
    if (found != ids_.end()) {
        if (found->second != no_mesh) ++hits_;
        return found->second;
    }
    // Bound storage even if a list points into many overlapping strips.
    constexpr size_t budget = 64 * 1024 * 1024;
    if (ids_.size() >= 65536 || bytes_ >= budget) return no_mesh;
    auto& id = ids_.emplace(address, no_mesh).first->second;
    const auto read = [this](uint32_t at) { return word(at); };
    // A first polygon borrowing corners from another model depends on draw order.
    if (word(address) & 15u) return no_mesh;
    Mesh mesh;
    Corners previous{};
    for (int i = 0; i < max_polygons; ++i) {
        Polygon p;
        const Read result = read_polygon(address, past_vrom, read, previous, p);
        if (result == Read::Truncated) return no_mesh;
        if (result == Read::Face) {
            mesh.polygons.push_back(p);
            previous = p.corners;
            if (!p.last()) continue;
        }
        if (mesh.polygons.empty()) return no_mesh;
        const size_t bytes = mesh.polygons.capacity() * sizeof(Polygon);
        if (bytes > budget - bytes_) return no_mesh;
        mesh.end = address;
        id = uint32_t(meshes_.size());
        meshes_.push_back(std::move(mesh));
        bytes_ += bytes;
        return id;
    }
    return no_mesh;   // no terminator within the builder's guard
}

} // namespace model3_mesh
