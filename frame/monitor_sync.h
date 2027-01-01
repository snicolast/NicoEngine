// Sync to monitor: a game of 57.5 frames a second on a screen set to about as
// many refreshes, one frame for each refresh, as an emulator synced to the
// screen does. On its own clock such a game never agrees with the screen for
// long: every so often a frame is shown twice or never, which is seen as a
// small stutter when nothing is drawn between the frames (Motion Smooth does
// that, and needs none of this).
//
// This is the side of whoever shows the game, any board's: whether the game
// may go by the refreshes, and how many a second there really are (measured:
// Windows gives a 57.5 Hz screen as 57 or 58). The side of the game is its
// board's (model3/board: board_by_refresh, board_refreshed).
//
// No window, no game: tests/pace_test.cpp runs it by itself.
#pragma once
#include <cmath>
#include <cstddef>

namespace nico {

struct MonitorSync {
    static constexpr double NEAR_HZ = 0.01, LEAVE_HZ = 0.013;       // how far from the game's rate the screen's may be, to begin and to go on
    static constexpr double ONE_EACH = 0.05, LEAVE_EACH = 0.15;   // and the pictures from one a refresh
    static constexpr double FORGET = 0.99;   // of what was measured, kept at each picture: the last hundred or so
    static constexpr double ENOUGH = 30;     // refreshes measured before it is trusted

    bool on = false;      // the game goes by the refreshes
    double said = 0;      // the screen's rate as Windows gives it
    double last = 0;      // when the last picture was
    double seconds = 0, refreshes = 0, pictures = 0;   // measured, the latest counting most

    // The screen's refreshes a second as measured (0: not known yet)
    double rate() const { return seconds > 0 && refreshes >= ENOUGH ? refreshes / seconds : 0; }

    // At each picture, once the screen has room for it (after the wait for the
    // present before). `can`: the player asked for it, the pictures wait for
    // the screen (Vsync) and nothing is drawn between the game's frames.
    // Returns the rate the game is to go at, a frame for each of these calls
    // (board_by_refresh, then board_refreshed); 0: by its own clock.
    //
    // A screen too far from the game's rate would change its speed, and so
    // would pictures that are not one a refresh (a graphics card that does not
    // keep up, Vsync turned off in the driver): its own clock then
    double step(double now, bool can, double said_hz, double game_hz) {
        const double dt = last > 0 ? now - last : 0;
        last = now;
        if (!(said_hz > 0) || !(game_hz > 0)) return *this = {}, 0;
        if (std::abs(said_hz / (said > 0 ? said : said_hz) - 1.0) > 0.005 || said == 0) {   // another screen, or another rate
            seconds = refreshes = pictures = 0;
            said = said_hz;
            on = false;
            return 0;
        }
        if (!can) {   // (what was measured stays: a menu closed goes on at once)
            last = 0;
            on = false;
            return 0;
        }
        // (a stop, a window being dragged: not counted. A picture a little
        // early is none, and the one after it two: together they are right)
        if (dt > 0 && dt * said < 4.5) {
            seconds = seconds * FORGET + dt;
            refreshes = refreshes * FORGET + double(std::lround(dt * said));
            pictures = pictures * FORGET + 1;
        }
        const double hz = rate();
        on = hz > 0 && std::abs(hz / game_hz - 1.0) < (on ? LEAVE_HZ : NEAR_HZ) &&
             std::abs(pictures / refreshes - 1.0) < (on ? LEAVE_EACH : ONE_EACH);
        return on ? hz : 0;
    }

    // Of the game's frames that wait to be shown, oldest first, the one this
    // refresh takes: each in turn. The newest at once would show one twice and
    // leave the next out whenever one was ready just after the look. One may
    // wait behind it; more are left out
    static size_t turn(size_t waiting) { return waiting > 2 ? waiting - 2 : 0; }
};

}   // namespace nico
