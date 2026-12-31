// The game itself in the viewer: the one in hand as a program that can run,
// before it is started (for what a player may set of it, and the menu's pages
// about its devices) and once F5 has started it, going or held. A game is
// started once in a run of the program (nico::Live): ended before then, when
// its project closes, its thread stands still until the program ends, and it
// cannot be started again until the next run.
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
    // The game ran in this run of the program and was ended: it cannot be started again
    bool ended(const nico::Game* game) const;
    // A game was started in this run, ended or not: its thread is left behind when the program ends
    bool any_ran() const { return live_ || !ended_.empty(); }
    // Going (with the keyboard the cabinet's), or held
    bool playing() const { return playing_; }
    // The frame in hand is the game's (not a snapshot opened while it is held)
    bool on_frame() const { return on_frame_; }
    // It has shown a frame (it goes through its power-on tests unseen first),
    // since the last begin()
    bool seen() const { return seen_; }
    // PLAY in the main menu: a game that begins by itself goes to its
    // player's first choice, unseen (nico::Live's begin_game()). One that
    // does not is shown as it is
    void begin();
    // Such a game goes on: from that first choice until its game over
    bool in_game() const { return live_ && live_->in_game(); }
    // The main menu from a game half way: the game goes back to where it was
    // before that one began (nico::Live's go_home()), unseen, while the menu
    // is up already. false: it cannot
    bool go_home();
    // ... and it is not there yet (a begin() meanwhile waits for it)
    bool going_home() const { return going_home_; }
    // Each picture: whether it is there
    void step();
    // The game's folder, the current one for as long as it runs
    const std::string& dir() const { return dir_; }

    // F5 the first time: the game starts, held, with the pack in `textures`
    // (for a renderer that keeps `slots` pictures at most), its own files in
    // `data_dir`, what it keeps in `save_dir`. NoProgram: this build has none
    // of it; Failed: the reason in `error`; Ended: it ran in this run and was
    // ended (ended()). Nothing is started but in the first case
    enum class Start { Started, NoProgram, Failed, Ended };
    Start start(const std::string& game_dir, const std::string& textures, uint32_t slots, const std::string& data_dir,
                const std::string& save_dir, float wide, nico::Devices* devices, std::string& error);
    // Going on (true) or held (false). Going, the frames are the game's
    void go(bool on);
    // The menu opened over the game going (it stands still under it) or closed
    void under_menu(bool open);
    // A snapshot opened while the game is held: the frame in hand is no longer the game's
    void leave_frame() { on_frame_ = false; }
    // The next frame the game made, if there is one: made with `pack`, the
    // renderer's light, and the whole of its memory held (whole: 0 as the
    // game draws it, 1 all of it, 2 and what it turned off). Its pack's
    // pictures in `images`. false: `out` is left as it was
    bool frame(nico::PackUse pack, nico::Lighting lit, int whole, bool smooth, nico::Frame& out, std::vector<nico::Image>& images);
    // A game made for what a player may set and never started lets go of the devices
    nico::Live* spare() const { return spare_.get(); }
    void drop_spare();
    // Before the program ends: a game started stops, and what it keeps is written
    void stop();
    // The game started ends before the program does (its project closes):
    // it stops as above, and is kept as it is, never made anew (its module,
    // whose code its thread is parked in, stays loaded)
    void end();

private:
    std::unique_ptr<nico::Live> make() const;

    const nico::Game* game_ = nullptr;
    nico::GameModule* module_ = nullptr;   // the module the game is of (nullptr: compiled in)
    std::unique_ptr<nico::Live> live_;    // started
    std::unique_ptr<nico::Live> spare_;   // before it is started: F5 starts this one
    std::vector<std::unique_ptr<nico::Live>> ended_;   // started and ended: left as they are until the program ends
    std::vector<std::string> ended_ids_;               // the games they are of
    std::string dir_;
    std::string id_;   // of the game started
    bool smooth_delivery_ = false;
    bool playing_ = false, on_frame_ = false, seen_ = false;
    bool going_home_ = false, begins_there_ = false;
};

}   // namespace viewer
