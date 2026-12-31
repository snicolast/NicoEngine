// The stand-in for the games compiled in (CMakeLists.txt writes the real one)
// in tests/game_session_test.cpp, which makes the one game there is
#pragma once
#include <memory>

#include "source.h"

std::unique_ptr<nico::Live> nico_live(const nico::Game* game);
inline bool nico_can_run(const nico::Game*) { return true; }
