// One row per full record(). A game frame can produce several such images.
// record_repeat() only repeats composition and has no new timestamp queries.
#pragma once
#include "../frame/profile_csv.h"

namespace nico::profile {

enum class Pass {
    Sky, Shadow, Probe, OpaqueDepth, Opaque, TransDepth, Trans, Blob, Rain,
    AO, Alpha, Bloom, Shafts, Diffusion, Exposure, Compose, Count
};

struct GpuTimes {
    uint64_t total = 0, uploads = 0, rt = 0, shadows = 0, world = 0, ao = 0;
    bool valid = false;
};

inline uint64_t elapsed_ticks(uint64_t begin, uint64_t end, unsigned bits) {
    return bits >= 64 ? end - begin : (end - begin) & ((uint64_t(1) << bits) - 1);
}

struct Image {
    uint64_t frame = 0, serial = 0, width = 0, height = 0;
    uint64_t vertices = 0, backs = 0, rain = 0, rt = 0;
    uint64_t record_ns = 0, upload_ns = 0, repeat_ns = 0;
    uint64_t reused_bytes = 0, vertex_copy_ns = 0;
    uint32_t draws[size_t(Pass::Count)] = {};
    uint32_t repeats = 0;
    void count(Pass pass) { ++draws[size_t(pass)]; }

    void write(Csv& out, const GpuTimes& gpu) const {
        uint64_t total = 0;
        for (auto n : draws) total += n;
        auto n = [&](Pass p) { return draws[size_t(p)]; };
        out.row(frame, serial, width, height, vertices, backs, rain, rt, total,
                n(Pass::Sky), n(Pass::Shadow), n(Pass::Probe), n(Pass::OpaqueDepth), n(Pass::Opaque),
                n(Pass::TransDepth), n(Pass::Trans), n(Pass::Blob), n(Pass::Rain), n(Pass::AO),
                n(Pass::Alpha), n(Pass::Bloom), n(Pass::Shafts), n(Pass::Diffusion), n(Pass::Exposure),
                n(Pass::Compose), repeats, record_ns, upload_ns, repeat_ns,
                gpu.valid, gpu.total, gpu.uploads, gpu.rt, gpu.shadows, gpu.world, gpu.ao,
                reused_bytes, vertex_copy_ns);
    }
};

class RenderProfile {
    static Csv* output() {
        static Csv csv(".render.csv",
            "frame,serial,width,height,vertex_bytes,back_bytes,rain_bytes,rt_bytes,draws,"
            "sky,shadow,probe,opaque_depth,opaque,trans_depth,trans,blob,rain,ao,alpha,bloom,shafts,"
            "diffusion,exposure,compose,repeat_draws,record_ns,upload_ns,repeat_ns,"
            "gpu_valid,gpu_ns,gpu_uploads_ns,gpu_rt_ns,gpu_shadows_ns,gpu_world_ns,gpu_ao_ns,"
            "reused_bytes,vertex_copy_ns");
        return csv ? &csv : nullptr;
    }
    Csv* csv_ = output();
    static constexpr int slots = 2;   // the images the GPU may have on its hands (VkPresenter::set_in_flight)
    Image images_[slots];
    bool pending_[slots] = {};
    uint64_t start_ = 0;
    int slot_ = 0;                    // the one being recorded
public:
    unsigned timestamp_bits = 0;
    bool enabled() const { return csv_ != nullptr; }
    Image* begin(int slot, uint64_t frame, uint64_t serial, uint32_t width, uint32_t height) {
        if (!csv_) return nullptr;
        slot_ = slot;
        images_[slot] = {frame, serial, width, height};
        start_ = now();
        return &images_[slot];
    }
    void end() {
        if (!csv_) return;
        images_[slot_].record_ns = now() - start_;
        pending_[slot_] = true;
    }
    // Only the slot's next record (or shutdown) can resolve the GPU timestamps.
    void resolve(int slot, const GpuTimes& times = {}) {
        if (pending_[slot]) images_[slot].write(*csv_, times);
        pending_[slot] = false;
    }
};

} // namespace nico::profile
