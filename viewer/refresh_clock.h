// Motion Smooth's time, counted in the screen's refreshes. Each picture is on
// the screen for one refresh, but the program wakes up for it a little early
// or late: moved by the time between two wake-ups, what moves on the screen
// goes in uneven steps. This clock goes on by one refresh a picture instead,
// and what is left over between it and the real time is given back a little at
// a time. So it never drifts from the game, a screen that is not quite at the
// rate Windows gives (119.88 Hz called 120) included, and there is no jump
// when a picture came late.
//
// No window: tests/pace_test.cpp runs it by itself.
#pragma once
#include <algorithm>
#include <cmath>

namespace viewer {
struct RefreshClock {
    static constexpr double GIVE = 0.15;     // how much of what is left over a picture gives back
    static constexpr double MOST = 0.25;     // and no more than this, in refreshes
    static constexpr double BEHIND = 1.5;    // left over beyond this, in refreshes, is given back at once (a long stop)
    double period = 0, error = 0, average = 0;   // a refresh; the real time less the clock's; between pictures, eased
    bool locked = false;                     // the pictures go out one a refresh

    void reset() { *this = {}; }

    // `dt`: since the last picture (seconds). Returns how far the motion goes on
    double step(double dt, double hz) {
        if (!(dt > 0 && dt < 0.1 && hz >= 20 && hz <= 1000)) {
            reset();
            return dt;
        }
        const double tick = 1.0 / hz;
        if (tick != period) {
            period = tick;
            average = tick;
            error = 0;
            locked = true;
            return dt;
        }
        // Not one a refresh (a variable rate, a computer that does not keep
        // up): the average pace instead. Entered and left at different
        // values, not to go back and forth between the two
        average += 0.01 * (std::min(dt, 0.05) - average);
        const double off = std::abs(average / tick - 1.0);
        locked = off < (locked ? 0.04 : 0.02);
        const double pace = locked ? tick : average;
        const double elapsed = dt + error, left = elapsed - pace;
        double advance = pace + std::clamp(GIVE * left, -MOST * tick, MOST * tick);
        const double over = std::abs(elapsed - advance) - BEHIND * tick;
        if (over > 0) advance = std::max(0.0, advance + (elapsed > advance ? over : -over));
        error = elapsed - advance;
        return advance;
    }
};
}  // namespace viewer
