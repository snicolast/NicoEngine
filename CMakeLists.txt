cmake_minimum_required(VERSION 3.27)
project(NicoEngine C CXX)

# Ninja learns each file's headers from cl's /showIncludes lines, which a
# Visual Studio in another language translates: the prefix is taken from cl
# itself, in UTF-8 (as SegaRally2Native's CMakeLists.txt does, see there)
if(MSVC AND CMAKE_GENERATOR MATCHES "Ninja")
  file(WRITE "${CMAKE_BINARY_DIR}/showincludes.c" "#include <stddef.h>\n")
  execute_process(COMMAND "${CMAKE_C_COMPILER}" /nologo /showIncludes /Zs showincludes.c
                  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" OUTPUT_VARIABLE _incl ERROR_VARIABLE _incl ENCODING UTF8)
  if(_incl MATCHES "\n([^\n]*[^ \n]) *[A-Za-z]:\\\\[^\n]*stddef\\.h")
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "${CMAKE_MATCH_1} ")
  endif()
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# No C++ modules anywhere: no target is scanned for them. (SDL3's own
# CMakeLists.txt asks for CMake's newer policies, CMP0155 among them, so with
# C++20 set here its C++ was scanned: dyndep files that a build restarted by
# a new configure trips Ninja on, "Assertion failed: edge && !edge->outputs_ready()")
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if(WIN32 AND NOT MSVC)
    # clang or GCC for Windows: their C++ runtime goes inside each program
    add_link_options(-static)
endif()

# What is here:
#   frame/    Nico Frame, the frame of a game as the engine holds it, and the
#             tools that work on it. Compiled with no game
#   render/   the engine's renderer: it draws a Nico Frame
#   model3/   the Model 3 adapter: a game's frames made into Nico Frames, from
#             a snapshot or from the game itself, running
#   input/    the gamepads a game is played with, read once for every game
#   modules/  the control modules a game is played with (NICO_MODULE_*): the
#             light guns and the lever. Compiled with no game
#   api/      the game API (docs/GAME_API.md): what a game gives the engine
#   viewer/   NicoEngine.exe, the editor and viewer: one program for every game
#
# The adapter does not read a game's frames by itself yet: it is compiled with
# each game's own scene builder, tile generator and texture pack, read from a
# checkout of that game and compiled as they are. Nothing of them is copied
# here. So that several games' builders, which have the same names, fit in
# one program, each game's sources are compiled inside a namespace of its own
# (nico_wrap below).
#
# The libraries are the engine's own: glslang, volk and the Vulkan headers in
# third_party/, SDL3 downloaded as third_party/deps.txt names it. No game's
# copies are used, so the engine builds the same whichever games are there.
set(SR2_DIR "${CMAKE_SOURCE_DIR}/../SegaRally2Native" CACHE PATH "A checkout of SegaRally2Native")
option(NICO_TESTS "Build the unit tests" ON)
if(NICO_TESTS)
    enable_testing()
endif()

# glslang compiles the GLSL shaders to SPIR-V during the build (no SDK needed)
set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
set(ENABLE_GLSLANG_BINARIES ON CACHE BOOL "" FORCE)
set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(ENABLE_SPVREMAPPER OFF CACHE BOOL "" FORCE)
set(SKIP_GLSLANG_INSTALL ON CACHE BOOL "" FORCE)
if(MSVC)
    # (glslang's precompiled header has the full path of pch.h in UTF-8)
    add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>)
endif()

set(NICO_ENGINE_DIRS ${CMAKE_SOURCE_DIR}/frame ${CMAKE_SOURCE_DIR}/render ${CMAKE_SOURCE_DIR}/modules ${CMAKE_SOURCE_DIR}/api ${CMAKE_SOURCE_DIR}/host)
# A game's own headers that stay outside its namespace too, as the engine's:
# libraries written to be in the global one (the OGS-TS writer names its
# types from it, ::ogs::...)
set(NICO_OUTSIDE "/third_party/ogs_telemetry/")
set(NICO_GAMES)         # the games found, by id

# nico_wrap(<out variable> <namespace> <folder for the generated files>
#           SOURCES <file>... INCLUDE <folder>... [MAIN <function>])
# For each source, a file that compiles it inside the namespace:
#     #include <every system header it uses>
#     #include "every header of the engine it uses"
#     namespace <namespace> {
#     #include "<the source>"
#     }
# The headers that are not to be inside the namespace are included first, so
# that their own guards leave them out when the source asks for them: those
# in <...>, the engine's (frame/, render/, modules/), whose types are the same for
# every game, and the libraries in NICO_OUTSIDE. They are found by reading the source and what it includes, as
# the compiler would look for it (INCLUDE: the target's include folders).
# Only the headers of that one source: Windows' define words (near, far) that
# a source written without them may well use. And as that source takes them:
# one that asks for the lean windows.h gets the lean one here too.
# MAIN: the source's function to run as the program's main.
function(nico_wrap out namespace folder)
    cmake_parse_arguments(W "" "MAIN" "SOURCES;INCLUDE" ${ARGN})
    set(result)
    foreach(source ${W_SOURCES})
        get_filename_component(source "${source}" ABSOLUTE)
        set(todo "${source}")
        set(seen)
        set(system)
        set(engine)
        file(STRINGS "${source}" lean REGEX "^[ \t]*#[ \t]*define[ \t]+WIN32_LEAN_AND_MEAN")
        while(todo)
            list(POP_FRONT todo file)
            if(file IN_LIST seen)
                continue()
            endif()
            list(APPEND seen "${file}")
            get_filename_component(here "${file}" DIRECTORY)
            file(STRINGS "${file}" lines REGEX "^[ \t]*#[ \t]*include[ \t]*[<\"][^>\"]+[>\"]")
            foreach(line ${lines})
                if(line MATCHES "#[ \t]*include[ \t]*<([^>]+)>")
                    list(APPEND system "${CMAKE_MATCH_1}")
                elseif(line MATCHES "#[ \t]*include[ \t]*\"([^\"]+)\"")
                    set(name "${CMAKE_MATCH_1}")
                    foreach(dir "${here}" ${W_INCLUDE})
                        if(EXISTS "${dir}/${name}")
                            get_filename_component(found "${dir}/${name}" ABSOLUTE)
                            get_filename_component(found_dir "${found}" DIRECTORY)
                            if((found_dir IN_LIST NICO_ENGINE_DIRS OR found MATCHES "${NICO_OUTSIDE}") AND NOT found IN_LIST engine)
                                list(APPEND engine "${found}")
                            endif()
                            list(APPEND todo "${found}")
                            break()
                        endif()
                    endforeach()
                endif()
            endforeach()
        endwhile()
        list(REMOVE_DUPLICATES system)
        # (another processor's: the compiler has the file and stops at it. A
        # source asks for it under a condition, which is not read here)
        list(REMOVE_ITEM system "arm_neon.h")
        if("windows.h" IN_LIST system)   # (before the Windows headers that need it)
            list(REMOVE_ITEM system "windows.h")
            list(PREPEND system "windows.h")
        endif()
        set(text "// Made by CMakeLists.txt (nico_wrap): ${source} inside a namespace of its game's own.\n")
        # (a game's source can tell it is the engine that compiles it: one that
        # draws with the engine's renderer builds its scene in that renderer's
        # form for itself, and in the form the adapter reads here)
        string(APPEND text "#ifndef NICO_IN_ENGINE\n#define NICO_IN_ENGINE 1\n#endif\n")
        # (the engine's code never has Windows' min and max in its way)
        string(APPEND text "#ifndef NOMINMAX\n#define NOMINMAX\n#endif\n")
        if(lean)
            string(APPEND text "#ifndef WIN32_LEAN_AND_MEAN\n#define WIN32_LEAN_AND_MEAN\n#endif\n")
        endif()
        foreach(header ${system})
            # (asked for under a condition in the source, perhaps: only where there is one)
            string(APPEND text "#if __has_include(<${header}>)\n#include <${header}>\n#endif\n")
        endforeach()
        foreach(header ${engine})
            string(APPEND text "#include \"${header}\"\n")
        endforeach()
        string(APPEND text "namespace ${namespace} {\n#include \"${source}\"\n}\n")
        if(W_MAIN)
            string(APPEND text "int main() { return ${namespace}::${W_MAIN}(); }\n")
        endif()
        get_filename_component(name "${source}" NAME)
        set(wrapped "${folder}/${name}")
        if(wrapped IN_LIST result)
            message(FATAL_ERROR "nico_wrap: two sources named ${name}")
        endif()
        file(CONFIGURE OUTPUT "${wrapped}" CONTENT "${text}" @ONLY)
        list(APPEND result "${wrapped}")
    endforeach()
    set(${out} ${result} PARENT_SCOPE)
endfunction()

