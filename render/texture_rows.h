// Model 3 texture RAM. The staging buffer keeps a row at its image offset.
// Several updates can arrive before the draw that consumes them.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>
#include "mapped_buffer.h"

namespace nico {

class TextureRows {
public:
    static constexpr int side = 2048;
    static constexpr size_t row_bytes = side * sizeof(uint16_t);

    // Standalone games already know which rows the board wrote.
    bool stage(MappedBuffer& buffer, const std::vector<uint16_t>& rows, int first, int end) {
        if (first < 0 || first >= end || end > side || rows.size() != size_t(end - first) * side ||
            !buffer.mapped || buffer.size < size_t(end) * row_bytes) return false;
        write(buffer, rows.data(), first, end);
        return true;
    }

    // Modules supply complete, immutable snapshots. Compare in CPU memory,
    // never by reading the write-combined Vulkan staging allocation.
    void snapshot(MappedBuffer& buffer, const std::vector<uint16_t>& now, const std::vector<uint16_t>* previous) {
        if (now.size() != side * side || !buffer.mapped || buffer.size < side * row_bytes) return;
        if (!previous || previous->size() != now.size()) {
            write(buffer, now.data(), 0, side);
            return;
        }
        // Eight rows per comparison (one Real3D tile high).
        constexpr int step = 8;
        for (int y = 0; y < side; y += step) {
            const auto* row = now.data() + y * side;
            if (std::memcmp(row, previous->data() + y * side, step * row_bytes))
                write(buffer, row, y, y + step);
        }
    }

    bool pending() const { return first_ < end_; }

    // The caller transitions the image once on each side of this copy.
    void record(VkCommandBuffer cmd, VkBuffer buffer, VkImage image) {
        if (!pending()) return;
        regions_.clear();
        for (int y = first_; y < end_;) {
            if (!dirty_[y]) { ++y; continue; }
            const int start = y;
            while (y < end_ && dirty_[y]) dirty_[y++] = false;
            VkBufferImageCopy c{};
            c.bufferOffset = VkDeviceSize(start) * row_bytes;
            c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            c.imageOffset = {0, start, 0};
            c.imageExtent = {side, uint32_t(y - start), 1};
            regions_.push_back(c);
        }
        vkCmdCopyBufferToImage(cmd, buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               uint32_t(regions_.size()), regions_.data());
        first_ = side;
        end_ = 0;
    }

private:
    void write(MappedBuffer& buffer, const uint16_t* src, int first, int end) {
        std::memcpy(static_cast<uint8_t*>(buffer.mapped) + first * row_bytes, src, (end - first) * row_bytes);
        std::fill(dirty_.begin() + first, dirty_.begin() + end, true);
        first_ = std::min(first_, first);
        end_ = std::max(end_, end);
    }

    int first_ = side, end_ = 0;
    std::array<bool, side> dirty_{};
    std::vector<VkBufferImageCopy> regions_;
};

} // namespace nico
