// What a game hands the 3D renderer for a picture (r3d_renderer.cpp): the
// 2D layers and their motion, the text, texture pack images and pictures,
// and their uploads to the graphics card

#include "r3d_renderer_internal.h"

namespace {

// The shadow map's casters include the world's polygons turned away from the
// camera (R3DScene::backs), as the traced shadows' do: left out, about half
// the scenery cast no shadow, and as the camera turned the hills' and
// cliffs' sides came and went, their shadows sweeping over the road in
// chunks (GitHub issue #131). Uploaded after the scene's vertices.
// NICO_SHADOWMAP_BACKS=0: as before
bool shadowmap_backs() {
    static const bool on = !(nico::env("NICO_SHADOWMAP_BACKS") && atoi(nico::env("NICO_SHADOWMAP_BACKS")) == 0);
    return on;
}

}  // namespace

void R3DRenderer::set_layers(const uint32_t* back, const uint32_t* front) {
    uint8_t* dst = static_cast<uint8_t*>(layer_staging_.mapped);
    memcpy(dst, back, BACK_W * SCREEN_H * 4);
    memcpy(dst + BACK_W * SCREEN_H * 4, front, SCREEN_W * SCREEN_H * 4);
    layers_dirty_ = true;
    // Average colour of each row of the back layer, for the horizon colour
    // (over the 200 columns past each side it always had, as before the
    // margin grew for ultrawide views)
    constexpr int AVG_FROM = BACK_MARGIN - 200, AVG_TO = BACK_MARGIN + SCREEN_W + 200;
    for (int y = 0; y < SCREEN_H; y++) {
        float sum[3] = {0, 0, 0}, n = 0;
        for (int x = AVG_FROM; x < AVG_TO; x += 2) {
            uint32_t p = back[y * BACK_W + x];
            float a = float(p >> 24);
            if (a < 128) continue;
            sum[0] += float((p >> 16) & 255) / a;   // premultiplied
            sum[1] += float((p >> 8) & 255) / a;
            sum[2] += float(p & 255) / a;
            n++;
        }
        for (int i = 0; i < 3; i++) back_rows_[y * 4 + i] = sum[i];
        back_rows_[y * 4 + 3] = n;
    }
    {   // how bright the backdrop is on the whole (a snowfield's pale sky is all bright)
        double l = 0, n = 0;
        for (int y = 0; y < SCREEN_H; y++) {
            l += 0.2126 * back_rows_[y * 4] + 0.7152 * back_rows_[y * 4 + 1] + 0.0722 * back_rows_[y * 4 + 2];
            n += back_rows_[y * 4 + 3];
        }
        back_luma_ = n > 0 ? float(l / n) : 0.0f;
    }
    // Nothing but black (or nothing at all) behind the 3D image in the 4:3
    // area: where the night sky may show (The Lost World's night at the trailer)
    bool black = true;
    for (int y = 0; y < SCREEN_H && black; y++)
        for (int x = BACK_MARGIN; x < BACK_MARGIN + SCREEN_W; x++)
            if (back[y * BACK_W + x] & 0xFFFFFF) {
                black = false;
                break;
            }
    back_black_ = black;
}

void R3DRenderer::set_text_cells(const uint32_t* cells) {
    memcpy(static_cast<uint8_t*>(layer_staging_.mapped) + (BACK_W + SCREEN_W) * SCREEN_H * 4, cells,
           TEXT_CELLS_BYTES);
}

void R3DRenderer::set_sky_coords(const uint32_t* coords) {
    memcpy(static_cast<uint8_t*>(layer_staging_.mapped) + (BACK_W + SCREEN_W) * SCREEN_H * 4 + TEXT_CELLS_BYTES, coords,
           SKY_COORDS_BYTES);
    // Whether some pixel shows a drawn sky (compose.frag, sky_layer: one
    // that is taken, with blue's top bit): only then are its clouds drawn
    const size_t pixels = size_t(SKY_COORDS_W) * SCREEN_H;
    size_t i = 0;
    while (i < pixels && (coords[i] & 0x80000080u) != 0x80000080u) i++;
    sky_drawn_ = i < pixels;
}

// (the motion is solved here, once the frame's layers, scene and shift are
// all in)
void R3DRenderer::set_back_shift(float frames, bool camera) {
    back_shift_ = frames;
    back_shift_camera_ = camera;
    solve_sky_motion();
}

