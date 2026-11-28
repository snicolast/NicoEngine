// The renderer's switches: debugging aids and ways to compare a change with
// what was there before, read from the environment. One table of them
// (switches.cpp), each named NICO_<what> after what it does, never after a
// game (docs/GAME_API.md, rule 7). The names they had when the renderer was
// a game's (SR2_*, LW_*) are still read, with a line in the console saying
// the new one, and go away later
#pragma once
#include <vector>

namespace nico {

struct Switch {
    const char* name;      // NICO_...
    const char* was;       // the old name ("": none); a second after a comma
    const char* about;     // what it does, and what its value is
};

// Every switch of the renderer, in the order the table has them
const std::vector<Switch>& switches();

// A switch's text from the environment: its NICO_ name, else its old one;
// nullptr when neither is set. `name` is one of the table's
const char* env(const char* name);

}  // namespace nico
