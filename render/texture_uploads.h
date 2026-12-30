// Upload RGBA textures on the next draw. Whoever draws has waited for every
// frame before it when there is something to upload (pending(): a set in use
// may be written, an image in use replaced).
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "mapped_buffer.h"
#include "real3d_targets.h"

namespace nico {

class TextureUploads {
public:
    using Slots = std::unordered_map<uint32_t, RenderImage>;

    // A slot map belongs to the renderer and must outlive its pending
    // uploads. Without one, keep the image until shutdown (texture packs).
    template<class Presenter>
    bool enqueue(Presenter& vk, VkDescriptorSet set, uint32_t binding, VkSampler sampler, uint32_t slot,
                 int w, int h, const std::vector<uint8_t>& rgba, Slots* slots = nullptr) {
        if (w <= 0 || h <= 0 || std::size_t(w) > SIZE_MAX / 4 / std::size_t(h) ||
            rgba.size() != std::size_t(w) * h * 4) return false;

        const auto dev = vk.device();
        const auto gpu = vk.gpu();
        uint32_t mips = 1;
        for (int size = std::max(w, h); size > 1; size >>= 1) ++mips;
        Upload u{{}, {}, mips, set, binding, slot, sampler, slots};
        if (!u.img.create_texture(dev, gpu, uint32_t(w), uint32_t(h), mips)) return false;
        if (!u.staging.create(dev, gpu, rgba.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
            u.img.destroy(dev);
            return false;
        }
        std::memcpy(u.staging.mapped, rgba.data(), rgba.size());
        pending_.push_back(u);

        // A large pack need not keep all of its staging buffers until
        // the next picture. run_once waits for this queue to finish.
        if (rgba.size() >= batch_bytes - bytes_) {
            vk.run_once([&](VkCommandBuffer cmd) { record(cmd); });
            bind(dev);
            retire(dev);
        } else {
            bytes_ += rgba.size();
        }
        return true;
    }

    bool pending() const { return !pending_.empty(); }

    // Once per draw, before using the sets. What an earlier draw copied from
    // or took the place of goes once that draw is done: at the next one, or
    // with several frames in flight as many draws later.
    void flush(VkDevice dev, VkCommandBuffer cmd, int in_flight = 1) {
        if (!pending_.empty() || ++draws_ >= in_flight) retire(dev);
        if (pending_.empty()) return;
        record(cmd);
        bind(dev);
    }

    // With the device idle. Bound slot images are owned by their maps.
    void destroy(VkDevice dev) {
        for (auto& u : pending_) {
            u.img.destroy(dev);
            u.staging.destroy(dev);
        }
        pending_.clear();
        bytes_ = 0;
        retire(dev);
        for (auto& img : retained_) img.destroy(dev);
        retained_.clear();
    }

private:
    struct Upload {
        RenderImage img;
        MappedBuffer staging;
        uint32_t mips;
        VkDescriptorSet set;
        uint32_t binding, slot;
        VkSampler sampler;
        Slots* slots;
    };
    static constexpr std::size_t batch_bytes = 64u << 20;
    std::size_t bytes_ = 0;
    int draws_ = 0;   // since the last upload
    std::vector<Upload> pending_;
    std::vector<RenderImage> retained_, spent_;
    std::vector<MappedBuffer> staging_;

    void record(VkCommandBuffer cmd) {
        for (auto& u : pending_) copy(cmd, u);
    }

    static void copy(VkCommandBuffer cmd, Upload& u) {
        RenderImage& img = u.img;
        auto barrier = [&](uint32_t level, VkImageLayout from, VkImageLayout to) {
            VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
            b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
            b.oldLayout = from;
            b.newLayout = to;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = img.image;
            b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, 1};
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0,
                                 nullptr, 0, nullptr, 1, &b);
        };
        barrier(0, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy c{};
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = {img.w, img.h, 1};
        vkCmdCopyBufferToImage(cmd, u.staging.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        for (uint32_t l = 1; l < u.mips; l++) {
            barrier(l - 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            barrier(l, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, l - 1, 0, 1};
            blit.srcOffsets[1] = {int32_t(std::max(1u, img.w >> (l - 1))), int32_t(std::max(1u, img.h >> (l - 1))), 1};
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, l, 0, 1};
            blit.dstOffsets[1] = {int32_t(std::max(1u, img.w >> l)), int32_t(std::max(1u, img.h >> l)), 1};
            vkCmdBlitImage(cmd, img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, img.image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
            barrier(l - 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        barrier(u.mips - 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        img.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }

    void bind(VkDevice dev) {
        for (auto& u : pending_) {
            VkDescriptorImageInfo info{u.sampler, u.img.view, u.img.layout};
            VkWriteDescriptorSet wr{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            wr.dstSet = u.set;
            wr.dstBinding = u.binding;
            wr.dstArrayElement = u.slot;
            wr.descriptorCount = 1;
            wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            wr.pImageInfo = &info;
            vkUpdateDescriptorSets(dev, 1, &wr, 0, nullptr);
            if (u.slots) {
                // Two writes to one slot may be in the same command buffer.
                // Even the first image must survive until its copy completes.
                auto& old = (*u.slots)[u.slot];
                if (old.image) spent_.push_back(old);
                old = u.img;
            } else {
                retained_.push_back(u.img);
            }
            staging_.push_back(u.staging);
        }
        pending_.clear();
        bytes_ = 0;
        draws_ = 0;
    }

    void retire(VkDevice dev) {
        for (auto& img : spent_) img.destroy(dev);
        for (auto& b : staging_) b.destroy(dev);
        spent_.clear();
        staging_.clear();
    }
};

} // namespace nico
