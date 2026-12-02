// The editor's own controls, drawn with Dear ImGui's draw lists: what the
// mock-up has and ImGui does not (a row of choices, a switch, a tag, small
// line icons, a number field with its axis' colour). Nothing of a game or of
// the viewer: each takes what it shows and says what was done to it.
#pragma once
#include "imgui.h"

namespace ui {

// `k` times as tall as the letters in use now (for PushFont)
float em(float k);

enum class Icon { Play, Pause, Undo, Redo, Gear, Search, Cube, Eye, Folder, Camera };

// An icon `size` pixels square about `centre`, in lines of `color`
void icon(ImDrawList* draw, Icon which, ImVec2 centre, float size, ImU32 color);

// Choices side by side in one rounded box, the chosen one filled (`on`, its
// letters `on_ink`); `width` 0: as wide as their names. true: one was clicked
// (`chosen` is it now)
bool segmented(const char* id, const char* const* labels, int count, int* chosen, float width = 0, ImU32 on = 0, ImU32 on_ink = 0);

// A switch, on or off. true: clicked (`on` changed)
bool toggle(const char* id, bool* on);

// One of many choices in a rounded box `width` wide: its name, with an arrow
// at each end to the one before and the one after (`less`, `more`: there is
// one that way). -1 or 1: an arrow was clicked. 2: the name was (to list
// them all, under the box: it is the last item). 0: nothing
int stepper(const char* id, const char* value, bool less, bool more, float width);

// A number from `least` to `most` along a thin track, `width` wide with
// what `text` says of it at its right end. true: dragged or clicked to
// another (`value` is it)
bool level(const char* id, int* value, int least, int most, float width, const char* text);

// A key as its cap, small and on the line of the text about it: its name,
// or an arrow for "up", "down", "left" and "right"
void keycap(const char* key);

// A rounded tag that can be clicked, filled when on (a view's switch: HUD,
// culled faces). true: clicked
bool chip(const char* label, bool on, const char* tooltip = nullptr);

// A tag that is only shown (VROM, "in the pack")
void pill(const char* text, ImU32 back, ImU32 ink);

// A square button with an icon (and a name after it, when given), filled
// with `back` when that is not 0. true: clicked
bool icon_button(const char* id, Icon which, const char* tooltip, const char* name = nullptr, ImU32 back = 0, ImU32 ink = 0);

// Text that can be clicked, in the accent's colour (Reset, Save textures)
bool link(const char* text);

// A small heading in capitals, dim (INSPECTOR)
void caption(const char* text);

// A section's heading in heavier letters, with a link at its right end
// when `action` is given. true: the link was clicked
bool heading(ImFont* bold, const char* title, const char* action = nullptr);

// A number field `width` wide with a coloured tag before it (X red, Y green,
// Z blue); a drag changes it, Ctrl+click or a double click types it. The
// field is the last item (IsItemActivated...). true: changed
bool axis_field(const char* id, const char* axis, ImU32 tag, float width, float* value, float speed, const char* format);

}  // namespace ui
