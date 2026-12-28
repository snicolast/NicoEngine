// The shadows a game draws on the ground as a part of its models: solid
// black polygons that look, one by one, like any other black thing of the
// scenery (a dark window, a hole). What tells them is their place in the
// model: they are all of it (a shadow with a model of its own), or they lie
// flat at the foot of a thing that stands over them (a car with its shadow
// under it; not the dark bed of a stretch of ground, long and flat).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

// (compiled inside each game's namespace, as the adapter that asks for it: not in nico)
namespace model_shadows {

// A model's `count` vertices (three to a polygon): `black` says that a vertex
// is of a polygon that could be a shadow, `up` is the world's up. mark(i) is
// called for the vertices of its shadows
template <class V, class Black, class Mark>
void find(const V* list, size_t count, const float up[3], Black black, Mark mark) {
    count -= count % 3;
    size_t blacks = 0;
    for (size_t i = 0; i < count; i += 3)
        if (black(list[i])) blacks++;
    if (!blacks) return;
    if (blacks * 3 == count) {
        for (size_t i = 0; i < count; i++) mark(i);
        return;
    }
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}, foot = 1e30f, top = -1e30f;
    auto height = [&](const V& v) { return v.pos[0] * up[0] + v.pos[1] * up[1] + v.pos[2] * up[2]; };
    for (size_t i = 0; i < count; i++) {
        const float h = height(list[i]);
        foot = std::min(foot, h), top = std::max(top, h);
        for (int k = 0; k < 3; k++) lo[k] = std::min(lo[k], list[i].pos[k]), hi[k] = std::max(hi[k], list[i].pos[k]);
    }
    const float size = std::hypot(hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]);
    if (top - foot < 0.1f * size) return;
    // (a hundredth of its size: a sheet laid just over the ground)
    const float near_foot = foot + 0.01f * size;
    for (size_t i = 0; i < count; i += 3) {
        if (!black(list[i])) continue;
        if (std::max({height(list[i]), height(list[i + 1]), height(list[i + 2])}) > near_foot) continue;
        for (size_t k = 0; k < 3; k++) mark(i + k);
    }
}

}   // namespace model_shadows
