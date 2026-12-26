# A game's own program: the engine without its editor. The game's own
# CMakeLists.txt includes this file from the engine it pins, beside
# cmake/nico_game_module.cmake, and calls nico_player. No game's sources are
# needed. (The engine's own build makes one with no game, as a test: that it
# compiles, links and starts.)
#
#   nico_player(<target> NAME <"its name"> RC <file> [OUTPUT <folder>])
#
# makes <target>.exe: the game alone, from the start, with its options (F1)
# and its pause menu (Esc), drawn and played as NicoEngine.exe does. It opens
# the game of the folder it is in, the module that folder's nicoengine.toml
# names (cmake/nico_game_module.cmake makes it), and keeps everything in that
# folder's save/: the settings, the controls, the cabinet's memory and the
# compiled pipelines. It has no window of its own for a log: started from a
# terminal, it writes there.
#
# NAME: the window's title, and the title of its messages. RC: its resources;
# resource 1 is its icon. OUTPUT: where the program goes (default: the folder
# of the CMakeLists.txt that calls it, the game's).
#
# The program's files are the engine's viewer/, whose NicoEngine.exe is the
# same program with the editor: cmake/nico_viewer.cmake lists them and
# viewer/program.h says what differs.
include("${CMAKE_CURRENT_LIST_DIR}/nico_viewer.cmake")

function(nico_player target)
    cmake_parse_arguments(P "" "NAME;RC;OUTPUT" "" ${ARGN})
    if(NOT P_NAME OR NOT P_RC)
        message(FATAL_ERROR "nico_player: ${target} needs a NAME and its resources (RC)")
    endif()
    set(out ${CMAKE_CURRENT_SOURCE_DIR})
    if(P_OUTPUT)
        get_filename_component(out "${P_OUTPUT}" ABSOLUTE)
    endif()
    set(work ${CMAKE_CURRENT_BINARY_DIR}/player_${target})
    file(CONFIGURE OUTPUT ${work}/program.cpp @ONLY CONTENT
"// Made by the engine's cmake/nico_player.cmake: which program this is.
#include \"program.h\"

const viewer::Program viewer::PROGRAM = {\"@P_NAME@\", \"@target@\", \"save\", \"save/pipeline_cache.bin\", true};
")
    # (its game is a module: none is compiled in)
    file(CONFIGURE OUTPUT ${work}/nico_games.h @ONLY CONTENT
"// Made by the engine's cmake/nico_player.cmake: no game is compiled into this program.
#pragma once
#include <memory>
#include <vector>

#include \"source.h\"

inline std::vector<const nico::Game*> nico_games() { return {}; }
inline std::unique_ptr<nico::Live> nico_live(const nico::Game*) { return nullptr; }
inline bool nico_can_run(const nico::Game*) { return false; }
")
    nico_viewer_program(${target} PROGRAM ${work}/program.cpp GENERATED ${work} RC ${P_RC})
    # A windowed program: no console window opens with the game. main() stays
    # the entry point
    set_target_properties(${target} PROPERTIES WIN32_EXECUTABLE ON RUNTIME_OUTPUT_DIRECTORY "$<1:${out}>")
    if(MSVC)
        target_link_options(${target} PRIVATE /ENTRY:mainCRTStartup)
    endif()
    message(STATUS "The game's program: ${target}.exe, into ${out}, with the engine of ${NICO_VIEWER_ENGINE}")
endfunction()
