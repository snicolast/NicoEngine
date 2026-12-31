#include "commands.h"

#include <windows.h>

namespace viewer {

namespace {

constexpr uint8_t F = Frame, G = Game, P = Player, D = Player | Debug;

// In the help's order: its tables are the groups as they come
const Command COMMANDS[] = {
    {Cmd::None, "Right button", {}, F, "Camera", "look around (wheel: how fast)", nullptr},
    {Cmd::None, "+ W A S D Q E", {}, F, "Camera", "fly (Shift faster, Ctrl slower)", nullptr},
    {Cmd::None, "Alt + buttons", {}, F, "Camera", "orbit, pan, zoom (Maya's)", nullptr},
    {Cmd::None, "Wheel", {}, F, "Camera", "nearer, farther", nullptr},
    {Cmd::Wider, "+", {{VK_OEM_PLUS}, {VK_ADD}}, F | Repeats, "Camera", "a wider lens", nullptr},
    {Cmd::Narrower, "-", {{VK_OEM_MINUS}, {VK_SUBTRACT}}, F | Repeats, "Camera", "a narrower lens", nullptr},
    {Cmd::GameCamera, "Home", {{VK_HOME}}, F, "Camera", "the game's camera", nullptr},
    {Cmd::Focus, "F", {{'F'}}, F, "Camera", "go to the selected model", nullptr},

    {Cmd::None, "Click", {}, F, "Models", "select (Ctrl+click: let go)", nullptr},
    {Cmd::LetGo, "Esc", {{VK_ESCAPE}}, F, "Models", "let go of the selected model", nullptr},
    {Cmd::ToolSelect, "Q", {{'Q'}}, F, "Models", "the gizmo off: select only", nullptr},
    {Cmd::ToolMove, "W", {{'W'}}, F, "Models", "the gizmo moves", nullptr},
    {Cmd::ToolTurn, "E", {{'E'}}, F, "Models", "the gizmo rotates", nullptr},
    {Cmd::ToolScale, "R", {{'R'}}, F, "Models", "the gizmo scales (without the editor: the game's camera)", nullptr},
    {Cmd::Pivot, "Z", {{'Z'}}, F, "Models", "the gizmo in the middle of the model, or on its own origin (pivot)", nullptr},
    {Cmd::None, "Drag a handle", {}, F, "Models", "one change (Ctrl: in steps)", nullptr},
    {Cmd::Hide, "Del", {{VK_DELETE}}, F, "Models", "hide it, or show it again", nullptr},
    {Cmd::None, "Arrows, PgUp PgDn", {}, F, "Models", "move it", nullptr},
    {Cmd::OneCopy, "C", {{'C'}}, F, "Models", "edits to this copy alone, or to every copy", nullptr},
    {Cmd::Restore, "Backspace", {{VK_BACK}}, F, "Models", "as the game has it", nullptr},
    {Cmd::ClearMod, "Ctrl+Backspace", {{VK_BACK, Ctrl}}, F, "Models", "the whole Mod emptied", nullptr},
    {Cmd::Undo, "Ctrl+Z", {{'Z', Ctrl}}, F, "Models", "undo", nullptr},
    {Cmd::Redo, "Ctrl+Y", {{'Y', Ctrl}, {'Z', Ctrl | Shift}}, F, "Models", "redo (Ctrl+Shift+Z as well)", nullptr},
    {Cmd::ModOn, "M", {{'M'}}, F | G, "Models", "the Mod on or off", "turns the Mod on and off"},
    {Cmd::SaveTextures, "X", {{'X'}}, F, "Models", "save its textures", nullptr},

    {Cmd::ShadeNormal, "1", {{'1'}}, F, "View", "as the game draws it", nullptr},
    {Cmd::ShadeFlat, "2", {{'2'}}, F, "View", "no textures", nullptr},
    {Cmd::ShadeWire, "3", {{'3'}}, F, "View", "wire frame", nullptr},
    {Cmd::ShadeNext, "F6", {{VK_F6}}, F | G, "View", "the next of those three (while the game plays too)", "changes how the picture is drawn"},
    {Cmd::Culled, "B", {{'B'}}, F, "View", "the faces the game leaves out, in red", nullptr},
    {Cmd::Hud, "H", {{'H'}}, F, "View", "the HUD", nullptr},
    {Cmd::Backdrop, "K", {{'K'}}, F, "View", "the 2D backdrop", nullptr},
    {Cmd::Pack, "T", {{'T'}}, F | G | D, "View", "the texture pack", "turns the pack on and off"},
    {Cmd::Viewport, "V", {{'V'}}, F, "View", "viewports: all, then each alone", nullptr},
    {Cmd::Whole, "L", {{'L'}}, F, "View", "the whole course, then with what is turned off", nullptr},
    {Cmd::Objects, "J", {{'J'}}, F, "View", "where the game's own objects are (the Objects panel's)", nullptr},
    {Cmd::Width, "F7", {{VK_F7}}, F | G | D, "View", "how wide the picture may get", "sets the picture's width"},
    {Cmd::FullScreen, "F11", {{VK_F11}}, F | G | P | Window, "View", "full screen", "is full screen"},
    {Cmd::Shot, "F12", {{VK_F12}}, F | G | P, "View", "a picture of the window", "takes a shot"},
    {Cmd::SmoothCheck, "F9", {{VK_F9}}, G, "View", "Motion Smooth's check: the game held, pictures between its last two frames and a report",
     "holds the game and checks Motion Smooth"},
    {Cmd::LookBack, "Shift+F9", {{VK_F9, Shift}, {VK_F9}}, G | D, "View", "the game's last seconds told about: what went missing and came back (a report in out; F9 alone in a game's own program)",
     "tells what went missing"},

    {Cmd::Play, "F5", {{VK_F5}}, F | G, "Program", "run the game, hold it, go on", "holds the game"},
    {Cmd::Hold, "Esc", {{VK_ESCAPE}}, G | P, "Program", "while the game plays: hold it", "holds the game"},
    {Cmd::Options, "F1", {{VK_F1}}, F | G | D, "Program", "options", "opens this menu"},
    {Cmd::Editor, "F2", {{VK_F2}}, F, "Program", "the editor, or the picture alone", nullptr},
    {Cmd::PlayPlace, "P", {{'P'}}, G, "Program", "while the game plays: in the editor's picture, or alone in full screen",
     "moves the game between the editor and full screen"},
    {Cmd::Panel, "Tab", {{VK_TAB}}, G | D, "Program", "the card of the game's controls, while it plays", "hides the card"},
    {Cmd::Open, "O", {{'O'}}, F, "Program", "open a snapshot", nullptr},
    {Cmd::OpenProject, "Ctrl+O", {{'O', Ctrl}}, F, "Program", "open a project: a game's folder", nullptr},
};

int count(uint8_t mods) { return ((mods & Ctrl) ? 1 : 0) + ((mods & Shift) ? 1 : 0); }

}   // namespace

std::span<const Command> commands() { return COMMANDS; }

bool kept_by_player(const Command& c, bool debug) { return (c.flags & Player) && (debug || !(c.flags & Debug)); }

const Command* find(unsigned vk, bool ctrl, bool shift, bool playing, bool player, bool debug) {
    const uint8_t held = uint8_t((ctrl ? Ctrl : 0) | (shift ? Shift : 0));
    const uint8_t when = playing ? Game : Frame;
    const Command* best = nullptr;
    int best_mods = -1;
    for (const Command& c : COMMANDS) {
        if (!(c.flags & when) || (player && !kept_by_player(c, debug))) continue;
        for (const Binding& b : c.binding) {
            if (b.vk == 0 || b.vk != vk || (b.mods & held) != b.mods) continue;
            if (count(b.mods) > best_mods) best = &c, best_mods = count(b.mods);
        }
    }
    return best;
}

bool looks_only(Cmd cmd, bool player) {
    switch (cmd) {
    case Cmd::ShadeNormal: case Cmd::ShadeFlat: case Cmd::ShadeWire: case Cmd::ShadeNext:
    case Cmd::Culled: case Cmd::Hud: case Cmd::Backdrop: case Cmd::Shot: return true;
    case Cmd::Wider: case Cmd::Narrower: case Cmd::GameCamera: case Cmd::Focus: return !player;
    default: return false;
    }
}

const char* keys(Cmd cmd) {
    for (const Command& c : COMMANDS)
        if (c.cmd == cmd) return c.keys;
    return "";
}

}   // namespace viewer
