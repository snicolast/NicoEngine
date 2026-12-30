// The Model 3 kit's scene builder (docs/MODEL3_SCENE.md): what a game that
// has no builder of its own draws with in NicoEngine. Its side for the engine
// says what it wants of it (game_scene.h, setup_builder).
//
// Walks the Real3D scene graph of one frame and produces GPU-ready geometry:
// vertices already transformed to view space (GL convention: camera looks
// down -Z, Y up), grouped by viewport and pass. See docs/real3d_spec.md
// sections 2-5.
#pragma once
#define NICO_MODEL3_MESH_LINKS 1
#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "r3d_state.h"
#include "r3d_scene_profile.h"
#include "r3d_draw_list.h"
#include "r3d_world.h"
#include "scenery_links.h"
#include "viewport_pass.h"
#include "copy_pairing.h"
#include "vertex_motion.h"
#include "texture_pack.h"

// (the scene in the form the engine's Model 3 adapter reads)
#include "adapter_scene.h"

class R3DSceneBuilder {
public:
    void set_vrom(const uint8_t* data, size_t size) {
        meshes_.bind(data, size);
        ++binding_;
        draws_.begin(0);
        prev_ = {};
    }
    // Game policy honours NICO_R3D_MESH. Tests can force a mode directly.
    void set_mesh_default(model3_mesh::Mode mode) { mesh_options_ = model3_mesh::environment_options(mode); }
    void set_mesh_mode(model3_mesh::Mode mode) { mesh_options_ = {mode, mode != model3_mesh::Mode::Off}; }
    void prefer_triangle_index() { motion_.prefer_triangle_index(); }
    void prefer_direct_emit() { direct_emit_.prefer_enabled(); }
    void prefer_batch_triangles() { motion_.prefer_batch_triangles(); }
    void prefer_fast_links() { motion_.prefer_fast_links(); }
    void prefer_face_pages() { motion_.prefer_face_pages(); }
    void prefer_fast_copy_pairing() { copies_.prefer_fast(); }
    bool fast_copy_pairing() const { return copies_.fast(); }
    bool direct_emit() const { return direct_emit_.enabled(); }
    bool batch_triangles() const { return motion_.batch_triangles(); }
    bool fast_links() const { return motion_.fast_links(); }
    bool face_pages() const { return motion_.face_pages(); }
    bool indexed_triangles() const { return motion_.indexed_triangles(); }
    void prefer_scenery_links() { recover_.prefer_enabled(); }
    void prefer_compact_world() { world_.prefer_compact_history(); }
    bool compact_world() const { return world_.compact_history(); }
    // The live adapter sends each mesh once and then only where it stands
    // (MeshStream), and the list of what the game placed (InstanceStream)
    void prefer_resident_meshes() { resident_.prefer_enabled(); }
    void prefer_placements() { placements_.prefer_enabled(); }
    bool resident_meshes() const { return resident_.enabled(); }
    bool placements() const { return placements_.enabled(); }
    const model3_mesh::Cache& meshes() const { return meshes_; }
    const model3_mesh::DrawList& draw_list() const { return draws_; }
    void capture_mesh_links(bool on) { motion_.keep_links = on; }
    const auto& emitted_keys() const { return keys_; }
    const auto& emitted_backs() const { return back_keys_; }
    // One local corner code per triangle, in the same two streams as the motion keys.
    const auto& face_codes() const { return face_codes_; }
    const auto& back_codes() const { return back_codes_; }
    const auto& mesh_links() const { return motion_.links; }
    void set_instance_metres(float units_per_metre) { units_per_metre_ = units_per_metre; }
    float instance_metres() const { return units_per_metre_; }
    uint64_t instance_binding() const { return binding_; }
    uint64_t world_reference() const { return world_.reference(); }
    bool world_measured() const { return world_.measured(); }
    const float* atmosphere_offset() const { return world_.atmosphere_offset(); }
    const float* tracker_camera() const { return world_.tracker_camera(); }
    void build(const R3DFrameState& state, R3DScene& out);
    // Each of the three below is off until the game's side asks for it
    // (game_scene.h, setup_builder).
    // Removes the black cinematic bars the game draws over the scene
    void set_remove_letterbox(bool remove) { remove_letterbox_ = remove; }
    // Marks the 3D HUD elements at the sides of the screen (a counter drawn
    // in an overlay viewport) so the renderer can move them to the edges of
    // a widescreen window
    void set_hud_edges(bool edges) { hud_edges_ = edges; }
    // Keeps the polygons the back-face test leaves out (R3DScene::backs).
    // The game's picture never draws them: NicoEngine's adapter does
    // (the far side of every model, for its traced shadows), and would
    // otherwise build every frame a second time to find them
    void set_keep_backs(bool keep) { keep_backs_ = keep; }
    // The viewports a game draws beside the world, over it and with its
    // camera, that hold things standing in it (its people and vehicles, not
    // its effects): `beside` says it of a viewport of the world's own
    // priority, given the world's too. What they hold is then marked as the world's (R3D_WORLD,
    // R3D_ACTOR), and casts and takes the sun's shadows with it
    void set_beside_world(bool (*beside)(const R3DViewport& world, const R3DViewport& v)) { beside_world_ = beside; }
    // Replacement textures (nullptr = none)
    void set_texture_pack(TexturePack* pack, R3DTextureRam* ram) {
        pack_ = pack;
        texture_ram_ = ram;
    }
    // The models drawn by the last build, per viewport in build order (R3DViewport::build_index).
    // NicoEngine's adapter reads them (model3/real3d_frame.cpp)
    const std::vector<std::vector<R3DInstance>>& instances() const { return viewport_instances_; }

private:
    struct Mat {
        float m[16];   // column-major
    };
    struct Attribs {
        int tex_x = 0, tex_y = 0, page = 0;
        float model_scale = 1, alpha = 1;
        bool no_cull = false;
    };
    void viewport(uint32_t addr, int depth);
    void node(uint32_t addr, const Mat& m, Attribs a, int depth);
    void node_ptr(uint32_t ptr, const Mat& m, const Attribs& a, int depth);
    void pointer_list(uint32_t addr, const Mat& m, const Attribs& a, int depth);
    void model(uint32_t addr, const Mat& m, const Attribs& a, uint32_t lod = 0);
    uint32_t model_word(uint32_t addr);
    Mat matrix(uint32_t index);
    void link_previous(R3DScene& out, bool tracked);
    void mark_beside_world(R3DScene& out) const;
    uint32_t instance_key(uint32_t model_addr);
    void apply_texture_pack(R3DScene& out);

