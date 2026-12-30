// Presentation cadence for Motion Smooth. Time is sampled after the queue
// wait. Keep a phase in seconds, so rounding a tick never loses elapsed time.
#pragma once
#include <algorithm>
#include <cmath>

namespace viewer {
struct RefreshClock {
    double period = 0, error = 0, average = 0;
    bool locked = false;

    void reset() { *this = {}; }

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
        // A present per refresh, with uneven wake-ups. Hysteresis avoids
        // rapidly switching clocks on a variable-refresh screen or under load.
        average += 0.01 * (std::min(dt, 0.05) - average);
        const double off = std::abs(average / tick - 1.0);
        locked = off < (locked ? 0.04 : 0.02);
        const double elapsed = dt + error;
        double advance;
        if (locked) {
            // Cope with two commands returning in the same refresh. Only
            // count a missed refresh once the whole period has elapsed.
            advance = tick;
            if (elapsed >= 2*tick) advance = std::floor(elapsed/tick)*tick;
            if (elapsed < 0) advance = std::max(0.0, elapsed + tick);
        } else {
            advance = average + (elapsed - average) * 0.10;
            if (std::abs(elapsed - average) > average) advance = std::max(0.0, elapsed);
        }
        error = elapsed - advance;
        return advance;
    }
};
}  // namespace viewer
