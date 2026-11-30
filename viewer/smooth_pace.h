// Motion Smooth's clock: when a game's next frame is taken, and where the
// picture is between the frame before and the one in hand (the viewer draws
// every refresh of the screen there, Renderer::set_between).
//
// The pictures keep a clock of their own, counted in the game's frames, that
// runs at the game's rate. The frame in hand takes the picture from the one
// before it (the one its vertices moved from: the last taken) to itself, and
// the next is taken only once the clock is there. So no picture comes twice
// and none is skipped, whenever the viewer happens to see a frame (at a
// refresh of the screen, not when the game made it); a frame that is late
// holds the picture where it got to, and the clock goes on from there.
//
// No window, no game: tests/pace_test.cpp runs it by itself.
#pragma once
#include <algorithm>
#include <cstdint>

namespace viewer {

struct SmoothPace {
    bool on = false;       // the clock runs (a frame was taken since it started)
    bool waited = false;   // it was at the frame in hand and none new came
    double clock = 0;      // the game's frame the picture is at
    uint64_t from = 0, to = 0;   // the frame in hand goes from the one before it to itself
    static constexpr double BEHIND = 3.0;   // frames behind the one taken that the clock may be

    // Whether the next frame is to be taken now
    bool due() const { return !on || clock >= double(to); }
    // The clock on by `seconds`, a game's frame taking `frame_seconds`
    void step(double seconds, double frame_seconds) {
        if (on && frame_seconds > 0) clock += seconds / frame_seconds;
    }
    // The next frame was due and none new came
    void missed() { waited = on; }
    // A frame of the game with this number is in hand. Where the clock waited
    // for it, or is not about there (the first, a jump), it starts at the
    // frame before: the picture where it got to
    // `before`: the frame its vertices moved from (Frame::number_before), when
    // that is not the one taken before it (frames made that were never
    // taken); 0: the one taken before it
    void took(uint64_t number, uint64_t before = 0) {
        const bool said = before && before < number && number - before <= 30;
        if (!on || number <= to || number - to > 30) {
            from = said ? before : number - 1, to = number;
            clock = double(from);
            on = true;
        } else {
            from = said ? before : to, to = number;
            if (waited || clock < double(from) || clock > double(to)) clock = double(from);
            // Fallen behind the game (a picture that took long, whose time
            // the clock was not given in full): to just before the frame
            // taken, or every frame after would be drawn from one this far
            // back, with what moved too far in between not drawn between
            // them at all (the picture doubled, The Lost World 2026-11-30)
            if (double(number) - clock > BEHIND) clock = double(number) - 1.0;
        }
        waited = false;
    }
    void stop() { on = false, waited = false; }
    // From 0 (the frame before) to 1 (the frame in hand); 1 while it is not running
    float between() const {
        if (!on || to <= from) return 1.0f;
        return float(std::clamp((clock - double(from)) / double(to - from), 0.0, 1.0));
    }
};

}   // namespace viewer
