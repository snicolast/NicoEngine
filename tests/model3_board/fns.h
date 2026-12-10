// The stand-in for a game's build/gen/fns.h in tests/model3_board_test.cpp
#pragma once
#include "ppc_rt.h"

struct FnEntry { uint32_t addr; void (*fn)(Ctx&); };
extern const FnEntry g_fn_table[];
extern const int g_fn_count;
