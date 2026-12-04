// A game that gives its table (api/nico_game_api.h), running in the engine:
// the nico::Live the viewer drives (frame/source.h), made of the engine's
// host of the table (game_table.h: its life, its controls, its settings, the
// control modules it is played with) and its frames, which the board's
// adapter gives through the API's table of them (NicoLiveFrames, read by
// frame/frame_tables.h's TableFrames). Nothing of a game or of a board in
// it: whether the game is compiled into the engine or a module it loaded,
// it is the same two tables.
#pragma once
#include <memory>

#include "nico_game_api.h"
#include "source.h"

namespace nico {

// `game`: what the game's nico_game_entry gave; `frames`: its adapter's
// frames (closed when the Live goes). nullptr: either is missing
std::unique_ptr<Live> hosted_live(const NicoGame* game, const NicoLiveFrames* frames);

}   // namespace nico
