// Single-owner Vulkan handles. Like MappedBuffer, release explicitly after
// the last user finishes (including deferred texture uploads).
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include "volk.h"

namespace nico {

struct RenderImage {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkImageView alpha_view = VK_NULL_HANDLE;  // sample alpha as grey
    VkImageView attach_view = VK_NULL_HANDLE; // draw to depth and stencil together
    VkImageAspectFlags barrier_aspect = 0;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    uint32_t w = 0, h = 0;

    void destroy(VkDevice dev) {
        if (attach_view) vkDestroyImageView(dev, attach_view, nullptr);
        if (alpha_view) vkDestroyImageView(dev, alpha_view, nullptr);
        if (view) vkDestroyImageView(dev, view, nullptr);
        if (image) vkDestroyImage(dev, image, nullptr);
        if (memory) vkFreeMemory(dev, memory, nullptr);
        *this = {};
    }

    enum class ExtraView { None, Alpha, DepthStencil };

    bool create(VkDevice dev, VkPhysicalDevice gpu, uint32_t width, uint32_t height, VkFormat format,
                VkImageUsageFlags usage, VkImageAspectFlags aspect, VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT,
                uint32_t levels = 1, ExtraView extra = ExtraView::None) {
        if (image || !width || !height || !levels) return false;
        RenderImage next;
        auto failed = [&](const char* step, VkResult result) {
            std::fprintf(stderr, "[vulkan] %s failed for %ux%u image (format %d, samples %d, usage 0x%x): %d\n",
                         step, width, height, int(format), int(samples), unsigned(usage), int(result));
            next.destroy(dev);
            return false;
        };
        // Vulkan output handles can be undefined on failure. Track only
        // objects that were successfully created, in their destruction order.
        VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ii.imageType = VK_IMAGE_TYPE_2D;
        ii.format = format;
        ii.extent = {width, height, 1};
        ii.mipLevels = levels;
        ii.arrayLayers = 1;
        ii.samples = samples;
        ii.tiling = VK_IMAGE_TILING_OPTIMAL;
        ii.usage = usage;
        VkImage handle;
        VkResult result = vkCreateImage(dev, &ii, nullptr, &handle);
        if (result != VK_SUCCESS) return failed("vkCreateImage", result);
        next.image = handle;
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(dev, handle, &req);
        VkPhysicalDeviceMemoryProperties props;
        vkGetPhysicalDeviceMemoryProperties(gpu, &props);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        result = VK_ERROR_FEATURE_NOT_PRESENT;
        for (uint32_t i = 0; i < props.memoryTypeCount; ++i) {
            const auto flags = props.memoryTypes[i].propertyFlags;
            if (!(req.memoryTypeBits & (1u << i)) || !(flags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) continue;
            if (flags & (VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT | VK_MEMORY_PROPERTY_PROTECTED_BIT |
                         VK_MEMORY_PROPERTY_DEVICE_COHERENT_BIT_AMD)) continue;
            ai.memoryTypeIndex = i;
            VkDeviceMemory allocation;
            result = vkAllocateMemory(dev, &ai, nullptr, &allocation);
            if (result == VK_SUCCESS) {
                next.memory = allocation;
                break;
            }
            if (result != VK_ERROR_OUT_OF_DEVICE_MEMORY) break;
        }
        if (!next.memory) return failed("device memory allocation", result);
        result = vkBindImageMemory(dev, handle, next.memory, 0);
        if (result != VK_SUCCESS) return failed("vkBindImageMemory", result);
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = handle;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = format;
        vi.subresourceRange = {aspect, 0, levels, 0, 1};
        VkImageView v;
        result = vkCreateImageView(dev, &vi, nullptr, &v);
        if (result != VK_SUCCESS) return failed("vkCreateImageView", result);
        next.view = v;
        if (extra == ExtraView::Alpha) {
            vi.components = {VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_ONE};
            result = vkCreateImageView(dev, &vi, nullptr, &v);
            if (result != VK_SUCCESS) return failed("alpha view", result);
            next.alpha_view = v;
        } else if (extra == ExtraView::DepthStencil) {
            vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
            result = vkCreateImageView(dev, &vi, nullptr, &v);
            if (result != VK_SUCCESS) return failed("depth/stencil view", result);
            next.attach_view = v;
            next.barrier_aspect = vi.subresourceRange.aspectMask;
        }
        next.w = width;
        next.h = height;
        *this = next;
        return true;
    }

    bool create_texture(VkDevice dev, VkPhysicalDevice gpu, uint32_t width, uint32_t height, uint32_t levels) {
        return create(dev, gpu, width, height, VK_FORMAT_R8G8B8A8_UNORM,
                      VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                      VK_IMAGE_ASPECT_COLOR_BIT, VK_SAMPLE_COUNT_1_BIT, levels);
    }
};

// Size-dependent Real3D images. The renderers keep their own descriptor
// layouts and update them only after the whole set is ready.
struct RenderTargets {
    RenderImage color_, color_ms_, depth_, depth_resolved_;
    RenderImage motion_, dlaa_out_, dlaa_alpha_, alpha_out_, alpha_history_;
    RenderImage ao_, ao_hist_[2], ao_meta_[2];
    RenderImage glow_, glow_ms_, bloom_a_, bloom_b_, bloom_c_;
    RenderImage diff_a_, diff_b_, rays_a_, rays_b_;

