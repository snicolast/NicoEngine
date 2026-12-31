// Ray tracing (not in the original): the opaque game world of each displayed
// image goes into acceleration structures the shaders trace rays through
// (VK_KHR_ray_query): the sun shadows in the 3D pass (r3d.frag) and the
// ambient occlusion (ao.frag).
//
// The scene arrives as a triangle soup already in view space, rebuilt every
// game frame, so the world is built from scratch for each new game frame.
// The images between two game frames only move the same triangles
// (interpolation): the bottom levels are then refitted in place, and an image
// just like the last builds nothing. (Built anew for every image, as it was,
// the structures took three full builds per game frame at 180 Hz:
// NICO_RT_REBUILD does that again, to compare.) Bottom levels, one instance
// each: what stands near the ground (instance mask RT_LOW, the only
// shadow casters, as with the shadow map) and what is higher up (RT_HIGH:
// canopies and roofs, which the ambient occlusion also sees). Each has two
// geometries: solid triangles, which stop a ray at once, and cut-out ones
// (alpha-tested foliage, texture alpha), whose texture the shader reads to
// decide whether a ray passes through. One more instance (RT_FIXED) holds
// the shadow casters of things fixed about the camera (a cockpit:
// R3DScene::casters), built once and placed in every image (set_fixed).
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "r3d_scene.h"
#include "vk_presenter.h"

class R3DRayTracer {
public:
    // Per triangle, read by the shaders (struct Cutout in raytrace.glsl): the
    // cut-outs' texture decides whether a ray passes, and every triangle's
    // texture and colour shade what a reflected ray meets. In the order of the
    // positions: each level's solid triangles, then its cut-outs, after a
    // 16-byte header (the solid count of each level); an instance's custom
    // index is where its level starts
    struct Cutout {
        float uv[6];        // the three corners
        uint32_t tex;       // R3DVertex::tex
        uint32_t flags;     // R3DVertex::flags
        uint32_t replace;   // texture pack slot
        uint32_t color;     // R3DVertex::color (RGBA8, alpha in the top byte)
    };
    static constexpr size_t HEADER = 16;
    static_assert(sizeof(Cutout) == 40, "layout is shared with raytrace.glsl");
    // Instance masks (raytrace.glsl). RT_ACTOR: the models that move on their
    // own (the cars, people): they cast sun shadows and show in reflections,
    // but the ambient occlusion leaves them out (traced from a car, it met
    // the car itself and the ground under it: the bodywork went dark)
    enum : uint32_t { RT_LOW = 1, RT_HIGH = 2, RT_ACTOR = 4, RT_FIXED = 8, RT_HISTORY = 16 };
    // The optional fourth level is visible to direct sun rays only.
    static constexpr uint32_t max_levels = 4;
    static_assert(max_levels*sizeof(uint32_t)<=HEADER);
    static constexpr uint32_t masks[max_levels] = {RT_LOW, RT_HIGH, RT_ACTOR, RT_HISTORY};

    // false: the device has no ray queries (VkPresenter::ray_query)
    bool init(VkPresenter& vk);
    void shutdown();
    bool ready() const { return tlas_ != VK_NULL_HANDLE; }

    // Collects the triangles of the world viewport for this image: positions
    // between the previous and the current game frame (interp). `serial`: the
    // game frame's, which changes with each new scene: the triangles are
    // sorted anew then; for the other images of the same game frame they are
    // the same ones, only moved (a refit), even as the camera's up and
    // height move with the image (Motion Smooth). What stands up
    // to max_height above the ground (height of a view-space point:
    // dot(p, up) + camera_height, as the game frame's first image has them)
    // goes into the low level; with `high`, the
    // rest goes into the high one, otherwise it is left out. actors_solid:
    // the models that move (R3D_ACTOR, R3D_CAR) stop the rays whole, in the
    // level of their own at any height, their cut-outs and their textured
    // see-through polygons (a car's glass) as solid as the rest; false: they
    // are in that level as the scenery is in its own, up to max_height (the
    // rest in the high one), cut-outs by their texture, nothing see-through
    void prepare(const R3DScene& scene, uint64_t serial, const R3DViewport& world, float interp, const float up[3],
                 float camera_height, float max_height, bool high, bool actors_solid = true,
                 std::span<const R3DVertex> history = {});
    // The shadow casters of things fixed about the camera (R3DScene::casters:
    // a cockpit), an instance of their own (RT_FIXED) placed by `m` (rows of
    // a 3x4 matrix into the world viewport's view space). Their structure is
    // built when they change (by the pointer), then only placed. No
    // triangles: none this image
    void set_fixed(const std::shared_ptr<const std::vector<float>>& triangles, const float m[12]);
    // Builds the structures (or refits them, or nothing when they are as they
    // were); afterwards fragment shaders can trace through them
    void record(VkCommandBuffer cmd);
    // What the images since the last call did: full builds, refits, kept as
    // they were; and the milliseconds prepare() took on the CPU
    struct Work {
        uint32_t builds = 0, refits = 0, kept = 0;
        double cpu_ms = 0;
    };
    // Host writes for the last prepare() and set_fixed(), excluding allocation.
    uint64_t upload_bytes() const { return upload_bytes_; }
    Work take_work() {
        Work w = work_;
        work_ = Work{};
        return w;
    }

