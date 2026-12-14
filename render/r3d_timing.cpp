// The 3D renderer's times on the graphics card, and the dynamic resolution
// that follows them (r3d_renderer.cpp)

#include "r3d_renderer_internal.h"

// The previous frame is done (one frame in flight): its times are added up
void R3DRenderer::gpu_time_report(uint32_t out_w, uint32_t out_h, bool last) {
    uint64_t t[GPU_MARKS];
    if (!gpu_times_ || !gpu_pending_ ||
        vkGetQueryPoolResults(dev_, gpu_times_, 0, GPU_MARKS, sizeof(t), t, 8, VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) {
        profile_.resolve();   // never block or carry this sample over to another image
        return;
    }
    if (profile_.enabled()) {
        const auto ns = [&](GpuMark a, GpuMark b) {
            return uint64_t(double(nico::profile::elapsed_ticks(t[a], t[b], profile_.timestamp_bits)) * timestamp_period_);
        };
        profile_.resolve({ns(GPU_START, GPU_COMPOSE), ns(GPU_START, GPU_UPLOADS), ns(GPU_UPLOADS, GPU_RT),
                          ns(GPU_RT, GPU_SHADOWS), ns(GPU_SHADOWS, GPU_AO_FROM) + ns(GPU_AO_TO, GPU_WORLD),
                          ns(GPU_AO_FROM, GPU_AO_TO), profile_.timestamp_bits != 0});
    }
    if (last) return;
    auto ms = [&](uint32_t from, uint32_t to) { return double(t[to] - t[from]) * timestamp_period_ * 1e-6; };
    double total = ms(GPU_START, GPU_COMPOSE);
    update_dynamic_scale(total);
    if (total > gpu_worst_ms_ && total < 1000.0) {
        char text[320];
        snprintf(text, sizeof(text),
                 "gpu %.1f ms: uploads %.1f rt build %.1f shadows %.1f 3D+AO %.1f DLAA %.1f bloom %.1f, %zu traced triangles",
                 total, ms(GPU_START, GPU_UPLOADS), ms(GPU_UPLOADS, GPU_RT), ms(GPU_RT, GPU_SHADOWS),
                 ms(GPU_SHADOWS, GPU_WORLD), ms(GPU_WORLD, GPU_DLAA), ms(GPU_DLAA, GPU_BLOOM),
                 rt_frame_ ? rt_.triangles() : size_t(0));
        std::lock_guard<std::mutex> lock(gpu_worst_mutex_);
        gpu_worst_ms_ = total;
        gpu_worst_ = text;
    }
    // Debugging aid: NICO_GPU_LOG=file, a line per image (the game frame being
    // drawn when it is read, one image later; ms: whole, traced structure, 3D,
    // occlusion, DLAA; polygons)
    static FILE* each = nico::env("NICO_GPU_LOG") ? fopen(nico::env("NICO_GPU_LOG"), "w") : nullptr;
    if (each)
        fprintf(each, "%llu %.2f %.2f %.2f %.2f %.2f %zu\n", (unsigned long long)(scene_ ? scene_->frame : 0), total,
                ms(GPU_UPLOADS, GPU_RT), ms(GPU_SHADOWS, GPU_AO_FROM) + ms(GPU_AO_TO, GPU_WORLD), ms(GPU_AO_FROM, GPU_AO_TO),
                ms(GPU_WORLD, GPU_DLAA), scene_ ? scene_->polygons : size_t(0));
    for (uint32_t i = 0; i < GPU_MARKS; i++) {
        const double pass = i ? ms(i - 1, i) : total;
        gpu_recent_[i] = gpu_recent_[i] == 0 ? pass : gpu_recent_[i] * 0.95 + pass * 0.05;
    }
    recent_w_ = out_w, recent_h_ = out_h;
    static const bool print = nico::env("NICO_GPU_TIME");
    if (!print) return;
    for (uint32_t i = 1; i < GPU_MARKS; i++) gpu_sum_[i] += ms(i - 1, i);
    gpu_sum_[0] += ms(GPU_START, GPU_COMPOSE);   // the whole frame
    if (++gpu_frames_ < 300) return;
    auto avg = [&](uint32_t i) { return gpu_sum_[i] / gpu_frames_; };
    // The 3D pass runs from the shadows to its end, around the occlusion
    double world = avg(GPU_AO_FROM) + avg(GPU_WORLD);
    printf("[gpu] ms/image %ux%u: total %.2f | uploads %.2f  rt build %.2f  shadows %.2f  3D %.2f  AO %.2f  "
           "DLAA %.2f  bloom %.2f  diffusion %.2f  exposure %.2f  compose %.2f  (%zu traced triangles)\n",
           out_w, out_h, avg(0), avg(GPU_UPLOADS), avg(GPU_RT), avg(GPU_SHADOWS), world, avg(GPU_AO_TO), avg(GPU_DLAA),
           avg(GPU_BLOOM), avg(GPU_DIFFUSION), avg(GPU_EXPOSURE), avg(GPU_COMPOSE),
           rt_frame_ ? rt_.triangles() : size_t(0));
    // ... and what the traced structure took: built anew for a new game
    // frame, refitted for an image between two, kept for one like the last;
    // and the CPU's share (sorting or moving its triangles)
    const R3DRayTracer::Work w = rt_.take_work();
    if (w.builds + w.refits + w.kept)
        printf("[gpu] rt: %u builds, %u refits, %u kept in %d images; CPU %.2f ms per image\n", w.builds, w.refits, w.kept, gpu_frames_,
               w.cpu_ms / double(w.builds + w.refits + w.kept));
    fflush(stdout);
    std::fill(std::begin(gpu_sum_), std::end(gpu_sum_), 0.0);
    gpu_frames_ = 0;
}

// Dynamic resolution: with DLAA / DLSS and a time between images to keep
// to. NICO_NO_DYNRES: debugging aid, always the full size
bool R3DRenderer::dynamic_resolution() const {
    static const bool off = nico::env("NICO_NO_DYNRES") != nullptr;
    return !off && gpu_budget_ms_ > 0.0f && dlaa_.dynamic_resolution() && motion_pass_;
}

// The share of the 3D drawn next, from the time the graphics card took for
// the last image (The Lost World's own, as it is). Near the end of the time
// there is (90% of it) down towards what should take 80%, at most 8% a step
// (a single slow image, the graphics card busy with something else for a
// moment, would otherwise send it straight to the smallest size for a dozen
// images); back up a step at a time once there is room, never to where the
// estimate is over 85%. The estimate: what does not change with the size
// (DLAA's own share, the traced structure, the composition: some 2 ms at
// 1440p, more as the picture shown grows: dyn_fixed_ms_) plus the rest as
// the pixels drawn. Never below 70% each way (half the pixels), nor below
// what DLSS takes (dyn_min_, record)
void R3DRenderer::update_dynamic_scale(double gpu_ms) {
    if (nico::env("NICO_DYNRES_SCALE")) return;   // (fixed: record)
    if (!dynamic_resolution() || gpu_ms <= 0.0 || gpu_ms > 200.0) return;
    const double budget = gpu_budget_ms_, fixed = dyn_fixed_ms_;
    const float MIN_SCALE = dyn_min_;
    double per_pixel = std::max(gpu_ms - fixed, 0.5) / (double(dyn_scale_) * dyn_scale_);   // at the full size
    auto estimate = [&](float s) { return fixed + per_pixel * s * s; };
    if (gpu_ms > 0.9 * budget) {
        float s = float(std::sqrt(std::max(0.8 * budget - fixed, 0.1) / per_pixel));
        dyn_scale_ = std::clamp(std::clamp(s, dyn_scale_ - 0.08f, dyn_scale_ - 0.02f), MIN_SCALE, 1.0f);
        dyn_calm_ = 0;
        return;
    }
    if (gpu_ms > 0.8 * budget) {
        dyn_calm_ = 0;
        return;
    }
    if (dyn_scale_ < 1.0f && ++dyn_calm_ >= 15) {
        float s = std::min(dyn_scale_ + 0.01f, 1.0f);
        if (estimate(s) < 0.85 * budget) dyn_scale_ = s;
    }
}

std::string R3DRenderer::recent_gpu() {
    const double* g = gpu_recent_;
    char text[400];
    snprintf(text, sizeof(text),
             "gpu ms/image %ux%u: total %.2f | uploads %.2f  rt build %.2f  shadows %.2f  3D %.2f  AO %.2f  DLAA %.2f  "
             "bloom %.2f  diffusion %.2f  exposure %.2f  compose %.2f  (%zu traced triangles)",
             recent_w_, recent_h_, g[0], g[GPU_UPLOADS], g[GPU_RT], g[GPU_SHADOWS], g[GPU_AO_FROM] + g[GPU_WORLD], g[GPU_AO_TO],
             g[GPU_DLAA], g[GPU_BLOOM], g[GPU_DIFFUSION], g[GPU_EXPOSURE], g[GPU_COMPOSE], rt_frame_ ? rt_.triangles() : size_t(0));
    return text;
}

std::string R3DRenderer::worst_gpu_frame() {
    std::lock_guard<std::mutex> lock(gpu_worst_mutex_);
    std::string text = gpu_worst_;
    gpu_worst_.clear();
    gpu_worst_ms_ = 0;
    return text;
}

void R3DRenderer::gpu_time_mark(VkCommandBuffer cmd, uint32_t index) {
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, gpu_times_, index);
}
