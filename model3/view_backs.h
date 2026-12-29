// The culled faces of a frame: the one-sided polygons the game's back-face
// test leaves out, about half of every closed model. The game never draws
// them, so a camera that leaves the game's own would see every model open on
// its far side. They are found next to the scene; the Model 3 adapter
// (real3d_frame.h) puts them in the frame, as each view's culled faces.
//
// Solid and see-through alike (a model fading in or out is see-through, all
// of it): a see-through one has less than a whole alpha in its colour.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "r3d_scene.h"   // the game's this is compiled with
#include "game_packs.h"

struct ViewBacks {
    // A live resident frame already owns the scene. Adapters with exactly its
    // sequence of back faces may skip the copy. Never store a borrowed pointer.
    bool allow_direct = false, direct = false;
#ifdef NICO_MODEL3_MESH_LINKS
#define NICO_MODEL3_DIRECT_BACKS 1
    void keep_scene(const R3DScene& scene) {
        direct = allow_direct;
        if (!direct) vertices = scene.backs;
    }
#endif
    std::vector<R3DVertex> vertices;   // viewport by viewport, model by model, as the scene's own lists
    struct Range {
        uint32_t first = 0, count = 0;
    };
    std::vector<Range> viewports;   // one per viewport of the scene, in its order
    // Each model's, as R3DInstance::opaque: first and end in its viewport's
    // range. [R3DViewport::build_index][its place in R3DSceneBuilder::instances()]
    std::vector<std::vector<std::array<uint32_t, 2>>> models;
    // The second build's builder (view_find_backs), kept from frame to frame
    // as the game keeps its own: it pairs each face with its place in the
    // frame before (R3DVertex::prev), so the culled faces move between frames
    // with the rest (Motion Smooth: they cast the world's shadows, and a far
    // side a frame ahead of its near side shadowed it). clear() keeps it
    std::shared_ptr<R3DSceneBuilder> builder;

    Range viewport(size_t i) const { return i < viewports.size() ? viewports[i] : Range{}; }
    const uint32_t* model(uint32_t build_index, size_t instance) const {
        static const uint32_t none[2] = {0, 0};
        return build_index < models.size() && instance < models[build_index].size() ? models[build_index][instance].data() : none;
    }
    void clear() {
        direct = false;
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
