// The engine's projects: for now a project is a game's folder, and one is
// open at a time. A game that is a module of its own says where its module
// is in a file of the engine's in its folder, nicoengine.toml (module =
// "build/nico_lw.dll"; not in its hub.toml, which NicoLauncher reads and
// where a key it does not know is an error); a game compiled into the
// engine is told by its program in the folder (viewer_main.cpp, game_in).
//
// The projects opened last are kept beside the program
// (NicoEngine-projects.txt), newest first, for the File menu and the start
// screen. What is here is text alone: no file is read, no game is known.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace viewer {

// The engine's file in a game's folder
constexpr const char* PROJECT_FILE = "nicoengine.toml";

// The module that file names (its key module, above any table), as written
// there: "" when it names none
std::string module_named(const std::string& text);

// A project opened before: its folder, and the game it was
struct Recent {
    std::string dir;
    std::string name;   // "" when not known
    bool operator==(const Recent&) const = default;
};

inline constexpr size_t RECENT_MOST = 10;

// The list of projects as its file has it (a folder a line, a tab and the
// game's name after it), and the file's text for a list
std::vector<Recent> read_recent(const std::string& text);
std::string write_recent(const std::vector<Recent>& list);

// The list after `opened` was opened: it first, no other line of its folder,
// RECENT_MOST at most
std::vector<Recent> recent_after(std::vector<Recent> list, const Recent& opened);

// Two of Windows' paths of the same folder: letters of either case, either
// slash, and a slash at the end or none
bool same_folder(const std::string& a, const std::string& b);

}   // namespace viewer
