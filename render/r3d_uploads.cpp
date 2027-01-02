// What a game hands the 3D renderer for a picture (r3d_renderer.cpp): the
// 2D layers and their motion, the text, texture pack images and pictures,
// and their uploads to the graphics card

#include "r3d_renderer_internal.h"
#include "resident_draw.h"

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

// Where a part of the 2D layers goes for the next picture: only the parts
// written since the last one are copied from there
uint8_t* R3DRenderer::layer_part(LayerPart part) {
    static constexpr size_t LAYERS = size_t(BACK_W + SCREEN_W) * SCREEN_H * 4;
    uint8_t* to = static_cast<uint8_t*>(layer_staging_.open(dev_, vk_->gpu(), vk_->in_flight()).mapped);
    layers_dirty_ |= part;
    if (part == PART_LOW) return to + LAYERS + TEXT_CELLS_BYTES + SKY_COORDS_BYTES;
    return part == PART_LAYERS ? to : part == PART_TEXT ? to + LAYERS : to + LAYERS + TEXT_CELLS_BYTES;
}

void R3DRenderer::set_layers(const uint32_t* back, const uint32_t* front) {
    uint8_t* dst = layer_part(PART_LAYERS);
    memcpy(dst, back, BACK_W * SCREEN_H * 4);
    memcpy(dst + BACK_W * SCREEN_H * 4, front, SCREEN_W * SCREEN_H * 4);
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

void R3DRenderer::set_front_low(const uint32_t* low, bool once, float across) {
    front_low_shown_ = low != nullptr;
    front_low_once_ = once, front_low_across_ = across;
    if (low) memcpy(layer_part(PART_LOW), low, size_t(SCREEN_W) * SCREEN_H * 4);
}

void R3DRenderer::set_text_cells(const uint32_t* cells) {
    memcpy(layer_part(PART_TEXT), cells, TEXT_CELLS_BYTES);
}

void R3DRenderer::set_sky_coords(const uint32_t* coords) {
    memcpy(layer_part(PART_SKY), coords, SKY_COORDS_BYTES);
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
    layers_dirty_ |= PART_SKY_MOTION;
}

// x on the sky coordinates' row SCREEN_H + 1, y on the next (compose.frag)
void R3DRenderer::update_sky_motion() {
    solve_sky_motion();
    if (!(layers_dirty_ & (PART_SKY | PART_SKY_MOTION))) return;
    uint8_t* rows = layer_part(PART_SKY_MOTION);
    for (int axis = 0; axis < 2; axis++)
        memcpy(rows + size_t(SCREEN_H + 1 + axis) * SKY_COORDS_W * 4, sky_motion_.texels() + axis * SkyMotion::ROWS,
               size_t(SkyMotion::ROWS) * 4);
}

void R3DRenderer::set_text_atlas(int w, int h, const std::vector<uint8_t>& rgba) {
    if (rgba.empty()) return;
    uploads_.enqueue(*vk_, compose_set_, 5, overlay_sampler_, 0, w, h, rgba);
}

void R3DRenderer::set_sight_picture(int player, int w, int h, const std::vector<uint8_t>& rgba) {
    player &= 1;
    sight_picture_[player] = !rgba.empty() && w > 0 && h > 0;
    if (sight_picture_[player]) uploads_.enqueue(*vk_, compose_set_, 8, overlay_sampler_, uint32_t(player), w, h, rgba, &sight_images_);
}

void R3DRenderer::upload_texture_rows(const std::vector<uint16_t>& rows, int y0, int y1) {
    texture_rows_.stage(texture_staging_.open(dev_, vk_->gpu(), vk_->in_flight()), rows, y0, y1);
}

void R3DRenderer::upload_texture_snapshot(const std::vector<uint16_t>& now, const std::vector<uint16_t>* previous) {
    texture_rows_.snapshot(texture_staging_.open(dev_, vk_->gpu(), vk_->in_flight()), now, previous);
}

void R3DRenderer::add_replacements(const std::vector<RgbaImage>& images) {
    for (const RgbaImage& src : images)
        uploads_.enqueue(*vk_, r3d_set_, 1, replace_sampler_, src.slot, src.w, src.h, src.rgba);
}

void R3DRenderer::add_overlays(const std::vector<RgbaImage>& images) {
    for (const RgbaImage& src : images)
        uploads_.enqueue(*vk_, compose_set_, 3, overlay_sampler_, src.slot, src.w, src.h, src.rgba, &overlay_images_);
}

void R3DRenderer::add_sky_pictures(const std::vector<RgbaImage>& images) {
    for (const RgbaImage& src : images)
        uploads_.enqueue(*vk_, compose_set_, 3, overlay_sampler_, src.slot, src.w, src.h, src.rgba, &overlay_images_);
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
void R3DRenderer::record_uploads(Frame& f) {
    VkCommandBuffer cmd = f.cmd;
    const size_t vcount = f.vcount;
    // Uploads
    if (texture_rows_.pending()) {
        transition(cmd, texture_ram_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        texture_rows_.record(cmd, texture_staging_.now().buffer, texture_ram_.image);
        texture_staging_.taken = true;
        transition(cmd, texture_ram_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    update_sky_motion();
    if (layers_dirty_) {
        // (rows of the image, from `y`, `w` pixels of each)
        auto copy = [&](Image& img, VkDeviceSize offset, uint32_t w, uint32_t h, uint32_t y = 0) {
            transition(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkBufferImageCopy c{};
            c.bufferOffset = offset + VkDeviceSize(y) * img.w * 4;
            c.bufferRowLength = img.w;
            c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            c.imageOffset = {0, int32_t(y), 0};
            c.imageExtent = {w, h, 1};
            vkCmdCopyBufferToImage(cmd, layer_staging_.now().buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
            transition(cmd, img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        };
        constexpr VkDeviceSize FRONT = VkDeviceSize(BACK_W) * SCREEN_H * 4, TEXT = FRONT + VkDeviceSize(SCREEN_W) * SCREEN_H * 4;
        constexpr VkDeviceSize SKY = TEXT + TEXT_CELLS_BYTES;
        if (layers_dirty_ & PART_LAYERS) copy(back_, 0, back_.w, SCREEN_H), copy(front_, FRONT, front_.w, SCREEN_H);
        if (layers_dirty_ & PART_TEXT) copy(text_cells_, TEXT, text_cells_.w, text_cells_.h);
        if (layers_dirty_ & PART_SKY) copy(sky_coords_, SKY, sky_coords_.w, sky_coords_.h);
        else if (layers_dirty_ & PART_SKY_MOTION) copy(sky_coords_, SKY, SkyMotion::ROWS, 2, SCREEN_H + 1);
        if (layers_dirty_ & PART_LOW) copy(front_low_, SKY + SKY_COORDS_BYTES, front_low_.w, front_low_.h);
        layers_dirty_ = 0;
        layer_staging_.taken = true;
    }
    const size_t nbacks = vcount && shadowmap_backs() ? scene_->backs.size() : 0;
    const size_t total = vcount + nbacks + rain_vertices_.size();
    if (resident_ && resident_->verify) resident_->inspect(vk_->slot());
    if (vcount && scene_->mesh && rain_vertices_.empty() &&
        !(rain_.amount() > 0.f && !rain_.game_streaks().empty()) && record_resident(f, nbacks)) {
        backs_uploaded_ = nbacks;
        return;
    }
    Buffer& vertices = vertices_[vk_->slot()];
    R3DVertexUpload& vertex_upload = vertex_upload_[vk_->slot()];
    // (one that has outgrown the first is a heavy game's, and growing stops the
    // picture for tens of milliseconds in the middle of its heaviest scene:
    // once, for half a million vertices)
    constexpr size_t HEAVY = 40u << 20;
    if (!vertices.ensure_vertices<R3DVertex>(dev_, vk_->gpu(), total, vertices_in_gpu(), vertex_upload, total * sizeof(R3DVertex) > (8u << 20) ? HEAVY : 0)) {
        backs_uploaded_ = 0;
        // Keep the 2D layers, but never draw this scene from a smaller buffer.
        f.vcount = 0;
        return;
    }
    f.vertex_buffer = vertices.buffer;
    static const bool reuse = [] {
        const char* value = nico::env("NICO_R3D_REUSE_UPLOADS");
        return value && std::strcmp(value, "1") == 0;
    }();
    const float keep = 1.0f - rain_.amount();
    const bool patch = vcount && keep < 1.0f && !rain_.game_streaks().empty();
    R3DVertex* mapped = static_cast<R3DVertex*>(vertices.mapped);
    const auto start = f.profile ? nico::profile::now() : 0;
    const bool reused = vertex_upload.write(mapped, scene_, scene_serial_, nbacks, reuse && !patch);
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
