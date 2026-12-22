// Emulate the Vulkan copy and check the complete image after each draw.
#include "texture_rows.h"
#include <cstdlib>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while (false)

namespace {
using Rows = nico::TextureRows;
constexpr int side = Rows::side;
std::vector<uint16_t> staging(side * side), image(side * side);
uint32_t calls, regions, rows;
}

PFN_vkCmdCopyBufferToImage vkCmdCopyBufferToImage = [](VkCommandBuffer, VkBuffer, VkImage, VkImageLayout layout,
                                                       uint32_t count, const VkBufferImageCopy* copies) {
    CHECK(layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && count);
    ++calls;
    regions = count;
    int end = -1;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& c = copies[i];
        int y = c.imageOffset.y;
        CHECK(y > end && c.imageExtent.height > 0 && c.imageExtent.height <= uint32_t(side - y));
        CHECK(!c.imageOffset.x && !c.imageOffset.z && c.imageExtent.width == side && c.imageExtent.depth == 1);
        CHECK(c.imageSubresource.aspectMask == VK_IMAGE_ASPECT_COLOR_BIT && c.imageSubresource.layerCount == 1);
        CHECK(!c.imageSubresource.mipLevel && !c.imageSubresource.baseArrayLayer);
        CHECK(!c.bufferRowLength && !c.bufferImageHeight && c.bufferOffset == y * Rows::row_bytes);
        end = y + int(c.imageExtent.height);
        rows += c.imageExtent.height;
        std::copy(staging.begin() + y * side, staging.begin() + end * side, image.begin() + y * side);
    }
};

int main() {
    nico::MappedBuffer buffer;
    buffer.mapped = staging.data();
    buffer.size = staging.size() * sizeof(uint16_t);
    Rows pending;
    std::vector<uint16_t> a(side * side, 1);
    auto draw = [&](const auto& expected, uint32_t n, uint32_t height) {
        calls = regions = rows = 0;
        CHECK(pending.pending() == (n != 0));
        pending.record({}, {}, {});
        CHECK(!pending.pending() && calls == (n ? 1u : 0u));
        CHECK(regions == n && rows == height && image == expected);
    };
    pending.snapshot(buffer, a, nullptr);
    draw(a, 1, side);
    auto same = a;
    pending.snapshot(buffer, same, &a);
    draw(a, 0, 0);

    // The intermediate frame was never submitted. Two staged snapshots
    // before the next draw overlap, including a write that is undone.
    auto skipped = a;
    skipped[0] = 2;
    auto b = skipped;
    b.back() = 3;
    pending.snapshot(buffer, b, &a);
    auto c = b;
    c[0] = 1;
    c[side * 8] = 4;
    pending.snapshot(buffer, c, &b);
    draw(c, 2, 24);
    auto d = c;
    for (int y = 0; y < side; y += 16) d[y * side] = 9;
    pending.snapshot(buffer, d, &c);
    draw(d, 128, side / 2);

    std::vector<uint16_t> one(side, 7), two(side * 2, 8);
    CHECK(!pending.stage(buffer, one, -1, 0));
    CHECK(!pending.stage(buffer, one, 3, 3));
    CHECK(!pending.stage(buffer, two, 4, 5));
    CHECK(!pending.stage(buffer, one, side, side + 1));
    pending.snapshot(buffer, one, &d);
    draw(d, 0, 0);
    CHECK(pending.stage(buffer, two, 13, 15));
    CHECK(pending.stage(buffer, one, 14, 15));
    CHECK(pending.stage(buffer, one, 2, 3));
    std::copy(two.begin(), two.end(), d.begin() + 13 * side);
    for (int y : {2, 14}) std::copy(one.begin(), one.end(), d.begin() + y * side);
    draw(d, 2, 3);
    pending.snapshot(buffer, a, &one);
    draw(a, 1, side);
    pending.stage(buffer, one, 1, 2);
    pending = {};
    draw(a, 0, 0);
}
