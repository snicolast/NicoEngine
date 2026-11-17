// What Sega Rally 2's emulator asks of whoever hosts it: the game's own
// window has these (its src/runtime/app.cpp, and the files of its menus and
// controls); inside the engine they are the engine's to give.
//
// Apart from live_game.cpp, which starts the game and gives it its controls: a test runs the emulator's
// own code with a game of its own in that file's place (tests/live_test.cpp).
#include "options.h"
#include "runtime.h"
#include "stats.h"
#include "wheel.h"

Options g_opt;   // the cabinet as its EEPROM says: nothing held to a value

void frame_log(const char*, ...) {}   // (the game's frame log: a debugging aid of its window)
void console_prompt() {}              // (the game gives a terminal its prompt back as it ends)

// Records and achievements belong to the game's own program and its save
// folder: a game run here counts nothing
void stats_frame() {}
void stats_save() {}
void stats_game_cheated() {}

// The game's own code for the steering wheel (its src/runtime/wheel.cpp) is
// compiled as it is. It adds up here the time its calls to the wheel's motor
// take, for a log of the game's window that the engine does not keep
double g_vibration_seconds = 0;
