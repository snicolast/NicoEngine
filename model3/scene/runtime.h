// What the engine's Model 3 adapter (model3/live_frames.cpp) reads of a game
// running on the kit's board (model3/board/board.h, docs/MODEL3_SCENE.md):
// the names it reads them by, the board's own. A game with a runtime.h of
// its own (in its src/runtime) gives these names itself and this file is
// never reached: it is only on the path of a side that names scene in
// NICO_GAME_KIT, after the game's folders.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "board.h"
#include "r3d_state.h"

// The ROMs the board runs (the textures the scene builder reads)
inline std::vector<uint8_t>& g_vrom = model3::board_roms().vrom;
// The last closed 3D frame, behind its mutex (notified when it changes)
inline std::mutex& g_r3d_mutex = model3::board_shared().r3d_mutex;
inline std::shared_ptr<const R3DFrameState>& g_r3d_latest = model3::board_shared().r3d_latest;
inline std::condition_variable& g_r3d_cv = model3::board_shared().r3d_cv;
inline R3DTextureRam& g_texture_ram = model3::board_shared().texture_ram;
// The 2D layers' memory of the frame on screen, behind its mutex
inline std::mutex& g_video_mutex = model3::board_shared().video_mutex;
inline std::vector<uint8_t>& g_video_vram = model3::board_shared().video_vram;
inline uint64_t& g_video_frame = model3::board_shared().video_frame;
// A game with its own runtime.h can omit the snapshot notification.
#define NICO_VIDEO_READY model3::board_shared().video_ready
inline uint64_t (&g_video_page_serial)[model3::TILEGEN_PAGES] = model3::board_shared().video_page_serial;