# nico_game_side(<id> <folder>): where a game's side for the engine is, in
# NICO_SIDE, and what the engine compiles of the game, in NICO_GAME_*. A game
# that keeps the game API (docs/GAME_API.md) has its side in its own
# src/engine/, with nico_game.cmake saying what of it the engine compiles;
# one that does not yet has it here, in model3/games/<id>/, and the lists
# where the engine calls nico_model3_game and nico_model3_live for it.
file(STRINGS ${CMAKE_SOURCE_DIR}/api/nico_game_api.h NICO_GAME_API_VERSION REGEX "^#define NICO_GAME_API_VERSION ")
string(REGEX REPLACE "^#define NICO_GAME_API_VERSION +([0-9]+).*" "\\1" NICO_GAME_API_VERSION "${NICO_GAME_API_VERSION}")
macro(nico_game_side id dir)
    set(NICO_GAME_API)
    set(NICO_GAME_ADAPTER_SOURCES)
    set(NICO_GAME_LIVE_SOURCES)
    set(NICO_GAME_LIVE_C_SOURCES)
    set(NICO_GAME_LIVE_INCLUDE)
    set(NICO_GAME_MUSASHI)
    set(NICO_GAME_HOST live_host.cpp)
    set(NICO_GAME_START live_game.cpp)
    if(EXISTS ${dir}/src/engine/nico_game.cmake)
        include(${dir}/src/engine/nico_game.cmake)
        set(NICO_SIDE ${dir}/src/engine)
        if(NOT "${NICO_GAME_ID}" STREQUAL "${id}")
            message(FATAL_ERROR "${dir}/src/engine/nico_game.cmake is the side of the game \"${NICO_GAME_ID}\", not of ${id}")
        endif()
        if(NICO_GAME_API LESS NICO_GAME_API_VERSION)
            message(WARNING "The game in ${dir} keeps the game API version ${NICO_GAME_API}; the engine's is "
                            "${NICO_GAME_API_VERSION} (docs/GAME_API.md): it is read as a game of ${NICO_GAME_API}. "
                            "A git pull of that folder brings the newest it has.")
        endif()
    elseif(EXISTS ${CMAKE_SOURCE_DIR}/model3/games/${id})
        set(NICO_SIDE ${CMAKE_SOURCE_DIR}/model3/games/${id})
    else()
        message(FATAL_ERROR "The game in ${dir} is older than the engine needs: its side for the engine "
                            "(src/engine/, docs/NICOENGINE.md) is not there. Update that folder (git pull) and build again.")
    endif()
endmacro()

# The game API's frames (version 6): a Nico Frame as the API's view of it
# and back (frame/frame_view.h), and the tables a game's adapter gives its
# frames through (frame/frame_tables.h). Every adapter gives its frames
# through them, and the engine reads them so, whether the game is compiled
# in or a module of its own. No game in it
add_library(nico_frames STATIC frame/frame_view.cpp frame/frame_tables.cpp)
target_include_directories(nico_frames PUBLIC frame api)
if(MSVC)
    target_compile_options(nico_frames PRIVATE /W4 /utf-8)
endif()

# nico_model3_game(<id> <folder> [SOURCES <the game's own files, from its src/video>...])
# (SOURCES: for a game whose side is still the engine's; one that keeps the
# API lists them in its nico_game.cmake)
# The Model 3 adapter for one game: the object library model3_<id>, in the
# namespace nico_<id>, and its test adapter_test_<id>
function(nico_model3_game id dir)
    cmake_parse_arguments(G "" "" "SOURCES" ${ARGN})
    if("${dir}" STREQUAL "")   # (-DSR2_DIR= : without this game)
        message(STATUS "Adapter for ${id}: not built (no folder given)")
        return()
    endif()
    file(TO_CMAKE_PATH "${dir}" dir)
    get_filename_component(dir "${dir}" ABSOLUTE)
    if(NOT EXISTS ${dir}/src/video/r3d_scene.cpp)
        message(STATUS "Adapter for ${id}: not built (no game in ${dir})")
        return()
    endif()
    # (the adapter reads the models the builder drew: a checkout from before a game's builder gave them is too old)
    file(STRINGS ${dir}/src/video/r3d_scene.h gives_models REGEX "instances\\(\\) const")
    if(NOT gives_models)
        message(FATAL_ERROR "The game in ${dir} is older than the adapter needs (its scene builder does not give "
                            "the models it drew). Update that folder (git pull) and build again.")
    endif()
    nico_game_side(${id} ${dir})
    message(STATUS "Adapter for ${id}: with the scene builder of ${dir}, its side in ${NICO_SIDE}")
    set(video ${dir}/src/video)
    # The game's packs (HD textures, letters and 2D pictures from a textures/
    # folder): Star Wars Trilogy took them out of its own code (2026-11-24),
    # and its builder no longer marks a texture's replacement
    # (model3/game_packs.h tells the engine's code which games have them)
    set(packs)
    foreach(f texture_pack.cpp text_hd.cpp pack2d.cpp)
        if(EXISTS ${video}/${f})
            list(APPEND packs ${video}/${f})
        endif()
    endforeach()
    set(own)
    foreach(f ${G_SOURCES} ${NICO_GAME_ADAPTER_SOURCES})
        list(APPEND own ${video}/${f})
    endforeach()
    # (the game's side before the engine's: both have files of the same name.
    # The engine's own folder last: a game that draws with the engine's
    # renderer asks for that renderer's headers by <render/...>)
    set(include ${NICO_SIDE} ${CMAKE_SOURCE_DIR}/model3 ${video} ${CMAKE_SOURCE_DIR}/frame ${CMAKE_SOURCE_DIR}/api ${CMAKE_SOURCE_DIR})
    # The reading of pictures (image_io.h, which the adapter asks for too):
    # the game's own, or, for a game that draws with the engine's renderer,
    # that renderer's, which the engine has already (render/image_io.cpp;
    # the tests here take it by themselves)
    set(image_io)
    set(engine_image_io)
    if(EXISTS ${video}/image_io.cpp)
        set(image_io ${video}/image_io.cpp)
    else()
        set(engine_image_io ${CMAKE_SOURCE_DIR}/render/image_io.cpp)
        list(APPEND include ${CMAKE_SOURCE_DIR}/render)
    endif()
    set(NICO_IMAGE_IO_${id} "${engine_image_io}" PARENT_SCOPE)
    nico_wrap(sources nico_${id} ${CMAKE_BINARY_DIR}/model3-${id}
        INCLUDE ${include}
        SOURCES
            model3/capture.cpp
            model3/real3d_frame.cpp
            model3/screen_pack.cpp
            model3/snapshot_source.cpp
            model3/view_backs.cpp
            model3/whole_world.cpp
            model3/scene_report.cpp
            model3/game_space.cpp
            ${video}/r3d_state.cpp
            ${video}/r3d_scene.cpp
            ${video}/r3d_screen.cpp
            ${video}/r3d_world.cpp
            ${image_io}
            ${video}/tilegen.cpp
            ${video}/sky_pack.cpp
            ${packs}
            ${own})
    add_library(model3_${id} OBJECT ${sources})
    target_include_directories(model3_${id} PRIVATE ${include})
    # (its frames go out through the API's tables: whatever links it has them)
    target_link_libraries(model3_${id} PUBLIC nico_frames)
    if(MSVC)
        target_compile_options(model3_${id} PRIVATE /W4 /wd4146 /fp:strict /utf-8)
        target_compile_definitions(model3_${id} PRIVATE _CRT_SECURE_NO_WARNINGS)
    elseif(WIN32)
        # (the game's code as the game builds it)
        target_compile_options(model3_${id} PRIVATE -ffp-contract=off -fno-strict-aliasing -fwrapv)
    endif()

    # The adapter without a window: a frame made by hand through the game's
    # builder, the adapter and the engine's own tools
    if(NICO_TESTS)
        set(test adapter_test_${id})
        nico_wrap(test_source nico_${id} ${CMAKE_BINARY_DIR}/model3-${id}
            INCLUDE ${include} ${CMAKE_SOURCE_DIR}/render
            SOURCES tests/adapter_test.cpp
            MAIN adapter_test_main)
        add_executable(${test} ${test_source} frame/free_view.cpp render/frame_scene.cpp render/real3d_textures.cpp ${engine_image_io})
        target_include_directories(${test} PRIVATE ${include} render)
        target_link_libraries(${test} PRIVATE model3_${id} ole32 windowscodecs)
        if(MSVC)
            target_compile_options(${test} PRIVATE /W4 /utf-8)
            target_compile_definitions(${test} PRIVATE _CRT_SECURE_NO_WARNINGS)
        endif()
        add_test(NAME adapter_${id} COMMAND ${test})
    endif()
    list(APPEND NICO_GAMES ${id})
    set(NICO_GAMES ${NICO_GAMES} PARENT_SCOPE)
endfunction()

