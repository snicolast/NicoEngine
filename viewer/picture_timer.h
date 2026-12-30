// The wait from one picture to the next where the screen's refreshes do not
// do it (Vsync off, Background FPS: screen_options.h, PictureRate).
#pragma once
#include <windows.h>

#include <chrono>

namespace viewer {

class PictureTimer {
public:
    PictureTimer() {
        // (to half a millisecond where Windows has such a timer: 10 1803 on; to its own ticks before)
        timer_ = CreateWaitableTimerExW(nullptr, nullptr, 0x2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
        if (!timer_) timer_ = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS), ticks_ = 0.016;
    }
    ~PictureTimer() {
        if (timer_) CloseHandle(timer_);
    }
    PictureTimer(const PictureTimer&) = delete;
    PictureTimer& operator=(const PictureTimer&) = delete;

    // Until `interval` seconds after the last picture (0: no wait). After a
    // slow one the time goes on from now: nothing is caught up with
    void wait(double interval) {
        if (interval <= 0) {
            next_ = 0;
            return;
        }
        double now = seconds();
        if (now - next_ > interval) next_ = now;
        if (const double left = next_ - now - ticks_; timer_ && left > 0.0005) {
            LARGE_INTEGER due;
            due.QuadPart = -LONGLONG(left * 1e7);
            if (SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer_, 100);
        }
        while (seconds() < next_) YieldProcessor();   // (the last of it, exactly)
        next_ += interval;
    }

private:
    static double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    HANDLE timer_ = nullptr;
    double ticks_ = 0.0005;   // how late it may be
    double next_ = 0;
};

}   // namespace viewer
