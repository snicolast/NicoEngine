# A tune of the game's own for its menus, from its player's own ROM: nothing
# of it is in the game's repository. For a Model 3 game whose module plays the
# engine's sound board (cmake/nico_game_module.cmake). The game's
# CMakeLists.txt includes this file and calls, after nico_model3_module:
#
#   nico_menu_song(<id> <command>...)
#
# While the game is built, model3/sound/song_to_wav.cpp starts the sound board
# by itself with data/sound_program.bin and data/sound_samples.bin (the ROM
# tool's), sends it those commands (hexadecimal, as the game sends them: the
# last one starts the tune) and writes data/menu_music.wav, which the game's
# program plays in its menus while res/menu/ has no music.mp3.
set(NICO_MENU_SONG_ENGINE "${CMAKE_CURRENT_LIST_DIR}/..")

function(nico_menu_song id)
    get_filename_component(engine "${NICO_MENU_SONG_ENGINE}" ABSOLUTE)
    set(data ${CMAKE_CURRENT_SOURCE_DIR}/data)
    if(NOT TARGET nico_${id} OR NOT TARGET nico_${id}_m68kmake)
        message(STATUS "The menus' music: the module nico_${id} is not built here with the engine's sound board, so none is made")
        return()
    endif()
    if(NOT EXISTS ${data}/sound_program.bin OR NOT EXISTS ${data}/sound_samples.bin)
        message(STATUS "The menus' music: ${data} has no sound board's files, so none is made")
        return()
    endif()
    set(musashi ${engine}/third_party/musashi)
    set(musashi_gen ${CMAKE_CURRENT_BINARY_DIR}/nico_${id}_song)
    set(tool nico_${id}_song)
    add_custom_command(OUTPUT ${musashi_gen}/m68kops.c ${musashi_gen}/m68kops.h
        COMMAND ${CMAKE_COMMAND} -E make_directory ${musashi_gen}
        COMMAND $<TARGET_FILE:nico_${id}_m68kmake> ${musashi_gen} ${musashi}/m68k_in.c
        DEPENDS nico_${id}_m68kmake ${musashi}/m68k_in.c
        COMMENT "Musashi opcode tables (the menus' music)")
    set(sources ${engine}/model3/sound/song_to_wav.cpp)
    foreach(f scsp.cpp sound_board.cpp audio_stream.cpp audio_out.cpp)
        list(APPEND sources ${engine}/model3/sound/${f})
    endforeach()
    add_executable(${tool} ${sources} ${musashi}/m68kcpu.c ${musashi}/softfloat/softfloat.c ${musashi_gen}/m68kops.c)
    target_include_directories(${tool} PRIVATE ${engine}/model3/sound ${musashi} ${musashi_gen})
    target_compile_definitions(${tool} PRIVATE NOMINMAX= _CRT_SECURE_NO_WARNINGS)
    if(WIN32)
        target_link_libraries(${tool} PRIVATE ole32)
    endif()
    if(MSVC)
        target_compile_options(${tool} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
    endif()
    add_custom_command(OUTPUT ${data}/menu_music.wav
        COMMAND $<TARGET_FILE:${tool}> ${data}/sound_program.bin ${data}/sound_samples.bin ${data}/menu_music.wav ${ARGN}
        DEPENDS ${tool} ${data}/sound_program.bin ${data}/sound_samples.bin
        COMMENT "The menus' music, from the game's own ROM" VERBATIM)
    add_custom_target(${tool}_wav ALL DEPENDS ${data}/menu_music.wav)
    add_dependencies(nico_${id} ${tool}_wav)   # (a build that names its targets has it too)
endfunction()
