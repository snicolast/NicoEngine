// The sky, where a game draws it as a model of its world: a dome of a few big
// flat panels around the eye, which a renderer would light as it does the
// walls of a house, one panel brighter than the next by the way each faces
// (L.A. Machineguns' bay: pale on one side of an edge and grey on the other).
// Told to the renderer as what it is, Material::Surface::Sky.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

#include "nico_frame.h"

namespace nico {

// Every polygon of the models `id` is the sky's (0: no model is). What has a
// rule of its own already keeps it
inline void mark_sky(Frame& f, uint32_t id) {
    if (!id) return;
    const uint32_t first = uint32_t(f.materials.size());   // (the ones made here go after the game's)
    std::vector<uint32_t> made;                            // ... and the game's each was made from
    for (const Model& m : f.models) {
        if (m.id != id) continue;
        for (const Range& r : {m.opaque, m.translucent, m.culled})
            for (uint32_t i = r.first; i < r.end() && i < f.vertices.size(); i++) {
                uint32_t& of = f.vertices[i].material;
                if (of >= first || f.materials[of].is(Material::Particle | Material::SurfaceBits)) continue;
                const size_t k = size_t(std::find(made.begin(), made.end(), of) - made.begin());   // (a sky has a few)
                if (k == made.size()) {
                    Material to = f.materials[of];
                    to.flags |= Material::with(Material::Surface::Sky);
                    made.push_back(of), f.materials.push_back(to);
                }
                of = first + uint32_t(k);
            }
    }
}

}   // namespace nico
