// Exercise allocation failures without a window, a driver or GPU memory pressure.
#include "mapped_buffer.h"
#include <vector>

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); return 1; } } while (false)

namespace {
constexpr auto host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
uint32_t types = 7, fail_alloc = 0, fail_map = 0;
bool fail_create = false, fail_bind = false, fail_wait = false;
int buffers = 0, allocations = 0, maps = 0, waits = 0;
uintptr_t serial = 0;
VkDeviceSize requested = 0, limit = 1024;
std::vector<uint32_t> attempts;
struct History {
    int invalidations = 0;
    void invalidate() { ++invalidations; }
};
} // namespace

PFN_vkCreateBuffer vkCreateBuffer = [](VkDevice, const VkBufferCreateInfo* info, const VkAllocationCallbacks*, VkBuffer* b) {
    if (fail_create) return VK_ERROR_OUT_OF_HOST_MEMORY;
    requested = info->size;
    *b = reinterpret_cast<VkBuffer>(++serial);
    ++buffers;
    return VK_SUCCESS;
};
PFN_vkGetBufferMemoryRequirements vkGetBufferMemoryRequirements = [](VkDevice, VkBuffer, VkMemoryRequirements* req) {
    *req = {requested, 1, types};
};
PFN_vkGetPhysicalDeviceMemoryProperties vkGetPhysicalDeviceMemoryProperties = [](VkPhysicalDevice, VkPhysicalDeviceMemoryProperties* p) {
    p->memoryTypeCount = 4;
    p->memoryTypes[0] = {VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, 0};
    p->memoryTypes[1] = {host, 0};
    p->memoryTypes[3] = {host | VK_MEMORY_PROPERTY_DEVICE_COHERENT_BIT_AMD, 1};
    p->memoryTypes[2] = {host | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 1};
};
PFN_vkAllocateMemory vkAllocateMemory = [](VkDevice, const VkMemoryAllocateInfo* info, const VkAllocationCallbacks*, VkDeviceMemory* mem) {
    attempts.push_back(info->memoryTypeIndex);
    if (info->allocationSize > limit || (fail_alloc & (1u << info->memoryTypeIndex))) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    *mem = reinterpret_cast<VkDeviceMemory>(++serial);
    ++allocations;
    return VK_SUCCESS;
};
PFN_vkMapMemory vkMapMemory = [](VkDevice, VkDeviceMemory, VkDeviceSize, VkDeviceSize, VkMemoryMapFlags, void** out) {
    if (fail_map & (1u << attempts.back())) return VK_ERROR_MEMORY_MAP_FAILED;
    *out = &requested; // A replacement can get the same mapped address.
    ++maps;
    return VK_SUCCESS;
};
PFN_vkBindBufferMemory vkBindBufferMemory = [](VkDevice, VkBuffer, VkDeviceMemory, VkDeviceSize) {
    return fail_bind ? VK_ERROR_OUT_OF_DEVICE_MEMORY : VK_SUCCESS;
};
PFN_vkDeviceWaitIdle vkDeviceWaitIdle = [](VkDevice) { ++waits; return fail_wait ? VK_ERROR_DEVICE_LOST : VK_SUCCESS; };
PFN_vkUnmapMemory vkUnmapMemory = [](VkDevice, VkDeviceMemory) { --maps; };
PFN_vkFreeMemory vkFreeMemory = [](VkDevice, VkDeviceMemory, const VkAllocationCallbacks*) { --allocations; };
PFN_vkDestroyBuffer vkDestroyBuffer = [](VkDevice, VkBuffer, const VkAllocationCallbacks*) { --buffers; };

