// The pictures of a pad's buttons, as the menus' help draws them while a pad
// drives them: an Xbox pad's (ElDuderino's, CC0) and a PlayStation pad's,
// drawn for the ports from them (res/pad and its README). PNG files kept
// inside the program (CMakeLists.txt embeds them)
#pragma once
#include "settings.h"

namespace nico {

struct PadIcon {
    const unsigned char* png = nullptr;   // nullptr: none
    unsigned size = 0;
};

// A pad's input (Pad::Button, then its two triggers) as such a pad has it
// marked. None for the d-pad (a menu writes its name) and for anything else
PadIcon pad_icon(int input, PadStyle style);

}   // namespace nico
