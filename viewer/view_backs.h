// The culled faces of a frame: the one-sided polygons the game's back-face
// test leaves out, about half of every closed model. The game never draws
// them, so a camera that leaves the game's own would see every model open on
// its far side. The viewer keeps them next to the scene and draws them too.
//
// Opaque ones only: a translucent face that was left out is not kept.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "r3d_scene.h"   // the game's the viewer is built for

// Some vertices in a row, three to a triangle
struct ViewSpan {
    const R3DVertex* first = nullptr;
    size_t count = 0;
};

struct ViewBacks {
    std::vector<R3DVertex> vertices;   // viewport by viewport, model by model, as the scene's own lists
    struct Range {
        uint32_t first = 0, count = 0;
    };
    std::vector<Range> viewports;   // one per viewport of the scene, in its order
    // Each model's, as R3DInstance::opaque: first and end in its viewport's
    // range. [R3DViewport::build_index][its place in R3DSceneBuilder::instances()]
    std::vector<std::vector<std::array<uint32_t, 2>>> models;

    Range viewport(size_t i) const { return i < viewports.size() ? viewports[i] : Range{}; }
    const uint32_t* model(uint32_t build_index, size_t instance) const {
        static const uint32_t none[2] = {0, 0};
        return build_index < models.size() && instance < models[build_index].size() ? models[build_index][instance].data() : none;
    }
    // The culled faces of one model of the scene's viewport `i`
    ViewSpan of_model(size_t i, uint32_t build_index, size_t instance) const {
        Range v = viewport(i);
        const uint32_t* r = model(build_index, instance);
        size_t from = std::min<size_t>(r[0], v.count), to = std::min<size_t>(r[1], v.count);
        if (to <= from || v.first + to > vertices.size()) return {};
        return {vertices.data() + v.first + from, to - from};
    }
    void clear() {
        vertices.clear();
        viewports.clear();
        models.clear();
    }
};

// The culled faces of `base`, the scene `state` was built into (with the
// builder set up by game::setup_builder, this VROM and this texture pack;
// `instances` its R3DSceneBuilder::instances()).
//
// A game whose builder keeps them hands them over (game::kept_backs). For the
// others the frame is built a second time with every polygon of the models it
// drew made two-sided (a bit of the polygon's header, in a copy of polygon RAM
// and, for the time of the build, in `vrom`): what that build draws and the
// first did not are the culled faces (the builder turns their normals to the
// side they are seen from). A model the two builds do not agree on is left
// without.
void view_find_backs(const R3DFrameState& state, std::vector<uint8_t>& vrom, TexturePack* pack, R3DTextureRam& ram,
                     const R3DScene& base, const std::vector<std::vector<R3DInstance>>& instances, ViewBacks& out);
