// The lever module (NICO_MODULE_LEVER in api/nico_game_api.h): what the
// keyboard, the mouse and a gamepad do to a cabinet's flight lever (a yoke,
// a stick), its buttons and the cabinet's own, the same for every game
// played with one. The game says how wide its view is now, how far the
// lever's travel takes its sight and what its buttons are called (Seen); it
// gets where the lever is held, its buttons, the cabinet's coin, START, TEST
// and SERVICE (State), and does with them what its own program does. First
// made for Star Wars Trilogy, as its own window reads its lever (its
// src/runtime/app_input.cpp and gamepad.cpp), without its menus and without
// what that window does for a pad besides (no gyroscope, no aim assist).
//
// Nothing of a game or of Windows in it: it is tried by itself
// (tests/lever_test.cpp).
//
//   Keyboard  5 a coin, 1 START (6 and 2 the second pair), F2 TEST, F3
//             SERVICE; the arrows hold the lever all the way over; Space,
//             Ctrl and E are the lever's first, second and third buttons
//   Mouse     the lever is held so that the game's sight goes where the
//             mouse points; its left, right and middle buttons are the
//             lever's first, second and third
//   Gamepad   the sticks move the sight, which stays where it is left (or
//             are the lever itself, back to the centre when let go); RT and
//             A are the first button, LT and B the second, X the third, BACK
//             a coin and START is START. A stick pressed puts the sight back
//             in the middle. The first pad plugged in flies; a coin and
//             START work on any
//
// The mouse, the pad and the arrows all hold the one lever: whichever of the
// mouse and the pad moved last aims, and the arrows over either while held.
//
// Those are the keys and the buttons until a player gives the controls
// others (Controls, and the settings a menu lists them as).
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "controls.h"
#include "settings.h"

namespace nico::lever {

// The buttons a lever has, at most
constexpr int BUTTONS = 3;

// A lever cabinet's controls, as plain values
struct State {
    bool coin[2] = {false, false}, start[2] = {false, false}, test = false, service = false;   // held (the keyboard's)
    // Where the lever is held: across and down, 0..1, 0.5 let go
    float x = 0.5f, y = 0.5f;
    bool button[BUTTONS] = {};   // held
    // A pad's coin and START, pressed just now: the game holds each for a
    // moment, as it does a credit
    bool press_coin = false, press_start = false;
    int pad = -1;   // the pad that flies (what the lever feels goes to it), -1: none
    // Its first and second buttons, pressed just now (a jolt each)
    bool pad_pressed[2] = {false, false};
};

// What the game says (at each step, and whenever it knows it)
struct Seen {
    // How much wider than the game's screen its view is now (1: as wide):
    // the mouse's sight reaches the sides of a wider one
    float wide = 1;
    // The lever's whole travel takes the game's sight over 1 / travel of its
    // view, across and down (0: the mouse does not aim)
    float travel = 1;
    // The game's screen, its width over its height: a pad's stick moves the
    // sight as many pixels up as across
    float aspect = 4.0f / 3.0f;
};

// Which key and which of a pad's buttons or triggers each control is. A key
// is a Windows virtual-key code, 0: none; a pad's input a nico::Pad::Input,
// -1: none. The second coin and START, TEST and SERVICE are always 6, 2, F2
// and F3
struct Controls {
    enum Action { Left, Right, Up, Down, First, Second, Third, Coin, Start, ACTIONS };
    int key[ACTIONS] = {0x25, 0x27, 0x26, 0x28, 0x20, 0x11, 'E', '5', '1'};
    // (a pad moves the lever with its sticks, not with four buttons)
    int pad[ACTIONS] = {-1, -1, -1, -1, nico::Pad::RightTrigger, nico::Pad::LeftTrigger, nico::Pad::West, nico::Pad::Back, nico::Pad::Start};
    int pad_also[2] = {nico::Pad::South, nico::Pad::East};   // the first and the second buttons, on a second input each
    int mouse = 1;        // 0: the mouse is not read; 1: the sight goes where it points, and its buttons are the lever's
    int sticks = 0;       // a pad's: 0 they move the sight, which stays where it is left; 1 they are the lever itself
    int stick_speed = 5;  // 1..10: how fast they move it
};

class Pilot {
public:
    Controls controls;
    // The lever's buttons by name, as the game calls them, in its menus and
    // its lines ("Trigger"); as many as it has (at most BUTTONS: the rest
    // are not listed and never held). Until it says: three, "Button 1".. 3
    void name_buttons(const std::vector<std::string>& names);
    int buttons() const { return int(names_.size()); }
    // The controls as a menu's settings (pages "Keyboard", "Mouse" and
    // "Pad"), with the values they have now; and one of them set by its id.
    // false: no such setting, one that is always the same, or not a value of it
    std::vector<nico::Setting> settings() const;
    bool set(const std::string& id, int value);
    // What the keys, the mouse and a pad do, a line each, as they are now
    std::vector<std::string> lines() const;

    // The controls now. `keys` tells whether a key or a button of the mouse
    // (a Windows virtual-key code) is down; nullptr: the window is behind
    // another or the game is held, and nothing is (the pads neither).
    // `devices`: the pads, nullptr: none. `pointer`: where the mouse points,
    // across and down the game's own screen, 0..1 each (beyond: in the sides
    // of a wider picture, or outside it); nullptr: nowhere known. `now`:
    // seconds, of any clock
    const State& step(const std::function<bool(int)>* keys, const nico::Devices* devices, const float* pointer, const Seen& seen, double now);
    // What the last step gave (nothing yet: as nothing is held)
    const State& last() const { return d_; }

private:
    std::vector<std::string> names_ = {"Button 1", "Button 2", "Button 3"};
    State d_;
    double last_ = -1;
    float aim_[2] = {0.5f, 0.5f};      // where the mouse or the pad last left the lever
    bool pad_aims_ = false;            // the pad moved it last (not the mouse)
    float pointer_[2] = {-1e9f, -1e9f};   // where the mouse last was
    float full_tilt_ = 0;              // seconds a stick has been held all the way
    bool pressed_was_[2] = {false, false};           // the pad that flies: its first two buttons, held at the last step
    bool pulled_was_[nico::Devices::PADS][2] = {};   // each pad's triggers, pulled past half
};

// Where the lever is to be held for the game's sight to be where the mouse
// points (`at`: across or down the game's screen, 0..1; `wide`: how much
// wider the view is, 1 for down; `travel`: Seen::travel)
float lever_for_sight(float at, float wide, float travel);

}   // namespace nico::lever