// The motion of the back layers for the frame fed last (SkyMotion), with the
// world camera's turn from the previous 3D frame when the one drawn is of
// the same frame and the game's scale is known; its texels go to the sky
// coordinates' last two rows (update_sky_motion)
void R3DRenderer::solve_sky_motion() {
    if (!sky_motion_.pending()) return;
    const R3DViewport* w = nullptr;
    if (scene_)
        for (const R3DViewport& v : scene_->viewports)
            if (v.world) w = &v;
    refresh_pose(w);
    const bool camera = back_shift_camera_ && back_turn_ > 0 && !pose_cut_ && pose_now_.valid && pose_prev_.valid;
    float turn[2] = {0, 0};
    if (camera) {   // yaw and pitch of the camera's forward axis (the world's -z in view space)
        auto yaw = [](const float* a) { return std::atan2(-a[2], -a[8]); };
        auto pitch = [](const float* a) { return std::asin(std::clamp(-a[5], -1.0f, 1.0f)); };
        const float dyaw = std::remainder(yaw(pose_now_.axes) - yaw(pose_prev_.axes), 6.2831853f);
        turn[0] = back_turn_ * dyaw;
        turn[1] = -back_turn_ * (pitch(pose_now_.axes) - pitch(pose_prev_.axes));
    }
    sky_motion_.solve(camera, turn[0], turn[1]);
    sky_motion_serial_++;
    layers_dirty_ = true;
}

// x on the sky coordinates' row SCREEN_H + 1, y on the next (compose.frag)
void R3DRenderer::update_sky_motion() {
    solve_sky_motion();
    if (!layers_dirty_) return;
    uint8_t* rows = static_cast<uint8_t*>(layer_staging_.mapped) + (BACK_W + SCREEN_W) * SCREEN_H * 4 + TEXT_CELLS_BYTES;
    for (int axis = 0; axis < 2; axis++)
        memcpy(rows + size_t(SCREEN_H + 1 + axis) * SKY_COORDS_W * 4, sky_motion_.texels() + axis * SkyMotion::ROWS,
               size_t(SkyMotion::ROWS) * 4);
}

void R3DRenderer::set_text_atlas(int w, int h, const std::vector<uint8_t>& rgba) {
    if (rgba.empty()) return;
    upload_slot(compose_set_, 5, overlay_sampler_, 0, w, h, rgba);
}

void R3DRenderer::set_sight_picture(int player, int w, int h, const std::vector<uint8_t>& rgba) {
    player &= 1;
    sight_picture_[player] = !rgba.empty() && w > 0 && h > 0;
    if (sight_picture_[player]) upload_slot(compose_set_, 8, overlay_sampler_, uint32_t(player), w, h, rgba, true, &sight_images_);
}

void R3DRenderer::upload_texture_rows(const std::vector<uint16_t>& rows, int y0, int y1) {
    memcpy(static_cast<uint8_t*>(texture_staging_.mapped) + size_t(y0) * 2048 * 2, rows.data(), rows.size() * 2);
    if (tex_y0_ >= tex_y1_) {
        tex_y0_ = y0;
        tex_y1_ = y1;
    } else {
        tex_y0_ = std::min(tex_y0_, y0);
        tex_y1_ = std::max(tex_y1_, y1);
    }
}

// A picture into a slot of a descriptor set (a pack's texture, a picture
// placed on the screen, a drawn sky). Its image is made now; its copy, mip
// chain and the slot itself wait for the start of the next picture's commands
// (flush_uploads), when the picture before is over, rather than the GPU
// stopping for each one. A batch that grows past UPLOAD_BATCH (a whole pack at
// once) goes out right away in one submit instead, rather than holding that
// much staging memory.
constexpr size_t UPLOAD_BATCH = 64 << 20;