    R3DStateReader s_;   // the frame being built, its pages as flat tables
    R3DScene* out_ = nullptr;
    std::vector<R3DVertex> opaque_, trans_, backs_;
    uint32_t matrix_base_ = 0, lod_base_ = 0;
    uint32_t color_table_ = 0x400;
    Mat coord_sys_{};
    model3_mesh::Corners prev_{};
    model3_mesh::Options mesh_options_ = model3_mesh::environment_options();
    model3_mesh::Cache meshes_;
    model3_mesh::DrawList draws_;
    model3_mesh::SceneProfile profile_;
    std::unordered_set<uint32_t> visited_viewports_;
    bool remove_letterbox_ = false;
    // Interpolation: every vertex gets a key (scene path + model instance +
    // polygon + corner) to find where it was in the previous frame
    std::vector<uint32_t> face_codes_, trans_codes_, back_codes_;
    std::vector<uint64_t> keys_, opaque_keys_, trans_keys_;
    // ... and every kept back face's (R3DScene::backs), the same keys: a
    // polygon that turns round between frames is found where it was
    std::vector<uint64_t> back_keys_, backs_keys_;
    bool keep_backs_ = false;
    bool (*beside_world_)(const R3DViewport&, const R3DViewport&) = nullptr;
    model3_motion::CopyPairing<R3DInstance> copies_;
    std::unordered_map<uint32_t, uint32_t> instance_count_;
    uint32_t node_key_ = 0, viewport_key_ = 0;
    bool hud_edges_ = false;
    TexturePack* pack_ = nullptr;
    R3DTextureRam* texture_ram_ = nullptr;
    std::unordered_map<uint32_t, uint32_t> frame_slots_;   // texture word -> slot, this frame

    // Models drawn in each viewport, for the interpolation (copies of a model
    // are paired by place) and the world tracking
    std::vector<R3DInstance> instances_;                         // viewport being built
    std::vector<std::vector<R3DInstance>> viewport_instances_;   // per viewport, in build order
    R3DWorldTracker world_;
    uint64_t binding_ = 0;
    float units_per_metre_ = 1.f;
    model3::BuilderOption recover_{"NICO_R3D_SCENERY_LINKS"};
    SceneryLinks scenery_links_;
    model3_motion::VertexMotion motion_;
    model3::BuilderOption direct_emit_{"NICO_R3D_DIRECT_EMIT"};
    model3::BuilderOption resident_{"NICO_R3D_RESIDENT", "check"};
    model3::BuilderOption placements_{"NICO_R3D_INSTANCES"};
};
