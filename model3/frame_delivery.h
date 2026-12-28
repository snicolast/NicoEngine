// The Model 3 worker publishes complete pictures under the same lock the
// viewer takes them with. Usually the newest wins. During Motion Smooth the
// viewer can still be drawing towards N when N+2 replaces N+1. Keep N+1 in
// that case: N+2's vertices move from it. Never grow a backlog.
#pragma once
#include <utility>

#include "nico_frame.h"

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