    struct Config {
        uint32_t w, h, up_w, up_h;
        VkSampleCountFlagBits samples;
        VkFormat depth;
        VkFormat occlusion;
        bool motion;
        bool alpha_history = false;
        bool ao_history = false;
        bool operator==(const Config&) const = default;
    };

    void destroy_targets(VkDevice dev) {
        for (auto* img : {&color_, &color_ms_, &depth_, &depth_resolved_, &motion_, &dlaa_out_, &dlaa_alpha_,
                          &alpha_out_, &alpha_history_, &ao_, &ao_hist_[0], &ao_hist_[1], &ao_meta_[0], &ao_meta_[1],
                          &glow_, &glow_ms_, &bloom_a_, &bloom_b_, &bloom_c_, &diff_a_, &diff_b_, &rays_a_, &rays_b_})
            img->destroy(dev);
        invalidate_targets();
    }

    void invalidate_targets() { current_ = {}; }
    enum class Resize { Unchanged, Ready, Failed };

    Resize resize_targets(VkDevice dev, VkPhysicalDevice gpu, const Config& config) {
        if (color_.image && current_ == config) return Resize::Unchanged;
        if (vkDeviceWaitIdle(dev) != VK_SUCCESS) return Resize::Failed;
        // Don't require room for two full sets of multisampled images.
        destroy_targets(dev);
        if (!allocate_targets(dev, gpu, config)) {
            destroy_targets(dev);
            return Resize::Failed;
        }
        current_ = config;
        return Resize::Ready;
    }

    // On failure the swapchain image still needs defined contents. Do not
    // sample a partial target set or advance the temporal histories.
    static void clear_output(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent) {
        if (!extent.width || !extent.height) return;
        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = target;
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color.clearValue.color.float32[3] = 1.0f;
        VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
        info.renderArea.extent = extent;
        info.layerCount = 1;
        info.colorAttachmentCount = 1;
        info.pColorAttachments = &color;
        vkCmdBeginRendering(cmd, &info);
        vkCmdEndRendering(cmd);
    }

private:
    Config current_{};

    bool allocate_targets(VkDevice dev, VkPhysicalDevice gpu, const Config& c) {
        using Extra = RenderImage::ExtraView;
        constexpr auto single = VK_SAMPLE_COUNT_1_BIT;
        constexpr auto color = VK_IMAGE_ASPECT_COLOR_BIT;
        constexpr auto depth = VK_IMAGE_ASPECT_DEPTH_BIT;
        constexpr auto rgba = VK_FORMAT_R8G8B8A8_UNORM;
        constexpr auto hdr = VK_FORMAT_R16G16B16A16_SFLOAT;
        constexpr auto rg = VK_FORMAT_R16G16_SFLOAT;
        constexpr auto attachment = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        constexpr VkImageUsageFlags target = attachment | VK_IMAGE_USAGE_SAMPLED_BIT;
        constexpr VkImageUsageFlags z = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        const auto w = c.w, h = c.h;
        const auto half_w = w / 2 + w % 2, half_h = h / 2 + h % 2;
        const auto view = c.depth == VK_FORMAT_D32_SFLOAT_S8_UINT ? Extra::DepthStencil : Extra::None;
        if (!color_.create(dev, gpu, w, h, hdr, target, color, single, 1, Extra::Alpha)) return false;
        if (c.samples != single && !color_ms_.create(dev, gpu, w, h, hdr, attachment, color, c.samples)) return false;
        if (!depth_.create(dev, gpu, w, h, c.depth, z | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, depth, c.samples, 1, view) ||
            !depth_resolved_.create(dev, gpu, w, h, c.depth, z | VK_IMAGE_USAGE_TRANSFER_DST_BIT, depth, single, 1, view) ||
            !ao_.create(dev, gpu, half_w, half_h, c.occlusion, target, color)) return false;

        if (c.motion) {
            // NGX can clear either output itself.
            constexpr VkImageUsageFlags output = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                                 VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            if (!motion_.create(dev, gpu, w, h, rg, target, color) ||
                !dlaa_out_.create(dev, gpu, c.up_w, c.up_h, hdr, output, color) ||
                !dlaa_alpha_.create(dev, gpu, c.up_w, c.up_h, rgba, output, color)) return false;
            if (c.alpha_history) {
                if (!alpha_out_.create(dev, gpu, c.up_w, c.up_h, VK_FORMAT_R8_UNORM,
                                       target | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, color) ||
                    !alpha_history_.create(dev, gpu, c.up_w, c.up_h, VK_FORMAT_R8_UNORM,
                                           VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, color)) return false;
            }
            if (c.ao_history) {
                for (int k = 0; k < 2; ++k) {
                    if (!ao_hist_[k].create(dev, gpu, half_w, half_h, hdr, target, color) ||
                        !ao_meta_[k].create(dev, gpu, half_w, half_h, rg, target, color)) return false;
                }
            }
        }
        if (!glow_.create(dev, gpu, w, h, rgba, target, color)) return false;
        if (c.samples != single && !glow_ms_.create(dev, gpu, w, h, rgba, attachment, color, c.samples)) return false;
        for (auto* img : {&bloom_a_, &bloom_b_, &bloom_c_, &diff_a_, &diff_b_, &rays_a_, &rays_b_})
            if (!img->create(dev, gpu, std::max(1u, w / 4), std::max(1u, h / 4), rgba, target, color)) return false;
        return true;
    }
};

} // namespace nico
