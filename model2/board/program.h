/* A game's recompiled i960 program running on the board of bus.h. */
#pragma once
#include <cstdint>
#include "i960_rt.h"

/* The run stops once the program has run this many instructions. It can be changed while it
 * runs (from the board's on_vblank, say): 0 stops it at its next poll point */
extern uint64_t run_limit;

/* Runs the program from its reset until run_limit, with c as its registers from the start to
 * where it stopped. The bus is loaded before (bus_load) and is not reset here: to run it again
 * from power on, bus_reset_ram() first */
void run_program(Ctx &c);
