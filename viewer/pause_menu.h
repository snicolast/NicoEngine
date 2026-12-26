// The pause menu of a game's own program (program.h): Esc, a player's MENU
// button or a pad's two sticks open it, the game standing still under it:
// continue, the options, or exit the game. Here is what its keys and a pad do;
// how it is drawn is picture_overlays.cpp's (Viewer::draw_pause). No window,
// no game.
#pragma once
#include "controls.h"

namespace viewer {

class PauseMenu {
public:
    enum Row { Resume, Options, Exit, ROWS };
    enum class Key { Up, Down, Accept, Back };

    void open() { open_ = true, row_ = Resume; }
    void close() { open_ = false; }
    bool is_open() const { return open_; }
    int row() const { return row_; }
    void point(int row) {
        if (row >= 0 && row < ROWS) row_ = row;
    }

    // What the key asks for (-1: nothing but the menu itself): a row accepted,
    // or Back, which goes on with the game. The menu is closed by then
    int key(Key k) {
        if (!open_) return -1;
        switch (k) {
        case Key::Up: row_ = (row_ + ROWS - 1) % ROWS; return -1;
        case Key::Down: row_ = (row_ + 1) % ROWS; return -1;
        case Key::Accept: return take(row_);
        case Key::Back: return take(Resume);
        }
        return -1;
    }
    // A row clicked
    int take(int row) {
        open_ = false;
        return row;
    }
    // A pad, read every picture, open or not (a stick held as it opens moves
    // nothing until it is let go). A and B where the pad prints them, as Menu's
    int pad(const nico::Pad& p) {
        const bool stick[2] = {p.stick[0][1] < -0.6f, p.stick[0][1] > 0.6f};
        const bool went[2] = {stick[0] && !stick_was_[0], stick[1] && !stick_was_[1]};
        stick_was_[0] = stick[0], stick_was_[1] = stick[1];
        if (!open_) return -1;
        if (p.pressed[nico::Pad::Up] || went[0]) key(Key::Up);
        if (p.pressed[nico::Pad::Down] || went[1]) key(Key::Down);
        if (p.pressed[p.nintendo ? nico::Pad::South : nico::Pad::East]) return key(Key::Back);
        if (p.pressed[p.nintendo ? nico::Pad::East : nico::Pad::South]) return key(Key::Accept);
        return -1;
    }

private:
    bool open_ = false;
    int row_ = Resume;
    bool stick_was_[2] = {false, false};
};

}   // namespace viewer
