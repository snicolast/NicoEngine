// The screen of a game's own program, as its options have it: the sizes a
// monitor has, each one number for the settings' file, and how many pictures
// a second are drawn (Vsync, Max FPS, Background FPS), as in The Lost World.
// No window, no game: tests/frontend_test.cpp tries it by itself.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace viewer {

// A size as a setting's value: 2560 x 1440 is 25601440. A larger one is a
// larger number (by its width, then by its height), and 0 is none said
constexpr int size_number(int w, int h) { return w > 0 && h > 0 && w < 100000 && h < 10000 ? w * 10000 + h : 0; }
constexpr int size_w(int number) { return number / 10000; }
constexpr int size_h(int number) { return number % 10000; }
inline std::string size_name(int number) { return std::to_string(size_w(number)) + " x " + std::to_string(size_h(number)); }
// The one of `sizes` nearest to another (one kept for a monitor that is not there today); itself where there is none
inline int nearest_size(const std::vector<int>& sizes, int number) {
    int best = number, away = -1;
    for (const int s : sizes) {
        const int d = std::abs(size_w(s) - size_w(number)) + std::abs(size_h(s) - size_h(number));
        if (away < 0 || d < away) best = s, away = d;
    }
    return best;
}

// Max FPS: pictures a second at most while Motion Smooth runs. 0: the
// monitor's own rate, below 0: as many as the graphics card can (without Vsync)
inline constexpr int MAX_FPS[] = {0, 30, 60, 90, 120, 144, 165, 240, -1};
// What an older file has: the place in the list there was (the monitor's, 120, 90, 60)
inline int max_fps_from_file(int kept) { return kept == 1 ? 120 : kept == 2 ? 90 : kept == 3 ? 60 : kept; }

struct PictureRate {
    bool vsync = true;         // the pictures go out at the monitor's refreshes (Vsync on, or adaptive)
    bool smooth = false;       // Motion Smooth is drawing pictures of its own between the game's
    int max_fps = 0;           // MAX_FPS
    double hz = 0;             // the monitor's refreshes a second (0: not known)
    bool background = false;   // another window is in front, and Background FPS is on

    static constexpr double IN_BACKGROUND = 1.0 / 30;

    // With Vsync, Max FPS is in whole refreshes: how many each picture drawn
    // is shown for, the monitor's own rate said by who measures it
    int refreshes(double rate) const {
        if (!vsync || background || !smooth || max_fps <= 0 || rate <= 0) return 1;
        return std::max(1, int(std::lround(rate / max_fps)));
    }
    // The time the program itself leaves from one picture to the next, in
    // seconds. 0: none, the refreshes do it, or nothing is waited for
    double interval() const {
        const double refresh = 1.0 / (hz > 0 ? hz : 60.0);
        const double own = vsync ? 0.0 : !smooth || max_fps == 0 ? refresh : max_fps > 0 ? 1.0 / max_fps : 0.0;
        return background ? std::max(own, IN_BACKGROUND) : own;
    }
    // The time a picture may take on the graphics card (dynamic resolution),
    // where each is shown for `every` refreshes. 0: no time to keep to
    double budget(int every) const {
        const double shown = !vsync ? interval() : hz > 0 ? every / hz : 0.0;
        return background ? std::max(shown, IN_BACKGROUND) : shown;
    }
};

}   // namespace viewer
