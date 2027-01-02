// The Model 3 worker publishes complete pictures under the same lock the
// viewer takes them with. Usually the newest wins. During Motion Smooth the
// viewer takes each in its turn: its clock (viewer/smooth_pace.h) is between
// two frames of the game, and it needs the later of the two, whose vertices
// move from the other, whatever came after. The last three wait here, no
// more. Where a card cannot draw as many pictures as the game makes frames,
// the viewer passes over those its clock has left behind.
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
    static constexpr int MOST = 3;   // frames that wait

    void smooth(bool on) {
        smooth_ = on;
        if (!on) discard_previous();
    }
    bool ordered() const { return smooth_; }
    // All but the newest: made as nobody asks for any more
    void discard_previous() {
        if (waiting_ > 1) std::swap(frames_[0], frames_[waiting_ - 1]), waiting_ = 1;
    }
    bool pending() const { return waiting_ > 1; }

    void publish(nico::Frame& next) {
        if (waiting_ && frames_[waiting_ - 1].number == next.number) {
            // A layer refresh of the same 3D scene replaces it without making
            // that scene young again or taking another place in the queue
            // (unless it moves from another frame now: then it is alone)
            nico::Frame& last = frames_[waiting_ - 1];
            if (next.number_before != last.number_before) discard_previous();
            nico::Frame& same = frames_[waiting_ - 1];
            next.ready = same.ready;
            std::swap(same, next);
            return;
        }
        // (a state loaded, another run: what waits is of before)
        if (!smooth_ || (waiting_ && next.number < frames_[waiting_ - 1].number)) waiting_ = 0;
        if (waiting_ == MOST) {
            for (int i = 1; i < MOST; i++) std::swap(frames_[i - 1], frames_[i]);
            waiting_--;
        }
        std::swap(frames_[waiting_++], next);
    }

    // The one that has waited longest, or none (`out` stays as it is)
    bool take(nico::Frame& out) {
        if (!waiting_) return false;
        std::swap(out, frames_[0]);
        for (int i = 1; i < waiting_; i++) std::swap(frames_[i - 1], frames_[i]);
        waiting_--;
        return true;
    }

private:
    nico::Frame frames_[MOST];   // the oldest first; the storage of the rest goes round
    int waiting_ = 0;
    bool smooth_ = false;
};
