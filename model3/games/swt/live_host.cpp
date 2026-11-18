// What Star Wars Trilogy's emulator asks of whoever hosts it: the game's own
// window has these (its src/runtime/app.cpp, and the file of its records);
// inside the engine they are the engine's to give.
//
// Apart from live_game.cpp, which starts the game and gives it its controls: a test runs the emulator's
// own code with a game of its own in that file's place (tests/live_test.cpp).
#include "options.h"
#include "ppc_rt.h"
#include "runtime.h"
#include "stats.h"

Options g_opt;   // the cabinet as its EEPROM says: nothing held to a value

void frame_log(const char*, ...) {}   // (the game's frame log: a debugging aid of its window)

// Records and achievements belong to the game's own program and its save
// folder: a game run here counts nothing
void stats_frame() {}
void stats_game_cheated() {}
void stats_enter(Ctx&, uint32_t) {}

// A game being played, as the game's own records tell it (its
// src/runtime/stats.cpp): the mode byte at 6..9 and the main loop at the
// game. The emulator asks while it widens the game's view
bool swt_playing() {
    const int mode = rd8(0x1BC85B);
    return mode >= 6 && mode <= 9 && rd32(0x2210FC) == 3;
}
