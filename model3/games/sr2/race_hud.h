// Sega Rally 2's race HUD in a picture wider than the game's: what of it
// belongs to the screen's corners and goes out with them (nico::Band). The
// rule is the game's own window's (its src/runtime/app.cpp, the splits of
// the race HUD; its renderer's sr2_hud_on), read off the picture the board
// draws over the 3D image, whole: before any of it is left out for a pack's
// letters and pictures.
//
// Nothing of the game's code is in it: tests/sr2_hud_test.cpp tries it by itself.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

#include "nico_frame.h"

namespace game {

// On top, the times at the left (down to row 199: practice's list of laps)
// and the position with the stage's top 3 at the right (down to row 127),
// the time left and the co-driver's arrow staying in the middle; below (from
// row 264), the rev counter and the speed at the left, the car and its
// driver at the right. Each band parts at a column with nothing in it,
// between a corner's group and the middle: one that has none (a message
// across it) stays as it is.
//
// Only a race's HUD: its TOTAL TIME and POSITION labels are up (not the
// results after it), and `rev_counter` says the rev counter's needle is on
// screen, a small view of its own under the 2D dial (the selects, a stage's
// intro and the results have none)
inline std::vector<nico::Band> race_hud_bands(const nico::Picture& over, bool rev_counter) {
    constexpr int W = 496, H = 384;
    constexpr int TOP = 128, LEFT = 200, BOTTOM = 264;
    std::vector<nico::Band> out;
    if (!rev_counter || over.w != uint32_t(W) || over.h != uint32_t(H) || over.pixels.size() < size_t(W) * H) return out;
    auto shows = [&](int x, int y) { return (over.pixels[size_t(y) * W + x] >> 24) != 0; };
    auto lit = [&](int x0, int x1, int y0, int y1) {
        int n = 0;
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) n += shows(x, y);
        return n;
    };
    if (lit(16, 120, 18, 30) <= 150 || lit(370, 480, 18, 30) <= 150) return out;
    auto empty = [&](int x, int y0, int y1) {
        for (int y = y0; y < y1; y++)
            if (shows(x, y)) return false;
        return true;
    };
    // The first column with nothing in it from x0 to x1 (step 1) or the last (step -1); 0: none
    auto gap = [&](int x0, int x1, int y0, int y1, int step) {
        for (int x = step > 0 ? x0 : x1; x >= x0 && x <= x1; x += step)
            if (empty(x, y0, y1)) return x;
        return 0;
    };
    const int top_left = gap(138, 214, 0, LEFT, 1);   // (practice's laps reach x 135)
    const int top_right = gap(282, 362, 0, TOP, -1);
    const int bottom = gap(232, 384, BOTTOM, H, 1);
    if (top_left || top_right)
        out.push_back({0.0f, float(TOP), float(top_left), top_right ? float(top_right) : float(W)});
    if (top_left) out.push_back({float(TOP), float(LEFT), float(top_left), float(W)});
    if (bottom) out.push_back({float(BOTTOM), float(H), float(bottom), float(bottom)});
    return out;
}

// The race HUD's TOTAL TIME and POSITION labels are up as sharp letters (the
// same two places the bands' rule looks at, most of each in letters' cells).
// A stage's START!! card has none: with them up and no game world drawn yet,
// the game is between the card and the race (game::nothing_to_show)
inline bool race_hud_labels_sharp(const std::vector<nico::Letter>& letters) {
    constexpr int SIDE = nico::Letter::SIDE;
    // How much of the rows 18 to 29 the letters' cells cover, from x0 to x1
    auto covered = [&](int x0, int x1) {
        int n = 0;
        for (const nico::Letter& l : letters) {
            const int across = std::min(x1, int(l.x) + SIDE) - std::max(x0, int(l.x));
            const int down = std::min(30, int(l.y) + SIDE) - std::max(18, int(l.y));
            if (across > 0 && down > 0) n += across * down;
        }
        return n;
    };
    return covered(16, 120) > 150 && covered(370, 480) > 150;
}

}   // namespace game
