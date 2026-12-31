# The Model 3 kit's files (docs/MODEL3_BOARD.md), for a game's own program
# (its exe), which compiles them from the engine it pins:
#
#   include(${NICO_ENGINE_DIR}/model3/kit.cmake)
#
# gives NICO_KIT_BOARD_SOURCES (the board, the Real3D's memory included),
# NICO_KIT_SOUND_SOURCES (the sound board, the PC's output) and
# NICO_KIT_INCLUDE (their folders). The game's module for the engine
# (cmake/nico_game_module.cmake) takes the same files by itself.
get_filename_component(nico_kit_dir "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
set(NICO_KIT_BOARD_SOURCES
    ${nico_kit_dir}/board/board.cpp
    ${nico_kit_dir}/board/eeprom.cpp
    ${nico_kit_dir}/board/disk_writer.cpp
    ${nico_kit_dir}/board/game_state.cpp
    ${nico_kit_dir}/board/jtag.cpp
    ${nico_kit_dir}/board/scsi53c810.cpp
    ${nico_kit_dir}/board/r3d_memory.cpp)
set(NICO_KIT_SOUND_SOURCES
    ${nico_kit_dir}/sound/audio_out.cpp
    ${nico_kit_dir}/sound/audio_stream.cpp
    ${nico_kit_dir}/sound/scsp.cpp
    ${nico_kit_dir}/sound/sound_board.cpp)
# A custom scene builder can also use the shared Motion Smooth header.
set(NICO_KIT_MOTION_INCLUDE ${nico_kit_dir}/motion)
set(NICO_KIT_INCLUDE ${nico_kit_dir}/board ${nico_kit_dir}/sound ${NICO_KIT_MOTION_INCLUDE})
