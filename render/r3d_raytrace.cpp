#include "r3d_raytrace.h"
#include "../frame/profile_csv.h"
#include "rt_widen.h"
#include "shadow_history.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "switches.h"

static constexpr VkBufferUsageFlags BUILD_INPUT = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;

bool R3DRayTracer::create_buffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage, bool host) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    if (vkCreateBuffer(dev_, &bi, nullptr, &b.buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(dev_, b.buffer, &req);
    VkMemoryAllocateFlagsInfo fi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
    fi.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.pNext = &fi;
    ai.allocationSize = req.size;
    // What the CPU writes for the rays goes in the GPU's own memory where it
    // can write there, as the vertices do (256 MB without resizable BAR). A
    // ray reads the cut-outs it crosses, here and there in the list: from
    // the system's memory each of those reads went over the PCI Express bus.
    // Only written, never read back: from there that is very slow.
    // NICO_RT_SYSTEM_MEMORY: in the system's, as before, to compare
    static const bool in_gpu = nico::env("NICO_RT_SYSTEM_MEMORY") == nullptr;
    constexpr VkMemoryPropertyFlags written = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    b.local = !host;
    if (host && in_gpu) {
        ai.memoryTypeIndex = vk_->find_memory(req.memoryTypeBits, written | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        b.local = ai.memoryTypeIndex != UINT32_MAX && vkAllocateMemory(dev_, &ai, nullptr, &b.memory) == VK_SUCCESS;
    }
    if (!b.memory) {
        ai.memoryTypeIndex = vk_->find_memory(req.memoryTypeBits, host ? written : VkMemoryPropertyFlags(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT));
        if (vkAllocateMemory(dev_, &ai, nullptr, &b.memory) != VK_SUCCESS) return false;
    }
    vkBindBufferMemory(dev_, b.buffer, b.memory, 0);
    if (host) vkMapMemory(dev_, b.memory, 0, VK_WHOLE_SIZE, 0, &b.mapped);
    VkBufferDeviceAddressInfo addr{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    addr.buffer = b.buffer;
    b.address = vkGetBufferDeviceAddress(dev_, &addr);
    b.size = size;
    return true;
}

void R3DRayTracer::destroy_buffer(Buffer& b) {
    if (b.buffer) vkDestroyBuffer(dev_, b.buffer, nullptr);
    if (b.memory) vkFreeMemory(dev_, b.memory, nullptr);
    b = Buffer{};
}

// The one of `each` this image may write. Without room for a second one, the
// only one there is, once no image reads it (from then on every image waits)
// (none at all: mapped stays null)
R3DRayTracer::Buffer& R3DRayTracer::writable(Buffer (&each)[IN_FLIGHT], VkDeviceSize size, VkBufferUsageFlags usage) {
    if (one_only_) vk_->wait_others();
    Buffer& mine = each[vk_->slot()];
    if (mine.mapped || create_buffer(mine, size, usage, true)) return mine;
    destroy_buffer(mine);
    one_only_ = true;
    vk_->wait_others();
    for (Buffer& b : each)
        if (b.mapped) return b;
    return mine;
}

// A bottom level: its solid triangles, then its cut-outs right after them in
// the position buffer
void R3DRayTracer::build_info(VkAccelerationStructureBuildGeometryInfoKHR& info,
                              VkAccelerationStructureGeometryKHR geo[2], const Level& level) const {
    for (int i = 0; i < 2; i++) {
        geo[i] = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
        geo[i].geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
        auto& t = geo[i].geometry.triangles;
        t.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
        t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
        t.vertexStride = 12;
        t.indexType = VK_INDEX_TYPE_NONE_KHR;
        uint32_t count = i == 0 ? level.solid : level.cut;
        t.maxVertex = std::max(count * 3, 1u) - 1;
        t.vertexData.deviceAddress = positions_at_ + VkDeviceSize(level.first + (i == 0 ? 0 : level.solid)) * 36;
    }
    geo[0].flags = VK_GEOMETRY_OPAQUE_BIT_KHR;   // a hit is a hit
    // the shader looks at the texture first, once per triangle (the sun's rays
    // multiply what each lets through: raytrace.glsl rt_light)
    geo[1].flags = VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR;
    info = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    // Built for the rays rather than for the build: with some 15000
    // triangles it takes 0.1 ms more to build, and the tens of millions of
    // rays of an image (shadows, ambient occlusion) go through it 0.2 to
    // 0.6 ms sooner. NICO_RT_FAST_BUILD: built for the build, for comparing.
    // Refitted between game frames (ALLOW_UPDATE)
    static const bool fast_build = nico::env("NICO_RT_FAST_BUILD") != nullptr;
    info.flags = (fast_build ? VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR
                             : VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR) |
                 VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;
    info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    info.geometryCount = 2;
    info.pGeometries = geo;
}

bool R3DRayTracer::reserve(uint32_t triangles) {
    if (triangles <= capacity_ && levels_[0].blas) return true;
    uint32_t cap = std::max({triangles + triangles / 2, capacity_, 8192u});
    vkDeviceWaitIdle(dev_);
    for (Level& l : levels_) {
        if (l.blas) vkDestroyAccelerationStructureKHR(dev_, l.blas, nullptr);
        l.blas = VK_NULL_HANDLE;
        destroy_buffer(l.storage);
    }
    for (Buffer* b : {&cutouts_, &scratch_}) destroy_buffer(*b);
    for (Buffer& b : positions_) destroy_buffer(b);
    for (Buffer& b : cutouts_new_) destroy_buffer(b);
    capacity_ = 0;
    if (!create_buffer(positions_[vk_->slot()], VkDeviceSize(cap) * 36, BUILD_INPUT, true) ||
        !create_buffer(cutouts_, HEADER + VkDeviceSize(cap) * sizeof(Cutout),
                       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, true))
        return false;
    positions_at_ = positions_[vk_->slot()].address;
    // Each level sized for all of them (either may hold most of the world)
    Level sizing;
    sizing.solid = sizing.cut = cap;
    VkAccelerationStructureBuildGeometryInfoKHR info;
    VkAccelerationStructureGeometryKHR geo[2];
    build_info(info, geo, sizing);
    uint32_t counts[2] = {cap, cap};
    VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    vkGetAccelerationStructureBuildSizesKHR(dev_, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, counts, &sizes);
    VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
    ci.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    ci.size = sizes.accelerationStructureSize;
    auto align = [&](VkDeviceSize v) { return (v + scratch_align_ - 1) / scratch_align_ * scratch_align_; };
    VkDeviceSize scratch = 0;
    for (Level& l : levels_) {
        // The optional final level is bounded independently of the world.
        if (level_count_==4 && &l==&levels_.back()) {
            counts[0]=counts[1]=(std::min)(cap,uint32_t(nico::sun_history::History::max_vertices/3));
            vkGetAccelerationStructureBuildSizesKHR(dev_,VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                                                    &info,counts,&sizes);
            ci.size=sizes.accelerationStructureSize;
        }
        if (!create_buffer(l.storage, sizes.accelerationStructureSize,
                           VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, false))
            return false;
        ci.buffer = l.storage.buffer;
        if (vkCreateAccelerationStructureKHR(dev_, &ci, nullptr, &l.blas) != VK_SUCCESS) return false;
        VkAccelerationStructureDeviceAddressInfoKHR ai{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
        ai.accelerationStructure = l.blas;
        l.address = vkGetAccelerationStructureDeviceAddressKHR(dev_, &ai);
        // Their own parts of the scratch buffer: they are built (or refitted) side by side
        l.scratch_offset = scratch;
        scratch = align(scratch + std::max(sizes.buildScratchSize, sizes.updateScratchSize));
    }

    // The top level: its part of the scratch buffer after the bottom levels'
    VkAccelerationStructureGeometryKHR tgeo{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    tgeo.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    tgeo.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
    VkAccelerationStructureBuildGeometryInfoKHR tinfo{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    tinfo.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    tinfo.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
    tinfo.geometryCount = 1;
    tinfo.pGeometries = &tgeo;
    // (one instance per level: sized for 2 when there were 2, it was built with
    // more levels and came out short, VUID-vkCmdBuildAccelerationStructuresKHR-pInfos-10126)
    uint32_t instances = level_count_ + 1;   // (and the fixed casters')
    VkAccelerationStructureBuildSizesInfoKHR tsizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    vkGetAccelerationStructureBuildSizesKHR(dev_, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &tinfo, &instances,
                                            &tsizes);
    tlas_scratch_offset_ = scratch;
    if (!create_buffer(scratch_, scratch + tsizes.buildScratchSize + scratch_align_, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       false))
        return false;
    if (!tlas_) {
        if (!create_buffer(tlas_buffer_, tsizes.accelerationStructureSize,
                           VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, false))
            return false;
        ci.buffer = tlas_buffer_.buffer;
        ci.size = tsizes.accelerationStructureSize;
        ci.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
        if (vkCreateAccelerationStructureKHR(dev_, &ci, nullptr, &tlas_) != VK_SUCCESS) return false;
    }
    capacity_ = cap;
    generation_++;
    return true;
}

bool R3DRayTracer::init(VkPresenter& vk) {
    if (!vk.ray_query()) return false;
    level_count_ = nico::sun_history::mode()==nico::sun_history::Mode::Cast ? 4u : 3u;
    levels_.resize(level_count_);
    vk_ = &vk;
    dev_ = vk.device();
    VkPhysicalDeviceAccelerationStructurePropertiesKHR asp{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    props.pNext = &asp;
    vkGetPhysicalDeviceProperties2(vk.gpu(), &props);
    scratch_align_ = std::max<VkDeviceSize>(asp.minAccelerationStructureScratchOffsetAlignment, 1);
    if (!create_buffer(instances_[vk.slot()], sizeof(inst_), BUILD_INPUT, true) || !reserve(0)) {
        fprintf(stderr, "[raytrace] could not create the acceleration structures\n");
        shutdown();
        return false;
    }
    // Built once empty, so the shaders always see a valid structure
    for (uint32_t i = 0; i < level_count_; i++) {
        inst_[i] = {};
        inst_[i].mask = masks[i];
        inst_[i].accelerationStructureReference = levels_[i].address;
    }
    vk.run_once([&](VkCommandBuffer cmd) { record(cmd); });
    printf("[raytrace] what the rays read is in %s memory\n", cutouts_.local ? "the GPU's own" : "system");
    return true;
}

void R3DRayTracer::shutdown() {
    if (!dev_) return;
    vkDeviceWaitIdle(dev_);
    for (Level& l : levels_) {
        if (l.blas) vkDestroyAccelerationStructureKHR(dev_, l.blas, nullptr);
        l.blas = VK_NULL_HANDLE;
        destroy_buffer(l.storage);
    }
    if (tlas_) vkDestroyAccelerationStructureKHR(dev_, tlas_, nullptr);
    tlas_ = VK_NULL_HANDLE;
    drop_fixed();
    for (Buffer* b : {&cutouts_, &tlas_buffer_, &scratch_}) destroy_buffer(*b);
    for (auto* each : {&positions_, &instances_, &cutouts_new_})
        for (Buffer& b : *each) destroy_buffer(b);
    cutouts_from_ = VK_NULL_HANDLE;
    capacity_ = 0;
    dev_ = VK_NULL_HANDLE;
}

namespace {

// NICO_RT_SEAL: how far the scenery's solid polygons are widened for the rays (1: as it is; 0: not at all)
float rt_seal() {
    static const float seal = nico::env("NICO_RT_SEAL") ? float(atof(nico::env("NICO_RT_SEAL"))) : 1.0f;
    return seal;
}

float dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

}   // namespace

// The spectators (and the other flat figures that turn to face the camera:
// self-lit, alpha tested pictures on an upright card) cast the shadow of the
// card they are drawn on, a solid rectangle, and the card is edge-on to the
// sun while it is ahead (the sun is always to one side of the view): no
// shadow at all, then, as the car passes it and the card turns with the
// camera, a black bar that opens out across the ground in an instant: at
// speed, a black flash by the roadside. For the rays the card is turned about
// its upright middle to face the sun, and it is the figure's outline (its
// texture's alpha) that stops them: a person's shadow, there from afar and
// steady. false: not an upright card, or no sun to turn it to (as it is)
bool R3DRayTracer::turn_card(float* p, const float sun[3], const float up[3]) {
    float e1[3], e2[3];
    for (int c = 0; c < 3; c++) e1[c] = p[3 + c] - p[c], e2[c] = p[6 + c] - p[c];
    float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
    float len = std::sqrt(dot3(n, n));
    // The sun's direction along the ground, and across it: where the card's width goes
    float s_up = dot3(sun, up);
    float flat[3] = {sun[0] - up[0] * s_up, sun[1] - up[1] * s_up, sun[2] - up[2] * s_up};
    float flat_len = std::sqrt(dot3(flat, flat));
    if (!(len > 0 && std::fabs(dot3(n, up)) < 0.3f * len && flat_len > 0.1f)) return false;
    // the card's own width: level, in its plane
    float h[3] = {up[1] * n[2] - up[2] * n[1], up[2] * n[0] - up[0] * n[2], up[0] * n[1] - up[1] * n[0]};
    float h_len = std::sqrt(dot3(h, h));
    float to[3] = {up[1] * flat[2] - up[2] * flat[1], up[2] * flat[0] - up[0] * flat[2], up[0] * flat[1] - up[1] * flat[0]};
    float to_len = std::sqrt(dot3(to, to));
    if (!(h_len > 0 && to_len > 0)) return false;
    for (int c = 0; c < 3; c++) h[c] /= h_len, to[c] /= to_len;
    // (the two triangles of a card must turn the same way: one sense for the width)
    if (h[0] < 0 || (h[0] == 0 && h[2] < 0))
        for (float& x : h) x = -x;
    if (dot3(to, h) < 0)
        for (float& x : to) x = -x;
    float a[3] = {dot3(p, h), dot3(p + 3, h), dot3(p + 6, h)};
    float mid = 0.5f * (std::min({a[0], a[1], a[2]}) + std::max({a[0], a[1], a[2]}));
    for (int k = 0; k < 3; k++)
        for (int c = 0; c < 3; c++) p[k * 3 + c] += (to[c] - h[c]) * (a[k] - mid);
    return true;
}

void R3DRayTracer::place(const R3DScene& scene, const R3DViewport& world, const Source& s, float interp, const float up[3],
                         float* p, std::span<const R3DVertex> history) const {
    const R3DVertex* v = (s.how & HISTORY) ? &history[s.index] : (s.how & BACKS) ? &scene.backs[s.index] : &scene.vertices[s.index];
    const bool moves = (s.how & MOVES) != 0;
    for (int k = 0; k < 3; k++)
        for (int c = 0; c < 3; c++) p[k * 3 + c] = moves ? v[k].prev[c] + (v[k].pos[c] - v[k].prev[c]) * interp : v[k].pos[c];
    if (s.how & CARD) turn_card(p, world.sun, up);
    if (s.how & WIDEN) nico::rt_widen::one(p, rt_seal());
}

// The positions of every triangle of the levels, the scenery's widened four at
// a time (rt_widen.h). They are placed in ordinary memory and copied whole
// afterwards: the upload buffer is written fast and read back very slowly.
// `check`: every triangle placed again one by one, the two compared byte by
// byte (.widen.csv), and those of one by one are the ones drawn
void R3DRayTracer::seal_batches(const R3DScene& scene, const R3DViewport& world, float interp, const float up[3],
                                std::span<const R3DVertex> history, bool refit, bool check) {
    const float seal = rt_seal();
    size_t packed = 0, alone = 0;
    for (Level& l : levels_) {
        if (refit) {
            for (size_t i = 0; i < l.solid_src.size(); i++) {
                Source src = l.solid_src[i];
                src.how &= ~WIDEN;
                place(scene, world, src, interp, up, l.solid_pos.data() + i * 9, history);
            }
            for (size_t i = 0; i < l.cut_src.size(); i++)
                place(scene, world, l.cut_src[i], interp, up, l.cut_pos.data() + i * 9, history);
        }
        // (what is widened was chosen before, one by one: only runs of them, in their order)
        for (size_t i = 0; i < l.solid_src.size();) {
            if (!(l.solid_src[i].how & WIDEN)) {
                i++;
                continue;
            }
            size_t end = i + 1;
            while (end < l.solid_src.size() && (l.solid_src[end].how & WIDEN)) end++;
#if NICO_RT_SSE2
            for (; i + 4 <= end; i += 4) {
                float* p = l.solid_pos.data() + i * 9;
                if (nico::rt_widen::four(p, seal)) {
                    packed += 4;
                    continue;
                }
                for (int j = 0; j < 4; j++) nico::rt_widen::one(p + j * 9, seal);
                alone += 4;
            }
#endif
            alone += end - i;
            for (; i < end; i++) nico::rt_widen::one(l.solid_pos.data() + i * 9, seal);
        }
    }
    if (!check) return;
    std::vector<float> one, four;
    for (Level& l : levels_) {
        auto again = [&](const std::vector<Source>& sources, std::vector<float>& points) {
            four.insert(four.end(), points.begin(), points.end());
            for (size_t i = 0; i < sources.size(); i++) place(scene, world, sources[i], interp, up, points.data() + i * 9, history);
            one.insert(one.end(), points.begin(), points.end());
        };
        again(l.solid_src, l.solid_pos);
        again(l.cut_src, l.cut_pos);
    }
    const size_t bytes = one.size() * sizeof(float);
    const bool different = bytes && std::memcmp(one.data(), four.data(), bytes) != 0;
    static nico::profile::Csv csv(".widen.csv", "frame,refit,triangles,packed,scalar,bytes,different");
    csv.row(scene.frame, refit, one.size() / 9, packed, alone, bytes, different);
    if (different)
        std::fprintf(stderr, "[widen] different positions in frame %llu (refit %d)\n", static_cast<unsigned long long>(scene.frame), int(refit));
}

void R3DRayTracer::prepare(const R3DScene& scene, uint64_t serial, const R3DViewport& world, float interp, const float up[3],
                           float camera_height, float max_height, bool high, bool actors_solid, std::span<const R3DVertex> history) {
    const auto t0 = std::chrono::steady_clock::now();
    struct Timed {
        const std::chrono::steady_clock::time_point t0;
        double& into;
        ~Timed() { into += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); }
    } timed{t0, work_.cpu_ms};
    // NICO_RT_WIDEN: 1 four at a time (where there is SSE2, as it comes), 0 one by one, check (2) both, compared
    static const int batch = [] {
        const char* option = nico::env("NICO_RT_WIDEN");
        const int mode = !NICO_RT_SSE2 ? 0 : !option ? 1 : !std::strcmp(option, "check") ? 2 : !std::strcmp(option, "0") ? 0 : 1;
        if (option) std::fprintf(stderr, "[widen] %s\n", mode == 2 ? "check" : mode == 1 ? "1" : "0");
        return mode;
    }();
    upload_bytes_ = 0;
    if (level_count_!=4 || history.size()>nico::sun_history::History::max_vertices) history={};
    const Key key{serial, &scene, &world, interp, max_height, high, actors_solid, history.size()};
    // The same game frame as the structures hold: the same triangles, moved
    // to this image's place in it (a refit), or not at all when the image is
    // the last one again. NICO_RT_REBUILD: built anew for every image
    static const bool rebuild_all = nico::env("NICO_RT_REBUILD") != nullptr;
    if (!rebuild_all && todo_ != Todo::Build && built_ && built_generation_ == generation_ && key.same_frame(key_)) {
        if (interp == key_.interp) {
            todo_ = Todo::Nothing;
            work_.kept++;
            return;
        }
        // (each placed here and then copied: the buffer is the graphics
        // card's memory, written fast and read back very slowly, and
        // widening or turning a triangle reads it. Placed in the buffer
        // itself, a refit took a tenth of a second)
        const Buffer& moved = writable(positions_, VkDeviceSize(capacity_) * 36, BUILD_INPUT);
        positions_at_ = moved.address;
        float* pos = static_cast<float*>(moved.mapped);
        float p[9];
        if (batch) seal_batches(scene, world, interp, up, history, true, batch == 2);
        for (const Level& l : levels_) {
            if (batch) {
                if (l.solid) memcpy(pos + size_t(l.first) * 9, l.solid_pos.data(), l.solid_pos.size() * sizeof(float));
                if (l.cut) memcpy(pos + size_t(l.first + l.solid) * 9, l.cut_pos.data(), l.cut_pos.size() * sizeof(float));
                continue;
            }
            for (uint32_t j = 0; j < l.solid; j++) {
                place(scene, world, l.solid_src[j], interp, up, p, history);
                memcpy(pos + size_t(l.first + j) * 9, p, sizeof(p));
            }
            for (uint32_t j = 0; j < l.cut; j++) {
                place(scene, world, l.cut_src[j], interp, up, p, history);
                memcpy(pos + size_t(l.first + l.solid + j) * 9, p, sizeof(p));
            }
        }
        key_.interp = interp;
        upload_bytes_ = triangles() * 9 * sizeof(float);
        todo_ = Todo::Refit;
        work_.refits++;
        return;
    }
    key_ = key;
    todo_ = Todo::Build;
    work_.builds++;
    for (Level& l : levels_) {
        l.solid_pos.clear();
        l.cut_pos.clear();
        l.solid_data.clear();
        l.cut_data.clear();
        l.solid_src.clear();
        l.cut_src.clear();
    }
    const float seal = rt_seal();
    // The world and what is drawn beside it in viewports of its own, with its
    // camera (R3DViewport::casts: Star Wars Trilogy's ships beside its planets)
    for (const R3DViewport& vp : scene.viewports) {
        // and Sega Rally 2's own car, drawn in a viewport of its own (R3D_CAR):
        // it casts its shadow on the road and shows in the others' paint
        bool car = vp.opaque_count > 0 && vp.opaque_first < scene.vertices.size() &&
                   (scene.vertices[vp.opaque_first].flags & R3D_CAR);
        const bool casts = &vp == &world || vp.casts;
        if (!casts && !car) continue;
        auto add = [&](size_t index, bool backs, bool moves, bool held=false) {
            const R3DVertex* v = held ? &history[index] : backs ? &scene.backs[index] : &scene.vertices[index];
            Source src{uint32_t(index), uint8_t((held ? HISTORY : 0) | (backs ? BACKS : 0) | (moves ? MOVES : 0))};
            float p[9], lowest = 1e30f;
            for (int k = 0; k < 3; k++) {
                for (int c = 0; c < 3; c++)
                    p[k * 3 + c] = moves ? v[k].prev[c] + (v[k].pos[c] - v[k].prev[c]) * interp : v[k].pos[c];
                lowest = std::min(lowest, p[k * 3] * up[0] + p[k * 3 + 1] * up[1] + p[k * 3 + 2] * up[2] + camera_height);
            }
            // (Nico Engine: a frame that is shown keeps what is not to be seen
            // as triangles shrunk to a point, the faces turned away from the
            // camera among them: as many again as the world has, and nothing a ray can meet)
            if (memcmp(p, p + 3, 3 * sizeof(float)) == 0 && memcmp(p, p + 6, 3 * sizeof(float)) == 0) return;
            // (nor a shadow the game draws, lying on the ground: it would shade that ground)
            // (nor the sky: a ray that meets nothing sees it)
            if (v[0].surface == R3D_SURFACE_DRAWN_SHADOW || v[0].surface == R3D_SURFACE_SKY) return;
            // Canopies and roofs high above would put whole scenes in the dark:
            // they cast no sun shadows, only the ambient occlusion sees them.
            // Nor what gives off light (R3D_CASTS_NO_SHADOW: Star Wars
            // Trilogy's laser bolts drew dark lines on Hoth's snow, its issue #112)
            uint32_t flags = v[0].flags | (car ? uint32_t(R3D_CAR) : 0u);
            bool actor = (flags & (R3D_ACTOR | R3D_CAR)) != 0;
            // (the models that move: whole, from any height, a game of cars;
            // or as the scenery, one whose doors and barriers are such models)
            bool whole = actor && actors_solid && !(flags & R3D_CASTS_NO_SHADOW);
            bool above = (lowest > max_height && v[0].surface != R3D_SURFACE_UNCLIPPED_CASTER) || v[0].surface == R3D_SURFACE_OVERHEAD ||
                         (flags & R3D_CASTS_NO_SHADOW);
            if (above && (held || (!high && !whole))) return;
            Level& l = levels_[held ? 3 : whole ? 2 : above ? 1 : actor ? 2 : 0];
            // The flat figures that turn to face the camera (turn_card).
            // NICO_FLAT_SHADOWS: as before, to compare
            static const bool flat_shadows = nico::env("NICO_FLAT_SHADOWS") != nullptr;
            const uint32_t figure = R3D_ACTOR | R3D_LUMINOUS | R3D_ALPHA_TEST | R3D_TEXTURED;
            bool card = !flat_shadows && !car && (flags & figure) == figure && turn_card(p, world.sun, up);
            if (card) src.how |= CARD;
            Cutout c;
            for (int k = 0; k < 3; k++) {
                c.uv[k * 2] = v[k].uv[0];
                c.uv[k * 2 + 1] = v[k].uv[1];
            }
            c.tex = v[0].tex;
            c.flags = flags;
            c.replace = v[0].replace;
            c.color = v[0].color;
            // The cars' decals are alpha tested over the bodywork: as cut-outs
            // their clear texels let the sun through, holes in the car's
            // shadow. The cars (and people) are solid to the rays
            // A camera flash (raytrace.glsl's glow_sprite) is a cut-out: the sun's rays pass it
            const uint32_t glow_mask = R3D_TEXTURED | R3D_ALPHA_TEST | R3D_LUMINOUS | R3D_TEX_ALPHA | R3D_SPECULAR;
            // (and what the game says is light: nothing of it in the occlusion either)
            bool glow = (flags & R3D_CASTS_NO_SHADOW) || (flags & glow_mask) == (glow_mask & ~uint32_t(R3D_SPECULAR));
            // Fading by LOD (R3D_LOD_FADE): partly solid, a cut-out (raytrace.glsl cutout_solid)
            bool fading = (flags & R3D_LOD_FADE) && !actor;
            if (card || glow || fading || ((flags & R3D_TEXTURED) && (flags & (R3D_ALPHA_TEST | R3D_TEX_ALPHA)) && !whole)) {
                l.cut_pos.insert(l.cut_pos.end(), p, p + 9);
                l.cut_data.push_back(c);
                l.cut_src.push_back(src);
            } else {
                if (!actor && seal > 0) {
                    if (!batch) nico::rt_widen::one(p, seal);
                    src.how |= WIDEN;
                }
                l.solid_pos.insert(l.solid_pos.end(), p, p + 9);
                l.solid_data.push_back(c);
                l.solid_src.push_back(src);
            }
        };
        if (&vp==&world && level_count_==4) {
            for (size_t i=0; i+2<history.size(); i+=3) add(i,false,true,true);
        }
        // The solid polygons, the cars' see-through textured ones (their
        // glass), and what the game's LOD is fading in or out (R3D_LOD_FADE).
        // NICO_LOD_SHADOWS=0: not the last, as before (their shadows popped in)
        static const bool lod_shadows = !(nico::env("NICO_LOD_SHADOWS") && atoi(nico::env("NICO_LOD_SHADOWS")) == 0);
        for (int pass = 0; pass < 2; pass++) {
            size_t first = pass ? vp.trans_first : vp.opaque_first;
            size_t end = std::min<size_t>(first + (pass ? vp.trans_count : vp.opaque_count), scene.vertices.size());
            for (size_t i = first; i + 2 < end; i += 3) {
                const R3DVertex* v = &scene.vertices[i];
                if (pass) {
                    bool glass = actors_solid && (v[0].flags & (R3D_ACTOR | R3D_CAR)) && (v[0].flags & R3D_TEXTURED);
                    bool fading = lod_shadows && (v[0].flags & R3D_LOD_FADE) && !(v[0].flags & (R3D_ACTOR | R3D_CAR));
                    if (!glass && !fading) continue;
                }
                add(i, false, true);
            }
        }
        // The player's car is a shell seen from behind: its sides turned away
        // from the camera were left out, and the sun's rays came out through
        // them (light patches in its shadow, behind it). They are taken as they
        // are (no motion between frames: the car keeps its place on screen)
        if (car) {
            size_t end = std::min<size_t>(size_t(vp.back_first) + vp.back_count, scene.backs.size());
            for (size_t i = vp.back_first; i + 2 < end; i += 3) add(i, true, false);
        }
        // So is the world: about half of its polygons face away from the
        // camera, and which do changes as it turns. Left out, the scenery
        // facing away let the sun through, and as the camera turned (into a
        // curve on the mountain) they came back one by one: the cliffs'
        // shadows popped in over the road in chunks (issue #131). Moved as
        // the camera moved (R3DSceneBuilder::link_previous).
        // NICO_RT_BACKS=0: left out, as before
        static const bool world_backs = !(nico::env("NICO_RT_BACKS") && atoi(nico::env("NICO_RT_BACKS")) == 0);
        if (casts && world_backs) {
            size_t end = std::min<size_t>(size_t(vp.back_first) + vp.back_count, scene.backs.size());
            for (size_t i = vp.back_first; i + 2 < end; i += 3) add(i, true, true);
        }
    }
    if (batch) seal_batches(scene, world, interp, up, history, false, batch == 2);
    uint32_t total = 0;
    for (Level& l : levels_) total += uint32_t((l.solid_pos.size() + l.cut_pos.size()) / 9);
    if (!reserve(total)) {
        for (Level& l : levels_) l.solid = l.cut = 0;
        key_.serial = ~0ull;   // (tried again at the next image)
        return;
    }
    const Buffer& placed = writable(positions_, VkDeviceSize(capacity_) * 36, BUILD_INPUT);
    positions_at_ = placed.address;
    float* pos = static_cast<float*>(placed.mapped);
    const Buffer* list = &cutouts_;
    cutouts_from_ = VK_NULL_HANDLE;
    if (vk_->in_flight() > 1)
        if (const Buffer& b = writable(cutouts_new_, cutouts_.size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT); b.mapped) {
            list = &b;
            cutouts_from_ = b.buffer;
        }
    uint32_t* header = static_cast<uint32_t*>(list->mapped);
    Cutout* cut = reinterpret_cast<Cutout*>(static_cast<uint8_t*>(list->mapped) + HEADER);
    uint32_t first = 0;
    for (uint32_t i = 0; i < level_count_; i++) {
        Level& l = levels_[i];
        l.solid = uint32_t(l.solid_pos.size() / 9);
        l.cut = uint32_t(l.cut_data.size());
        l.first = first;
        header[i] = l.solid;
        if (l.solid) {
            memcpy(pos + size_t(first) * 9, l.solid_pos.data(), l.solid_pos.size() * sizeof(float));
            memcpy(cut + first, l.solid_data.data(), l.solid * sizeof(Cutout));
        }
        if (l.cut) {
            memcpy(pos + size_t(first + l.solid) * 9, l.cut_pos.data(), l.cut_pos.size() * sizeof(float));
            memcpy(cut + first + l.solid, l.cut_data.data(), l.cut * sizeof(Cutout));
        }
        // The world as it is: no transform; the custom index finds the level's triangles
        VkAccelerationStructureInstanceKHR& inst = inst_[i];
        inst = {};
        inst.transform.matrix[0][0] = inst.transform.matrix[1][1] = inst.transform.matrix[2][2] = 1.0f;
        inst.instanceCustomIndex = first;
        inst.mask = masks[i];
        inst.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
        inst.accelerationStructureReference = l.address;
        first += l.solid + l.cut;
    }
    cutouts_bytes_ = HEADER + VkDeviceSize(first) * sizeof(Cutout);
    upload_bytes_ = size_t(first) * (9 * sizeof(float) + sizeof(Cutout)) + level_count_ * sizeof(uint32_t) + level_count_ * sizeof(inst_[0]);
}

void R3DRayTracer::fixed_info(VkAccelerationStructureBuildGeometryInfoKHR& info,
                              VkAccelerationStructureGeometryKHR& geo) const {
    geo = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    geo.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
    geo.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
    auto& t = geo.geometry.triangles;
    t.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
    t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
    t.vertexStride = 12;
    t.indexType = VK_INDEX_TYPE_NONE_KHR;
    t.maxVertex = std::max(fixed_count_ * 3, 1u) - 1;
    t.vertexData.deviceAddress = fixed_positions_.address;
    info = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;   // built once, traced every image
    info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    info.geometryCount = 1;
    info.pGeometries = &geo;
}

void R3DRayTracer::drop_fixed() {
    if (fixed_blas_) vkDestroyAccelerationStructureKHR(dev_, fixed_blas_, nullptr);
    fixed_blas_ = VK_NULL_HANDLE;
    for (Buffer* b : {&fixed_positions_, &fixed_storage_, &fixed_scratch_}) destroy_buffer(*b);
    fixed_src_.reset();
    fixed_count_ = 0;
    fixed_address_ = 0;
    fixed_build_ = fixed_on_ = false;
}

void R3DRayTracer::set_fixed(const std::shared_ptr<const std::vector<float>>& triangles, const float m[12]) {
    fixed_on_ = false;
    if (!dev_ || !triangles || triangles->size() < 9) return;
    if (triangles != fixed_src_) {   // other casters: their structure anew
        vkDeviceWaitIdle(dev_);
        drop_fixed();
        fixed_src_ = triangles;   // (kept even if what follows fails: not tried again every image)
        fixed_count_ = uint32_t(triangles->size() / 9);
        const VkDeviceSize bytes = VkDeviceSize(fixed_count_) * 36;
        VkAccelerationStructureBuildGeometryInfoKHR info;
        VkAccelerationStructureGeometryKHR geo;
        VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
        VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
        ci.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        bool ok = create_buffer(fixed_positions_, bytes, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, true);
        if (ok) {
            memcpy(fixed_positions_.mapped, triangles->data(), size_t(bytes));
            upload_bytes_ += bytes;
            fixed_info(info, geo);
            vkGetAccelerationStructureBuildSizesKHR(dev_, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &fixed_count_, &sizes);
            ok = create_buffer(fixed_storage_, sizes.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, false) &&
                 create_buffer(fixed_scratch_, sizes.buildScratchSize + scratch_align_, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);
        }
        if (ok) {
            ci.buffer = fixed_storage_.buffer;
            ci.size = sizes.accelerationStructureSize;
            ok = vkCreateAccelerationStructureKHR(dev_, &ci, nullptr, &fixed_blas_) == VK_SUCCESS;
        }
        if (!ok) {
            fprintf(stderr, "[raytrace] could not create the structure of the fixed casters\n");
            drop_fixed();
            fixed_src_ = triangles;
            return;
        }
        VkAccelerationStructureDeviceAddressInfoKHR ai{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
        ai.accelerationStructure = fixed_blas_;
        fixed_address_ = vkGetAccelerationStructureDeviceAddressKHR(dev_, &ai);
        fixed_build_ = true;
    }
    if (!fixed_blas_) return;
    VkAccelerationStructureInstanceKHR& inst = inst_[level_count_];
    inst = {};
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++) inst.transform.matrix[r][c] = m[r * 4 + c];
    inst.mask = RT_FIXED;
    inst.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
    inst.accelerationStructureReference = fixed_address_;
    upload_bytes_ += sizeof(inst);
    fixed_on_ = true;
}

void R3DRayTracer::record(VkCommandBuffer cmd) {
    // (as they were; the fixed casters are placed anew in every image they are in)
    const bool levels = todo_ != Todo::Nothing;
    if (!levels && !fixed_on_ && !fixed_in_tlas_) return;
    const bool refit = todo_ == Todo::Refit && built_ && built_generation_ == generation_;
    todo_ = Todo::Nothing;
    if (cutouts_from_) {
        const VkBufferCopy all{0, 0, cutouts_bytes_};
        vkCmdCopyBuffer(cmd, cutouts_from_, cutouts_.buffer, 1, &all);
        cutouts_from_ = VK_NULL_HANDLE;
        VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &b, 0, nullptr, 0, nullptr);
    }
    VkDeviceAddress scratch = (scratch_.address + scratch_align_ - 1) / scratch_align_ * scratch_align_;
    if (fixed_on_ && fixed_build_) {   // the fixed casters' own structure, once
        VkAccelerationStructureBuildGeometryInfoKHR info;
        VkAccelerationStructureGeometryKHR geo;
        fixed_info(info, geo);
        info.dstAccelerationStructure = fixed_blas_;
        info.scratchData.deviceAddress = (fixed_scratch_.address + scratch_align_ - 1) / scratch_align_ * scratch_align_;
        VkAccelerationStructureBuildRangeInfoKHR range{fixed_count_, 0, 0, 0};
        const VkAccelerationStructureBuildRangeInfoKHR* pr = &range;
        vkCmdBuildAccelerationStructuresKHR(cmd, 1, &info, &pr);
        fixed_build_ = false;
    }
    VkAccelerationStructureBuildGeometryInfoKHR infos[max_levels];
    VkAccelerationStructureGeometryKHR geos[max_levels][2];
    VkAccelerationStructureBuildRangeInfoKHR ranges[max_levels][2];
    const VkAccelerationStructureBuildRangeInfoKHR* pr[max_levels];
    for (uint32_t i = 0; i < level_count_; i++) {
        const Level& l = levels_[i];
        build_info(infos[i], geos[i], l);
        infos[i].dstAccelerationStructure = l.blas;
        if (refit) {   // the same triangles, moved: updated in place
            infos[i].mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR;
            infos[i].srcAccelerationStructure = l.blas;
        }
        infos[i].scratchData.deviceAddress = scratch + l.scratch_offset;
        ranges[i][0] = {l.solid, 0, 0, 0};
        ranges[i][1] = {l.cut, 0, 0, 0};
        pr[i] = ranges[i];
    }
    if (levels) {
        vkCmdBuildAccelerationStructuresKHR(cmd, level_count_, infos, pr);
        if (!refit) built_ = true, built_generation_ = generation_;
    }

    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
    mb.dstAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                         VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, 0, 1, &mb, 0, nullptr, 0, nullptr);

    VkAccelerationStructureGeometryKHR tgeo{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    tgeo.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    tgeo.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
    const Buffer& instances = writable(instances_, sizeof(inst_), BUILD_INPUT);
    memcpy(instances.mapped, inst_, (level_count_ + 1) * sizeof(inst_[0]));
    tgeo.geometry.instances.data.deviceAddress = instances.address;
    VkAccelerationStructureBuildGeometryInfoKHR tinfo{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    tinfo.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    tinfo.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
    tinfo.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    tinfo.geometryCount = 1;
    tinfo.pGeometries = &tgeo;
    tinfo.dstAccelerationStructure = tlas_;
    tinfo.scratchData.deviceAddress = scratch + tlas_scratch_offset_;
    VkAccelerationStructureBuildRangeInfoKHR trange{level_count_ + (fixed_on_ ? 1u : 0u), 0, 0, 0};
    fixed_in_tlas_ = fixed_on_;
    const VkAccelerationStructureBuildRangeInfoKHR* ptr = &trange;
    vkCmdBuildAccelerationStructuresKHR(cmd, 1, &tinfo, &ptr);

    mb.dstAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
}
