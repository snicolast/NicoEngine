// The viewer's commands: what each key, menu item, chip and button of the
// viewer does, written once. A key finds its command here (find), a menu item
// or a button runs the command by its name (Viewer::run in viewer_main.cpp),
// and the help window, the menus' shortcuts and the keys the options may not
// give to a control (the ones the viewer keeps while a game plays) are read
// from this table, so they cannot say something else than what the keys do.
//
// What a command does is the viewer's (Viewer::run); what is here is how it
// is reached and how it is told. No game is in it.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace viewer {

enum class Cmd : uint8_t {
    // Camera
    Wider, Narrower, GameCamera, Focus,
    // Models
    LetGo, ToolSelect, ToolMove, ToolTurn, ToolScale, Pivot, Hide, OneCopy, Restore, ClearMod, Undo, Redo, ModOn, SaveTextures,
    // View
    ShadeNormal, ShadeFlat, ShadeWire, ShadeNext, Culled, Hud, Backdrop, Pack, Viewport, Whole, Objects, Width, FullScreen, Shot, SmoothCheck, LookBack,
    // Program
    Play, Hold, Options, Editor, PlayPlace, Panel, Open, OpenProject,
    None,   // (a line of the help with no key of its own: the mouse's)
};

// When a command's key works
enum Flag : uint8_t {
    Frame = 1u << 0,     // on a held frame or a snapshot
    Game = 1u << 1,      // while the game plays: the viewer keeps that key from it
    Repeats = 1u << 2,   // again and again while the key is held
    Window = 1u << 3,    // the window's own (full screen): the viewer leaves the key to it
    Player = 1u << 4,    // while the game plays in its own program (program.h) too: the others are the editor's
    Debug = 1u << 5,     // ...only when that program was built for who develops it (Program::debug)
};

// A key with what must be held with it
enum Mods : uint8_t { NoMods = 0, Ctrl = 1u << 0, Shift = 1u << 1 };

struct Binding {
    uint16_t vk = 0;   // Windows' virtual key; 0: none
    uint8_t mods = NoMods;
};

struct Command {
    Cmd cmd;
    const char* keys;        // as the help and the menus show them: "Ctrl+Z"
    Binding binding[2];      // the keys that run it (a second one: the keypad's, or another way)
    uint8_t flags;
    const char* group;       // the help's table it is in
    const char* help;        // what it does, as the help says it
    const char* in_game;     // what its key does while the game plays, as the options say it (Game)
};

// Every command and line of the help, in the help's order
std::span<const Command> commands();

// The command a key runs, with Ctrl and Shift as they are held, on a held
// frame or while the game plays (`playing`); nullptr: none. A key that needs
// Ctrl or Shift wins over the same key alone (Ctrl+Backspace over Backspace);
// a key alone runs whatever else is held (Shift, Ctrl fly slower or faster).
// `player`: in a game's own program, only the commands it has (`debug`: one
// built for who develops it)
const Command* find(unsigned vk, bool ctrl, bool shift, bool playing, bool player = false, bool debug = false);
bool kept_by_player(const Command& c, bool debug);

// Only the way the picture is looked at (the HUD, the shading, the camera),
// nothing of the models: these work while the geometry is inspected (F8) too.
// The camera's are the editor's, not a game's own program's
bool looks_only(Cmd cmd, bool player);

// A command's keys as shown ("" when it has none)
const char* keys(Cmd cmd);

}   // namespace viewer
