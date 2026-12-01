// Sub-pixel motion of the picture behind the 3D image (a game's sky, its
// tile layers) between game frames, from The Lost World's own program.
//
// The game scrolls the sky in whole pixels as the camera turns, so its scroll
// is a rounded sample of a smooth motion: 10, 10, 11, 11, 11, 12... on a slow
// turn. Drawn between frames by its last step, the sky went on by a whole
// pixel after each step and came back when the next frame had none: a
// tremor of a few pixels on a large screen, worst when the camera moved
// slowly or came to rest. Here each row's scroll is reconstructed at
// sub-pixel precision from the samples seen so far:
//
// - A row's recent positions (up to 16 frames) are taken as a corridor: the
//   true position at each frame lies within half a pixel of the integer the
//   game wrote. The longest run of newest samples that one constant velocity
//   can pass through gives the plausible velocities (an interval); a step
//   change that no velocity explains (a cut) starts the history again.
// - The velocity drawn in between is the world camera's turn in this frame
//   (R3DRenderer's pose, in the game's own pixels per radian: the frame's
//   behind_turn) when it lies within the corridor's range plus a tolerance,
//   or when it stops (a turn under 1.5 pixels after the sky was moving) or
//   turns far more than the sky did (13 pixels a frame): the game's scroll
//   shows the camera a frame late, so it cannot tell a stop or a start yet.
//   Otherwise, or when the game's scale is not known, the middle of the
//   range. The camera moves the scenery, so the sky follows exactly what it
//   will be next to; its single frame blips (The Lost World's world
//   tracker's, up to some 12 pixels a frame) fall outside the corridor and
//   are ignored.
// - The position at the frame goes on from where the sky was drawn at the end
//   of the previous one when the scroll seen allows it (no jump at all), else
//   the nearest point allowed: within a pixel of the game's own scroll with
//   the camera leading, half a pixel without it. The sky never drifts away
//   from where the game put it, and never steps back against its motion.
//
// Fed once per frame of the picture behind with its rows (nico::Scroll: the
// layer and scroll of each screen row); solved once per such frame when the
// renderer draws it, with the camera's turn when the 3D frames the pictures
// go between are those of the same frames. Its output is two rows of texels
// for compose.frag (x, then y): per screen row R = the integer step since
// the previous frame + 128 (a 0 texel: nothing known for this row), G = the
// sub-pixel offset of the position at the frame from the game's scroll
// ((G / 255 - 0.5) * 2 pixels), B:A = the velocity in pixels per game frame
// as a 16-bit number of 1/256 pixel biased by 32768. The shader draws the
// row's picture at scroll + offset + velocity * (how far the 3D has gone
// from the previous frame to this one, in game frames).
#pragma once
#include <cstdint>

#include "screen_2d.h"

class SkyMotion {
public:
    static constexpr int ROWS = SCREEN_H;
    static constexpr int HISTORY = 16;   // frames of scroll kept per row

    // The picture behind of a game's frame: per row the layer that shows
    // most of it (-1: none), its scroll x (0..1023) and picture row y
    // (0..511), as nico::Scroll::rows
    void feed(uint64_t frame, const int32_t* back_rows);
    // Solves the motion of the frame fed last. camera: whether the world
    // camera's turn from the previous 3D frame to the one of this vblank is
    // known, as cam_dx, cam_dy sky pixels (x right, y down)
    void solve(bool camera, float cam_dx, float cam_dy);
    bool pending() const { return pending_; }

    // The texels for the shader: ROWS for x, then ROWS for y (layout above)
    const uint32_t* texels() const { return texels_; }
    struct Row {
        bool known = false;   // the row's layer was seen in the previous frame too
        int step = 0;         // the game's scroll step since the previous frame (pixels)
        float move = 0;       // how far the drawn position moved since then (sub-pixel)
        float offset = 0;     // drawn position at the frame minus the game's scroll
        float velocity = 0;   // pixels per vblank drawn in between
    };
    Row row(int y, int axis) const;

private:
    struct Track {
        int layer = -1;
        int last[2] = {0, 0};           // raw scroll of the previous frame
        int n = 0;                      // samples kept
        uint64_t frames[HISTORY];       // oldest first
        int32_t pos[HISTORY][2];        // unwrapped positions
        bool drawn = false;             // a, v hold the last motion solved
        double a[2] = {0, 0}, v[2] = {0, 0};
        uint64_t k = 0;                 // the frame a, v were solved for
        Row out[2];
    };
    void reset(Track& t);
    void solve_axis(Track& t, int axis, bool camera, float cam_v);
    Track rows_[ROWS];
    uint64_t frame_ = ~0ull;
    bool pending_ = false;
    uint32_t texels_[2 * ROWS] = {};
};
