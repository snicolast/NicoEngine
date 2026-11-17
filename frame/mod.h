// A Mod: what someone changed of a game, kept apart from the game. The game
// goes on making its frames as it always did; the Mod is laid over each one
// (apply) before it is looked at or drawn, so a change is there in a
// snapshot, in a frame the game is held on and in the game as it runs.
//
// So far a Mod is a list of edits to models, and an edit hides a model or
// moves it. A model is named by what it is (Model::id; on the Model 3 the
// address of its polygons), which is the same in every frame: an edit is to
// every copy of the model, wherever the game places one, as an edit to a
// mesh is to every instance of it. One copy alone cannot be named yet: a
// frame does not say which copy of the frame before one of its own is.
//
// Like the rest of this directory it knows no game and needs no window:
// tests/frame_test.cpp runs it by itself.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "nico_frame.h"

namespace nico {

// What a Mod does to a model
struct Edit {
    uint32_t id = 0;             // Model::id
    bool hidden = false;         // nothing of it is drawn
    float move[3] = {0, 0, 0};   // along its own x, y and z axes (Model::axes), in the frame's unit

    bool moved() const { return move[0] != 0 || move[1] != 0 || move[2] != 0; }
    bool none() const { return !hidden && !moved(); }
    bool operator==(const Edit& o) const {
        return id == o.id && hidden == o.hidden && move[0] == o.move[0] && move[1] == o.move[1] && move[2] == o.move[2];
    }
};

class Mod {
public:
    std::string game;   // the game it is for (Game::id), "": not said

    const std::vector<Edit>& edits() const { return edits_; }   // one a model at most, by id; none of them empty
    bool empty() const { return edits_.empty(); }
    const Edit* find(uint32_t id) const;   // nullptr: the model is as the game has it

    void hide(uint32_t id, bool hidden);
    void move(uint32_t id, const float by[3]);   // on top of what it was moved already
    void restore(uint32_t id);                   // as the game has it
    void clear() { edits_.clear(); }

    bool operator==(const Mod& o) const { return game == o.game && edits_ == o.edits_; }

private:
    Edit& at(uint32_t id);
    void tidy(uint32_t id);   // an edit that changes nothing is not kept
    std::vector<Edit> edits_;
};

// What `apply` does with a hidden model
enum class Hidden {
    Gone,     // its triangles shrunk to points: nothing of it is drawn, whoever draws the frame
    Marked,   // left as they are and the model marked (Model::hidden), for to_show to leave out or draw a trace of
};

// The Mod laid over a frame, whatever camera the frame is seen from (each
// model is moved along its own axes as they are in that frame). A hidden
// model keeps its place in the lists. Returns how many models of the frame
// it changed
size_t apply(const Mod& mod, Frame& frame, Hidden hidden = Hidden::Gone);

// A step in the frame's space as a move along a model's own axes (what
// Mod::move takes), and such a move back as a step in the frame's space
void along_axes(const Model& model, const float step[3], float move[3]);
void in_frame(const Model& model, const float move[3], float step[3]);

// A Mod as text, a line an edit:
//   nico mod 1
//   game sr2
//   hide 0x1A2B3C
//   move 0x1A2B3C 0.5 0 -2
// (# starts a comment). Nothing of a game is in it: it can be shared
std::string mod_text(const Mod& mod);
// false with the reason in `error` (a line that is not understood: the file
// may be of a later version, and is better left alone), and `mod` is left as it was
bool mod_from_text(const std::string& text, Mod& mod, std::string& error);

enum class ModFile { Read, Missing, Bad };
// Bad: it is there and cannot be read or understood (`error` says why)
ModFile load_mod(const std::string& path, Mod& mod, std::string& error);
bool save_mod(const std::string& path, const Mod& mod);

// The Mod as it was before each change, to go back to and forth again
class History {
public:
    void before(const Mod& mod);   // just before a change to it
    bool undo(Mod& mod);           // false: nothing to undo
    bool redo(Mod& mod);
    void clear() { past_.clear(), future_.clear(); }

private:
    std::vector<Mod> past_, future_;
};

}   // namespace nico
