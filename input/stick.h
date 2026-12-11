// A pad's stick as an aim gets it: a round dead zone (a share of its travel),
// and the travel past it as 0..1 up to where the stick gives everything. The
// light guns' sticks read through it (modules/light_guns.cpp: Stick dead zone
// and Stick response); the lever module will too (modules/lever.cpp's note).
//
// MAME reads an analog joystick for a lever straight, with a dead zone of
// 15% (its joystick_deadzone) and all of it at 85% (joystick_saturation);
// PORT_SENSITIVITY changes nothing for a joystick, only for a mouse. A
// response that is LINEAR and full at 0.85 is that.
#pragma once
#include <algorithm>
#include <cmath>

namespace nico::stick {

constexpr int DEAD_DEFAULT = 15, DEAD_MOST = 30;   // Stick dead zone, %: 15 the feel before the setting
enum Response { Curve = 0, Linear = 1 };            // Stick response: a game's own curve, or as far as the stick is pushed

// The stick's distance from the middle (0..1) past the dead zone (`dead`, a
// share of the travel), as 0..1 up to `full`; 0 inside the dead zone
inline float travel(float m, float dead, float full) {
    if (m < dead) return 0.0f;
    return std::min((m - dead) / std::max(full - dead, 0.05f), 1.0f);
}

}   // namespace nico::stick