void R3DRenderer::upload_slot(VkDescriptorSet set, uint32_t binding, VkSampler sampler, uint32_t slot, int w, int h,
                              const std::vector<uint8_t>& rgba, bool replace, std::unordered_map<uint32_t, Image>* held) {
    uint32_t mips = 1;
    while ((std::max(w, h) >> mips) > 0) mips++;
    Image img;
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = VK_FORMAT_R8G8B8A8_UNORM;
    ii.extent = {uint32_t(w), uint32_t(h), 1};
    ii.mipLevels = mips;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateImage(dev_, &ii, nullptr, &img.image) != VK_SUCCESS) return;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev_, img.image, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = vk_->find_memory(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(dev_, &ai, nullptr, &img.memory) != VK_SUCCESS) {
        vkDestroyImage(dev_, img.image, nullptr);
        return;
    }
    vkBindImageMemory(dev_, img.image, img.memory, 0);
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = img.image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = ii.format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, 0, 1};
    vkCreateImageView(dev_, &vi, nullptr, &img.view);
    img.w = uint32_t(w);
    img.h = uint32_t(h);

    Upload u{.img = img, .staging = {}, .mips = mips, .set = set, .binding = binding, .slot = slot, .sampler = sampler,
             .replace = replace, .held = held};
    if (!create_buffer(u.staging, rgba.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
        destroy_image(u.img);
        return;
    }
    memcpy(u.staging.mapped, rgba.data(), rgba.size());
    uploads_.push_back(u);
    upload_bytes_ += rgba.size();
    if (upload_bytes_ >= UPLOAD_BATCH) {
        vk_->run_once([&](VkCommandBuffer cmd) { record_pending_uploads(cmd); });   // (it waits for the queue)
        bind_pending_uploads(true);
    }
}

