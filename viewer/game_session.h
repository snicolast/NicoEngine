// The game itself in the viewer: the one in hand as a program that can run,
// before it is started (for what a player may set of it, and the menu's pages
// about its devices) and once F5 has started it, going or held. It runs
// until the program ends (nico::Live: a game is started once).
//
// The viewer asks this for the game and tells it what F5, the menu and the
// window do; what it shows and how is the viewer's. The game is a module the
// engine loaded (host/game_module.h), which makes it through its table, or
// one compiled in (nico_live()). No game is named in it.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "game_module.h"
#include "source.h"

namespace viewer {

class GameSession {
public:
    // The game in hand from now on (nullptr: none), of `module` when it is a
    // module's (which outlives what is made of it): a spare one of the game
    // that was in hand goes. (A game started stays: one game's folder at a time)
    void use(const nico::Game* game, nico::GameModule* module = nullptr);
    // The game in hand as one that can run, started or not: nullptr when this
    // build has no program of it
    nico::Live* live();
    // The game started, nullptr before F5 started it
    nico::Live* running() const { return live_.get(); }
    bool started() const { return live_ != nullptr; }
    // F5 can start the game in hand, or it is started already
    bool can_run() const;
    // Going (with the keyboard the cabinet's), or held
    bool playing() const { return playing_; }
    // The frame in hand is the game's (not a snapshot opened while it is held)
    bool on_frame() const { return on_frame_; }
    // It has shown a frame (it goes through its power-on tests unseen first)
    bool seen() const { return seen_; }
    // The game's folder, the current one for as long as it runs
    const std::string& dir() const { return dir_; }

    // F5 the first time: the game starts, held, with the pack in `textures`
    // (for a renderer that keeps `slots` pictures at most), its own files in
    // `data_dir`, what it keeps in `save_dir`. NoProgram: this build has none
    // of it; Failed: the reason in `error`. Nothing is started either way
    enum class Start { Started, NoProgram, Failed };
    Start start(const std::string& game_dir, const std::string& textures, uint32_t slots, const std::string& data_dir,
                const std::string& save_dir, float wide, nico::Devices* devices, std::string& error);
    // Going on (true) or held (false). Going, the frames are the game's
    void go(bool on);
    // The menu opened over the game going (it stands still under it) or closed
    void under_menu(bool open);
    // A snapshot opened while the game is held: the frame in hand is no longer the game's
    void leave_frame() { on_frame_ = false; }
    // The newest frame the game made, if there is one: made with `pack`, the
    // renderer's light, and the whole of its memory held (whole: 0 as the
    // game draws it, 1 all of it, 2 and what it turned off). Its pack's
    // pictures in `images`. false: `out` is left as it was
    bool frame(nico::PackUse pack, nico::Lighting lit, int whole, nico::Frame& out, std::vector<nico::Image>& images);
    // A game made for what a player may set and never started lets go of the devices
    nico::Live* spare() const { return spare_.get(); }
    void drop_spare();
    // Before the program ends: a game started stops, and what it keeps is written
    void stop();

private:
    std::unique_ptr<nico::Live> make() const;

    const nico::Game* game_ = nullptr;
    nico::GameModule* module_ = nullptr;   // the module the game is of (nullptr: compiled in)
    std::unique_ptr<nico::Live> live_;    // started
    std::unique_ptr<nico::Live> spare_;   // before it is started: F5 starts this one
    std::string dir_;
    bool playing_ = false, on_frame_ = false, seen_ = false;
};

}   // namespace viewer
