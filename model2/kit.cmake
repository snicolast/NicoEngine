# The Model 2 kit's files (docs/MODEL2_BOARD.md), for a game's own program,
# which compiles them from the engine it pins:
#
#   include(${NICO_ENGINE_DIR}/model2/kit.cmake)
#
# gives NICO_MODEL2_BOARD_SOURCES (the board and what runs the recompiled
# program on it), NICO_MODEL2_SOUND_SOURCES (the 2A-CRX's sound board; it needs
# Musashi, which the engine has in third_party/musashi),
# NICO_MODEL2_SCENE_SOURCES (what is on screen, docs/MODEL2_SCENE.md),
# NICO_MODEL2_WORLD_SOURCES (a stage's scenery as one map, docs/MODEL2_WORLD.md; it
# needs the scene's mesh.cpp), NICO_MODEL2_MOTION_SOURCES (its objects followed from
# one display list to the next, docs/MODEL2_SCENE.md; nothing else is needed),
# NICO_MODEL2_INCLUDE (their folders), NICO_MODEL2_REFERENCE_SOURCES (MAME's i960
# interpreter on the same board, a program of its own to compare with) and
# NICO_MODEL2_PICTURE_SOURCES (MAME's 3D, for board_check built with
# NICO_MODEL2_PICTURES; it needs the scene's, and model2/reference's folder).
get_filename_component(nico_model2_dir "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
set(NICO_MODEL2_BOARD_SOURCES
    ${nico_model2_dir}/board/bus.cpp
    ${nico_model2_dir}/board/i960_rt.cpp
    ${nico_model2_dir}/board/mb86233.cpp
    ${nico_model2_dir}/board/model2_board.cpp
    ${nico_model2_dir}/board/model2_tgp.cpp
    ${nico_model2_dir}/board/nvram.cpp
    ${nico_model2_dir}/board/program.cpp)
set(NICO_MODEL2_SOUND_SOURCES
    ${nico_model2_dir}/sound/scsp.cpp
    ${nico_model2_dir}/sound/scspdsp.cpp
    ${nico_model2_dir}/sound/sound_board.cpp
    ${nico_model2_dir}/sound/sound_host.cpp)
set(NICO_MODEL2_SCENE_SOURCES
    ${nico_model2_dir}/scene/board_scene.cpp
    ${nico_model2_dir}/scene/board_words.cpp
    ${nico_model2_dir}/scene/display_list.cpp
    ${nico_model2_dir}/scene/mesh.cpp
    ${nico_model2_dir}/scene/sky_panorama.cpp
    ${nico_model2_dir}/scene/tile_planes.cpp)
set(NICO_MODEL2_MOTION_SOURCES
    ${nico_model2_dir}/motion/object_motion.cpp)
set(NICO_MODEL2_WORLD_SOURCES
    ${nico_model2_dir}/world/scenery.cpp
    ${nico_model2_dir}/world/seams.cpp
    ${nico_model2_dir}/world/view.cpp
    ${nico_model2_dir}/world/weld.cpp
    ${nico_model2_dir}/world/world.cpp)
set(NICO_MODEL2_INCLUDE ${nico_model2_dir}/board ${nico_model2_dir}/sound ${nico_model2_dir}/scene ${nico_model2_dir}/world ${nico_model2_dir}/motion)
set(NICO_MODEL2_REFERENCE_SOURCES
    ${nico_model2_dir}/board/bus.cpp
    ${nico_model2_dir}/board/mb86233.cpp
    ${nico_model2_dir}/board/model2_board.cpp
    ${nico_model2_dir}/board/model2_tgp.cpp
    ${nico_model2_dir}/reference/i960_core.cpp
    ${nico_model2_dir}/reference/i960_reference.cpp)
set(NICO_MODEL2_PICTURE_SOURCES
    ${nico_model2_dir}/reference/board_picture.cpp
    ${nico_model2_dir}/reference/board_video.cpp
    ${nico_model2_dir}/reference/scene_check.cpp)
