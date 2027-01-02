# A game's own program: the engine without its editor. The game's own
# CMakeLists.txt includes this file from the engine it pins, beside
# cmake/nico_game_module.cmake, and calls nico_player. No game's sources are
# needed. (The engine's own build makes one with no game, as a test: that it
# compiles, links and starts.)
#
#   nico_player(<target> NAME <"its name"> RC <file> [TITLE <"title">] [YEAR <year>]
#               [CREDIT <"line">] [OUTPUT <folder>] [SMOOTH_DELIVERY] [PRESENT_QUEUE <2|3>]
#               [REFRESH_CLOCK] [TWO_IN_FLIGHT] [WITHOUT <setting>...]
#               [NOT_YET <setting>...])
#
# makes <target>.exe: the game alone, from the start, with a splash, a main
# menu, its options and its pause menu (viewer/frontend_draw.cpp), drawn and
# played as NicoEngine.exe does. It opens the game of the folder it is in, the
# module that folder's nicoengine.toml names (cmake/nico_game_module.cmake
# makes it), and keeps everything in that folder's save/: the settings, the
# controls, the cabinet's memory and the compiled pipelines. It has no window
# of its own for a log: started from a terminal, it writes there.
#
# NAME: the window's title, and the title of its messages. RC: its resources;
# resource 1 is its icon. OUTPUT: where the program goes (default: the folder
# of the CMakeLists.txt that calls it, the game's). TITLE: the game's title, as
# its menus write it: under its logo, or in its place while it has none
# (default: NAME). YEAR: the arcade game's, said there too. CREDIT: a
# line about the game's makers at the menu's foot. WITHOUT: the ids of the
# settings that do nothing in this game (render/extras.cpp has the effects'),
# which its options leave out. NOT_YET: those that will do something in it
# one day, listed greyed until then. The pictures, the splash and
# the music are the game's files in its res/menu/ (viewer/frontend_draw.cpp
# lists them); it may have none of them.
#
# SMOOTH_DELIVERY: the last few frames the game's module made wait their turn
# during Motion Smooth. Use with a module built with the same engine.
#
# PRESENT_QUEUE, REFRESH_CLOCK: with Motion Smooth, how many pictures may wait
# for the screen (3 is the even one, 2 answers the guns sooner), and the motion
# counted in the screen's refreshes (viewer/refresh_clock.h). NICO_R3D_QUEUE and
# NICO_R3D_REFRESH_CLOCK, set to 0 before a start, turn them off.
#
# TWO_IN_FLIGHT: with either of those, the next picture is recorded while the
# graphics card still draws the one before (render/vk_presenter.h,
# set_in_flight). NICO_R3D_IN_FLIGHT, 1 or 2 before a start, says otherwise.
#
# NICO_PLAYER_DEBUG (an option of the build, OFF): the program with the engine's
# own options (F1), the card of its keys (Tab) and T and F7 too, for who
# develops the game. A game's players get it OFF.
#
# The program's files are the engine's viewer/, whose NicoEngine.exe is the
# same program with the editor: cmake/nico_viewer.cmake lists them and
# viewer/program.h says what differs.
include("${CMAKE_CURRENT_LIST_DIR}/nico_viewer.cmake")

option(NICO_PLAYER_DEBUG "A game's own program with the engine's own options (F1) and keys, for its developers" OFF)

function(nico_player target)
    cmake_parse_arguments(P "SMOOTH_DELIVERY;REFRESH_CLOCK;TWO_IN_FLIGHT" "NAME;RC;TITLE;YEAR;CREDIT;OUTPUT;PRESENT_QUEUE" "WITHOUT;NOT_YET" ${ARGN})
    if(NOT P_NAME OR NOT P_RC)
        message(FATAL_ERROR "nico_player: ${target} needs a NAME and its resources (RC)")
    endif()
    if(NOT P_TITLE)
        set(P_TITLE "${P_NAME}")
    endif()
    set(delivery false)
    if(P_SMOOTH_DELIVERY)
        set(delivery true)
    endif()
    set(queue 0)
    if(P_PRESENT_QUEUE)
        if(NOT P_PRESENT_QUEUE MATCHES "^[23]$")
            message(FATAL_ERROR "nico_player: ${target}: PRESENT_QUEUE is 2 or 3")
        endif()
        set(queue ${P_PRESENT_QUEUE})
    endif()
    set(refreshes false)
    if(P_REFRESH_CLOCK)
        set(refreshes true)
    endif()
    set(two false)
    if(P_TWO_IN_FLIGHT)
        set(two true)
    endif()
    set(debug false)
    if(NICO_PLAYER_DEBUG)
        set(debug true)
    endif()
    list(JOIN P_WITHOUT " " without)
    list(JOIN P_NOT_YET " " not_yet)
    set(out ${CMAKE_CURRENT_SOURCE_DIR})
    if(P_OUTPUT)
        get_filename_component(out "${P_OUTPUT}" ABSOLUTE)
    endif()
    set(work ${CMAKE_CURRENT_BINARY_DIR}/player_${target})
    file(CONFIGURE OUTPUT ${work}/program.cpp @ONLY CONTENT
"// Made by the engine's cmake/nico_player.cmake: which program this is.
#include \"program.h\"

const viewer::Program viewer::PROGRAM = {\"@P_NAME@\", \"@target@\", \"save\", \"save/pipeline_cache.bin\", true,
                                         \"@P_TITLE@\", \"@P_CREDIT@\", @debug@, \"@P_YEAR@\", \"@without@\", @delivery@,
                                         @queue@, @refreshes@, @two@, \"@not_yet@\"};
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
