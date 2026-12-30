// The 3D renderer's times on the graphics card, and the dynamic resolution
// that follows them (r3d_renderer.cpp)

#include "r3d_renderer_internal.h"

// A slot's last frame is done (VkPresenter::frame() waited for it): its times
// are added up, once
void R3DRenderer::gpu_time_report(int slot, bool last) {
    GpuTimed& timed = gpu_timed_[slot];
    const bool pending = timed.pending;
    timed.pending = false;
    const uint32_t out_w = timed.w, out_h = timed.h;
    uint64_t t[GPU_MARKS];
    if (!timed.marks || !pending ||
        vkGetQueryPoolResults(dev_, timed.marks, 0, GPU_MARKS, sizeof(t), t, 8, VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) {
        profile_.resolve(slot);   // never block or carry this sample over to another image
        return;
    }
    if (profile_.enabled()) {
        const auto ns = [&](GpuMark a, GpuMark b) {
            return uint64_t(double(nico::profile::elapsed_ticks(t[a], t[b], profile_.timestamp_bits)) * timestamp_period_);
        };
        profile_.resolve(slot, {ns(GPU_START, GPU_COMPOSE), ns(GPU_START, GPU_UPLOADS), ns(GPU_UPLOADS, GPU_RT),
                                ns(GPU_RT, GPU_SHADOWS), ns(GPU_SHADOWS, GPU_AO_FROM) + ns(GPU_AO_TO, GPU_WORLD),
                                ns(GPU_AO_FROM, GPU_AO_TO), profile_.timestamp_bits != 0});
    }
    if (last) return;
    auto ms = [&](uint32_t from, uint32_t to) { return double(t[to] - t[from]) * timestamp_period_ * 1e-6; };
    double total = ms(GPU_START, GPU_COMPOSE);
    if (!nico::env("NICO_DYNRES_SCALE") && dynamic_resolution()) resolution_.observe(total);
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
    // drawn when it is read, one or two images later; ms: whole, traced structure, 3D,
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

bool R3DRenderer::dynamic_resolution() const {
    static const bool off = nico::env("NICO_NO_DYNRES") != nullptr;
    return !off && dlaa_.dynamic_resolution() && motion_pass_;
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
