// Sega Rally 2's cabinet as it is driven inside the engine: what the
// keyboard, a gamepad and a steering wheel do to its wheel, pedals, shifter
// and buttons. As the game's own window has them (its
// src/runtime/app_input.cpp and gamepad.cpp), without its menus.
//
// Apart from live_game.cpp, and with nothing of the game's emulator or of
// Windows in it: it is tried by itself (tests/sr2_drive_test.cpp).
//
//   Keyboard  5 a coin, 1 START (6 and 2 the second pair), F2 TEST, F3
//             SERVICE; the arrows steer, accelerate and brake, A and Z shift
//             up and down, V is VIEW CHANGE and Space the hand brake
//   Gamepad   the left stick steers, RT and LT are the accelerator and the
//             brake (A and B too), RB and LB shift up and down, Y is VIEW
//             CHANGE, X the hand brake, BACK a coin and START is START. The
//             first pad plugged in drives; BACK and START work on any
//   Wheel     as the game's own code reads it (its wheel.cpp, WheelNow below)
#pragma once
#include <functional>

#include "controls.h"

namespace game {

// The steering wheel as the game's own code gives it (its WheelState)
struct WheelNow {
    bool connected = false;
    float steer = 0;              // -1 (left) .. 1 (right)
    float gas = 0, brake = 0;     // 0..1
    bool view = false, handbrake = false;                                     // held
    bool shift_up = false, shift_down = false, coin = false, start = false;   // pressed since it was last read
    int gear = -1;                // an H shifter: -1 none, 0 neutral, 1..4
};

// The cabinet's controls: the game's own Inputs, as plain values
struct Drive {
    bool coin[2] = {false, false}, start[2] = {false, false}, test = false, service = false;   // held (the keyboard's)
    int steer = 128, accel = 0, brake = 0;   // as the cabinet's ADC reads them: 128 the wheel centred, 0 a pedal let go
    int gear = 1;                            // 0 neutral, 1..4
    bool view = false, handbrake = false;
    // A pad's or the wheel's coin and START, pressed just now: the game
    // holds each for a moment (its press_coin, press_start)
    bool press_coin = false, press_start = false;
    int pad = -1;                            // the pad that drives (what the car feels goes to it), -1: none
};

class Driver {
public:
    // The controls now. `keys` tells whether a key (a Windows virtual-key
    // code) is down; nullptr: the window is behind another or the game is
    // held, and nothing is (the pads and the wheel neither). `devices`: the
    // pads, nullptr: none. `car`: the car SELECT CAR is on (0..5; 6 and 7
    // the hidden pair), below 0 anywhere else. `now`: seconds, of any clock
    const Drive& step(const std::function<bool(int)>* keys, const nico::Devices* devices, const WheelNow& wheel, int car, double now);

private:
    int select_car(int car, int dir, double now);

    Drive d_;
    double last_ = -1;
    float steer_ = 0;                 // the keyboard's wheel, -1..1
    bool up_was_ = false, down_was_ = false;
    // SELECT CAR on the arrows: a car a press
    int last_dir_ = 0, held_ = 128, held_car_ = 0;
    double held_until_ = 0, repeat_at_ = 0;
};

// A pad's stick as the car's wheel, -1..1: nothing in a small dead zone, a
// gentler answer near the centre, the whole lock at the edge
float stick_steer(float across);
// A pad's trigger, or the button that is the same pedal pressed to the floor
float pedal(float trigger, bool button);

}   // namespace game
