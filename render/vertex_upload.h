// The stable prefix of one mapped vertex buffer. Each renderer supplies its
// own scene and vertex types. The scene must stay immutable for one serial.
// Any generated vertices after this prefix are still written every image.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace nico {

template<class Vertex, class Scene>
class VertexUpload {
    static_assert(std::is_trivially_copyable_v<Vertex>);
    std::uint64_t serial_ = 0;
    std::size_t vertices_ = 0, backs_ = 0;

public:
    // Called on every allocation, even if the mapped address is recycled.
    void invalidate() { vertices_ = 0; }

    // Returns true if both ranges were already in place. A new set_scene
    // always changes the serial, even for a repeated game frame number.
    bool write(Vertex* dst, const Scene* scene, std::uint64_t serial, std::size_t backs, bool allow_reuse) {
        const std::size_t count = scene ? scene->vertices.size() : 0;
        if (!count) {
            invalidate();
            return false;
        }
        if (allow_reuse && serial == serial_ && count == vertices_ && backs == backs_) return true;

        const Vertex* front = scene->vertices.data();
        std::memcpy(dst, front, count * sizeof(Vertex));
        if (backs) {
            const Vertex* back = scene->backs.data();
            std::memcpy(dst + count, back, backs * sizeof(Vertex));
        }
        serial_ = serial;
        backs_ = backs;
        // The first clean image after a colour patch must restore the original bytes.
        vertices_ = allow_reuse ? count : 0;
        return false;
    }
};

} // namespace nico
