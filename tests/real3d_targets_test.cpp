// Fail each Vulkan call in turn, including the extra alpha and stencil views.
// No driver is needed. On failure return bogus handles to catch invalid frees.
#include "real3d_targets.h"
#include <cstdlib>
#include <set>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while (false)

namespace {
using Targets = nico::RenderTargets;
using Resize = Targets::Resize;
uintptr_t serial = 0;
std::set<uintptr_t> live;
int step, fail_at, waits, clears;
bool wait_failed;
uint32_t types = 1, levels;
bool fail() { return ++step == fail_at; }
template<class T> VkResult make(T* out) {
    *out = reinterpret_cast<T>(++serial);
    if (fail()) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    live.insert(serial);
    return VK_SUCCESS;
}
template<class T> void release(T handle) {
    CHECK(live.erase(reinterpret_cast<uintptr_t>(handle)) == 1);
}
} // namespace

PFN_vkCreateImage vkCreateImage = [](VkDevice, const VkImageCreateInfo* ci, const VkAllocationCallbacks*, VkImage* image) {
    CHECK(ci->extent.width && ci->extent.height && ci->mipLevels && ci->arrayLayers == 1);
    levels = ci->mipLevels;
    return make(image);
};
PFN_vkGetImageMemoryRequirements vkGetImageMemoryRequirements = [](VkDevice, VkImage, VkMemoryRequirements* req) {
    *req = {1024, 1, types};
};
PFN_vkGetPhysicalDeviceMemoryProperties vkGetPhysicalDeviceMemoryProperties = [](VkPhysicalDevice, VkPhysicalDeviceMemoryProperties* p) {
    p->memoryTypeCount = 3;
    p->memoryTypes[0] = {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0};
    p->memoryTypes[1] = {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT, 0};
    p->memoryTypes[2] = {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 1};
};
PFN_vkAllocateMemory vkAllocateMemory = [](VkDevice, const VkMemoryAllocateInfo* ai, const VkAllocationCallbacks*, VkDeviceMemory* mem) {
    CHECK(ai->allocationSize == 1024 && ai->memoryTypeIndex != 1);
    return make(mem);
};
PFN_vkBindImageMemory vkBindImageMemory = [](VkDevice, VkImage, VkDeviceMemory, VkDeviceSize offset) {
    CHECK(offset == 0);
    return fail() ? VK_ERROR_OUT_OF_DEVICE_MEMORY : VK_SUCCESS;
};
PFN_vkCreateImageView vkCreateImageView = [](VkDevice, const VkImageViewCreateInfo* ci, const VkAllocationCallbacks*, VkImageView* view) {
    CHECK(ci->subresourceRange.levelCount == levels);
    return make(view);
};
PFN_vkDestroyImageView vkDestroyImageView = [](VkDevice, VkImageView view, const VkAllocationCallbacks*) { release(view); };
PFN_vkDestroyImage vkDestroyImage = [](VkDevice, VkImage image, const VkAllocationCallbacks*) { release(image); };
PFN_vkFreeMemory vkFreeMemory = [](VkDevice, VkDeviceMemory mem, const VkAllocationCallbacks*) { release(mem); };
PFN_vkDeviceWaitIdle vkDeviceWaitIdle = [](VkDevice) {
    ++waits;
    return wait_failed ? VK_ERROR_DEVICE_LOST : VK_SUCCESS;
};
PFN_vkCmdBeginRendering vkCmdBeginRendering = [](VkCommandBuffer, const VkRenderingInfo* info) {
    CHECK(info->colorAttachmentCount == 1 && info->pColorAttachments->loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR);
    CHECK(info->pColorAttachments->clearValue.color.float32[3] == 1.0f);
    ++clears;
};
PFN_vkCmdEndRendering vkCmdEndRendering = [](VkCommandBuffer) { ++clears; };

int main() {
    nico::RenderImage image;
    types = 2;
    CHECK(!image.create_texture(nullptr, nullptr, 32, 16, 6) && live.empty());
    types = 7;
    step = 0;
    fail_at = 2; // first allocation fails, next compatible heap works
    CHECK(image.create_texture(nullptr, nullptr, 32, 16, 6) && levels == 6 && step == 5);
    image.destroy(nullptr);
    CHECK(live.empty());
    types = 1;
    Targets targets;
    int failures = 0;
    for (bool stencil : {false, true}) for (bool motion : {false, true}) {
        Targets::Config c{791, 445, 1365, 768, motion ? VK_SAMPLE_COUNT_1_BIT : VK_SAMPLE_COUNT_4_BIT,
                          stencil ? VK_FORMAT_D32_SFLOAT_S8_UINT : VK_FORMAT_D32_SFLOAT,
                          stencil ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R8_UNORM, motion, stencil, stencil};
        auto resize = [&]() { return targets.resize_targets(nullptr, nullptr, c); };
        step = fail_at = 0;
        CHECK(resize() == Resize::Ready);
        const int calls = step;
        const int before = waits;
        CHECK(resize() == Resize::Unchanged && waits == before && step == calls);
        CHECK(targets.color_.alpha_view && targets.ao_.w == 396 && targets.ao_.h == 223);
        CHECK(targets.bloom_a_.w == 197 && targets.diff_b_.h == 111);
        CHECK(bool(targets.color_ms_.image) == !motion && bool(targets.glow_ms_.image) == !motion);
        CHECK(bool(targets.depth_.attach_view) == stencil && bool(targets.depth_resolved_.attach_view) == stencil);
        CHECK(bool(targets.ao_hist_[1].image) == (motion && stencil));
        CHECK(bool(targets.alpha_history_.image) == (motion && stencil));
        CHECK(bool(targets.dlaa_alpha_.image) == motion);
        if (motion) {
            CHECK(targets.dlaa_out_.w == 1365);
            c.up_w = 1366;
            CHECK(resize() == Resize::Ready && targets.dlaa_out_.w == 1366);
        }
        const auto old = targets.color_.image;
        ++c.w;
        wait_failed = true;
        CHECK(resize() == Resize::Failed && targets.color_.image == old);
        wait_failed = false;
        for (int i = 1; i <= calls; ++i) {
            ++c.w;
            step = 0;
            fail_at = i;
            CHECK(resize() == Resize::Failed && live.empty() && !targets.color_.image);
            ++failures;
            fail_at = 0;
            CHECK(resize() == Resize::Ready && targets.color_.w == c.w);
        }
        targets.invalidate_targets();
        CHECK(resize() == Resize::Ready);
        targets.destroy_targets(nullptr);
        targets.destroy_targets(nullptr);
        CHECK(live.empty());
    }
    Targets::clear_output(nullptr, nullptr, {0, 0});
    CHECK(!clears);
    Targets::clear_output(nullptr, nullptr, {1280, 720});
    CHECK(clears == 2);
    std::printf("%d simulated failures recovered\n", failures);
    return 0;
}
