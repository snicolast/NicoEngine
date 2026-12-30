// A single-frame presenter with fake Vulkan handles. Check lifetimes even
// when two uploads replace one slot before the next draw.
#include "texture_uploads.h"
#include <cstdlib>
#include <set>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while (false)

namespace {
uintptr_t serial;
std::set<uintptr_t> live;
int copies, blits, writes, barriers, submits;
bool fail_buffer, fail_map;
std::vector<uint8_t> pixels;
VkImageView last;
template<class T> VkResult make(T* out) {
    *out = reinterpret_cast<T>(++serial);
    live.insert(serial);
    return VK_SUCCESS;
}
template<class T> void release(T handle) {
    CHECK(live.erase(reinterpret_cast<uintptr_t>(handle)) == 1);
}
struct Presenter {
    VkDevice device() const { return nullptr; }
    VkPhysicalDevice gpu() const { return nullptr; }
    template<class Record> void run_once(Record record) {
        ++submits;
        record(nullptr);
    }
};
} // namespace

PFN_vkCreateImage vkCreateImage = [](VkDevice, const VkImageCreateInfo*, const VkAllocationCallbacks*, VkImage* img) {
    return make(img);
};
PFN_vkCreateImageView vkCreateImageView = [](VkDevice, const VkImageViewCreateInfo*, const VkAllocationCallbacks*, VkImageView* v) {
    return make(v);
};
PFN_vkGetImageMemoryRequirements vkGetImageMemoryRequirements = [](VkDevice, VkImage, VkMemoryRequirements* out) {
    *out = {1024, 1, 1};
};
PFN_vkGetPhysicalDeviceMemoryProperties vkGetPhysicalDeviceMemoryProperties = [](VkPhysicalDevice, VkPhysicalDeviceMemoryProperties* p) {
    p->memoryTypeCount = 1;
    p->memoryTypes[0] = {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0};
};
PFN_vkAllocateMemory vkAllocateMemory = [](VkDevice, const VkMemoryAllocateInfo*, const VkAllocationCallbacks*, VkDeviceMemory* m) {
    return make(m);
};
PFN_vkBindImageMemory vkBindImageMemory = [](VkDevice, VkImage, VkDeviceMemory, VkDeviceSize) { return VK_SUCCESS; };
PFN_vkCreateBuffer vkCreateBuffer = [](VkDevice, const VkBufferCreateInfo* ci, const VkAllocationCallbacks*, VkBuffer* b) {
    if (fail_buffer) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    pixels.resize(size_t(ci->size));
    return make(b);
};
PFN_vkGetBufferMemoryRequirements vkGetBufferMemoryRequirements = [](VkDevice, VkBuffer, VkMemoryRequirements* out) {
    *out = {pixels.size(), 1, 1};
};
PFN_vkMapMemory vkMapMemory = [](VkDevice, VkDeviceMemory, VkDeviceSize, VkDeviceSize, VkMemoryMapFlags, void** p) {
    if (fail_map) return VK_ERROR_MEMORY_MAP_FAILED;
    *p = pixels.data();
    return VK_SUCCESS;
};
PFN_vkUnmapMemory vkUnmapMemory = [](VkDevice, VkDeviceMemory) {};
PFN_vkBindBufferMemory vkBindBufferMemory = [](VkDevice, VkBuffer, VkDeviceMemory, VkDeviceSize) { return VK_SUCCESS; };
PFN_vkDestroyBuffer vkDestroyBuffer = [](VkDevice, VkBuffer b, const VkAllocationCallbacks*) { release(b); };
PFN_vkDestroyImageView vkDestroyImageView = [](VkDevice, VkImageView v, const VkAllocationCallbacks*) { release(v); };
PFN_vkDestroyImage vkDestroyImage = [](VkDevice, VkImage img, const VkAllocationCallbacks*) { release(img); };
PFN_vkFreeMemory vkFreeMemory = [](VkDevice, VkDeviceMemory m, const VkAllocationCallbacks*) { release(m); };
PFN_vkCmdPipelineBarrier vkCmdPipelineBarrier = [](VkCommandBuffer, VkPipelineStageFlags, VkPipelineStageFlags, VkDependencyFlags,
        uint32_t, const VkMemoryBarrier*, uint32_t, const VkBufferMemoryBarrier*, uint32_t n, const VkImageMemoryBarrier* b) {
    CHECK(n == 1 && b->subresourceRange.levelCount == 1);
    ++barriers;
};
PFN_vkCmdCopyBufferToImage vkCmdCopyBufferToImage = [](VkCommandBuffer, VkBuffer, VkImage, VkImageLayout layout,
        uint32_t n, const VkBufferImageCopy* c) {
    CHECK(n == 1 && c->imageSubresource.mipLevel == 0 && layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    ++copies;
};
PFN_vkCmdBlitImage vkCmdBlitImage = [](VkCommandBuffer, VkImage src, VkImageLayout, VkImage dst, VkImageLayout,
        uint32_t n, const VkImageBlit* b, VkFilter filter) {
    CHECK(src == dst && n == 1 && filter == VK_FILTER_LINEAR);
    CHECK(b->dstSubresource.mipLevel == b->srcSubresource.mipLevel + 1);
    CHECK(b->dstOffsets[1].x >= 1 && b->dstOffsets[1].y >= 1);
    ++blits;
};
PFN_vkUpdateDescriptorSets vkUpdateDescriptorSets = [](VkDevice, uint32_t n, const VkWriteDescriptorSet* wr,
        uint32_t, const VkCopyDescriptorSet*) {
    CHECK(n == 1 && wr->dstBinding == 3 && wr->dstArrayElement == 7);
    CHECK(wr->pImageInfo->imageLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    last = wr->pImageInfo->imageView;
    ++writes;
};

int main() {
    Presenter vk;
    nico::TextureUploads uploads;
    nico::TextureUploads::Slots slots;
    auto add = [&](int w, int h, size_t bytes) {
        return uploads.enqueue(vk, nullptr, 3, nullptr, 7, w, h, std::vector<uint8_t>(bytes, 123), &slots);
    };
    CHECK(!add(0, 1, 0) && !add(-1, 1, 4) && !add(2, 3, 23) && live.empty());
    CHECK(add(1, 1, 4) && add(7, 1, 28));
    CHECK(pixels.back() == 123 && !writes && !copies && slots.empty());
    uploads.flush(nullptr, nullptr);
    CHECK(!submits && writes == 2 && copies == 2 && blits == 2 && barriers == 10);
    CHECK(slots.at(7).view == last && live.size() == 10);
    uploads.flush(nullptr, nullptr);
    CHECK(live.size() == 3 && writes == 2);
    fail_buffer = true;
    CHECK(!add(1, 1, 4) && live.size() == 3);
    fail_buffer = false;
    fail_map = true;
    CHECK(!add(1, 1, 4) && live.size() == 3 && slots.at(7).view == last);
    fail_map = false;
    CHECK(uploads.enqueue(vk, nullptr, 3, nullptr, 7, 1, 1, {1, 2, 3, 4}));
    uploads.flush(nullptr, nullptr);
    uploads.flush(nullptr, nullptr);
    CHECK(live.size() == 6 && writes == 3);
    // Two frames in flight: what the upload used stays for one draw more
    CHECK(!uploads.pending() && uploads.enqueue(vk, nullptr, 3, nullptr, 7, 1, 1, {1, 2, 3, 4}, &slots));
    CHECK(uploads.pending());
    uploads.flush(nullptr, nullptr, 2);
    CHECK(!uploads.pending() && live.size() == 11 && writes == 4);
    uploads.flush(nullptr, nullptr, 2);
    CHECK(live.size() == 11);
    uploads.flush(nullptr, nullptr, 2);
    CHECK(live.size() == 6 && writes == 4 && slots.at(7).view == last);
    CHECK(add(1, 1, 4)); // shutdown with pending work
    uploads.destroy(nullptr);
    uploads.destroy(nullptr);
    CHECK(live.size() == 3 && writes == 4);
    slots.at(7).destroy(nullptr);
    CHECK(live.empty());
}
