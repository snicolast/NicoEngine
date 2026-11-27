// Editing the Mod of the game in hand (frame/mod.h) from the viewer: the
// selected model hidden, moved, turned, scaled, named or put back as the game
// has it, to the selected copy alone or to every copy (C), each change one
// step of the undo and written to the Mod's file at once.
//
// What is edited is the viewer's (the frame in hand, the selected model) and
// so is what it shows and says: it is asked through Host. No window and no
// game are needed: tests/mod_editing_test.cpp runs it by itself.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "mod.h"
#include "nico_frame.h"

namespace viewer {

class ModEditing {
public:
    // What editing needs of whoever shows the frame
    struct Host {
        virtual ~Host() = default;
        // The frame in hand as the game made it (no Mod laid over it), and
        // the model of it selected (-1: none)
        virtual const nico::Frame& frame() const = 0;
        virtual int selected() const = 0;
        // A line for the person (`warning`: something could not be done)
        virtual void say(const std::string& what, bool warning) = 0;
        // Before an edit: the frame on screen made with the Mod as it is now
        // (lay_over), at once. `turned_on`: the Mod was off until now
        virtual void up_to_date(bool turned_on) = 0;
        // After each change to the Mod: the frame on screen made again with it
        virtual void changed() = 0;
    };
    explicit ModEditing(Host& host) : host_(host) {}

    // The Mod of the game `game` (Game::id) from its file: none there yet is
    // an empty Mod, written at the first edit. Bad (`error` says why): it is
    // left alone, and nothing can be edited until it is put right or deleted
    nico::ModFile load(const std::string& path, const std::string& game, std::string& error);

    const nico::Mod& mod() const { return mod_; }
    const std::string& path() const { return path_; }
    bool bad() const { return bad_; }
    // Off: the frames as the game makes them, to compare (M)
    bool on() const { return on_; }
    void toggle_on() { on_ = !on_; }
    // An edit is to the selected copy alone (C: to every copy of the model)
    bool one_copy() const { return one_copy_; }
    void toggle_one_copy() { one_copy_ = !one_copy_; }

    // The Mod laid over the frame about to be shown (when it is on), each
    // hidden model marked. For each model of it, which of the Mod's edits is
    // to that copy alone (own)
    void lay_over(nico::Frame& seen);
    const std::vector<int>& own() const { return own_; }
    // The Mod's edit to the selected copy alone, if it has one
    const nico::Edit* own_edit() const;
    // How many of a model the frame in hand has
    size_t copies(uint32_t id) const;

    // Del: the selected model hidden, or shown again
    void hide_selected();
    // Backspace: the selected model as the game has it. The copy's own edit,
    // or the one to every copy (C says which first)
    void restore_selected();
    // An Entity of the Scene put back as the game has it, by its edit
    void restore(const nico::Which& it);
    // Ctrl+Backspace: no Mod, everything as the game has it (Ctrl+Z brings it back)
    void clear();
    // Ctrl+Z, Ctrl+Y: the Mod as it was before the last change, and forth again
    void undo(bool again);
    // The selected model named: an Entity of the Scene from now on, changed
    // or not. No name: just its changes (none: the Mod forgets it)
    void name_selected(const std::string& name);

    // The arrows held: the move of the selected model begun (false: it
    // cannot be; already begun: true), then moved `by` that much more along
    // its own axes (Mod::move) as often as they are held. It is one change,
    // said and kept, when they are let go (end_move)
    bool moving() const { return moving_; }
    bool begin_move();
    void move(const float by[3]);
    void end_move();

    // A change to the selected model's Transform, from the Inspector or the
    // gizmo, as one step of the undo: begun (false: it cannot be; `it`: what
    // it goes to), placed as often as the drag goes, and done
    bool begin_transform(nico::Which& it);
    void place(const nico::Which& it, const float move[3], const float turn[3], const float scale[3]);
    void end_transform(const nico::Which& it);

private:
    const nico::Model* selected() const;
    bool which(nico::Which& it);
    bool can_edit();
    void edited(const std::string& what);

    Host& host_;
    nico::Mod mod_;
    nico::History history_;
    std::string path_;
    bool on_ = true, bad_ = false, one_copy_ = true;
    std::vector<int> own_;
    nico::Which moving_which_;
    bool moving_ = false;
};

}   // namespace viewer