nico_model3_game(sr2 "${SR2_DIR}" SOURCES r3d_dust.cpp)
# (a game that makes its own module, by cmake/nico_game_module.cmake, is
# not compiled in: the engine opens it with its folder)

if(NOT NICO_GAMES)
    message(FATAL_ERROR "No game found. The adapters are built with a game's scene builder: give the folder of "
                        "SegaRally2Native (-DSR2_DIR=...), or put it next to this one.")
endif()

# SDL3, for the gamepads and the wheels only (no window, sound or drawing of
# its own), linked statically: the version the games use, as this
# repository's third_party/deps.txt names it (file, URL, SHA256). Downloaded
# once at configure time, or taken from third_party/downloads when it was
# saved there by hand
include(FetchContent)
set(NICO_THIRD_PARTY ${CMAKE_SOURCE_DIR}/third_party)
file(STRINGS ${NICO_THIRD_PARTY}/deps.txt sdl REGEX "^SDL3 ")
string(STRIP "${sdl}" sdl)
string(REGEX REPLACE "[ \t]+" ";" sdl "${sdl}")
list(LENGTH sdl sdl_words)
if(NOT sdl_words EQUAL 4)
    message(FATAL_ERROR "No SDL3 line (name, file, URL, SHA256) in ${NICO_THIRD_PARTY}/deps.txt")
endif()
list(GET sdl 1 sdl_file)
list(GET sdl 2 sdl_url)
list(GET sdl 3 sdl_hash)
if(EXISTS ${NICO_THIRD_PARTY}/downloads/${sdl_file})
    set(sdl_url ${NICO_THIRD_PARTY}/downloads/${sdl_file})
endif()
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
foreach(sub AUDIO VIDEO GPU RENDER CAMERA POWER DIALOG TRAY)
    set(SDL_${sub} OFF CACHE BOOL "" FORCE)
endforeach()
# SDL looks for DirectInput only with its audio or video on (both off above).
# MSVC gets it anyway; clang or GCC for Windows do not, and without it the
# wheels that only speak DirectInput are not seen and no wheel has force
# feedback (as the games' own CMakeLists.txt say)
if(WIN32 AND NOT MSVC)
    set(HAVE_DINPUT_H 1 CACHE INTERNAL "Have include dinput.h")
