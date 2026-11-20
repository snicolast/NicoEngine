// A Mod: what someone changed of a game, kept apart from the game. The game
// goes on making its frames as it always did; the Mod is laid over each one
// (apply) before it is looked at or drawn, so a change is there in a
// snapshot, in a frame the game is held on and in the game as it runs.
//
// So far a Mod is a list of edits to models, and an edit hides a model or
// moves it. A model is named by what it is (Model::id; on the Model 3 the
// address of its polygons), which is the same in every frame: such an edit
// is to every copy of the model, wherever the game places one, as an edit to
// a mesh is to every instance of it.
//
// An edit can also be to one copy alone. A frame does not say which copy of
// the frame before one of its own is, and the game's camera is not known in
// the world well enough to tell by where a copy is. So a copy is named by
// what stands around it: where a dozen other models are from it, along the
// world's axes (around). In each frame the copy of the model that has
// models at most of those places is the one (apply). Where the copies of a
// model stand all alike (a row of posts and nothing else), one cannot be
// told from another, and only every copy can be edited.
//
// Like the rest of this directory it knows no game and needs no window:
// tests/frame_test.cpp runs it by itself.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "nico_frame.h"

namespace nico {

// Where another model is from a copy of a model: along the world's x, up
// and z axes (View::world_axes), in the frame's unit
struct Spot {
    float at[3] = {0, 0, 0};
    bool operator==(const Spot& o) const { return at[0] == o.at[0] && at[1] == o.at[1] && at[2] == o.at[2]; }
};

// What an edit is to: every copy of a model, or one
struct Which {
    uint32_t id = 0;            // Model::id
    std::vector<Spot> around;   // none: every copy. Or the copy that has a model at each of these places (around)

    Which() = default;
    Which(uint32_t model) : id(model) {}   // every copy of it
    Which(uint32_t model, std::vector<Spot> spots) : id(model), around(std::move(spots)) {}
    bool one() const { return !around.empty(); }
    bool operator==(const Which& o) const { return id == o.id && around == o.around; }
};

// A turn as Edit::turn has it (degrees about x, y and z: z first, then x,
// then y) as a matrix of rows, and back (x within a quarter round either way)
void turn_matrix(const float degrees[3], double r[9]);
void turn_degrees(const double r[9], float degrees[3]);
// A turn, then `by` degrees more about its own `axis` (0 x, 1 y, 2 z) as it is turned
void turn_more(const float degrees[3], int axis, float by, float out[3]);

// What a Mod does to it: an Entity of the Scene the editor shows, with its
// Components (a name; Transform: moved, turned, scaled; Visible)
struct Edit : Which {
    std::string name;             // what the person called it ("": none given)
    bool hidden = false;          // nothing of it is drawn
    float move[3] = {0, 0, 0};    // along its own x, y and z axes as the game has them (Model::axes), in the frame's unit
    // Turned about its own origin, in degrees about its own axes: z, then x,
    // then y (as Unity), and scaled along them, before it is moved. Its axes
    // are left as the game has them: a move is along those
    float turn[3] = {0, 0, 0};
    float scale[3] = {1, 1, 1};

    bool moved() const { return move[0] != 0 || move[1] != 0 || move[2] != 0; }
    bool turned() const { return turn[0] != 0 || turn[1] != 0 || turn[2] != 0; }
    bool scaled() const { return scale[0] != 1 || scale[1] != 1 || scale[2] != 1; }
    bool shaped() const { return turned() || scaled(); }   // its triangles change, not only where they are
    bool none() const { return name.empty() && !hidden && !moved() && !shaped(); }
    bool operator==(const Edit& o) const {
        for (int i = 0; i < 3; i++)
            if (move[i] != o.move[i] || turn[i] != o.turn[i] || scale[i] != o.scale[i]) return false;
        return Which::operator==(o) && name == o.name && hidden == o.hidden;
    }
};

class Mod {
public:
    std::string game;   // the game it is for (Game::id), "": not said

    // By id, a model's edit to every copy before its edits to one; one at
    // most to each, and none that changes nothing
    const std::vector<Edit>& edits() const { return edits_; }
    bool empty() const { return edits_.empty(); }
    bool copies() const;                        // some edit is to one copy alone
    const Edit* find(const Which& which) const;   // nullptr: no edit is to just that

    void hide(const Which& which, bool hidden);
    void move(const Which& which, const float by[3]);   // on top of what it was moved already
    // Its Transform as a whole: where it is moved, how turned and scaled
    // (a scale is kept between 0.001 and 1000)
    void place(const Which& which, const float move[3], const float turn[3], const float scale[3]);
    // Its name in the Scene ("": none; a '#' or the end of a line is left out)
    void name(const Which& which, const std::string& name);
    void restore(const Which& which);                   // as the game has it
    void clear() { edits_.clear(); }

    bool operator==(const Mod& o) const { return game == o.game && edits_ == o.edits_; }

private:
    Edit& at(const Which& which);
    void tidy(const Which& which);   // an edit that changes nothing is not kept
    std::vector<Edit> edits_;
};

// What `apply` does with a hidden model
enum class Hidden {
    Gone,     // its triangles shrunk to points: nothing of it is drawn, whoever draws the frame
    Marked,   // left as they are and the model marked (Model::hidden), for to_show to leave out or draw a trace of
};

// The Mod laid over a frame, whatever camera the frame is seen from (each
// model is moved along its own axes as they are in that frame). A model
// with an edit to every copy and one to itself alone has both: hidden by
// either, moved by the two. A hidden model keeps its place in the lists.
// Returns how many models of the frame it changed. `own`: for each model of
// the frame, which of Mod::edits() is to that copy alone (-1: none)
size_t apply(const Mod& mod, Frame& frame, Hidden hidden = Hidden::Gone, std::vector<int>* own = nullptr);

// Whether a model is somewhere a copy can be told by what is around it: in
// a view of the world whose axes the adapter knows
bool placed(const Frame& frame, size_t model);
// What names one copy of a model, for Which: where the models around it are
// from it. The frame as the game made it, from any camera (not one a Mod
// has moved models of). Empty: it cannot be told from the other copies of
// the model there (they stand alike, or too little stands around it), or it
// is not `placed`
std::vector<Spot> around(const Frame& frame, size_t model);

// A step in the frame's space as a move along a model's own axes (what
// Mod::move takes), and such a move back as a step in the frame's space
void along_axes(const Model& model, const float step[3], float move[3]);
void in_frame(const Model& model, const float move[3], float step[3]);

// A Mod as text, a line an edit:
//   nico mod 1
//   game sr2
//   hide 0x1A2B3C
//   move 0x1A2B3C 0.5 0 -2
//   turn 0x1A2B3C 0 90 0             (version 3, as the two below)
//   scale 0x1A2B3C 1 2 1
//   name 0x1A2B3C Cone at the third bend
// and, with edits to one copy alone (then it says `nico mod 2`), a block a copy:
//   one 0x1A2B3C
//   by 1.5 0 -2.25        (a Spot of it, a line each)
//   by -3 0.125 4
//   hide
//   move 0.5 0 -2
//   turn 0 45 0
//   scale 2 2 2
//   name The left one
// (# starts a comment). Nothing of a game is in it: it can be shared. A
// name, a turn or a scale makes it `nico mod 3`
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
    // A change begun (before) that left the Mod as it was: no step of the
    // undo after all. true: so it was, and the step is gone
    bool forget(const Mod& mod);
    void clear() { past_.clear(), future_.clear(); }

private:
    std::vector<Mod> past_, future_;
};

}   // namespace nico
