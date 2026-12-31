// The mouse's arrow over the program's window: who moves about the menus, a pad
// or the hand on the mouse and the keys, and whether the arrow is seen. A game
// aimed at the picture has a sight there, its own or the engine's: never both.
#pragma once
#include "controls.h"
#include <cstdlib>
#include <iterator>

namespace viewer {

class Pointer {
public:
    // Each picture, the window in front: every pad's buttons and sticks as one,
    // where the arrow is on the screen and whether a button of the mouse is held
    void look(const nico::Pad& pad, int x, int y, bool button) {
        // (a stick or a trigger once it goes past half way, not while it is held there)
        const float ways[] = {-pad.stick[0][0], pad.stick[0][0], -pad.stick[0][1], pad.stick[0][1], -pad.stick[1][0], pad.stick[1][0],
                              -pad.stick[1][1], pad.stick[1][1], pad.trigger[0], pad.trigger[1]};
        bool used = false;
        for (const bool pressed : pad.pressed) used |= pressed;
        for (size_t i = 0; i < std::size(ways); i++) {
            const bool is = ways[i] > 0.6f;
            used |= is && !was_[i];
            was_[i] = is;
        }
        // (a knock on the desk is no hand on the mouse)
        const bool moved = std::abs(x - x_) >= MOVED || std::abs(y - y_) >= MOVED;
        if (used) by_pad_ = true;
        else if (seen_ && (moved || button)) by_pad_ = false;
        if (moved || used || !seen_) x_ = x, y_ = y;
        seen_ = true;
    }
    void key() { by_pad_ = false; }          // a key of the keyboard
    bool by_pad() const { return by_pad_; }  // what was used last is a pad: its buttons are the menus' help, and the arrow is not seen in them

    struct Now {
        bool splash = false;       // the first pictures of a game's program
        bool marks = false;        // several mice, each with a mark of its own (Gun test)
        bool menus = false;        // a menu is open
        bool plays = false;        // the game goes
        bool panels = false;       // ...with the editor's panels round it, or the inspector's over it
        bool on_picture = false;   // the arrow is on the picture, not on those
        bool aimed = false;        // the game is aimed at the picture
        bool player = false;       // a game's own program: nothing in it is the arrow's but the menus
    };
    bool shown(const Now& n) const {
        if (n.splash || n.marks) return false;
        if (n.menus) return !by_pad_;
        if (!n.plays) return true;
        if (n.panels && !n.on_picture) return true;
        return !n.aimed && !n.player;
    }

private:
    static constexpr int MOVED = 3;
    bool by_pad_ = false, seen_ = false, was_[10] = {};
    int x_ = 0, y_ = 0;
};

}   // namespace viewer
