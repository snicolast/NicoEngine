// One command per triangle in the final draw order. The shader expands into
// the renderer's existing vertex layout. RT and CPU tools keep their inputs.
#pragma once
#include "../frame/mesh_frame.h"
#include "../frame/frame_instances.h"
#include "resident.comp.h"
#include "resident_rigid.comp.h"
#include <bit>
#include <cstdio>
#include <stdexcept>

namespace nico::resident {
struct Command {
    uint32_t corner, pose, material, history;
};
struct Material {
    uint32_t color, tex, flags, fog, spec, replace, surface;
    explicit Material(const R3DVertex& v)
        : color(v.color), tex(v.tex), flags(v.flags), fog(std::bit_cast<uint32_t>(v.fog)),
          spec(std::bit_cast<uint32_t>(v.spec)), replace(v.replace), surface(v.surface) {}
    bool operator==(const Material&) const = default;
};
static_assert(sizeof(Command) == 16 && sizeof(Material) == 28 && sizeof(R3DVertex) == 76);

struct Packet {
    std::vector<Command> commands;
    std::vector<Material> materials;
    std::vector<uint32_t> extra;
    size_t raw = 0, literal = 0, collapsed = 0;
    static constexpr uint32_t pull_bit = 1u << 30;  // high material bit is reserved for collapsed positions
    size_t pulled = 0;
    std::vector<uint8_t> direct;
    // Use the original source triangles. The renderer has already reordered
    // passes, and the shadow copy can repeat the very same commands.
    bool mark_direct(const R3DScene& scene) {
        if (!scene.instances || !scene.mesh) return false;
        direct.assign(scene.mesh->triangles.size(), 0);
        bool any = false;
        scene.instances->for_each_part([&](const NicoSceneryInstance& e, Range a, Range b, Range c) {
            if (!(e.flags & NICO_INSTANCE_RIGID) || e.last != scene.frame) return;
            for (const auto r : {a, b, c}) {
                if (!r.count || r.first % 3 || r.count % 3 || uint64_t(r.first) + r.count > direct.size()*3) continue;
                std::fill_n(direct.begin() + r.first / 3, r.count / 3, uint8_t(1));
                any = true;
            }
        });
        return any;
    }
    void encode(const R3DScene& scene, size_t nbacks, bool rigid = false) {
        const auto& m = *scene.mesh;
        const auto n = scene.vertices.size() / 3;
        commands.resize(n + nbacks / 3);
        materials.clear();
        extra.clear();
        raw = literal = collapsed = pulled = 0;
        auto emit = [&](size_t i, const R3DVertex* v) {
            const auto src = scene.mesh_order[i];
            if (src < m.triangles.size()) {
                const auto& t = m.triangles[src];
                if ((t.corner & 0x3fffffffu) + 4 <= m.count && t.pose < m.poses.size() &&
                    (t.previous == ~0u || t.previous < 8)) {
                    uint32_t history = t.previous | 0x80000000u;
                    if (!t.previous) {
                        history = uint32_t(extra.size());
                        extra.resize(history + 9);
                        for (int c = 0; c < 3; ++c)
                            std::memcpy(extra.data() + history + c * 3, v[c].prev, 12);
                        ++literal;
                    }
                    const Material material(v[0]);
                    if (materials.empty() || materials.back() != material) materials.push_back(material);
                    // to_show shrinks hidden back faces to a point. Their
                    // UVs, normals and the separate shadow copy are intact.
                    uint32_t mat = uint32_t(materials.size() - 1);
                    if (v[0].pos[0] == v[1].pos[0] && v[0].pos[0] == v[2].pos[0] &&
                        !std::memcmp(v[0].pos, v[1].pos, 12) && !std::memcmp(v[0].pos, v[2].pos, 12) &&
                        !std::memcmp(v[0].prev, v[1].prev, 12) && !std::memcmp(v[0].prev, v[2].prev, 12)) {
                        mat |= 0x80000000u;
                        ++collapsed;
                    }
                    if (rigid && direct[src]) {
                        mat |= pull_bit;
                        ++pulled;
                    }
                    commands[i] = {t.corner, t.pose, mat, history};
                    return;
                }
            }
            const uint32_t offset = uint32_t(extra.size());
            commands[i] = {~0u, offset, 0, 0};
            extra.resize(offset + 3 * sizeof(R3DVertex) / 4);
            std::memcpy(extra.data() + offset, v, 3 * sizeof(R3DVertex));
            ++raw;
        };
        for (size_t i = 0; i < n; ++i)
            emit(i, scene.vertices.data() + 3 * i);
        // Reuse commands for the shadow copy. Their material and literal
        // offsets still refer to this packet, including the raw fallback.
        size_t copied = 0;
        for (const auto& v : scene.viewports) {
            if (copied == nbacks) break;
            if (!v.back_count) continue;
            if (v.back_first != copied || v.back_count % 3 || v.back_source % 3 ||
                v.back_count > nbacks - copied || size_t(v.back_source) + v.back_count > scene.vertices.size())
                break;
            for (size_t j = 0; j < v.back_count / 3; ++j) {
                const auto& cmd = commands[v.back_source / 3 + j];
                commands[n + copied / 3 + j] = cmd;
                raw += cmd.corner == ~0u;
                literal += cmd.corner != ~0u && !(cmd.history & 0x80000000u);
                collapsed += cmd.material >> 31;
                pulled += (cmd.material & pull_bit) != 0;
            }
            copied += v.back_count;
        }
        for (size_t i = copied / 3; i < nbacks / 3; ++i)
            emit(n + i, scene.backs.data() + 3 * i);
    }
    size_t write(void* dst, size_t limit, const MeshFrame& m) const {
        const size_t c = commands.size() * sizeof(Command), p = m.poses.size() * sizeof(NicoMeshPose);
        const size_t a = materials.size() * sizeof(Material), x = extra.size() * sizeof(uint32_t);
        const size_t bytes = 16 + c + p + a + x;
        if (bytes > limit) return 0;
        uint32_t header[] = {4u, 4 + uint32_t(c / 4), 4 + uint32_t((c + p) / 4), 4 + uint32_t((c + p + a) / 4)};
        auto* out = static_cast<char*>(dst);
        std::memcpy(out, header, 16);
        std::memcpy(out + 16, commands.data(), c);
        std::memcpy(out + 16 + c, m.poses.data(), p);
        if (a) std::memcpy(out + 16 + c + p, materials.data(), a);
        if (x) std::memcpy(out + 16 + c + p + a, extra.data(), x);
        return bytes;
    }
};
static void check(VkResult result) {
    if (result != VK_SUCCESS) throw std::runtime_error("Vulkan result " + std::to_string(result));
}
struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize bytes = 0;
    void* cpu = nullptr;
};
struct Resources {
    VkPhysicalDevice gpu{};
    VkDevice dev{};
    VkDescriptorSetLayout layout{};
    VkPipelineLayout pipeLayout{};
    VkShaderModule shader{};
    VkPipeline pipeline{};
    VkDescriptorPool descriptors{};
    VkDescriptorSet rigid_set{};
    Buffer mesh, output, mixed;
    // Written and read by the CPU: one for each picture in flight, made when
    // its slot is first used (VkPresenter::set_in_flight)
    static constexpr int slots = VkPresenter::MAX_IN_FLIGHT;
    struct PerPicture {
        Buffer packet, transfer;
        VkDescriptorSet set{};
    } per_picture[slots];
    bool verify = false;
    static constexpr size_t capacity = 64ull << 20, packetLimit = 16ull << 20, outputLimit = 32ull << 20;
    void destroy(Buffer& b) {
        if (b.cpu) vkUnmapMemory(dev, b.memory);
        vkDestroyBuffer(dev, b.buffer, nullptr);
        vkFreeMemory(dev, b.memory, nullptr);
        b = {};
    }
    void allocate(Buffer& buf, size_t bytes, VkBufferUsageFlags usage, bool host = false) {
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = buf.bytes = bytes;
        info.usage = usage;
        check(vkCreateBuffer(dev, &info, nullptr, &buf.buffer));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(dev, buf.buffer, &req);
        VkPhysicalDeviceMemoryProperties memory;
        vkGetPhysicalDeviceMemoryProperties(gpu, &memory);
        const VkMemoryPropertyFlags required =
            host ? VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
                 : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        uint32_t idx = ~0u;
        for (uint32_t i = 0; i < memory.memoryTypeCount; i++) {
            auto f = memory.memoryTypes[i].propertyFlags;
            if (!(req.memoryTypeBits & (1u << i)) || (f & required) != required) continue;
            if (idx == ~0u) idx = i;
            if (host &&
                (f & (usage == VK_BUFFER_USAGE_TRANSFER_DST_BIT ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))) {
                idx = i;
                break;
            }
        }
        if (idx == ~0u) throw std::runtime_error("No compatible memory type");
        VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        a.allocationSize = req.size;
        a.memoryTypeIndex = idx;
        check(vkAllocateMemory(dev, &a, nullptr, &buf.memory));
        check(vkBindBufferMemory(dev, buf.buffer, buf.memory, 0));
        if (host) check(vkMapMemory(dev, buf.memory, 0, bytes, 0, &buf.cpu));
    }
    void init(VkDevice device, VkPhysicalDevice physical, uint32_t family, bool check_output, VkDescriptorSetLayout rigid_layout) {
        verify = check_output;
        gpu = physical;
        dev = device;
        uint32_t count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
        std::vector<VkQueueFamilyProperties> properties(count);
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, properties.data());
        if (family >= count || !(properties[family].queueFlags & VK_QUEUE_COMPUTE_BIT))
            throw std::runtime_error("No compute support on the renderer queue");
        VkPhysicalDeviceProperties features{};
        vkGetPhysicalDeviceProperties(gpu, &features);
        if (features.limits.maxStorageBufferRange < capacity) throw std::runtime_error("Insufficient buffer range");
        allocate(mesh, capacity, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        allocate(output, outputLimit,
                 VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                     VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        VkDescriptorSetLayoutBinding bindings[3]{};
        for (uint32_t i = 0; i < 3; i++)
            bindings[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        layoutInfo.bindingCount = 3;
        layoutInfo.pBindings = bindings;
        check(vkCreateDescriptorSetLayout(dev, &layoutInfo, nullptr, &layout));
        VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(uint32_t)};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount = 1;
        pl.pSetLayouts = &layout;
        pl.pushConstantRangeCount = 1;
        pl.pPushConstantRanges = &range;
        check(vkCreatePipelineLayout(dev, &pl, nullptr, &pipeLayout));
        VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        sm.codeSize = sizeof(spv_resident_comp);
        sm.pCode = spv_resident_comp;
        if (rigid_layout) {
            sm.codeSize = sizeof(spv_resident_rigid_comp);
            sm.pCode = spv_resident_rigid_comp;
        }
        check(vkCreateShaderModule(dev, &sm, nullptr, &shader));
        VkComputePipelineCreateInfo compute{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        compute.layout = pipeLayout;
        compute.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        compute.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        compute.stage.module = shader;
        compute.stage.pName = "main";
        check(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &compute, nullptr, &pipeline));
        VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3 * slots + (rigid_layout ? 3u : 0u)};
        VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpi.poolSizeCount = 1;
        dpi.pPoolSizes = &poolSize;
        dpi.maxSets = slots + (rigid_layout ? 1 : 0);
        check(vkCreateDescriptorPool(dev, &dpi, nullptr, &descriptors));
        if (rigid_layout) {
            // The previous CPU staging slot may be rewritten while an
            // interpolated picture is still rendering. Bind only GPU memory.
            try {
                allocate(mixed, packetLimit, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);
            } catch (const std::runtime_error&) {
                destroy(mixed);
                return;  // keep the original compute path available
            }
            VkDescriptorSetAllocateInfo ds{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            ds.descriptorPool = descriptors;
            ds.descriptorSetCount = 1;
            ds.pSetLayouts = &rigid_layout;
            if (vkAllocateDescriptorSets(dev, &ds, &rigid_set) != VK_SUCCESS) {
                rigid_set = VK_NULL_HANDLE;
                destroy(mixed);
                return;
            }
            VkDescriptorBufferInfo data[] = {{mesh.buffer, 0, capacity}, {mixed.buffer, 0, packetLimit},
                                              {output.buffer, 0, outputLimit}};
            VkWriteDescriptorSet writes[3]{};
            for (uint32_t i = 0; i < 3; ++i) {
                auto& w = writes[i];
                w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                w.dstSet = rigid_set;
                w.dstBinding = i;
                w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                w.descriptorCount = 1;
                w.pBufferInfo = data + i;
            }
            vkUpdateDescriptorSets(dev, 3, writes, 0, nullptr);
        }
    }
    PerPicture& at(int slot) {
        auto& p = per_picture[slot];
        if (p.set) return p;
        allocate(p.packet, packetLimit, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
        if (verify) allocate(p.transfer, outputLimit, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
        VkDescriptorSet set{};
        VkDescriptorSetAllocateInfo ds{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ds.descriptorPool = descriptors;
        ds.descriptorSetCount = 1;
        ds.pSetLayouts = &layout;
        check(vkAllocateDescriptorSets(dev, &ds, &set));
        VkDescriptorBufferInfo data[3] = {
            {mesh.buffer, 0, capacity}, {p.packet.buffer, 0, packetLimit}, {output.buffer, 0, outputLimit}};
        VkWriteDescriptorSet writes[3]{};
        for (uint32_t i = 0; i < 3; i++) {
            auto& w = writes[i];
            w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w.dstSet = set;
            w.dstBinding = i;
            w.descriptorCount = 1;
            w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            w.pBufferInfo = data + i;
        }
        vkUpdateDescriptorSets(dev, 3, writes, 0, nullptr);
        p.set = set;
        return p;
    }
    static void barrier(VkCommandBuffer cmd, VkPipelineStageFlags a, VkAccessFlags before, VkPipelineStageFlags b,
                        VkAccessFlags after) {
        VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        m.srcAccessMask = before;
        m.dstAccessMask = after;
        vkCmdPipelineBarrier(cmd, a, b, 0, 1, &m, 0, nullptr, 0, nullptr);
    }
    ~Resources() {
        if (dev) {
            vkDestroyPipeline(dev, pipeline, nullptr);
            vkDestroyShaderModule(dev, shader, nullptr);
            vkDestroyDescriptorPool(dev, descriptors, nullptr);
            vkDestroyPipelineLayout(dev, pipeLayout, nullptr);
            vkDestroyDescriptorSetLayout(dev, layout, nullptr);
            for (auto& p : per_picture)
                for (auto* b : {&p.packet, &p.transfer}) destroy(*b);
            for (auto* b : {&mesh, &output, &mixed}) destroy(*b);
        }
    }
};
} // namespace nico::resident

struct R3DRenderer::ResidentDraw {
    using Resources = nico::resident::Resources;
    std::unique_ptr<Resources> gpu;
    std::shared_ptr<const nico::MeshStore> store;
    size_t uploaded = 0;
    uint64_t serial = 0;
    size_t total = 0;
    nico::resident::Packet packet;
    nico::profile::Csv log{".mesh.csv", "frame,serial,triangles,raw,literal,reference_bytes,packet_bytes,added_bytes,"
                                        "resident_bytes,cpu_ns,reused,collapsed,direct_triangles"};
    nico::profile::Csv checks{".verify.csv", "frame,serial,vertices,different_words,first_word"};
    struct Check {   // what a picture's copy of the output should hold
        std::vector<uint32_t> expected;
        uint64_t frame = 0, serial = 0;
    } pending[Resources::slots];
    uint64_t checked = 0, differences = 0;
    bool verify = false;
    bool failed = false;
    bool direct = false;

    // The presenter waits for a slot's last picture before the next record()
    // in it. The last pending checks are made after device idle at shutdown.
    void inspect(int slot) {
        auto& [expected, frame, id] = pending[slot];
        if (expected.empty()) return;
        const auto* actual = static_cast<const uint32_t*>(gpu->per_picture[slot].transfer.cpu);
        size_t bad = 0, first = expected.size();
        if (std::memcmp(actual, expected.data(), expected.size() * 4)) {
            for (size_t i = 0; i < expected.size(); ++i) {
                if (actual[i] == expected[i]) continue;
                if (!bad) first = i;
                ++bad;
            }
            if (!differences)
                std::fprintf(stderr, "[resident] frame %llu first difference at vertex %zu word %zu, %08x != %08x\n",
                             (unsigned long long)frame, first / 19, first % 19, actual[first], expected[first]);
            failed = true;
        }
        checked += expected.size() / 19;
        differences += bad;
        if (checks) checks.row(frame, id, expected.size() / 19, bad, first);
        expected.clear();
    }

    bool record(Frame& f, const R3DScene& scene, uint64_t id, size_t nbacks, int slot, bool can_pull) {
        if (failed || !gpu) return false;
        auto& g = *gpu;
        const auto count = scene.vertices.size() + nbacks;
        const size_t bytes = count * sizeof(R3DVertex);
        if (!count || bytes > Resources::outputLimit || scene.vertices.size() % 3 || nbacks % 3 ||
            scene.mesh_order.size() < count / 3 || !scene.mesh->store)
            return false;
        const auto& m = *scene.mesh;
        const uint64_t begin = (f.profile || log) ? nico::profile::now() : 0;
        const bool same = store == m.store && id == serial && count == total && (!direct || can_pull);
        size_t added = 0, dynamic = 0;
        if (!same) {
            const size_t end = m.count * sizeof(NicoMeshCorner);
            const size_t start = store == m.store && uploaded <= end ? uploaded : 0;
            if (!end || end > Resources::capacity) return false;
            added = end - start;
            if (added >= Resources::packetLimit) return false;
            const bool eligible = can_pull && g.rigid_set && packet.mark_direct(scene);
            packet.encode(scene, nbacks, eligible);
            const bool pull = packet.pulled != 0;
            auto& p = g.at(slot);
            dynamic = packet.write(p.packet.cpu, (std::min)(Resources::packetLimit - added, bytes - 1), m);
            if (!dynamic) return false;
            if (verify) {
                auto& expected = pending[slot].expected;
                expected.resize(bytes / 4);
                std::memcpy(expected.data(), scene.vertices.data(), bytes - nbacks * sizeof(R3DVertex));
                if (nbacks)
                    std::memcpy(expected.data() + scene.vertices.size() * 19, scene.backs.data(),
                                nbacks * sizeof(R3DVertex));
                pending[slot].frame = scene.frame;
                pending[slot].serial = id;
            }
            VkCommandBuffer cmd = f.cmd;
            if (added) {
                std::memcpy(static_cast<char*>(p.packet.cpu) + dynamic,
                            reinterpret_cast<const char*>(m.store->corners.get()) + start, added);
                VkBufferCopy region{dynamic, start, added};
                vkCmdCopyBuffer(cmd, p.packet.buffer, g.mesh.buffer, 1, &region);
            }
            if (pull) {
                // The presenter orders this buffer between pictures just as it
                // orders output. A repeat needs neither a copy nor a dispatch.
                VkBufferCopy region{0, 0, dynamic};
                vkCmdCopyBuffer(cmd, p.packet.buffer, g.mixed.buffer, 1, &region);
            }
            if (added || pull)
                Resources::barrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                   VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT,
                                   VK_ACCESS_SHADER_READ_BIT);
            const uint32_t vertices = uint32_t(count);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g.pipeline);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g.pipeLayout, 0, 1, &p.set, 0, nullptr);
            vkCmdPushConstants(cmd, g.pipeLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(vertices), &vertices);
            vkCmdDispatch(cmd, (vertices + 127) / 128, 1, 1);
            Resources::barrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                               pull ? VK_PIPELINE_STAGE_VERTEX_SHADER_BIT :
                                      VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | (verify ? VK_PIPELINE_STAGE_TRANSFER_BIT : 0),
                               pull ? VK_ACCESS_SHADER_READ_BIT :
                                      VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | (verify ? VK_ACCESS_TRANSFER_READ_BIT : 0));
            direct = pull;
            if (verify) {
                VkBufferCopy region{0, 0, bytes};
                vkCmdCopyBuffer(cmd, g.output.buffer, p.transfer.buffer, 1, &region);
                Resources::barrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                   VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
            }
            store = m.store;
            uploaded = end;
            serial = id;
            total = count;
        }
        f.vertex_buffer = g.output.buffer;
        if (direct) f.rigid_set = g.rigid_set;
        const uint64_t elapsed = (f.profile || log) ? nico::profile::now() - begin : 0;
        if (f.profile) {
            f.profile->vertex_copy_ns = elapsed;
            f.profile->vertices = dynamic + added;
            f.profile->backs = 0;
            f.profile->reused_bytes = same ? bytes : 0;
        }
        if (log)
            log.row(scene.frame, id, count / 3, packet.raw, packet.literal, bytes, dynamic, added, uploaded, elapsed,
                    same, packet.collapsed, packet.pulled);
        return true;
    }
};

