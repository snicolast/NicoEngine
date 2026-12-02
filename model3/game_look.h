// A game's calibration of the extras (nico::Look, frame/source.h), as the
// game has it compiled in: its src/video/look.h, which its own program
// compiles too and the editor writes (Game > Calibrate the effects). A game
// without one gets the strongest. Compiled inside the game's namespace.
#pragma once
#include "source.h"

#if __has_include("look.h")
#include "look.h"
// A look.h written before a value existed lacks it: the name is then found
// here, one namespace out, instead of in the game's look (plain name lookup,
// innermost first), and that value is the engine's default
namespace look_missing {
constexpr float SELF_LIT = nico::Look{}.self_lit;
}
namespace look::as_read {
using namespace look_missing;
constexpr float self_lit = SELF_LIT;
}   // namespace look::as_read
inline nico::Look game_look() {
    nico::Look l;
    l.sun = look::SUN;
    l.self_lit = look::as_read::self_lit;
    return l;
}
#else
inline nico::Look game_look() { return {}; }
#endif
