// A game's calibration of the extras (nico::Look, frame/source.h), as the
// game has it compiled in: its src/video/look.h, which its own program
// compiles too and the editor writes (Game > Calibrate the effects). A game
// without one gets the strongest. Compiled inside the game's namespace.
#pragma once
#include "source.h"

#if __has_include("look.h")
#include "look.h"
inline nico::Look game_look() {
    nico::Look l;
    l.sun = look::SUN;
    return l;
}
#else
inline nico::Look game_look() { return {}; }
#endif
