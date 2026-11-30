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
// Frames reach the viewer some time after the game made them (made on a
// thread of their own, LiveSource), and that time changes a little from one
// to the next. A frame taken at the last moment holds the picture for one
// refresh whenever the next is a little later; one ready long before it is
// needed is put aside for a newer before it is taken, and the picture jumps
// over it. So, where the frame says when it was made, the clock is kept
// about halfway between the two: each frame ready that much before the clock
// needs it (`lead`), nudged a little at every frame taken.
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
    static constexpr double GAIN = 0.15, NUDGE = 0.05;   // how much of the way to `aim` a frame taken goes, at most (frames)
    double frame_seconds = 0;   // a game's frame (as the last step said)
    double refresh = 0;         // a picture, in the game's frames (eased)
    double lead = 0;            // how long before the clock needed it the frame taken was ready, in frames (the last said)

    // Whether the next frame is to be taken now
    bool due() const { return !on || clock >= double(to); }
    // The clock on by `seconds`, a game's frame taking `frame_seconds`
    void step(double seconds, double frame_s) {
        if (frame_s <= 0) return;
        frame_seconds = frame_s;
        if (seconds > 0) {
            const double r = std::min(seconds / frame_s, 2.0);
            refresh = refresh == 0 ? r : refresh * 0.95 + r * 0.05;
        }
        if (on) clock += seconds / frame_s;
    }
    // Where the clock keeps the frames' `lead`: halfway between taken at the
    // last moment and put aside for a newer, which is a frame less a picture
    double aim() const { return std::clamp(0.5 * (1.0 - refresh), 0.1, 0.4); }
    // The next frame was due and none new came
    void missed() { waited = on; }
    // A frame of the game with this number is in hand. Where the clock waited
    // for it, or is not about there (the first, a jump), it starts at the
    // frame before: the picture where it got to
    // `before`: the frame its vertices moved from (Frame::number_before), when
    // that is not the one taken before it (frames made that were never
    // taken); 0: the one taken before it
    // `age`: how long ago (seconds) the frame was made ready for the viewer;
    // below 0: not said (the clock is not nudged)
    void took(uint64_t number, uint64_t before = 0, double age = -1) {
        const bool said = before && before < number && number - before <= 30;
        const double needed = double(to), at = clock;   // (when a frame was due, and the clock now)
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
            else if (age >= 0 && frame_seconds > 0) {
                lead = needed - (at - age / frame_seconds);
                clock -= std::clamp(GAIN * (aim() - lead), -NUDGE, NUDGE);
            }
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
