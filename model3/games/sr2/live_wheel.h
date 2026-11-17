// Sega Rally 2's steering wheel inside the engine. The game's own code reads
// it, sets it up and keeps what was set (its src/runtime/wheel.cpp, compiled
// as it is, and save/wheel.ini: the game's own program and the engine share
// the file). This file stands where the game's window and its menu do: it
// tells that code of the joysticks the engine's devices find, reads it for
// the drive, and gives its setup to the engine's menu as a page the game
// keeps by itself (settings.h: nico::Row, nico::Prompt, nico::Ask).
//
// Apart from live_game.cpp, and with nothing of the game's emulator or of
// Windows in it: it is tried by itself with a wheel that SDL makes up
// (tests/sr2_wheel_test.cpp).
#pragma once
#include <string>
#include <vector>

#include "controls.h"
#include "live_drive.h"
#include "settings.h"

namespace game {

// The game's wheel code is told of the joysticks `all` finds, from now on
// (nullptr: no more, and the wheel is let go, its motor with it). false:
// nobody tells it (`all` has no joysticks to tell of, or is nullptr)
bool wheel_devices(nico::Devices* all);

// The wheel as it is now, each time the devices were read: for the drive
// (`driving` false: nothing of it reaches the game)...
WheelNow wheel_drive(bool driving);
// ...or for a menu, which gets what its hat and buttons say while the
// window is in front (and not while the wheel's page listens for a control)
std::vector<nico::Menu::Key> wheel_in_menu(bool in_front);

// Its page of a menu, when there is a wheel code to ask: the rows the game's
// own menu has under CONTROLS > WHEEL (WHEEL SETUP, a row for each control,
// the force feedback, the rotation), the window it has while a control
// listens or the setup runs, and what the menu asks
extern const char* const WHEEL_PAGE;   // "Wheel"
bool wheel_page_on();
std::vector<nico::Row> wheel_page();
nico::Prompt wheel_page_prompt();
void wheel_page_ask(const nico::Ask& what);

}   // namespace game
