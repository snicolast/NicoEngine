// The Model 3 worker publishes complete pictures under the same lock the
// viewer takes them with. Usually the newest wins. During Motion Smooth the
// viewer can still be drawing towards N when N+2 replaces N+1. Keep N+1 in
// that case: N+2's vertices move from it. Never grow a backlog.
#pragma once
#include <condition_variable>
#include <future>
#include <mutex>
#include <utility>

#include "nico_frame.h"

// The tile task wakes on the next vblank or when the 3D build finishes.
// This also releases it if the board pauses or stops.
class Model3LayerWindow {
public:
    Model3LayerWindow(std::mutex& mutex, std::condition_variable* ready) : mutex_(mutex), ready_(ready) {}
    ~Model3LayerWindow() {
        finish();
        if (composing.valid()) composing.wait();
    }
    std::future<double> composing;
    Model3LayerWindow(const Model3LayerWindow&) = delete;
    Model3LayerWindow& operator=(const Model3LayerWindow&) = delete;

    std::unique_lock<std::mutex> snapshot(const uint64_t& frame, uint64_t after) {
        std::unique_lock<std::mutex> lock(mutex_);
        if (ready_) ready_->wait(lock, [&] { return done_ || frame > after; });
        return lock;
    }

    // Only the 3D thread finishes the build.
    void finish() {
        if (!ready_ || done_) return;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            done_ = true;
        }
        ready_->notify_all();
    }

private:
    std::mutex& mutex_;
    std::condition_variable* const ready_;
    bool done_ = false;
};

// The snapshot taken in vblank N shows the camera of N-1. With two
// matching N+1 snapshots we already have the destination instead. Reject
// a change of phase, repeated frames and unrelated tile updates.
inline float model3_back_motion(uint64_t before, uint64_t now, uint64_t tiles_before, uint64_t tiles_now, bool ordered) {
    if (!before || now <= before) return 0;
    const float span = float(now - before);
    if (tiles_before == before && tiles_now == now) return span;
    if (ordered && tiles_before > before && tiles_before - before == 1 && tiles_now > now && tiles_now - now == 1) return -span;
    return 0;
}

class Model3FrameDelivery {
public:
    void smooth(bool on) {
        smooth_ = on;
        if (!on) discard_previous();
    }
    bool ordered() const { return smooth_; }
    void discard_previous() { pending_ = false; }

    void publish(nico::Frame& next) {
        const bool changed = !ready_ || next.number != newest_.number;
        if (changed) {
            pending_ = smooth_ && ready_ && last_ && newest_.number == last_ + 1 && newest_.number_before == last_ &&
                       next.number == newest_.number + 1 && next.number_before == newest_.number;
            if (pending_) {
                std::swap(previous_, newest_);
                previous_time_ = first_time_;
            }
            first_time_ = next.ready;
        } else if (pending_ && next.number_before != previous_.number) {
            discard_previous();
        }
        // A layer refresh of the same 3D scene replaces it without making
        // that scene young again or taking another place in the queue.
        std::swap(newest_, next);
        ready_ = true;
    }

    bool pending() const { return pending_; }
    bool take(nico::Frame& out, double now) {
        if (!ready_) return false;
        // About one game frame plus a 120 Hz refresh. After a stall catch
        // up immediately, even when both pictures are still consecutive.
        constexpr double max_age = 0.025;
        if (pending_ && now - previous_time_ <= max_age) {
            std::swap(out, previous_);
        } else {
            std::swap(out, newest_);
            ready_ = false;
        }
        pending_ = false;
        last_ = out.number;
        return true;
    }

private:
    nico::Frame newest_, previous_;
    uint64_t last_ = 0;
    double first_time_ = 0, previous_time_ = 0;
    bool smooth_ = false, ready_ = false, pending_ = false;
};