int main() {
    nico::MappedBuffer b;
    History history;
    auto create = [&](bool local) { return b.create(nullptr, nullptr, 64, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, local); };
    auto grow = [&](size_t count) { return b.ensure_vertices<uint32_t>(nullptr, nullptr, count, true, history); };
    auto empty = [&] { return !buffers && !allocations && !maps && !b.buffer && !b.memory && !b.mapped && !b.size; };
    fail_create = true;
    CHECK(!create(true) && empty());
    fail_create = false;
    types = 1;
    CHECK(!create(true) && empty() && attempts.empty()); // visible but not coherent
    types = 8;
    CHECK(!create(true) && empty() && attempts.empty()); // requires an optional device feature
    types = 7;
    CHECK(create(false) && !b.device_local && attempts.back() == 1);
    b.destroy(nullptr);
    for (auto failure : {&fail_alloc, &fail_map}) {
        attempts.clear();
        *failure = 4;
        CHECK(create(true) && !b.device_local);
        CHECK(attempts == std::vector<uint32_t>({2, 1}));
        b.destroy(nullptr);
        CHECK(empty());
        *failure = 6;
        CHECK(!create(false) && empty());
        *failure = 0;
    }
    CHECK(create(true) && b.device_local);
    VkBuffer old = b.buffer;
    VkDeviceMemory old_memory = b.memory;
    CHECK(!create(false) && b.buffer == old && b.memory == old_memory);
    CHECK(grow(0) && grow(16) && !waits && !history.invalidations);
    auto preserved = [&] {
        return b.buffer == old && b.memory == old_memory && b.mapped == &requested && b.size == 64 &&
               buffers == 1 && allocations == 1 && maps == 1 && !history.invalidations;
    };
    CHECK(!grow(SIZE_MAX) && preserved());
    fail_bind = true;
    CHECK(!grow(20) && preserved());
    fail_bind = false;
    fail_wait = true;
    CHECK(!grow(20) && preserved());
    fail_wait = false;
    limit = 79;
    CHECK(!grow(20) && preserved());
    limit = 80;
    CHECK(grow(20) && b.buffer != old && b.size == 80 && history.invalidations == 1);
    limit = 1024;
    CHECK(grow(21) && b.size == 168 && history.invalidations == 2 && waits == 3);
    CHECK(grow(42) && history.invalidations == 2 && waits == 3);
    // (a heavy game's is given more than twice what it asks for, and what it asks for where there is no room)
    auto grow_to = [&](size_t count, size_t least) { return b.ensure_vertices<uint32_t>(nullptr, nullptr, count, true, history, least); };
    CHECK(grow_to(43, 800) && b.size == 800 && waits == 4);
    CHECK(grow_to(150, 900) && b.size == 800 && waits == 4);
    CHECK(grow_to(201, 2000) && b.size == 804 && waits == 5);
    b.destroy(nullptr);
    b.destroy(nullptr);
    CHECK(empty());

    // The staging ring: a frame that took the buffer moves what comes next
    // to another one, one more than the frames in flight.
    waits = 0;
    nico::StagingRing<3> ring;
    CHECK(ring.now().create(nullptr, nullptr, 64, VK_BUFFER_USAGE_TRANSFER_SRC_BIT));
    const VkBuffer first = ring.now().buffer;
    auto open = [&](int in_flight, bool took = true) {
        ring.taken = took;
        const VkBuffer b = ring.open(nullptr, nullptr, in_flight).buffer;
        return ring.taken ? VkBuffer(VK_NULL_HANDLE) : b;
    };
    CHECK(open(1, false) == first && buffers == 1);   // (nobody took it)
    const VkBuffer second = open(1);
    CHECK(second && second != first && buffers == 2 && ring.now().size == 64);
    CHECK(open(1, false) == second);   // (a second write before the frame)
    CHECK(open(1) == first && open(1) == second && buffers == 2);
    fail_create = true;   // no room for a third: the same one, with the device idle
    CHECK(open(2) == second && waits == 1 && buffers == 2);
    fail_create = false;
    const VkBuffer third = open(2);
    CHECK(third && third != first && third != second && buffers == 3);
    CHECK(open(2) == first && open(2) == second && open(2) == third);
    CHECK(open(1) == second && open(1) == first);   // (all were done when it went back to one)
    CHECK(buffers == 3 && waits == 1);
    ring.destroy(nullptr);
    CHECK(!buffers && !allocations && !maps && !ring.at && !ring.taken);
    return 0;
}