endif()
FetchContent_Declare(SDL3
    URL ${sdl_url}
    URL_HASH SHA256=${sdl_hash}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(SDL3)

# Dear ImGui (its docking branch, v1.92.4-docking): the editor's panels
# (viewer/editor.*), drawn over the frame with its Win32 and Vulkan back ends.
# Its few files are kept in this repository (third_party/imgui): nothing to
# download. It has no CMakeLists.txt of its own: the library is made below
set(imgui_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)

# nico_model3_live(<id> <folder> SOURCES <the game's own files, from its src>...
#                  [ENGINE_SOURCES <the engine's own for that game, besides its live_host.cpp>...]
#                  [C_SOURCES <the game's C files, from its folder>...]
#                  [INCLUDE <folders of the game's>...] [MUSASHI <its folder of the 68000 core>])
# The game itself, running inside the engine: the object libraries live_<id>
# and live_game_<id>, in the namespace nico_<id> as the adapter. The first is
# the game's own emulator of the board (src/runtime, src/audio) and its
# recompiled program, compiled as they are, with the engine in the place of
# the game's window (model3/live_source.cpp, the game side's live_host.cpp);
# the second is what starts that game (the game side's live_game.cpp), which
# the test live_test_<id> puts a game of its own in the place of.
#
# The recompiled program is made from the ROM by the game's own build, on the
# PC of whoever has the ROM (<folder>/build/gen): a game that was never built
# there is left out, and so it is wherever there is no ROM.
# NICO_LIVE_STANDIN: an empty program in its place, so that the rest builds
# and links without a ROM (the automatic builds). What it makes starts no game.
option(NICO_LIVE "Build the games that can run inside the engine (each needs that game built in its folder)" ON)
option(NICO_LIVE_STANDIN "Build them with an empty program in the place of the recompiled one: it runs no game" OFF)
set(NICO_LIVE_GAMES)   # the ones built, by id
function(nico_model3_live id dir)
    cmake_parse_arguments(L "" "MUSASHI" "SOURCES;ENGINE_SOURCES;C_SOURCES;INCLUDE" ${ARGN})
    if(NOT TARGET model3_${id})   # (no adapter: no game in that folder)
        return()
    endif()
    if(NOT NICO_LIVE)
        message(STATUS "Game ${id} running in the engine: not built (NICO_LIVE is off)")
        return()
    endif()
    file(TO_CMAKE_PATH "${dir}" dir)
    get_filename_component(dir "${dir}" ABSOLUTE)
    nico_game_side(${id} ${dir})
    list(APPEND L_SOURCES ${NICO_GAME_LIVE_SOURCES})
    list(APPEND L_C_SOURCES ${NICO_GAME_LIVE_C_SOURCES})
    list(APPEND L_INCLUDE ${NICO_GAME_LIVE_INCLUDE})
    if(NICO_GAME_MUSASHI)
        set(L_MUSASHI ${NICO_GAME_MUSASHI})
    endif()
    set(GEN_SOURCES)
    if(NICO_LIVE_STANDIN)
        set(gen ${CMAKE_BINARY_DIR}/live-${id}-standin)
        file(CONFIGURE OUTPUT ${gen}/fns.h @ONLY CONTENT
"// Made by CMakeLists.txt (NICO_LIVE_STANDIN): in the place of the game's recompiled program.
#pragma once
#include \"ppc_rt.h\"

void fn_FFF00100(Ctx& c);

struct FnEntry { uint32_t addr; void (*fn)(Ctx&); };
extern const FnEntry g_fn_table[];
extern const int g_fn_count;
")
        file(CONFIGURE OUTPUT ${gen}/table.cpp @ONLY CONTENT
"// Made by CMakeLists.txt (NICO_LIVE_STANDIN): in the place of the game's recompiled program.
#include \"fns.h\"

void fn_FFF00100(Ctx&) {}
const FnEntry g_fn_table[] = {{0xFFF00100u, fn_FFF00100}};
const int g_fn_count = 1;
")
        set(GEN_SOURCES ${gen}/table.cpp)
        message(STATUS "Game ${id} running in the engine: built with a stand-in for its program (it starts no game)")
    else()
        set(gen ${dir}/build/gen)
        if(EXISTS ${gen}/files.cmake AND EXISTS ${gen}/fns.h)
            set(GEN_DIR ${gen})
            include(${gen}/files.cmake)
        endif()
        foreach(f ${GEN_SOURCES})
            if(NOT EXISTS ${f})   # (a build that was cleaned half way)
                set(GEN_SOURCES)
                break()
            endif()
        endforeach()
        if(NOT GEN_SOURCES)
            message(STATUS "Game ${id} running in the engine: not built (the game itself was never built in ${dir}: "
                           "its recompiled program is made from the ROM by its own build)")
            return()
        endif()
        list(LENGTH GEN_SOURCES count)
        message(STATUS "Game ${id} running in the engine: with the program of ${gen} (${count} files)")
    endif()

    set(own)
    foreach(f ${L_SOURCES})
        list(APPEND own ${dir}/src/${f})
    endforeach()
    set(c_sources)
    foreach(f ${L_C_SOURCES})
        list(APPEND c_sources ${dir}/${f})
    endforeach()
    set(game_include)
    foreach(f ${L_INCLUDE})
        list(APPEND game_include ${dir}/${f})
    endforeach()
    if(L_MUSASHI)
        # Musashi (the 68000 of the sound boards): m68kmake writes its opcode tables
        set(musashi ${dir}/${L_MUSASHI})
        set(musashi_gen ${CMAKE_BINARY_DIR}/musashi-${id})
        add_executable(m68kmake_${id} ${musashi}/m68kmake.c)
        target_compile_definitions(m68kmake_${id} PRIVATE _CRT_SECURE_NO_WARNINGS)
        if(MSVC)
            target_compile_options(m68kmake_${id} PRIVATE /Od)   # (the generator misbehaves when optimised by MSVC)
        endif()
        add_custom_command(OUTPUT ${musashi_gen}/m68kops.c ${musashi_gen}/m68kops.h
            COMMAND ${CMAKE_COMMAND} -E make_directory ${musashi_gen}
            COMMAND $<TARGET_FILE:m68kmake_${id}> ${musashi_gen} ${musashi}/m68k_in.c
            DEPENDS m68kmake_${id} ${musashi}/m68k_in.c
            COMMENT "Musashi opcode tables (${id})")
        list(APPEND c_sources ${musashi}/m68kcpu.c ${musashi}/softfloat/softfloat.c ${musashi_gen}/m68kops.c)
        # (its disassembler, as the game's own build has it: The Lost World
        # left it out, and the memory reads it calls with it, 2026-11-25)
        file(STRINGS ${dir}/CMakeLists.txt dasm REGEX "m68kdasm\\.c")
        if(dasm)
            list(APPEND c_sources ${musashi}/m68kdasm.c)
        endif()
        list(APPEND game_include ${musashi} ${musashi_gen})
    endif()

    set(include ${NICO_SIDE} ${CMAKE_SOURCE_DIR}/model3 ${dir}/src/runtime ${dir}/src/video
        ${gen} ${game_include} ${CMAKE_SOURCE_DIR}/frame ${CMAKE_SOURCE_DIR}/modules ${CMAKE_SOURCE_DIR}/api ${CMAKE_SOURCE_DIR}/host
        ${CMAKE_SOURCE_DIR})   # (the engine's own folder: a game's <render/...>, as in nico_model3_game)
    if(NICO_IMAGE_IO_${id})   # (... and image_io.h, for a game without its own)
        list(APPEND include ${CMAKE_SOURCE_DIR}/render)
    endif()
    nico_wrap(sources nico_${id} ${CMAKE_BINARY_DIR}/live-${id}
        INCLUDE ${include}
        SOURCES
            model3/live_source.cpp
            model3/live_frames.cpp
            ${NICO_SIDE}/${NICO_GAME_HOST}
            ${L_ENGINE_SOURCES}
            ${own})
    nico_wrap(game_source nico_${id} ${CMAKE_BINARY_DIR}/live-${id}
        INCLUDE ${include}
        SOURCES ${NICO_SIDE}/${NICO_GAME_START})
    nico_wrap(program nico_${id} ${CMAKE_BINARY_DIR}/live-${id}
        INCLUDE ${include}
        SOURCES ${GEN_SOURCES})
    add_library(live_${id} OBJECT ${sources} ${program} ${c_sources})
    add_library(live_game_${id} OBJECT ${game_source})
    # The game's C (the 68000 and Z80 cores, the MP3 decoder) has no namespace
    # to be compiled in, and every game brings its own: its names are given
    # the game's id, in every file of the game that says them (model3/c_names.txt)
    file(STRINGS ${CMAKE_SOURCE_DIR}/model3/c_names.txt names REGEX "^[A-Za-z_]")
    set(text "// Made by CMakeLists.txt (nico_model3_live) from model3/c_names.txt: the game's C names, with its id.\n")
    foreach(name ${names})
        string(APPEND text "#define ${name} nico_${id}_${name}\n")
    endforeach()
    file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/live-${id}/c_names.h CONTENT "${text}" @ONLY)
    # (and the game's table, nico_game_entry, which a game's module exports by
    # that name: compiled into the engine, each game's has its own)
    foreach(lib live_${id} live_game_${id})
        if(MSVC)
            target_compile_options(${lib} PRIVATE "/FI${CMAKE_BINARY_DIR}/live-${id}/c_names.h")
        else()
            target_compile_options(${lib} PRIVATE -include "${CMAKE_BINARY_DIR}/live-${id}/c_names.h")
        endif()
        # A game that gives its table (version 2 on): the engine's host calls it
        if(NOT "${NICO_GAME_API}" STREQUAL "" AND NOT NICO_GAME_API LESS 2)
            target_compile_definitions(${lib} PRIVATE NICO_GAME_TABLE)
        endif()
    endforeach()
    if(NICO_LIVE_STANDIN)
        target_compile_definitions(live_game_${id} PRIVATE NICO_LIVE_STANDIN)
    endif()
    foreach(lib live_${id} live_game_${id})
        target_include_directories(${lib} PRIVATE ${include})
        # (a game's own code for its wheel reads it with SDL)
        target_link_libraries(${lib} PRIVATE SDL3::SDL3-static)
        target_link_libraries(${lib} PUBLIC nico_frames)
        if(WIN32)
            # (Sega Rally 2's telemetry sends by UDP: runtime/telemetry.cpp, telemetry_ogs.cpp)
            target_link_libraries(${lib} PRIVATE ws2_32)
        endif()
        if(MSVC)
            # /bigobj: the recompiled files hold many functions. As the game builds them
            target_compile_options(${lib} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/bigobj /W4 /wd4146 /wd4102 /fp:strict /utf-8>)
            target_compile_definitions(${lib} PRIVATE _CRT_SECURE_NO_WARNINGS)
        elseif(WIN32)
            # a*b+c stays two operations (the game's floating point must not
            # change), memory of any type is read as any other, integers wrap around
            target_compile_options(${lib} PRIVATE -ffp-contract=off -fno-strict-aliasing -fwrapv)
            if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
                target_compile_options(${lib} PRIVATE -Wa,-mbig-obj)
            endif()
        endif()
    endforeach()
    if(MSVC)
        # (boot loops that never return leave unreachable code after them: harmless)
        set_source_files_properties(${program} PROPERTIES COMPILE_OPTIONS /wd4702)
    endif()
    # What can be tried of it without a ROM: the emulator's own code and the
    # engine's, with a game in live_game.cpp's place that only says it started,
    # and the frames a game would publish written by hand
    if(NICO_TESTS)
        set(test live_test_${id})
        nico_wrap(test_source nico_${id} ${CMAKE_BINARY_DIR}/live-${id}
            INCLUDE ${include}
            SOURCES tests/live_test.cpp
            MAIN live_test_main)
        add_executable(${test} ${test_source} frame/free_view.cpp frame/settings.cpp host/game_table.cpp host/hosted_live.cpp
                       modules/light_guns.cpp modules/light_gun_outputs.cpp modules/lever.cpp ${NICO_IMAGE_IO_${id}})
        target_include_directories(${test} PRIVATE ${include})
        # (a game that gives its table: the test's stands in for it, by the game's own name of it)
        if(NOT "${NICO_GAME_API}" STREQUAL "" AND NOT NICO_GAME_API LESS 2)
            target_compile_definitions(${test} PRIVATE NICO_GAME_TABLE)
            if(MSVC)
                set_source_files_properties(${test_source} PROPERTIES COMPILE_OPTIONS "/FI${CMAKE_BINARY_DIR}/live-${id}/c_names.h")
            else()
                set_source_files_properties(${test_source} PROPERTIES COMPILE_OPTIONS "-include;${CMAKE_BINARY_DIR}/live-${id}/c_names.h")
            endif()
        endif()
        target_link_libraries(${test} PRIVATE live_${id} model3_${id} SDL3::SDL3-static winmm ole32 windowscodecs ws2_32)
        if(MSVC)
            target_compile_options(${test} PRIVATE /W4 /utf-8)
            target_compile_definitions(${test} PRIVATE _CRT_SECURE_NO_WARNINGS)
        endif()
        add_test(NAME live_${id} COMMAND ${test})
    endif()
    list(APPEND NICO_LIVE_GAMES ${id})
    set(NICO_LIVE_GAMES ${NICO_LIVE_GAMES} PARENT_SCOPE)
endfunction()

nico_model3_live(sr2 "${SR2_DIR}"
    ENGINE_SOURCES model3/games/sr2/live_drive.cpp model3/games/sr2/live_wheel.cpp
    SOURCES
        runtime/runtime.cpp
        runtime/eeprom.cpp
        runtime/disk_writer.cpp
        runtime/jtag.cpp
        runtime/drive_board.cpp
        runtime/inputs.cpp
        runtime/wheel.cpp
        runtime/scsi53c810.cpp
        runtime/game_hooks.cpp
        runtime/pad_rumble.cpp
        runtime/telemetry.cpp
        runtime/telemetry_ogs.cpp
        audio/audio_out.cpp
        audio/audio_stream.cpp
        audio/scsp.cpp
        audio/sound_board.cpp
        audio/dsb2.cpp
    C_SOURCES third_party/z80/z80.c
    INCLUDE third_party/z80 third_party/minimp3
    MUSASHI third_party/musashi)

# The games the viewer is built with: nico_games() in nico_games.h
set(text "// Made by CMakeLists.txt: the games this build has an adapter for.\n#pragma once\n#include <memory>\n#include <vector>\n\n#include \"source.h\"\n\n")
set(list)
foreach(id ${NICO_GAMES})
    string(APPEND text "namespace nico_${id} {\nconst nico::Game& game_entry();\n}\n")
    list(APPEND list "&nico_${id}::game_entry()")
endforeach()
list(JOIN list ", " list)
string(APPEND text "\ninline std::vector<const nico::Game*> nico_games() { return {${list}}; }\n")
# ... and the ones it can run: nico_live()
string(APPEND text "\n// The game itself, to run: nullptr for one this build has no program of\n")
foreach(id ${NICO_LIVE_GAMES})
    string(APPEND text "namespace nico_${id} {\nstd::unique_ptr<nico::Live> make_live();\n}\n")
endforeach()
string(APPEND text "inline std::unique_ptr<nico::Live> nico_live(const nico::Game* game) {\n")
foreach(id ${NICO_LIVE_GAMES})
    string(APPEND text "    if (game == &nico_${id}::game_entry()) return nico_${id}::make_live();\n")
endforeach()
string(APPEND text "    (void)game;\n    return nullptr;\n}\n")
string(APPEND text "inline bool nico_can_run(const nico::Game* game) {\n")
foreach(id ${NICO_LIVE_GAMES})
    string(APPEND text "    if (game == &nico_${id}::game_entry()) return true;\n")
endforeach()
string(APPEND text "    (void)game;\n    return false;\n}\n")
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/generated/nico_games.h CONTENT "${text}" @ONLY)

# The renderer's files and shaders (SPIR-V in headers), as a game's own
# program takes them too: render/render.cmake
add_subdirectory(${NICO_THIRD_PARTY}/glslang ${CMAKE_BINARY_DIR}/glslang EXCLUDE_FROM_ALL)
include(render/render.cmake)
nico_render_shaders(shaders)

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends
                                        ${NICO_THIRD_PARTY}/vulkan-headers/include ${NICO_THIRD_PARTY}/volk)
