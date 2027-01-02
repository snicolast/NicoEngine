// Persistently mapped, coherent buffers. The renderer owns their lifetime,
// including copies of staging handles handed to its in-flight list.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include "volk.h"

namespace nico {

struct MappedBuffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
    std::size_t size = 0;
    bool device_local = false;

    void destroy(VkDevice dev) {
        if (mapped) vkUnmapMemory(dev, memory);
        if (buffer) vkDestroyBuffer(dev, buffer, nullptr);
        if (memory) vkFreeMemory(dev, memory, nullptr);
        *this = {};
    }

    bool create(VkDevice dev, VkPhysicalDevice gpu, std::size_t bytes, VkBufferUsageFlags usage,
                bool prefer_local = false) {
        VkResult result = allocate(dev, gpu, bytes, usage, prefer_local);
        if (result == VK_SUCCESS) return true;
        std::fprintf(stderr, "[vulkan] mapped buffer of %zu bytes failed (%d)\n", bytes, int(result));
        return false;
    }

    // Keep the old allocation and its upload history until the replacement
    // is usable. If there is no room to double (or for `least` bytes, where
    // that is more: a growth stops the picture), try just this image's size.
    template<class Vertex, class Upload>
    bool ensure_vertices(VkDevice dev, VkPhysicalDevice gpu, std::size_t count, bool prefer_local, Upload& upload,
                         std::size_t least = 0) {
        if (count <= size / sizeof(Vertex)) return true;
        if (count > SIZE_MAX / sizeof(Vertex)) return false;
        const auto bytes = count * sizeof(Vertex);
        MappedBuffer next;
        VkResult result = VK_ERROR_OUT_OF_DEVICE_MEMORY;
        if (bytes <= SIZE_MAX / 2)
            result = next.allocate(dev, gpu, (std::max)(bytes * 2, least), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, prefer_local);
        if (result != VK_SUCCESS) {
            if (result == VK_ERROR_DEVICE_LOST ||
                !next.create(dev, gpu, bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, prefer_local)) return false;
        }
        if (vkDeviceWaitIdle(dev) != VK_SUCCESS) {
            next.destroy(dev);
            return false;
        }
        destroy(dev);
        *this = next;
        upload.invalidate();
        return true;
    }

private:
    // Only publish handles on success. Map before binding so a failed map
    // can be retried on another compatible heap with the same unbound buffer.
    VkResult allocate(VkDevice dev, VkPhysicalDevice gpu, std::size_t bytes, VkBufferUsageFlags usage,
                      bool prefer_local) {
        if (!bytes || buffer) return VK_ERROR_INITIALIZATION_FAILED;
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = bytes;
        bi.usage = usage;
        VkBuffer candidate;
        VkResult result = vkCreateBuffer(dev, &bi, nullptr, &candidate);
        if (result != VK_SUCCESS) return result;
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(dev, candidate, &req);
        VkPhysicalDeviceMemoryProperties props;
        vkGetPhysicalDeviceMemoryProperties(gpu, &props);
        constexpr auto host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        result = VK_ERROR_FEATURE_NOT_PRESENT;
        // Preserve first-compatible order unless the caller prefers the BAR.
        // With that preference, visit GPU-local types first, then the rest.
        for (int pass = prefer_local ? 0 : 1; pass < 2; ++pass) {
            for (uint32_t i = 0; i < props.memoryTypeCount; ++i) {
                const auto flags = props.memoryTypes[i].propertyFlags;
                if (!(req.memoryTypeBits & (1u << i)) || (flags & host) != host) continue;
                // Neither renderer enables deviceCoherentMemory on AMD.
                if (flags & VK_MEMORY_PROPERTY_DEVICE_COHERENT_BIT_AMD) continue;
                const bool local = (flags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0;
                if (prefer_local && local != (pass == 0)) continue;
                ai.memoryTypeIndex = i;
                VkDeviceMemory mem;
                result = vkAllocateMemory(dev, &ai, nullptr, &mem);
                if (result == VK_ERROR_DEVICE_LOST) break;
                if (result != VK_SUCCESS) continue;
                void* address;
                result = vkMapMemory(dev, mem, 0, VK_WHOLE_SIZE, 0, &address);
                if (result != VK_SUCCESS) {
                    vkFreeMemory(dev, mem, nullptr);
                    if (result == VK_ERROR_DEVICE_LOST) break;
                    continue;
                }
                result = vkBindBufferMemory(dev, candidate, mem, 0);
                if (result != VK_SUCCESS) {
                    vkUnmapMemory(dev, mem);
                    vkDestroyBuffer(dev, candidate, nullptr);
                    vkFreeMemory(dev, mem, nullptr);
                    return result;
                }
                *this = {candidate, mem, address, bytes, local};
                return VK_SUCCESS;
            }
            if (result == VK_ERROR_DEVICE_LOST) break;
        }
        vkDestroyBuffer(dev, candidate, nullptr);
        return result;
    }
};

// What the CPU writes before a frame is recorded, when the frames before may
// not have copied theirs yet: what comes after a frame that took the buffer
// goes to the next one, as many as the frames in flight
// (VkPresenter::set_in_flight) and one more. Count: one more than their most.
template<int Count>
struct StagingRing {
    MappedBuffer buffer[Count];
    int at = 0;
    bool taken = false;   // a frame was recorded with buffer[at]

    MappedBuffer& now() { return buffer[at]; }
    MappedBuffer& open(VkDevice dev, VkPhysicalDevice gpu, int in_flight) {
        if (taken) {
            const int next = (at + 1) % (in_flight + 1);
            if (buffer[next].buffer || buffer[next].create(dev, gpu, now().size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) at = next;
            else vkDeviceWaitIdle(dev);   // (no room for it: the same one, once nothing reads it)
        }
        taken = false;
        return now();
    }
    void destroy(VkDevice dev) {
        for (auto& b : buffer) b.destroy(dev);
        *this = {};
    }
};

} // namespace nico
