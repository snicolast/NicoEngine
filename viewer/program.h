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
    // to the end. No editor, no projects, no snapshots, no Mod
    bool player;
};

extern const Program PROGRAM;

}   // namespace viewer