# (Vulkan through volk, as the renderer: the functions it loaded)
target_compile_definitions(imgui PUBLIC IMGUI_IMPL_VULKAN_USE_VOLK VK_NO_PROTOTYPES VK_USE_PLATFORM_WIN32_KHR
                                        IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
target_link_libraries(imgui PUBLIC imm32 dwmapi)

# FreeType draws the editor's letters, through Dear ImGui's own loader for it
# (misc/freetype): fitted to the pixels (hinted), which ImGui's built-in
# rasteriser does not do, and its letters come out soft. Downloaded once at
# configure time and checked against its SHA-256, linked statically, with
# none of the libraries it can use of others (it has no need of them for
# TrueType). Off: the built-in rasteriser, as before
option(NICO_FREETYPE "Draw the editor's letters with FreeType (downloaded at configure time)" ON)
if(NICO_FREETYPE)
    foreach(lib ZLIB BZIP2 PNG HARFBUZZ BROTLI)
        set(FT_DISABLE_${lib} ON CACHE BOOL "" FORCE)
    endforeach()
    set(SKIP_INSTALL_ALL ON CACHE BOOL "" FORCE)
    FetchContent_Declare(freetype
        URL https://downloads.sourceforge.net/project/freetype/freetype2/2.13.3/freetype-2.13.3.tar.xz
            https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.xz
        URL_HASH SHA256=0550350666d427c74daeb85d5ac7bb353acba5f76956395995311a9c6f063289
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(freetype)
    target_sources(imgui PRIVATE ${imgui_SOURCE_DIR}/misc/freetype/imgui_freetype.cpp)
    target_compile_definitions(imgui PUBLIC IMGUI_ENABLE_FREETYPE)
    target_link_libraries(imgui PUBLIC freetype)
endif()

# NVIDIA DLSS: the Antialiasing choices DLAA and DLSS (render/dlss.h). With
# MSVC, NVIDIA's NGX library is linked in: its files are downloaded from
# NVIDIA's own repository into the build folder, each checked against its
# SHA-256 (they are not kept here: the SDK's license does not allow
# redistributing it), with the nvngx_dlss.dll the engine loads next to
# NicoEngine.exe. NGX links with MSVC only: built with another compiler the
# engine looks for dlss_bridge.dll next to it instead (Sega Rally 2 Native's
# tools/dlss_bridge makes it). Without either, or on a graphics card without
# DLSS, those choices fall back to MSAA
option(NICO_DLSS "DLAA and DLSS (NVIDIA): download NVIDIA's DLSS SDK into the build folder" ON)
set(NICO_DLSS_SOURCE render/dlss_stub.cpp)
set(NICO_DLSS_LIB "")
set(NICO_DLSS_INCLUDE "")
set(NICO_NGX_DLL "")
if(WIN32 AND NICO_DLSS AND NOT MSVC)
    set(NICO_DLSS_SOURCE render/dlss_loader.cpp)
elseif(WIN32 AND NICO_DLSS)
    set(NGX_TAG v310.9.16)
    set(NGX_URL https://raw.githubusercontent.com/NVIDIA/DLSS/${NGX_TAG})
    set(NGX_DIR ${CMAKE_BINARY_DIR}/ngx-${NGX_TAG})
    set(NGX_OK TRUE)
    # (the library for the C runtime in a DLL, /MD, as the engine is built: _d)
    foreach(entry
            "include/nvsdk_ngx.h|include/nvsdk_ngx.h|dc38e7467cf415379c9d12ae1b6e4a494c453ed92720fb53e92aecb523e7b848"
            "include/nvsdk_ngx_defs.h|include/nvsdk_ngx_defs.h|ea23f33497cd274860d1c25a97644fce807dcb0037c594547203343103fad03e"
            "include/nvsdk_ngx_defs_vk.h|include/nvsdk_ngx_defs_vk.h|0a24d0861ace7d6b9362a67b7f08bea1b33ea123c5ce730b19133de8a891d031"
            "include/nvsdk_ngx_helpers.h|include/nvsdk_ngx_helpers.h|5bcbadfe7478b802cf6d3aca4dc5ddd7d0889b99726e69c63f9e9bd555f44471"
            "include/nvsdk_ngx_helpers_vk.h|include/nvsdk_ngx_helpers_vk.h|c192bff72138f12f770db48e12c1d8f712dfc81ea0e8e055ebb27d8dd1b31623"
            "include/nvsdk_ngx_loader.h|include/nvsdk_ngx_loader.h|abdf5f66a692620538357d29fdf78e3e2a677ee8140b7a638962ecb766585e75"
            "include/nvsdk_ngx_params.h|include/nvsdk_ngx_params.h|943bc8cc5cdae03b6303016fbad3183636f2335ae27a2d18776798c3b4efabbc"
            "include/nvsdk_ngx_vk.h|include/nvsdk_ngx_vk.h|2d364ce7132881eb669e9498fd570d74cba563b1fbebc82c235f8e1ad2dd8b6d"
            "lib/nvsdk_ngx_d.lib|lib/Windows_x86_64/x64/nvsdk_ngx_d.lib|bc43df9ec032004fde681d3e3afd01cde239e03a0125b822e88674c84287f99c"
            "bin/nvngx_dlss.dll|lib/Windows_x86_64/rel/nvngx_dlss.dll|d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e"
            "LICENSE.txt|LICENSE.txt|d4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0")
        string(REPLACE "|" ";" entry "${entry}")
        list(GET entry 0 path)
        list(GET entry 1 url)
        list(GET entry 2 sha256)
        if(NGX_OK AND NOT EXISTS ${NGX_DIR}/${path})
            if(path MATCHES "dll$")
                message(STATUS "Downloading NVIDIA's nvngx_dlss.dll (about 60 MB, once)")
            endif()
            # (a .part first: an interrupted download never leaves a cut file behind)
            file(DOWNLOAD ${NGX_URL}/${url} ${NGX_DIR}/${path}.part EXPECTED_HASH SHA256=${sha256} STATUS status)
            list(GET status 0 code)
            if(code EQUAL 0)
                file(RENAME ${NGX_DIR}/${path}.part ${NGX_DIR}/${path})
            else()
                file(REMOVE ${NGX_DIR}/${path}.part)
                message(WARNING "Could not download ${NGX_URL}/${url} (${status}): NicoEngine is built without DLAA and DLSS")
                set(NGX_OK FALSE)
            endif()
        endif()
    endforeach()
    if(NGX_OK)
        set(NICO_DLSS_SOURCE render/dlss.cpp)
        set(NICO_DLSS_LIB ${NGX_DIR}/lib/nvsdk_ngx_d.lib)
        set(NICO_DLSS_INCLUDE ${NGX_DIR}/include)
        set(NICO_NGX_DLL ${NGX_DIR}/bin/nvngx_dlss.dll)
    endif()
endif()

# The editor's own letters, Inter (third_party/inter), kept inside the exe:
# each file as an array of bytes in a source made at build time
set(NICO_FONT_SOURCES)
foreach(font Regular SemiBold)
    string(TOLOWER ${font} name)
    set(out ${CMAKE_BINARY_DIR}/fonts/inter_${name}.cpp)
    add_custom_command(OUTPUT ${out}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/fonts
        COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/third_party/inter/Inter-${font}.otf -DOUT=${out}
                -DNAME=nico_inter_${name} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
        DEPENDS third_party/inter/Inter-${font}.otf cmake/embed.cmake
        COMMENT "Font Inter ${font}")
    list(APPEND NICO_FONT_SOURCES ${out})
endforeach()

# The pads' buttons as the menus' help draws them (res/pad: an Xbox pad's, and
# a PlayStation pad's in ps/; input/pad_icons.h), kept inside the exe the same way
set(NICO_PAD_ICON_SOURCES)
foreach(icon a b x y lb rb lt rt ls rs menu view
             ps/cross ps/circle ps/square ps/triangle ps/l1 ps/r1 ps/l2 ps/r2 ps/l3 ps/r3 ps/options ps/share)
    string(REPLACE "/" "_" name ${icon})
    set(out ${CMAKE_BINARY_DIR}/pad/pad_${name}.cpp)
    add_custom_command(OUTPUT ${out}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/pad
        COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/res/pad/${icon}.png -DOUT=${out}
                -DNAME=nico_pad_${name}_png -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
        DEPENDS res/pad/${icon}.png cmake/embed.cmake
        COMMENT "Pad icon ${icon}")
    list(APPEND NICO_PAD_ICON_SOURCES ${out})
endforeach()

# NicoEngine.exe: the editor, the viewer and the host of a running game, with every game that was found. A console
# program: what it loads and what is selected is also printed
add_executable(NicoEngine
    ${NICO_FONT_SOURCES}
    ${NICO_PAD_ICON_SOURCES}
    viewer/viewer_main.cpp
    viewer/editor_window.cpp
    viewer/panel_scene.cpp
    viewer/panel_inspector.cpp
    viewer/picture_overlays.cpp
    viewer/options_window.cpp
    viewer/camera_control.cpp
    viewer/commands.cpp
    viewer/game_session.cpp
    viewer/projects.cpp
    viewer/mod_editing.cpp
    viewer/editor.cpp
    viewer/widgets.cpp
    frame/entities.cpp
    frame/gizmo.cpp
    frame/free_view.cpp
    frame/mod.cpp
    frame/model_log.cpp
    frame/settings.cpp
    modules/light_guns.cpp
    modules/light_gun_outputs.cpp
    modules/lever.cpp
    host/game_table.cpp
    host/hosted_live.cpp
    host/game_module.cpp
    render/extras.cpp
    render/frame_renderer.cpp
    render/frame_scene.cpp
    render/real3d_textures.cpp
    ${NICO_DLSS_SOURCE}
    ${NICO_RENDER_SOURCES}
    res/nicoengine.rc
    input/raw_mice.cpp
    input/sdl_devices.cpp
    input/pad_icons.cpp
    ${NICO_THIRD_PARTY}/volk/volk.c
)
add_dependencies(NicoEngine shaders)
target_include_directories(NicoEngine PRIVATE
    ${NICO_RENDER_SHADER_OUT}
    ${CMAKE_BINARY_DIR}/generated
    viewer
    frame
    render
    input
    modules
    api
    host
    ${NICO_THIRD_PARTY}/vulkan-headers/include
    ${NICO_THIRD_PARTY}/volk
    ${NICO_DLSS_INCLUDE}
)
target_link_libraries(NicoEngine PRIVATE nico_frames)
foreach(id ${NICO_GAMES})
    target_link_libraries(NicoEngine PRIVATE model3_${id})
endforeach()
foreach(id ${NICO_LIVE_GAMES})
    target_link_libraries(NicoEngine PRIVATE live_${id} live_game_${id})
endforeach()
# volk loads vulkan-1.dll at runtime: the SDK is not needed
target_compile_definitions(NicoEngine PRIVATE VK_NO_PROTOTYPES VK_USE_PLATFORM_WIN32_KHR)
# (ws2_32: the light guns' force feedback speaks to its programs over TCP, modules/light_gun_outputs.cpp)
target_link_libraries(NicoEngine PRIVATE imgui SDL3::SDL3-static winmm ole32 oleaut32 windowscodecs gdi32 dwmapi shell32 comdlg32 hid ws2_32)
if(NICO_DLSS_LIB)
    target_link_libraries(NicoEngine PRIVATE ${NICO_DLSS_LIB})
    # (NGX loads NVIDIA's DLL from the program's own folder)
    add_custom_command(TARGET NicoEngine POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${NICO_NGX_DLL} $<TARGET_FILE_DIR:NicoEngine>)
endif()
if(MSVC)
    target_compile_options(NicoEngine PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /wd4146 /fp:strict /utf-8>)
    target_compile_definitions(NicoEngine PRIVATE _CRT_SECURE_NO_WARNINGS)
elseif(WIN32)
    # (the renderer's code as the game it comes from builds it)
    target_compile_options(NicoEngine PRIVATE -ffp-contract=off -fno-strict-aliasing -fwrapv)
endif()

if(NICO_TESTS)
    # The Model 3 tools (tools/model3/: ROM tool, analyser, recompiler) on a
    # made-up game, no ROM: run where there is a Python 3.10 or later
    find_package(Python3 3.10 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME model3_tools COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/model3_tools_test.py)
        # tools/picture_check.py (the renderer's pictures before and after a change), with a stand-in engine
        add_test(NAME picture_check COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/picture_check_test.py)
    endif()
    # The Model 3 board kit (model3/board/) running a stand-in program
    add_executable(model3_board_test tests/model3_board_test.cpp model3/board/board.cpp model3/board/eeprom.cpp
        model3/board/jtag.cpp model3/board/disk_writer.cpp model3/board/scsi53c810.cpp model3/board/r3d_memory.cpp)
    target_include_directories(model3_board_test PRIVATE model3/board tests/model3_board)
    if(NOT WIN32)
        find_package(Threads REQUIRED)
        target_link_libraries(model3_board_test PRIVATE Threads::Threads)
    endif()
    add_test(NAME model3_board COMMAND model3_board_test)
    # Its frames by a screen's refreshes (board_by_refresh)
    add_executable(model3_board_refresh_test tests/model3_board_refresh_test.cpp model3/board/board.cpp model3/board/eeprom.cpp
        model3/board/jtag.cpp model3/board/disk_writer.cpp model3/board/scsi53c810.cpp model3/board/r3d_memory.cpp)
    target_include_directories(model3_board_refresh_test PRIVATE model3/board tests/model3_board)
    if(NOT WIN32)
        target_link_libraries(model3_board_refresh_test PRIVATE Threads::Threads)
    endif()
    add_test(NAME model3_board_refresh COMMAND model3_board_refresh_test)
    # The same kit as a Step 1.5 board (the 53C810, the CROM's layout, a game's saved states)
    add_executable(model3_board_step1_test tests/model3_board_step1_test.cpp model3/board/board.cpp model3/board/eeprom.cpp
        model3/board/jtag.cpp model3/board/disk_writer.cpp model3/board/scsi53c810.cpp model3/board/r3d_memory.cpp)
    target_include_directories(model3_board_step1_test PRIVATE model3/board tests/model3_board)
    if(NOT WIN32)
        target_link_libraries(model3_board_step1_test PRIVATE Threads::Threads)
    endif()
    add_test(NAME model3_board_step1 COMMAND model3_board_step1_test)
    # Its sound board (model3/sound/): the 68000 (Musashi, its opcode tables
    # made by its own generator) and the two SCSPs, with a stand-in program
    set(musashi ${CMAKE_CURRENT_SOURCE_DIR}/third_party/musashi)
    set(musashi_gen ${CMAKE_CURRENT_BINARY_DIR}/musashi)
    add_executable(nico_m68kmake ${musashi}/m68kmake.c)
    target_compile_definitions(nico_m68kmake PRIVATE _CRT_SECURE_NO_WARNINGS)
    add_custom_command(OUTPUT ${musashi_gen}/m68kops.c ${musashi_gen}/m68kops.h
        COMMAND ${CMAKE_COMMAND} -E make_directory ${musashi_gen}
        COMMAND $<TARGET_FILE:nico_m68kmake> ${musashi_gen} ${musashi}/m68k_in.c
        DEPENDS nico_m68kmake ${musashi}/m68k_in.c
        COMMENT "Musashi opcode tables")
    add_executable(model3_sound_test tests/model3_sound_test.cpp model3/sound/scsp.cpp model3/sound/sound_board.cpp
        model3/sound/audio_stream.cpp model3/sound/audio_out.cpp
        ${musashi}/m68kcpu.c ${musashi}/softfloat/softfloat.c ${musashi_gen}/m68kops.c)
    target_include_directories(model3_sound_test PRIVATE model3/sound ${musashi} ${musashi_gen})
    if(WIN32)
        target_link_libraries(model3_sound_test PRIVATE ole32)
    else()
        target_link_libraries(model3_sound_test PRIVATE Threads::Threads)
    endif()
    add_test(NAME model3_sound COMMAND model3_sound_test)
    add_executable(model3_motion_test tests/model3_motion_test.cpp)
    target_include_directories(model3_motion_test PRIVATE model3/motion)
    add_test(NAME model3_motion COMMAND model3_motion_test)
    add_executable(copy_pairing_test tests/copy_pairing_test.cpp)
    target_include_directories(copy_pairing_test PRIVATE model3/motion)
    add_test(NAME copy_pairing COMMAND copy_pairing_test)
    add_executable(vertex_motion_test tests/vertex_motion_test.cpp)
    target_include_directories(vertex_motion_test PRIVATE model3/motion)
    add_test(NAME vertex_motion COMMAND vertex_motion_test)
    # Real3D local meshes and instance lists, with synthetic memory and no image I/O.
    set(scene_kit ${CMAKE_CURRENT_SOURCE_DIR}/model3/scene)
    add_executable(model3_mesh_test tests/model3_mesh_test.cpp ${scene_kit}/r3d_mesh.cpp
        ${scene_kit}/r3d_scene.cpp ${scene_kit}/r3d_screen.cpp ${scene_kit}/r3d_world.cpp model3/board/r3d_memory.cpp)
    target_include_directories(model3_mesh_test PRIVATE ${scene_kit} model3/motion model3/board frame ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME model3_mesh COMMAND model3_mesh_test)
    if(Python3_Interpreter_FOUND)
        add_test(NAME model3_scene_profile COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/scene_profile_test.py $<TARGET_FILE:model3_mesh_test>)
    endif()
    add_executable(r3d_profile_test tests/r3d_profile_test.cpp)
    target_include_directories(r3d_profile_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME r3d_profile COMMAND r3d_profile_test)
    set_tests_properties(r3d_profile PROPERTIES ENVIRONMENT "NICO_R3D_PROFILE=r3d_profile_test")
    # Scene builder and 2D layers on synthetic frames (image I/O uses Windows).
    if(WIN32)
        add_executable(model3_scene_test tests/model3_scene_test.cpp ${scene_kit}/r3d_mesh.cpp ${scene_kit}/r3d_scene.cpp ${scene_kit}/r3d_world.cpp
            ${scene_kit}/r3d_screen.cpp ${scene_kit}/texture_pack.cpp ${scene_kit}/tilegen.cpp ${scene_kit}/sky_pack.cpp
            ${scene_kit}/sky_procedural.cpp ${scene_kit}/text_hd.cpp model3/board/r3d_memory.cpp render/image_io.cpp)
        target_include_directories(model3_scene_test PRIVATE ${scene_kit} model3/motion model3/board model3 frame api render ${CMAKE_CURRENT_SOURCE_DIR})
        target_link_libraries(model3_scene_test PRIVATE ole32 windowscodecs)
        add_test(NAME model3_scene COMMAND model3_scene_test)
    endif()
    # Nico Frame and its tools by themselves: no game is compiled in
    add_executable(frame_test tests/frame_test.cpp frame/free_view.cpp frame/mod.cpp frame/model_log.cpp frame/entities.cpp frame/gizmo.cpp)
    target_include_directories(frame_test PRIVATE frame api)
    add_test(NAME frame COMMAND frame_test)
    # A frame across the game API, both ways, and its tables (frame/frame_view.h, frame_tables.h): no game
    add_executable(frame_view_test tests/frame_view_test.cpp)
    target_link_libraries(frame_view_test PRIVATE nico_frames)
    add_test(NAME frame_view COMMAND frame_view_test)
    # The settings a player may change, their file and the menu that lists them: no game, no window
    add_executable(settings_test tests/settings_test.cpp frame/settings.cpp)
    target_include_directories(settings_test PRIVATE frame)
    add_test(NAME settings COMMAND settings_test)
    # The viewer's commands: its keys, menus and help in one table (viewer/commands.h)
    add_executable(commands_test tests/commands_test.cpp viewer/commands.cpp)
    target_include_directories(commands_test PRIVATE viewer)
    add_test(NAME commands COMMAND commands_test)
    # Editing a Mod from the viewer (viewer/mod_editing.h): a made-up frame, no window, no game
    add_executable(mod_editing_test tests/mod_editing_test.cpp viewer/mod_editing.cpp frame/mod.cpp frame/free_view.cpp frame/entities.cpp)
    target_include_directories(mod_editing_test PRIVATE viewer frame api)
    add_test(NAME mod_editing COMMAND mod_editing_test)
    # The viewer's free camera (viewer/camera_control.h): a made-up frame, the mouse as numbers, no window, no game
    add_executable(camera_control_test tests/camera_control_test.cpp viewer/camera_control.cpp frame/free_view.cpp frame/mod.cpp frame/entities.cpp)
    target_include_directories(camera_control_test PRIVATE viewer frame api)
    add_test(NAME camera_control COMMAND camera_control_test)
    # Motion Smooth's clock (viewer/smooth_pace.h): frames and refreshes made up by the test
    add_executable(pace_test tests/pace_test.cpp)
    target_include_directories(pace_test PRIVATE viewer frame)
    add_test(NAME pace COMMAND pace_test)
    # The engine's host of a game's table (host/game_table.h): a game made up by the test, no window, no board
    add_executable(game_table_test tests/game_table_test.cpp host/game_table.cpp modules/light_guns.cpp modules/light_gun_outputs.cpp modules/lever.cpp frame/settings.cpp)
    target_include_directories(game_table_test PRIVATE host api frame modules)
    target_link_libraries(game_table_test PRIVATE ws2_32)
    add_test(NAME game_table COMMAND game_table_test)
    # A game's module loaded (host/game_module.h): a library made up in plain C (tests/test_game.c), built
    # as a game's own, and again of other versions of the API and as no game's at all
    set(test_modules)
    foreach(variant game old new none)
        add_library(nico_test_${variant} MODULE tests/test_game.c)
        target_include_directories(nico_test_${variant} PRIVATE api)
        set_target_properties(nico_test_${variant} PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)
        list(APPEND test_modules nico_test_${variant})
    endforeach()
    target_compile_definitions(nico_test_old PRIVATE TEST_API_VERSION=5)
    target_compile_definitions(nico_test_new PRIVATE TEST_API_VERSION=999)
    target_compile_definitions(nico_test_none PRIVATE TEST_NO_ENTRY)
    add_executable(game_module_test tests/game_module_test.cpp host/game_module.cpp host/game_table.cpp host/hosted_live.cpp
                   modules/light_guns.cpp modules/light_gun_outputs.cpp modules/lever.cpp frame/settings.cpp)
    target_include_directories(game_module_test PRIVATE host api frame modules)
    target_link_libraries(game_module_test PRIVATE nico_frames ${CMAKE_DL_LIBS})
    if(WIN32)
        target_link_libraries(game_module_test PRIVATE ws2_32)
    endif()
    target_compile_definitions(game_module_test PRIVATE
        TEST_GAME_PATH="$<TARGET_FILE:nico_test_game>" TEST_OLD_PATH="$<TARGET_FILE:nico_test_old>"
        TEST_NEW_PATH="$<TARGET_FILE:nico_test_new>" TEST_NO_ENTRY_PATH="$<TARGET_FILE:nico_test_none>")
    add_dependencies(game_module_test ${test_modules})
    add_test(NAME game_module COMMAND game_module_test)
    # The projects as text (viewer/projects.h): the module a game's folder names, the recent ones. No file, no game
    add_executable(projects_test tests/projects_test.cpp viewer/projects.cpp)
    target_include_directories(projects_test PRIVATE viewer)
    add_test(NAME projects COMMAND projects_test)
    # The devices as SDL gives them, with a gamepad made up by SDL itself: no pad has to be plugged in
    add_executable(input_test tests/input_test.cpp input/sdl_devices.cpp)
    target_include_directories(input_test PRIVATE frame input)
    target_link_libraries(input_test PRIVATE SDL3::SDL3-static)
    add_test(NAME input COMMAND input_test)
    # A pad's buttons' pictures kept inside the program (input/pad_icons.h): their headers read, nothing drawn
    add_executable(pad_icons_test tests/pad_icons_test.cpp input/pad_icons.cpp ${NICO_PAD_ICON_SOURCES})
    target_include_directories(pad_icons_test PRIVATE frame input)
    add_test(NAME pad_icons COMMAND pad_icons_test)
    # A pad's gyroscope made into turns (input/gyro.h): readings made up by the test
    add_executable(gyro_test tests/gyro_test.cpp)
    target_include_directories(gyro_test PRIVATE input)
    add_test(NAME gyro COMMAND gyro_test)
    # What the keyboard, a pad and a wheel do to Sega Rally 2's cabinet: no game, no device
    add_executable(sr2_drive_test tests/sr2_drive_test.cpp model3/games/sr2/live_drive.cpp frame/settings.cpp)
    target_include_directories(sr2_drive_test PRIVATE frame model3/games/sr2)
    add_test(NAME sr2_drive COMMAND sr2_drive_test)
    # ... and the keyboard, the mouse and a pad to a game flown with a lever: no game, no device
    add_executable(lever_test tests/lever_test.cpp modules/lever.cpp frame/settings.cpp)
    target_include_directories(lever_test PRIVATE frame modules)
    add_test(NAME lever COMMAND lever_test)
    # ... and the mouse, the keyboard and the pads to a game's two light guns: no game, no device
    add_executable(light_guns_test tests/light_guns_test.cpp modules/light_guns.cpp frame/settings.cpp)
    target_include_directories(light_guns_test PRIVATE frame modules)
    add_test(NAME light_guns COMMAND light_guns_test)
    # ... and their force feedback, the recoil and the hits a game's values make, as a light gun's program hears them: no game, no gun
    add_executable(light_gun_outputs_test tests/light_gun_outputs_test.cpp modules/light_gun_outputs.cpp)
    target_include_directories(light_gun_outputs_test PRIVATE modules)
    target_link_libraries(light_gun_outputs_test PRIVATE ws2_32)
    add_test(NAME light_gun_outputs COMMAND light_gun_outputs_test)
    # Sega Rally 2's wheel as a page of the menu: the game's own code for it as it
    # is, the engine's devices, and a wheel that SDL makes up. No game runs
    if("sr2" IN_LIST NICO_LIVE_GAMES)
        file(TO_CMAKE_PATH "${SR2_DIR}" sr2_dir)
        get_filename_component(sr2_dir "${sr2_dir}" ABSOLUTE)
        add_executable(sr2_wheel_test tests/sr2_wheel_test.cpp model3/games/sr2/live_wheel.cpp frame/settings.cpp
                       input/sdl_devices.cpp ${sr2_dir}/src/runtime/wheel.cpp)
        target_include_directories(sr2_wheel_test PRIVATE frame input model3/games/sr2 ${sr2_dir}/src/runtime)
        target_link_libraries(sr2_wheel_test PRIVATE SDL3::SDL3-static)
        add_test(NAME sr2_wheel COMMAND sr2_wheel_test)
        if(MSVC)
            target_compile_options(sr2_wheel_test PRIVATE /W4 /utf-8)
            target_compile_definitions(sr2_wheel_test PRIVATE _CRT_SECURE_NO_WARNINGS)   # (fopen: the wheel's file)
        endif()
    endif()
    # What of Sega Rally 2's race HUD goes out to the corners of a wider picture: no game
    add_executable(sr2_hud_test tests/sr2_hud_test.cpp)
    target_include_directories(sr2_hud_test PRIVATE frame model3/games/sr2)
    add_test(NAME sr2_hud COMMAND sr2_hud_test)
    # A frame as the renderer takes it, and its textures: no game, no window
    add_executable(render_test tests/render_test.cpp render/extras.cpp render/frame_scene.cpp render/real3d_textures.cpp render/switches.cpp frame/settings.cpp)
    target_include_directories(render_test PRIVATE frame render)
    add_test(NAME render COMMAND render_test)
    add_executable(mapped_buffer_test tests/mapped_buffer_test.cpp)
    target_include_directories(mapped_buffer_test PRIVATE render ${NICO_THIRD_PARTY}/vulkan-headers/include ${NICO_THIRD_PARTY}/volk)
    target_compile_definitions(mapped_buffer_test PRIVATE VK_NO_PROTOTYPES)
    add_test(NAME mapped_buffer COMMAND mapped_buffer_test)

    add_executable(real3d_targets_test tests/real3d_targets_test.cpp)
    target_include_directories(real3d_targets_test PRIVATE render ${NICO_THIRD_PARTY}/vulkan-headers/include ${NICO_THIRD_PARTY}/volk)
    target_compile_definitions(real3d_targets_test PRIVATE VK_NO_PROTOTYPES)
    add_test(NAME real3d_targets COMMAND real3d_targets_test)

    add_executable(texture_rows_test tests/texture_rows_test.cpp)
    target_include_directories(texture_rows_test PRIVATE render ${NICO_THIRD_PARTY}/vulkan-headers/include ${NICO_THIRD_PARTY}/volk)
    target_compile_definitions(texture_rows_test PRIVATE VK_NO_PROTOTYPES)
    add_test(NAME texture_rows COMMAND texture_rows_test)

    add_executable(texture_uploads_test tests/texture_uploads_test.cpp)
    target_include_directories(texture_uploads_test PRIVATE render ${NICO_THIRD_PARTY}/vulkan-headers/include ${NICO_THIRD_PARTY}/volk)
    target_compile_definitions(texture_uploads_test PRIVATE VK_NO_PROTOTYPES)
    add_test(NAME texture_uploads COMMAND texture_uploads_test)

    # The DLSS interfaces and fallback must also build without the engine's window, volk or NGX.
    add_executable(dynamic_resolution_test tests/dynamic_resolution_test.cpp)
    target_include_directories(dynamic_resolution_test PRIVATE render)
    add_test(NAME dynamic_resolution COMMAND dynamic_resolution_test)

    add_executable(temporal_sampling_test tests/temporal_sampling_test.cpp)
    target_include_directories(temporal_sampling_test PRIVATE render)
    add_test(NAME temporal_sampling COMMAND temporal_sampling_test)

    add_executable(dlss_api_test tests/dlss_api_test.cpp render/dlss_stub.cpp)
    target_include_directories(dlss_api_test PRIVATE render ${NICO_THIRD_PARTY}/vulkan-headers/include)
    target_compile_definitions(dlss_api_test PRIVATE VK_NO_PROTOTYPES)
    add_test(NAME dlss_api COMMAND dlss_api_test)
    # How the picture behind moves between the game's frames, row by row: scrolls made up by the test
    add_executable(sky_motion_test tests/sky_motion_test.cpp render/sky_motion.cpp)
    target_include_directories(sky_motion_test PRIVATE render)
    add_test(NAME sky_motion COMMAND sky_motion_test)
    # The roof over the camera, which keeps the rain out of the indoor scenes: worlds made up by the test
    add_executable(r3d_shelter_test tests/r3d_shelter_test.cpp render/r3d_shelter.cpp)
    target_include_directories(r3d_shelter_test PRIVATE render frame)
    add_test(NAME r3d_shelter COMMAND r3d_shelter_test)
    # Start-up's picture: its layout, the mark kept inside the program and the line Windows draws
    add_executable(wait_picture_test tests/wait_picture_test.cpp render/wait_picture.cpp render/logo_png.cpp render/image_io.cpp)
    target_include_directories(wait_picture_test PRIVATE frame render)
    target_link_libraries(wait_picture_test PRIVATE ole32 windowscodecs gdi32)
    add_test(NAME wait_picture COMMAND wait_picture_test)
    if(MSVC)
        target_compile_options(sky_motion_test PRIVATE /W4 /utf-8)
        target_compile_options(r3d_shelter_test PRIVATE /W4 /utf-8)
        target_compile_options(wait_picture_test PRIVATE /W4 /utf-8)
        target_compile_options(frame_test PRIVATE /W4 /utf-8)
        target_compile_definitions(frame_test PRIVATE _CRT_SECURE_NO_WARNINGS)   # (fopen: a Mod's file)
        target_compile_options(render_test PRIVATE /W4 /utf-8)
        target_compile_options(dynamic_resolution_test PRIVATE /W4 /utf-8)
        target_compile_options(texture_rows_test PRIVATE /W4 /utf-8)
        target_compile_options(texture_uploads_test PRIVATE /W4 /utf-8)
        target_compile_options(real3d_targets_test PRIVATE /W4 /utf-8)
        target_compile_options(mapped_buffer_test PRIVATE /W4 /utf-8)
        target_compile_options(temporal_sampling_test PRIVATE /W4 /utf-8)
        target_compile_options(dlss_api_test PRIVATE /W4 /utf-8)
        target_compile_options(input_test PRIVATE /W4 /utf-8)
        target_compile_options(gyro_test PRIVATE /W4 /utf-8)
        target_compile_options(pad_icons_test PRIVATE /W4 /utf-8)
        target_compile_options(sr2_drive_test PRIVATE /W4 /utf-8)
        target_compile_options(settings_test PRIVATE /W4 /utf-8)
        target_compile_options(commands_test PRIVATE /W4 /utf-8)
        target_compile_options(mod_editing_test PRIVATE /W4 /utf-8)
        target_compile_options(camera_control_test PRIVATE /W4 /utf-8)
        target_compile_options(pace_test PRIVATE /W4 /utf-8)
        target_compile_options(game_table_test PRIVATE /W4 /utf-8)
        target_compile_definitions(mod_editing_test PRIVATE _CRT_SECURE_NO_WARNINGS)   # (fopen: a Mod's file)
        target_compile_definitions(settings_test PRIVATE _CRT_SECURE_NO_WARNINGS)   # (fopen: the settings' file)
        target_compile_definitions(sr2_drive_test PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(lever_test PRIVATE /W4 /utf-8)
        target_compile_definitions(lever_test PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(light_guns_test PRIVATE /W4 /utf-8)
        target_compile_definitions(light_guns_test PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(light_gun_outputs_test PRIVATE /W4 /utf-8)
        target_compile_definitions(light_gun_outputs_test PRIVATE _CRT_SECURE_NO_WARNINGS _WINSOCK_DEPRECATED_NO_WARNINGS)
    endif()
endif()