// The copies of the waiting pictures and their mip chains (each level a
// filtered blit of the previous one), ready to be sampled
void R3DRenderer::record_pending_uploads(VkCommandBuffer cmd) {
    for (Upload& u : uploads_) {
        Image& img = u.img;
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
}

// Their slots, once the commands that copy them are recorded or done. What
// they replace (and their staging) may still be in use by the picture in
// flight unless the GPU is idle: freed at the next picture
void R3DRenderer::bind_pending_uploads(bool idle) {
    for (Upload& u : uploads_) {
        VkDescriptorImageInfo info{u.sampler, u.img.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet wr{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        wr.dstSet = u.set;
        wr.dstBinding = u.binding;
        wr.dstArrayElement = u.slot;
        wr.descriptorCount = 1;
        wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        wr.pImageInfo = &info;
        vkUpdateDescriptorSets(dev_, 1, &wr, 0, nullptr);
        if (u.replace) {
            std::unordered_map<uint32_t, Image>& held = u.held ? *u.held : overlay_images_;
            auto old = held.find(u.slot);
            if (old != held.end()) spent_images_.push_back(old->second);
            held[u.slot] = u.img;
        } else {
            replacements_.push_back(u.img);
        }
        spent_staging_.push_back(u.staging);
    }
    uploads_.clear();
    upload_bytes_ = 0;
    if (idle) free_spent();
}

void R3DRenderer::free_spent() {
    for (Image& img : spent_images_) destroy_image(img);
    for (Buffer& b : spent_staging_) destroy_buffer(b);
    spent_images_.clear();
    spent_staging_.clear();
}

// At the start of a picture's commands the one before is over (one picture
// in flight): what it left spent is freed, and the waiting pictures go out
void R3DRenderer::flush_uploads(VkCommandBuffer cmd) {
    free_spent();
    if (uploads_.empty()) return;
    record_pending_uploads(cmd);
    bind_pending_uploads(false);
}

void R3DRenderer::add_replacements(const std::vector<RgbaImage>& images) {
    for (const RgbaImage& src : images)
        upload_slot(r3d_set_, 1, replace_sampler_, src.slot, src.w, src.h, src.rgba);
}

void R3DRenderer::add_overlays(const std::vector<RgbaImage>& images) {
    for (const RgbaImage& src : images)
        upload_slot(compose_set_, 3, overlay_sampler_, src.slot, src.w, src.h, src.rgba, true);
}

void R3DRenderer::add_sky_pictures(const std::vector<RgbaImage>& images) {
    for (const RgbaImage& src : images)
        upload_slot(compose_set_, 3, overlay_sampler_, src.slot, src.w, src.h, src.rgba, true);
}

// The background layers continue beside the 4:3 area only while the 3D
// scene is widened too; a small 3D window (camera effects) keeps black sides
bool R3DRenderer::back_layer_extended() const {
    if (!scene_ || scene_->viewports.empty()) return true;
    int scene_priority = scene_->viewports.front().priority;
    for (const R3DViewport& v : scene_->viewports)
        if (v.priority == scene_priority && v.x <= 0.5f && v.w >= SCREEN_W - 0.5f) return true;
    return false;
}

// Texture RAM rows, 2D layers and the scene's vertices changed since the last frame
void R3DRenderer::record_uploads(const Frame& f) {
    VkCommandBuffer cmd = f.cmd;
    const size_t vcount = f.vcount;
    // Uploads
    if (tex_y0_ < tex_y1_) {
        transition(cmd, texture_ram_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy c{};
        c.bufferOffset = VkDeviceSize(tex_y0_) * 2048 * 2;
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageOffset = {0, tex_y0_, 0};
        c.imageExtent = {2048, uint32_t(tex_y1_ - tex_y0_), 1};
        vkCmdCopyBufferToImage(cmd, texture_staging_.buffer, texture_ram_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        transition(cmd, texture_ram_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        tex_y0_ = tex_y1_ = 0;
    }
    update_sky_motion();
    if (layers_dirty_) {
        Image* imgs[2] = {&back_, &front_};
        for (int i = 0; i < 2; i++) {
            transition(cmd, *imgs[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkBufferImageCopy c{};
            c.bufferOffset = VkDeviceSize(i) * BACK_W * SCREEN_H * 4;
            c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            c.imageExtent = {imgs[i]->w, SCREEN_H, 1};
            vkCmdCopyBufferToImage(cmd, layer_staging_.buffer, imgs[i]->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
            transition(cmd, *imgs[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        transition(cmd, text_cells_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy c{};
        c.bufferOffset = VkDeviceSize(BACK_W + SCREEN_W) * SCREEN_H * 4;
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = {text_cells_.w, text_cells_.h, 1};
        vkCmdCopyBufferToImage(cmd, layer_staging_.buffer, text_cells_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        transition(cmd, text_cells_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        transition(cmd, sky_coords_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        c.bufferOffset += TEXT_CELLS_BYTES;
        c.imageExtent = {sky_coords_.w, sky_coords_.h, 1};
        vkCmdCopyBufferToImage(cmd, layer_staging_.buffer, sky_coords_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        transition(cmd, sky_coords_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        layers_dirty_ = false;
    }
    const size_t nbacks = vcount && shadowmap_backs() ? scene_->backs.size() : 0;
    size_t total = vcount + nbacks + rain_vertices_.size();
    if (total * sizeof(R3DVertex) > vertices_.size) {
        vkDeviceWaitIdle(dev_);
        vertex_upload_.invalidate();
        destroy_buffer(vertices_);
        create_buffer(vertices_, total * sizeof(R3DVertex) * 2, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertices_in_gpu());
    }
    static const bool reuse = [] {
        const char* value = nico::env("NICO_R3D_REUSE_UPLOADS");
        return value && std::strcmp(value, "1") == 0;
    }();
    const float keep = 1.0f - rain_.amount();
    const bool patch = vcount && keep < 1.0f && !rain_.game_streaks().empty();
    R3DVertex* mapped = static_cast<R3DVertex*>(vertices_.mapped);
    const auto start = f.profile ? nico::profile::now() : 0;
    const bool reused = vertex_upload_.write(mapped, scene_, scene_serial_, nbacks, reuse && !patch);
    backs_uploaded_ = nbacks;
    if (f.profile) {
        f.profile->vertex_copy_ns = nico::profile::now() - start;
        f.profile->vertices = reused ? 0 : vcount * sizeof(R3DVertex);
        f.profile->backs = reused ? 0 : nbacks * sizeof(R3DVertex);
        f.profile->reused_bytes = reused ? (vcount + nbacks) * sizeof(R3DVertex) : 0;
        f.profile->rain = rain_vertices_.size() * sizeof(R3DVertex);
    }
    // Our rain (fx_rain) changes with interpolation even on a reuse hit.
    if (!rain_vertices_.empty())
        memcpy(mapped + vcount + nbacks, rain_vertices_.data(), rain_vertices_.size() * sizeof(R3DVertex));
    // The game's own rain (Material::Rain) fades out as ours comes in. Its
    // colours come from the scene (the buffer is write-combined memory, slow
    // to read back)
    if (patch)
        for (uint32_t first : rain_.game_streaks())
            for (uint32_t k = first; k < first + 3 && k < vcount; k++) {
                uint32_t color = scene_->vertices[k].color;
                uint32_t alpha = uint32_t(float(color >> 24) * keep);
                mapped[k].color = (color & 0xFFFFFFu) | (alpha << 24);
            }
}
