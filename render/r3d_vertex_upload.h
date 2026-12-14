// The stable prefix of one mapped vertex buffer. The renderer appends
// this image's rain after it and can also patch colours in the prefix.
#pragma once
#include "r3d_scene.h"
#include <cstring>

class R3DVertexUpload {
    uint64_t serial_ = 0;
    size_t vertices_ = 0, backs_ = 0;

public:
    // Called on every allocation, even if the mapped address is recycled.
    void invalidate() { vertices_ = 0; }

    // Returns true if both ranges were already in place. A new set_scene
    // always changes the serial, even for a repeated game frame number.
    bool write(R3DVertex* dst, const R3DScene* scene, uint64_t serial, size_t backs, bool allow_reuse) {
        const size_t count = scene ? scene->vertices.size() : 0;
        if (!count) {
            invalidate();
            return false;
        }
        if (allow_reuse && serial == serial_ && count == vertices_ && backs == backs_) return true;

        std::memcpy(dst, scene->vertices.data(), count * sizeof(R3DVertex));
        if (backs) std::memcpy(dst + count, scene->backs.data(), backs * sizeof(R3DVertex));
        serial_ = serial;
        backs_ = backs;
        // The first clean image after a colour patch must restore the original bytes.
        vertices_ = allow_reuse ? count : 0;
        return false;
    }
};
