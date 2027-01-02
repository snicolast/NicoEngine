// Which program this is: NicoEngine.exe (viewer/program.cpp), or a game's own
// program, the same one without the editor (cmake/nico_player.cmake writes
// its values). Every file of the viewer is compiled the same for both and
// asks here.
#pragma once

namespace viewer {

struct Program {
    const char* name;        // the window's title and its messages'
    const char* id;          // the window's class, as other programs find it
    // Where the settings, the controls and what the game itself keeps go, in the game's folder
    const char* save;
    const char* pipelines;   // the compiled pipelines' file, from the program's folder
    // A game's own program: the game of the folder it is in, from the start
    // to the end, with its frontend (frontend.h). No editor, no projects, no snapshots, no Mod
    bool player;
    const char* title = "";    // the game's title, as its main menu writes it without a logo
    const char* credit = "";   // a line about the game's makers, at the foot of the main menu
    bool debug = false;        // with the engine's own options (F1), card (Tab) and keys, for who develops it
    const char* year = "";     // the year of the arcade game, for the line under its logo
    const char* without = "";  // the settings its game has no use for, not among its options: their ids, a space between each
    bool smooth_delivery = false;   // the game's last frames wait their turn during Motion Smooth, not the newest alone
    // With Motion Smooth, in a player's program: how many pictures may wait for
    // the screen (2 or 3; 0: as many as the driver keeps), and whether the
    // motion goes on by the screen's refreshes (refresh_clock.h)
    int present_queue = 0;
    bool refresh_clock = false;
    // ... and, where either of those is on, whether the next picture is
    // recorded while the graphics card still draws the one before
    // (VkPresenter::set_in_flight)
    bool two_in_flight = false;
    const char* not_yet = "";  // the settings its game does nothing with yet, listed greyed: their ids, a space between each
};

extern const Program PROGRAM;

}   // namespace viewer
