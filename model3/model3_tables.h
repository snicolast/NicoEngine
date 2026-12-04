// The Model 3 adapter as the game API's tables of frames (version 6,
// frame/frame_tables.h): a source of the game's snapshots
// (snapshot_source.cpp) and the frames of the game running
// (live_frames.cpp), a new one each call. What a game's own table gives as
// its frames (NicoGame::new_source, new_live_frames): compiled with the
// game, inside its namespace in the engine.
#pragma once
#include "nico_game_api.h"

const NicoSource* model3_new_source();
const NicoLiveFrames* model3_new_live_frames();
