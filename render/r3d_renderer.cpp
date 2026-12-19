// The 3D renderer (r3d_renderer.h): a picture recorded (record), the
// last one composed again (record_repeat), the end (shutdown), and the
// screen's layout. Its other parts are in files of their own, by what they
// do, all of the same class:
//   r3d_pipelines.cpp   start-up: buffers, images, descriptor sets, pipelines
//   r3d_targets.cpp     antialiasing (MSAA, DLAA, DLSS) and the images drawn into
//   r3d_uploads.cpp     what the game hands over: 2D layers, text, packs, pictures
//   r3d_atmosphere.cpp  the world's pose, sun, weather and the atmosphere's uniform
//   r3d_world.cpp       the 3D passes: sky fields, rays, shadows, the car's probes, the world
//   r3d_post.cpp        after the 3D: DLAA, bloom, shafts, diffusion, exposure, the composition
//   r3d_timing.cpp      the graphics card's times and dynamic resolution
// What they share and is no one else's: r3d_renderer_internal.h

#include "r3d_renderer_internal.h"

ScreenLayout compute_layout(float win_w, float win_h, float max_aspect, float px_aspect) {
    ScreenLayout l{};
    l.px_aspect = px_aspect > 0 ? px_aspect : 1.0f;
    // (in Model 3 pixels: a window's width counts px_aspect times fewer of them)
    float aspect = win_h > 0 ? win_w / win_h / l.px_aspect : 4.0f / 3.0f;
    float max_w = SCREEN_H * std::max(max_aspect / l.px_aspect, float(SCREEN_W) / SCREEN_H);
    l.view_w = std::clamp(SCREEN_H * aspect, float(SCREEN_W), max_w);
    l.scale = std::min(win_w / (l.view_w * l.px_aspect), win_h / SCREEN_H);
    l.ox = (win_w - l.view_w * l.scale * l.px_aspect) / 2;
    l.oy = (win_h - SCREEN_H * l.scale) / 2;
    l.game_x0 = (l.view_w - SCREEN_W) / 2;
    l.hud_x = nico::sides_out(float(SCREEN_W), float(SCREEN_H), l.view_w);
    return l;
}

