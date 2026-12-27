// The two ways a game's own program (program.h) is played, as in the Nico
// games: the PC edition (a main menu, the picture with what the engine adds)
// and the arcade original (no main menu: the game from its attract, in the
// cabinet's 4:3 picture with nothing added). Each keeps its own picture in the
// settings' file; the sound, the controls and the guns are the same for both.
// No window, no game.
#pragma once
#include <string>

namespace viewer {

enum class Experience { Pc, Arcade };

// Whether a setting is of the picture's look, and so of one experience alone
// (not the screen's: its frame rate, its render scale). `arcade`: what it is
// in the arcade original where a player never said, but for the effects'
// (fx_*), which are nico::Extras' own: none of them, its 2D in square pixels
inline bool of_the_look(const std::string& id, int* arcade = nullptr) {
    static constexpr struct { const char* id; int arcade; } LOOK[] = {
        {"widest_picture", 0},      // 4:3
        {"msaa", 0},                // off: the board had none
        {"texture_filtering", 0},   // off: the board's own sharp textures
        {"hd_textures", 0},
        {"hd_screen", 0},
    };
    for (const auto& l : LOOK)
        if (id == l.id) {
            if (arcade) *arcade = l.arcade;
            return true;
        }
    return id.rfind("fx_", 0) == 0;
}

// The name a setting is kept under in the settings' file
inline std::string kept_as(const std::string& id, Experience e) { return e == Experience::Arcade && of_the_look(id) ? "arcade_" + id : id; }

}   // namespace viewer
