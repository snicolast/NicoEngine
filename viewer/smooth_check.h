// Motion Smooth's own check (F9 while a game plays): whether each vertex of
// the frame in hand comes from where a vertex of the frame before it was.
// Between two frames a vertex is drawn from pos - moved (Vertex::moved) to
// pos; where pos - moved is no vertex of the frame before, the pictures in
// between draw it from somewhere it never was.
//
// No window, no game: tests/pace_test.cpp runs it by itself.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "nico_frame.h"

namespace viewer {

struct MotionCheck {
    uint32_t vertices = 0;   // of the frame in hand
    uint32_t moving = 0;     // said to have moved since the frame before
    uint32_t lost = 0;       // of those, from a place no vertex of the frame before was
    uint32_t jumped = 0;       // moved more than a tenth of their distance from the eye
    struct Model {
        uint32_t model = 0;   // index in Frame::models (NO_INDEX: a vertex of no model)
        uint32_t moving = 0, lost = 0;
        float pos[3] = {}, from[3] = {};   // one of its lost vertices: where it is, where it is drawn from
    };
    std::vector<Model> worst;   // those with lost vertices, the most first (at most `keep`)
};

// `before`: where the vertices of the frame before were, in its own order
inline MotionCheck check_motion(const nico::Frame& now, const std::vector<std::array<float, 3>>& before, size_t keep = 16) {
    MotionCheck out;
    out.vertices = uint32_t(now.vertices.size());
    // The frame before's vertices by place: a grid of cells a hundredth across
    constexpr float CELL = 0.01f;
    auto cell = [&](float x) { return int64_t(std::floor(x / CELL)); };
    auto key = [](int64_t x, int64_t y, int64_t z) {
        return uint64_t(x & 0x1FFFFF) | uint64_t(y & 0x1FFFFF) << 21 | uint64_t(z & 0x1FFFFF) << 42;
    };
    std::unordered_map<uint64_t, std::vector<uint32_t>> grid;
    grid.reserve(before.size());
    for (uint32_t i = 0; i < before.size(); i++) grid[key(cell(before[i][0]), cell(before[i][1]), cell(before[i][2]))].push_back(i);
    auto found = [&](const float p[3]) {
        // (pos - moved is the place the game had, give or take the rounding of both)
        float size = std::max({1.0f, std::fabs(p[0]), std::fabs(p[1]), std::fabs(p[2])});
        float tol = 1e-4f * size;
        const int64_t cx = cell(p[0]), cy = cell(p[1]), cz = cell(p[2]);
        for (int64_t x = cx - 1; x <= cx + 1; x++)
            for (int64_t y = cy - 1; y <= cy + 1; y++)
                for (int64_t z = cz - 1; z <= cz + 1; z++) {
                    auto it = grid.find(key(x, y, z));
                    if (it == grid.end()) continue;
                    for (uint32_t i : it->second)
                        if (std::fabs(before[i][0] - p[0]) <= tol && std::fabs(before[i][1] - p[1]) <= tol &&
                            std::fabs(before[i][2] - p[2]) <= tol)
                            return true;
                }
        return false;
    };
    // Which model each vertex is of
    std::vector<uint32_t> model_of(now.vertices.size(), nico::NO_INDEX);
    for (uint32_t m = 0; m < now.models.size(); m++)
        for (nico::Range r : {now.models[m].opaque, now.models[m].translucent, now.models[m].culled})
            for (uint32_t i = r.first; i < r.end() && i < model_of.size(); i++) model_of[i] = m;
    std::unordered_map<uint32_t, MotionCheck::Model> models;
    for (uint32_t i = 0; i < now.vertices.size(); i++) {
        const nico::Vertex& v = now.vertices[i];
        if (v.moved[0] == 0 && v.moved[1] == 0 && v.moved[2] == 0) continue;
        out.moving++;
        const float d = std::sqrt(v.moved[0] * v.moved[0] + v.moved[1] * v.moved[1] + v.moved[2] * v.moved[2]);
        if (d > 0.1f * std::max(1.0f, std::fabs(v.pos[2]))) out.jumped++;
        MotionCheck::Model& m = models[model_of[i]];
        m.model = model_of[i];
        m.moving++;
        const float from[3] = {v.pos[0] - v.moved[0], v.pos[1] - v.moved[1], v.pos[2] - v.moved[2]};
        if (found(from)) continue;
        out.lost++;
        if (!m.lost++)
            for (int k = 0; k < 3; k++) m.pos[k] = v.pos[k], m.from[k] = from[k];
    }
    for (auto& [index, m] : models)
        if (m.lost) out.worst.push_back(m);
    std::sort(out.worst.begin(), out.worst.end(), [](const MotionCheck::Model& a, const MotionCheck::Model& b) {
        return a.lost != b.lost ? a.lost > b.lost : a.model < b.model;
    });
    if (out.worst.size() > keep) out.worst.resize(keep);
    return out;
}

}   // namespace viewer