// A frame, pass by pass (each one in its own function above)
void R3DRenderer::record(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent) {
    apply_pending();
    if (shadow_map_.w != nico::shadow_map_size(shadow_quality_)) apply_shadow_map(cmd);
    // Placement in the window (widescreen or 4:3) and internal 3D resolution
    Frame f{};
    f.cmd = cmd;
    f.extent = extent;
    {   // (in the part of the window set_area gave, inside the window)
        const float W = float(extent.width), H = float(extent.height);
        const bool part = area_[2] >= 1 && area_[3] >= 1 && W > 1 && H > 1;
        const float x = part ? std::clamp(area_[0], 0.0f, W - 1) : 0, y = part ? std::clamp(area_[1], 0.0f, H - 1) : 0;
        const float w = part ? std::clamp(area_[2], 1.0f, W - x) : W, h = part ? std::clamp(area_[3], 1.0f, H - y) : H;
        f.lay = compute_layout(w, h, max_aspect_, px_aspect_);
        f.lay.hud_x = std::clamp((SCREEN_H * sides_reach_ - SCREEN_W) / 2, 0.0f, f.lay.game_x0);   // (set_sides_reach)
        f.lay.ox += x;
        f.lay.oy += y;
    }
    f.up_w = std::max(1u, uint32_t(f.lay.view_w * f.lay.scale * f.lay.px_aspect * supersample_));
    f.up_h = std::max(1u, uint32_t(SCREEN_H * f.lay.scale * supersample_));
    f.full_w = upscale_ > 1.0f ? std::max(1u, uint32_t(float(f.up_w) / upscale_ + 0.5f)) : f.up_w;
    f.full_h = upscale_ > 1.0f ? std::max(1u, uint32_t(float(f.up_h) / upscale_ + 0.5f)) : f.up_h;
    {   // (once per size: the 3D's own resolution, RENDER SCALE / --scale)
        static uint32_t logged_w = 0, logged_h = 0;
        if (f.full_w != logged_w || f.full_h != logged_h) {
            logged_w = f.full_w, logged_h = f.full_h;
            printf("[video] 3D drawn at %ux%u (scale %.2f)\n", f.full_w, f.full_h, supersample_);
        }
    }
    ensure_targets(f.full_w, f.full_h, f.up_w, f.up_h);
    // Always timed: out/slow.log notes the slowest image of a slow second
    // (worst_gpu_frame); NICO_GPU_TIME also prints the averages
    if (!gpu_times_) {
        VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qi.queryCount = GPU_MARKS;
        vkCreateQueryPool(dev_, &qi, nullptr, &gpu_times_);
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(vk_->gpu(), &props);
        timestamp_period_ = props.limits.timestampPeriod;
        if (profile_.enabled()) {
            uint32_t count = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(vk_->gpu(), &count, nullptr);
            std::vector<VkQueueFamilyProperties> queues(count);
            vkGetPhysicalDeviceQueueFamilyProperties(vk_->gpu(), &count, queues.data());
            if (vk_->queue_family() < count)
                profile_.timestamp_bits = queues[vk_->queue_family()].timestampValidBits;
        }
    }
    // (the image before: its time decides the size of this one)
    gpu_time_report(drawn_w_ ? drawn_w_ : f.full_w, drawn_h_ ? drawn_h_ : f.full_h);
    // Dynamic resolution: this image drawn in the top left part of the
    // targets. (The height from the width's share: the same shape, for the
    // passes that take one share for both.) Never below what DLSS takes:
    // half of its output each way (NGX's dynamic minimum, the same for DLAA
    // made as QUALITY; a smaller part is refused, 0xBAD00005, and DLSS stops
    // for good), nor below 70% of the full size. DLSS PERFORMANCE and ULTRA
    // PERFORMANCE are there already: always the full size
    {
        const uint32_t min_w = std::min(f.full_w, (f.up_w + 1) / 2), min_h = std::min(f.full_h, (f.up_h + 1) / 2);
        dyn_min_ = std::max(float(min_w) / float(f.full_w), 0.7f);
        dyn_fixed_ms_ = std::max(1.0, 2.0 * double(f.up_w) * double(f.up_h) / (2560.0 * 1440.0));
        // (NICO_DYNRES_SCALE=F: debugging aid, always that share, to look at a smaller image)
        static const float forced = nico::env("NICO_DYNRES_SCALE") ? float(atof(nico::env("NICO_DYNRES_SCALE"))) : 0.0f;
        static const bool off = nico::env("NICO_NO_DYNRES") != nullptr;
        if (forced > 0.0f && !off && dlaa_.dynamic_resolution() && motion_pass_)
            dyn_scale_ = std::clamp(forced, float(min_w) / float(f.full_w), 1.0f);   // (down to DLSS's own minimum)
        else if (!dynamic_resolution()) dyn_scale_ = 1.0f;
        else dyn_scale_ = std::clamp(dyn_scale_, dyn_min_, 1.0f);
        f.out_w = std::clamp(uint32_t(float(f.full_w) * dyn_scale_ + 0.5f), min_w, f.full_w);
        f.out_h = std::clamp(uint32_t(float(f.full_h) * float(f.out_w) / float(f.full_w) + 0.5f), min_h, f.full_h);
        drawn_w_ = f.out_w, drawn_h_ = f.out_h;
    }
    f.profile = profile_.begin(scene_ ? scene_->frame : 0, scene_serial_, f.out_w, f.out_h);
    gpu_ao_marked_ = false;
    if (gpu_times_) {
        vkCmdResetQueryPool(cmd, gpu_times_, 0, GPU_MARKS);
        gpu_time_mark(cmd, GPU_START);
    }
    f.vcount = scene_ ? scene_->vertices.size() : 0;
    // Our rain, in the world viewport's view space, after the scene's vertices
    rain_vertices_.clear();
    if (scene_)
        for (const R3DViewport& v : scene_->viewports)
            if (v.world && v.proj[5] != 0) {
                float time = (float(scene_->frame % 100000) + interp_) / 57.5f;
                rain_.build(v, time, 2.0f / (std::fabs(v.proj[5]) * float(f.out_h)), rain_vertices_);
            }
    const auto upload_start = f.profile ? nico::profile::now() : 0;
    flush_uploads(cmd);
    record_uploads(f);
    if (f.profile) f.profile->upload_ns = nico::profile::now() - upload_start;
    update_atmosphere(f.lay, f.out_w, f.out_h);

    // Motion vectors point to where each surface was in the previously
    // displayed image: the same game frame part way back, or the previous
    // game frame (extrapolated backwards when it was itself interpolated)
    float before = scene_serial_ != drawn_serial_ ? drawn_interp_ - 1.0f : drawn_interp_;
    drawn_serial_ = scene_serial_;
    drawn_interp_ = interp_;
    // DLAA: the image is shifted by a different sub-pixel amount each frame
    // (Halton 2,3 over 8 phases; when DLSS upscales 8 for each pixel it makes:
    // jitter_phases_) so it can gather detail between pixels
    float jitter_x = 0, jitter_y = 0, alpha_seed = 0;
    if (dlaa_.ready()) {
        auto halton = [](uint32_t i, uint32_t base) {
            float digit = 1, r = 0;
            for (; i; i /= base) {
                digit /= float(base);
                r += digit * float(i % base);
            }
            return r;
        };
        uint32_t phase = uint32_t(jitter_index_++ % jitter_phases_) + 1;
        jitter_x = halton(phase, 2) - 0.5f;
        jitter_y = halton(phase, 3) - 0.5f;
        // Alpha-tested edges (foliage): noise threshold that changes every frame
        float golden = float(jitter_index_) * 0.618034f;
        alpha_seed = 0.01f + 0.98f * (golden - std::floor(golden));
    }
    f.before = before;
    f.jitter_x = jitter_x;
    f.jitter_y = jitter_y;
    f.alpha_seed = alpha_seed;

    record_sky_fields(f);   // (its time counts with the uploads')
    if (gpu_times_) gpu_time_mark(cmd, GPU_UPLOADS);
    record_ray_tracing(f);
    if (gpu_times_) gpu_time_mark(cmd, GPU_RT);
    record_shadows(f);
    record_car_probes(f);
    if (gpu_times_) gpu_time_mark(cmd, GPU_SHADOWS);
    record_world(f);
    if (gpu_times_ && !gpu_ao_marked_) {   // no occlusion pass this frame: it took no time
        gpu_time_mark(cmd, GPU_AO_FROM);
        gpu_time_mark(cmd, GPU_AO_TO);
    }
    if (gpu_times_) gpu_time_mark(cmd, GPU_WORLD);
    record_dlaa(f);
    if (gpu_times_) gpu_time_mark(cmd, GPU_DLAA);
    ComposePush pc = compose_push(f);
    record_bloom(f, pc);
    // Light shafts: the visible sky around the sun, then smeared towards it
    // (timed with the bloom)
    const bool shafts = rays_strength_ > 0 && sun_light_ > 0;
    pc.effects[3] = shafts ? 1.0f : 0.0f;
    record_light_shafts(f, pc, shafts);
    if (gpu_times_) gpu_time_mark(cmd, GPU_BLOOM);
    record_diffusion(f, pc);
    if (gpu_times_) gpu_time_mark(cmd, GPU_DIFFUSION);
    record_exposure(f, pc);
    if (gpu_times_) gpu_time_mark(cmd, GPU_EXPOSURE);
    place_sights(f.lay, pc);
    record_compose(f, pc, target);
    if (gpu_times_) {
        gpu_time_mark(cmd, GPU_COMPOSE);
        gpu_pending_ = true;
    }
    repeat_frame_ = std::make_shared<Frame>(f);
    repeat_push_ = std::make_shared<ComposePush>(pc);
    profile_.end();
}

