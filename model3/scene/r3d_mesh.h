// Real3D geometry before placement. The header belongs to the board adapter:
// colour-table entries, texture offsets, alpha and culling are resolved at draw time.
#pragma once
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace model3_mesh {

struct Vertex {
    float pos[3] = {}, nrm[3] = {}, shade = 0;
    uint16_t u = 0, v = 0;
};
using Corners = std::array<Vertex, 4>;

struct Polygon {
    uint32_t h[7];
    Corners corners;
    int count() const { return (h[0] & 0x40) ? 4 : 3; }
    bool last() const { return (h[1] & 4) != 0; }
    // 2.22 fixed point in bits 8-31
    float normal(int axis) const { return float(int32_t(h[1 + axis]) >> 8) / 4194304.0f; }
    bool same(const Polygon& other) const {
        static_assert(sizeof(Vertex) == 32);
        return !std::memcmp(h, other.h, sizeof h) &&
               !std::memcmp(corners.data(), other.corners.data(), sizeof(Vertex) * 4);
    }
};

enum class Read { Face, End, Truncated };

// The shared corners carry the previous polygon's normals (even when it was
// discarded). Start fresh for a triangle's unused fourth slot, as the board
// path does. A caller supplies either the frame's model reader or VROM alone.
template<class Word>
Read read_polygon(uint32_t& addr, uint32_t end, Word word, const Corners& previous, Polygon& p) {
    if (addr >= end || end - addr < 7) return Read::Truncated;
    for (int i = 0; i < 7; ++i) p.h[i] = word(addr + i);
    if (!p.h[6]) return Read::End;
    const int n = p.count();
    const int shared = std::popcount(p.h[0] & 15u);
    if (shared < n && uint32_t(n - shared) * 4 > end - addr - 7) return Read::Truncated;
    addr += 7;
    int j = 0;
    for (int i = 0; i < 4; ++i)
        if ((p.h[0] >> i) & 1) p.corners[j++] = previous[i];
    for (; j < n; ++j) {
        Vertex& v = p.corners[j];
        for (int axis = 0; axis < 3; ++axis) {
            const uint32_t w = word(addr++);
            v.pos[axis] = float(int32_t(w) >> 8) / 2048.0f;
            v.nrm[axis] = (2.0f * float(int8_t(w & 0xFF)) + 1.0f) / 255.0f;
            if (axis == 0) v.shade = (p.h[0] & 0x80) ? float(w & 0xFF) / 255.0f : v.nrm[axis];
        }
        const uint32_t uv = word(addr++);
        v.u = uint16_t(uv >> 16);
        v.v = uint16_t(uv);
    }
    if (j < 4) p.corners[3] = {};
    if (!(p.h[1] & 8))
        for (int i = 0; i < n; ++i)
            for (int axis = 0; axis < 3; ++axis) p.corners[i].nrm[axis] = p.normal(axis);
    return Read::Face;
}

struct Mesh {
    std::vector<Polygon> polygons;  // includes discarded polygons, preserving Motion Smooth ordinals
    uint32_t end = 0;
};
constexpr uint32_t no_mesh = ~0u;
constexpr uint32_t first_vrom = 0x100000, past_vrom = 0x1000000;
constexpr int max_polygons = 65536;

class Cache {
public:
    // IDs are local to this binding. The immutable bytes are owned by the host.
    void bind(const uint8_t* data, size_t bytes);
    uint32_t word(uint32_t address) const {
        if (!words_) return 0;
        uint32_t v;
        std::memcpy(&v, data_ + size_t(address % words_) * 4, 4);   // mirrored over 64 MB
        return v;
    }
    uint32_t find_or_decode(uint32_t address);
    const Mesh& operator[](uint32_t id) const { return meshes_[id]; }
    size_t size() const { return meshes_.size(); }
    size_t hits() const { return hits_; }

private:
    const uint8_t* data_ = nullptr;
    size_t words_ = 0, hits_ = 0, bytes_ = 0;
    std::unordered_map<uint32_t, uint32_t> ids_;
    std::vector<Mesh> meshes_;
};

} // namespace model3_mesh