    VkAccelerationStructureKHR tlas() const { return tlas_; }
    VkBuffer cutouts() const { return cutouts_.buffer; }
    // Changes when the cut-out buffer was replaced (descriptors to update)
    uint32_t generation() const { return generation_; }
    uint32_t history_triangles() const {
        return levels_.size()==4 ? levels_[3].solid + levels_[3].cut : 0;
    }
    size_t triangles() const {
        size_t n = 0;
        for (const Level& l : levels_) n += l.solid + l.cut;
        return n;
    }

private:
    uint64_t upload_bytes_ = 0;
    struct Buffer {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void* mapped = nullptr;
        VkDeviceSize size = 0;
        VkDeviceAddress address = 0;
        bool local = false;   // in the GPU's own memory
    };
    // A triangle of the scene: its first vertex, in scene.vertices or (BACKS)
    // scene.backs, and how it is placed (MOVES: between the two game frames;
    // CARD: turned to face the sun; WIDEN: its edges moved out a little)
    struct Source {
        uint32_t index;
        uint8_t how;
    };
    enum : uint8_t { BACKS = 1, MOVES = 2, CARD = 4, WIDEN = 8, HISTORY = 16 };
    struct Level {
        Buffer storage;
        VkAccelerationStructureKHR blas = VK_NULL_HANDLE;
        VkDeviceAddress address = 0;
        VkDeviceSize scratch_offset = 0;
        uint32_t solid = 0, cut = 0;   // triangles this game frame
        uint32_t first = 0;            // where its positions start (in triangles)
        std::vector<float> solid_pos, cut_pos;
        std::vector<Cutout> solid_data, cut_data;
        std::vector<Source> solid_src, cut_src;   // where each triangle comes from, to move it again
    };
    // A triangle placed for this image (the 9 floats of its corners)
    void place(const R3DScene& scene, const R3DViewport& world, const Source& s, float interp, const float up[3], float* p,
               std::span<const R3DVertex> history) const;
    void seal_batches(const R3DScene& scene, const R3DViewport& world, float interp, const float up[3],
                      std::span<const R3DVertex> history, bool refit, bool check);
    static bool turn_card(float* p, const float sun[3], const float up[3]);
    bool create_buffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage, bool host);
    void destroy_buffer(Buffer& b);
    bool reserve(uint32_t triangles);   // capacity of each bottom level and of the inputs
    void build_info(VkAccelerationStructureBuildGeometryInfoKHR& info, VkAccelerationStructureGeometryKHR geo[2],
                    const Level& level) const;
    // The fixed casters: positions, structure and scratch of their own
    std::shared_ptr<const std::vector<float>> fixed_src_;
    Buffer fixed_positions_, fixed_storage_, fixed_scratch_;
    VkAccelerationStructureKHR fixed_blas_ = VK_NULL_HANDLE;
    VkDeviceAddress fixed_address_ = 0;
    uint32_t fixed_count_ = 0;       // triangles
    bool fixed_build_ = false;       // still to be built (record)
    bool fixed_on_ = false;          // in this image
    bool fixed_in_tlas_ = false;     // in the top level as it was last built
    void fixed_info(VkAccelerationStructureBuildGeometryInfoKHR& info, VkAccelerationStructureGeometryKHR& geo) const;
    void drop_fixed();

    VkPresenter* vk_ = nullptr;
    VkDevice dev_ = VK_NULL_HANDLE;
    VkDeviceSize scratch_align_ = 256;
    uint32_t capacity_ = 0;   // triangles
    // What the CPU writes for an image is in one of two, the GPU may still be
    // reading the other (VkPresenter::set_in_flight; one in flight: always the same)
    static constexpr int IN_FLIGHT = VkPresenter::MAX_IN_FLIGHT;
    Buffer positions_[IN_FLIGHT];     // 3 corners per triangle: per level, solid ones then the cut-outs
    Buffer instances_[IN_FLIGHT];
    VkDeviceAddress positions_at_ = 0;   // the ones written last
    VkAccelerationStructureInstanceKHR inst_[max_levels + 1] = {};   // the levels', and the fixed casters'
    Buffer cutouts_;          // header, then a Cutout per triangle, low level first
    // Several in flight: written here and copied by the GPU (record) into the
    // one the descriptors name, which an image in flight may be reading
    Buffer cutouts_new_[IN_FLIGHT];
    VkBuffer cutouts_from_ = VK_NULL_HANDLE;   // to be copied, so many bytes
    VkDeviceSize cutouts_bytes_ = 0;
    bool one_only_ = false;
    Buffer& writable(Buffer (&each)[IN_FLIGHT], VkDeviceSize size, VkBufferUsageFlags usage);
    Buffer tlas_buffer_, scratch_;
    VkDeviceSize tlas_scratch_offset_ = 0;
    uint32_t level_count_ = 3;
    std::vector<Level> levels_;
    VkAccelerationStructureKHR tlas_ = VK_NULL_HANDLE;
    uint32_t generation_ = 0;
    // What the structures hold: the arguments of the last prepare() that
    // built them, and what the next record() does with them
    struct Key {
        uint64_t serial = ~0ull;
        const R3DScene* scene = nullptr;
        const R3DViewport* world = nullptr;
        float interp = 0, max_height = 0;
        bool high = false, actors_solid = false;
        size_t history_vertices = 0;
        // The same game frame, sorted the same way. The image's place between
        // the two game frames may differ (interp), and with it the camera's
        // up and height, which move in every image while the camera moves:
        // the triangles stay in the levels the build sorted them into
        bool same_frame(const Key& o) const {
            return serial == o.serial && scene == o.scene && world == o.world && max_height == o.max_height && high == o.high &&
                   actors_solid == o.actors_solid && history_vertices == o.history_vertices;
        }
    } key_;
    enum class Todo { Nothing, Refit, Build } todo_ = Todo::Build;
    bool built_ = false;                 // the structures hold key_'s game frame, built with these counts
    uint32_t built_generation_ = ~0u;    // ... in these buffers
    Work work_;
};
