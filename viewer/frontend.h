// The frontend of a game's own program (program.h), what its player sees
// around the game: the maker's splash, the main menu (play, options, quit),
// the wait until the game has a picture (for a game that begins by itself,
// its player's first choice), the main menu again once such a game is over,
// and the pause menu (Esc, a player's MENU button, a pad's START in the game
// or its two sticks), the game standing still under it. The options are
// nico::Menu's (settings.h), opened from either menu over it.
//
// Here is which screen is up, what its entries are and what the keys, a
// click and a pad do; how it is drawn is frontend_draw.cpp's. No window, no
// game.
#pragma once
#include <span>

#include "controls.h"

namespace viewer {

class Frontend {
public:
    // Restart: over the paused game, once the other experience was chosen
    enum class Screen { None, Splash, Main, Loading, Pause, Restart };
    enum class Key { Up, Down, Accept, Back };
    // What is asked of the program. Hurry: the splash to end now
    enum class Does { Nothing, Hurry, Play, Resume, Options, MainMenu, Restore, PcEdition, Restart, Quit };

    struct Entry {
        Does does;
        const char* name;
        const char* about;   // a line under it while it is the chosen one
        bool minor = false;  // smaller, apart under the others
    };

    Screen screen() const { return screen_; }
    bool is_open() const { return screen_ != Screen::None; }
    // A screen of its own, the game not in sight behind it
    bool covers() const { return is_open() && screen_ != Screen::Pause && screen_ != Screen::Restart; }
    void open(Screen screen) { screen_ = screen, row_ = 0; }
    void close() { screen_ = Screen::None; }
    // It opened by itself (a game over): what the player still presses for the
    // game chooses nothing for this long. Each picture: step()
    void rest(float seconds) { rests_ = seconds; }
    void step(float dt) { rests_ = rests_ > dt ? rests_ - dt : 0; }

    // The arcade original (experience.h): there is no main menu to go to, nor back to
    bool arcade = false;

    std::span<const Entry> entries() const {
        static constexpr Entry MAIN[] = {{Does::Play, "PLAY", "Start a game"},
                                         {Does::Options, "OPTIONS", "Picture, sound and controls"},
                                         {Does::Quit, "QUIT", "Close the game"}};
        static constexpr Entry PAUSE[] = {{Does::Resume, "CONTINUE", "Back to the game"},
                                          {Does::Options, "SETTINGS", "Picture, sound and controls"},
                                          {Does::MainMenu, "MAIN MENU", "This game ends"},
                                          {Does::Quit, "QUIT", "Close the game"}};
        static constexpr Entry ARCADE_PAUSE[] = {PAUSE[0], PAUSE[1], PAUSE[3],
                                                 {Does::Restore, "RESTORE ORIGINAL", "The arcade's own picture, without what was changed", true},
                                                 {Does::PcEdition, "BACK TO PC EDITION", "The main menu and the new graphics", true}};
        static constexpr Entry RESTART[] = {{Does::Restart, "RESTART NOW", "This game ends"}, {Does::Nothing, "LATER", "This game goes on"}};
        if (screen_ == Screen::Main) return MAIN;
        if (screen_ == Screen::Pause) return arcade ? std::span<const Entry>(ARCADE_PAUSE) : std::span<const Entry>(PAUSE);
        if (screen_ == Screen::Restart) return RESTART;
        return {};
    }
    int row() const { return row_; }
    // The pointer on an entry
    void point(int row) {
        if (row >= 0 && row < int(entries().size())) row_ = row;
    }

    Does key(Key k) {
        if (rests_ > 0) return Does::Nothing;
        const int rows = int(entries().size());
        switch (screen_) {
        case Screen::None: return Does::Nothing;
        case Screen::Splash: return k == Key::Accept || k == Key::Back ? Does::Hurry : Does::Nothing;
        case Screen::Loading:   // (given up: the game goes on starting behind the menu)
            if (k == Key::Back && !arcade) open(Screen::Main);
            return Does::Nothing;
        case Screen::Main: case Screen::Pause: case Screen::Restart: break;
        }
        switch (k) {
        case Key::Up: row_ = (row_ + rows - 1) % rows; break;
        case Key::Down: row_ = (row_ + 1) % rows; break;
        case Key::Accept: return take(row_);
        case Key::Back:   // (never the way out of the program)
            if (screen_ == Screen::Pause) return take(0);
            if (screen_ == Screen::Restart) return take(1);
            break;
        }
        return Does::Nothing;
    }
    // An entry accepted, or clicked
    Does take(int row) {
        if (rests_ > 0 || row < 0 || row >= int(entries().size())) return Does::Nothing;
        row_ = row;
        const Does does = entries()[size_t(row)].does;
        if (does == Does::Play) open(Screen::Loading);
        if (does == Does::Resume) close();
        if (does == Does::PcEdition) open(Screen::Restart);
        else if (screen_ == Screen::Restart && does == Does::Nothing) open(Screen::Pause);
        return does;
    }
    // Each picture: PLAY was chosen and the game has a picture now. The frontend is closed by then
    bool loaded(bool game_seen) {
        if (screen_ != Screen::Loading || !game_seen) return false;
        close();
        return true;
    }
    // A pad, read every picture, open or not (a stick held as it opens moves
    // nothing until it is let go). A and B where the pad prints them, as Menu's.
    // START, which paused the game, goes on with it whatever is chosen
    Does pad(const nico::Pad& p) {
        const bool stick[2] = {p.stick[0][1] < -0.6f, p.stick[0][1] > 0.6f};
        const bool went[2] = {stick[0] && !stick_was_[0], stick[1] && !stick_was_[1]};
        stick_was_[0] = stick[0], stick_was_[1] = stick[1];
        if (!is_open()) return Does::Nothing;
        if (p.pressed[nico::Pad::Up] || went[0]) key(Key::Up);
        if (p.pressed[nico::Pad::Down] || went[1]) key(Key::Down);
        if (p.pressed[p.nintendo ? nico::Pad::South : nico::Pad::East]) return key(Key::Back);
        if (p.pressed[nico::Pad::Start] && !covers()) return key(Key::Back);
        if (p.pressed[p.nintendo ? nico::Pad::East : nico::Pad::South] || p.pressed[nico::Pad::Start]) return key(Key::Accept);
        return Does::Nothing;
    }

private:
    Screen screen_ = Screen::None;
    int row_ = 0;
    float rests_ = 0;   // seconds
    bool stick_was_[2] = {false, false};
};

}   // namespace viewer