void R3DRenderer::record_repeat(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent) {
    if (!repeat_frame_ || !repeat_push_ || extent.width != repeat_frame_->extent.width || extent.height != repeat_frame_->extent.height) {
        record(cmd, target, extent);
        return;
    }
    // Everything the composition reads is as the last record() left it,
    // with the pictures uploaded since
    const auto start = repeat_frame_->profile ? nico::profile::now() : 0;
    flush_uploads(cmd);
    Frame f = *repeat_frame_;
    f.repeat = true;
    f.cmd = cmd;
    ComposePush pc = *repeat_push_;
    place_sights(f.lay, pc);
    record_compose(f, pc, target);
    if (f.profile) f.profile->repeat_ns += nico::profile::now() - start;
}

void R3DRenderer::shutdown() {
    if (!dev_) return;
    vkDeviceWaitIdle(dev_);
    if (profile_.enabled()) gpu_time_report(drawn_w_, drawn_h_, true);
    destroy_pipelines();
    for (Upload& u : uploads_) destroy_image(u.img), destroy_buffer(u.staging);
    uploads_.clear();
    free_spent();
    dlaa_.shutdown();
    rt_.shutdown();
    if (gpu_times_) vkDestroyQueryPool(dev_, gpu_times_, nullptr);
    for (Image* img : {&texture_ram_, &back_, &front_, &text_cells_, &sky_coords_, &sky_fields_, &color_, &color_ms_, &depth_, &motion_, &dlaa_out_, &alpha_out_, &alpha_history_,
                        &glow_, &glow_ms_, &bloom_a_, &bloom_b_, &bloom_c_, &depth_resolved_, &ao_, &ao_hist_[0], &ao_hist_[1], &ao_meta_[0], &ao_meta_[1], &shadow_map_, &exposure_, &diff_a_, &diff_b_, &rays_a_, &rays_b_, &blank_color_, &blank_depth_, &car_probe_})
        destroy_image(*img);
    for (Image& img : replacements_) destroy_image(img);
    for (auto& [slot, img] : overlay_images_) destroy_image(img);
    for (auto& [slot, img] : sight_images_) destroy_image(img);
    for (Buffer* b : {&texture_staging_, &layer_staging_, &vertices_, &atmosphere_uniform_}) destroy_buffer(*b);
}