uint32_t R3DRenderer::uploaded_prefix(const std::shared_ptr<const nico::MeshStore>& bank) const {
    if (!bank || !resident_ || resident_->failed || bank != resident_->store) return 0;
    return uint32_t(resident_->uploaded / sizeof(NicoMeshCorner));
}

void R3DRenderer::end_resident() {
    if (!resident_) return;
    for (int i = 0; i < ResidentDraw::Resources::slots; i++)   // (the older picture first)
        resident_->inspect((vk_->slot() + i) % ResidentDraw::Resources::slots);
    if (resident_->verify)
        std::fprintf(stderr, "[resident] verified %llu vertices, %llu different words\n",
                     (unsigned long long)resident_->checked, (unsigned long long)resident_->differences);
    delete resident_;
    resident_ = nullptr;
}

bool R3DRenderer::record_resident(Frame& f, size_t nbacks) {
    if (!resident_) {
        resident_ = new ResidentDraw();
        // (a frame has meshes only when its game sends them: no variable, they are used)
        const char* mode = nico::env("NICO_R3D_RESIDENT");
        resident_->verify = mode && !std::strcmp(mode, "check");
        if (mode && *mode && std::strcmp(mode, "1") && !resident_->verify) return false;
        try {
            auto gpu = std::make_unique<ResidentDraw::Resources>();
            gpu->init(dev_, vk_->gpu(), vk_->queue_family(), resident_->verify,
                      resident_->verify || !rigid_.ready ? VK_NULL_HANDLE : rigid_layout_);
            gpu->at(vk_->slot());
            if (gpu->rigid_set) std::fprintf(stderr, "[rigid] direct mesh input available\n");
            resident_->gpu = std::move(gpu);
            std::fprintf(stderr, "[resident] GPU vertex expansion active (check %d)\n", int(resident_->verify));
        } catch (const std::exception& error) {
            std::fprintf(stderr, "[resident] original vertex upload, %s\n", error.what());
        }
    }
    try {
        return resident_->record(f, *scene_, scene_serial_, nbacks, vk_->slot(), rigid_.ready);
    } catch (const std::exception&) {   // (no memory, or none for a second picture in flight)
        resident_->failed = true;
        resident_->pending[vk_->slot()].expected.clear();
        return false;
    }
}
