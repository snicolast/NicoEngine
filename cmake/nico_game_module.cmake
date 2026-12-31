# A game as a module of its own for NicoEngine (host/game_module.h,
# docs/GAME_API.md): the game's own CMakeLists.txt includes this file from
# the engine it pins and calls nico_model3_module. The engine's own build
# never reads it.
#
#   nico_model3_module(<id> [FOLDER <the game's folder>] [PROGRAM <object library>]
#                      [MUSASHI <object library>] [OUTPUT <folder>])
#
# makes nico_<id>, a library that exports nico_game_entry alone and holds
# the game whole as the engine opens it:
#   - its side for the engine (src/engine/: its table, its moments, its
#     window's stand-in), as its nico_game.cmake lists it: the same lists
#     the engine read when it compiled the game into itself;
#   - its scene builder and 2D (src/video/), compiled as the engine's
#     adapter reads them (NICO_IN_ENGINE), or the kit's (model3/scene, for a
#     side that names scene in NICO_GAME_KIT: docs/MODEL3_SCENE.md);
#   - the engine's Model 3 adapter (model3/) and the game API's frames
#     (frame/), which make the frames its table gives (new_source,
#     new_live_frames);
#   - the game running: its emulator of the board and its sound, or the
#     Model 3 kit's (model3/board, model3/sound) for the parts its side
#     names in NICO_GAME_KIT (board, sound; docs/MODEL3_BOARD.md), and its
#     recompiled program.
# Each game has its own library, so nothing of it is put in a namespace of
# its own or renamed, as the engine did to fit several games in one program.
#
# A side on the kit's sound (sound in NICO_GAME_KIT) that names no 68000 of
# its own (NICO_GAME_MUSASHI) gets the engine's (third_party/musashi).
#
# FOLDER: the game's folder (default: the folder of the CMakeLists.txt that
# calls it). PROGRAM: the game's recompiled program as its own program
# compiles it, an object library, so that it is compiled once for both;
# without it, the files of <folder>/build/gen are compiled here, and with
# none there (a build without the ROM) there is no module. MUSASHI: the same
# for the sound board's 68000, its opcode tables included; without it, it
# is compiled here from the folder the side names. OUTPUT: where the
# library goes (default: <folder>/build, where the game's nicoengine.toml
# names it).
#
# The library opens no device: the engine gives it the controls through the
# table's host (NicoHost). Its C++ never crosses to the engine, so the game
# and the engine may be built by different compilers.

get_filename_component(NICO_MODULE_ENGINE "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

function(nico_model3_module id)
    cmake_parse_arguments(M "" "FOLDER;PROGRAM;MUSASHI;OUTPUT" "" ${ARGN})
    set(engine ${NICO_MODULE_ENGINE})
    set(dir ${CMAKE_CURRENT_SOURCE_DIR})
    if(M_FOLDER)
        get_filename_component(dir "${M_FOLDER}" ABSOLUTE)
    endif()
    set(out ${dir}/build)
    if(M_OUTPUT)
        get_filename_component(out "${M_OUTPUT}" ABSOLUTE)
    endif()
    set(work ${CMAKE_CURRENT_BINARY_DIR}/nico_${id})

    # What the side says (and what a side that leaves it out has)
    set(NICO_GAME_API)
    set(NICO_GAME_ADAPTER_SOURCES)
    set(NICO_GAME_LIVE_SOURCES)
    set(NICO_GAME_LIVE_C_SOURCES)
    set(NICO_GAME_LIVE_INCLUDE)
    set(NICO_GAME_MUSASHI)
    set(NICO_GAME_KIT)
    set(NICO_GAME_HOST live_host.cpp)
    set(NICO_GAME_START live_game.cpp)
    set(side ${dir}/src/engine)
    if(NOT EXISTS ${side}/nico_game.cmake)
        message(FATAL_ERROR "nico_model3_module: ${dir} has no side for the engine (src/engine/nico_game.cmake)")
    endif()
    include(${side}/nico_game.cmake)
    if(NOT "${NICO_GAME_ID}" STREQUAL "${id}")
        message(FATAL_ERROR "nico_model3_module: ${side}/nico_game.cmake is the side of \"${NICO_GAME_ID}\", not of ${id}")
    endif()
    if(NOT "${NICO_GAME_BOARD}" STREQUAL "model3")
        message(FATAL_ERROR "nico_model3_module: the game in ${dir} is not of a Model 3 board (NICO_GAME_BOARD ${NICO_GAME_BOARD})")
    endif()
    # (from version 6 on, the game's table gives its frames: new_source, new_live_frames)
    if("${NICO_GAME_API}" STREQUAL "" OR NICO_GAME_API LESS 6)
        message(FATAL_ERROR "nico_model3_module: the game in ${dir} keeps version ${NICO_GAME_API} of the game API; "
                            "a module of its own needs 6 or later (docs/GAME_API.md)")
    endif()

    # Its recompiled program
    set(program)
    set(gen ${dir}/build/gen)
    if(NOT M_PROGRAM)
        if(EXISTS ${gen}/files.cmake AND EXISTS ${gen}/fns.h)
            set(GEN_DIR ${gen})
            include(${gen}/files.cmake)
            set(program ${GEN_SOURCES})
        endif()
        if(NOT program)
            message(STATUS "The game's module (nico_${id}): not built (no recompiled program in ${gen}: "
                           "it is made from the ROM by the game's own build)")
            return()
        endif()
    endif()

    # The engine's adapter and the game's scene builder and 2D (its own, or
    # the kit's). A game's own extra files (NICO_GAME_ADAPTER_SOURCES) are
    # in its src/video either way
    set(game_video ${dir}/src/video)
    set(video ${game_video})
    if("scene" IN_LIST NICO_GAME_KIT)
        set(video ${engine}/model3/scene)
    endif()
    set(adapter
        ${engine}/model3/capture.cpp
        ${engine}/model3/real3d_frame.cpp
        ${engine}/model3/screen_pack.cpp
        ${engine}/model3/snapshot_source.cpp
        ${engine}/model3/view_backs.cpp
        ${engine}/model3/whole_world.cpp
        ${engine}/model3/scene_report.cpp
        ${engine}/model3/game_space.cpp
        ${engine}/frame/frame_view.cpp
        ${engine}/frame/frame_tables.cpp
        ${video}/r3d_scene.cpp
        ${video}/r3d_screen.cpp
        ${video}/r3d_world.cpp
        ${video}/tilegen.cpp
        ${video}/sky_pack.cpp)
    if(NOT "${video}" STREQUAL "${game_video}")
        list(APPEND adapter ${video}/r3d_mesh.cpp)
        list(APPEND adapter ${video}/sky_procedural.cpp)   # (the kit's skies: its own, whole)
    endif()
    foreach(f texture_pack.cpp text_hd.cpp pack2d.cpp)   # (the packs, for a game that has them: model3/game_packs.h)
        if(EXISTS ${video}/${f})
            list(APPEND adapter ${video}/${f})
        endif()
    endforeach()
    foreach(f ${NICO_GAME_ADAPTER_SOURCES})
        list(APPEND adapter ${game_video}/${f})
    endforeach()
    # The Model 3 kit's parts the game runs on (docs/MODEL3_BOARD.md):
    # board (its memory, devices, the game thread; the Real3D's memory as the
    # builder reads it) and sound (the sound board and the PC's output)
    set(kit_sources)
    set(kit_include)
    # The scene kit uses rigid motion. A custom builder can use it on its own.
    if("scene" IN_LIST NICO_GAME_KIT OR "motion" IN_LIST NICO_GAME_KIT)
        list(APPEND kit_include ${engine}/model3/motion)
    endif()
    if("board" IN_LIST NICO_GAME_KIT)
        foreach(f board.cpp eeprom.cpp game_state.cpp jtag.cpp disk_writer.cpp scsi53c810.cpp)
            list(APPEND kit_sources ${engine}/model3/board/${f})
        endforeach()
        list(APPEND kit_include ${engine}/model3/board)
    endif()
    if("sound" IN_LIST NICO_GAME_KIT)
        foreach(f scsp.cpp sound_board.cpp audio_stream.cpp audio_out.cpp)
            list(APPEND kit_sources ${engine}/model3/sound/${f})
        endforeach()
        list(APPEND kit_include ${engine}/model3/sound)
    endif()
    # (the Real3D's memory: the game's own, or the kit's)
    if(EXISTS ${video}/r3d_state.cpp)
        list(APPEND adapter ${video}/r3d_state.cpp)
    else()
        list(APPEND adapter ${engine}/model3/board/r3d_memory.cpp)
        list(APPEND kit_include ${engine}/model3/board)
        list(REMOVE_DUPLICATES kit_include)
    endif()
    # (the side's files before the engine's: both have files of the same
    # name. The engine's own folder last, for <render/...>)
    set(adapter_include ${side} ${kit_include} ${engine}/model3 ${video} ${engine}/frame ${engine}/api ${engine})
    if(NOT "${video}" STREQUAL "${game_video}" AND EXISTS ${game_video})
        list(APPEND adapter_include ${game_video})
    endif()
    if(EXISTS ${video}/image_io.cpp)   # (the reading of pictures: the game's own, or the engine's)
        list(APPEND adapter ${video}/image_io.cpp)
    else()
        list(APPEND adapter ${engine}/render/image_io.cpp)
        list(APPEND adapter_include ${engine}/render)
    endif()

    # The game running
    set(live ${engine}/model3/live_frames.cpp ${side}/${NICO_GAME_HOST} ${side}/${NICO_GAME_START} ${kit_sources})
    foreach(f ${NICO_GAME_LIVE_SOURCES})
        list(APPEND live ${dir}/src/${f})
    endforeach()
    set(c_sources)
    foreach(f ${NICO_GAME_LIVE_C_SOURCES})
        list(APPEND c_sources ${dir}/${f})
    endforeach()
    set(game_include)
    foreach(f ${NICO_GAME_LIVE_INCLUDE})
        list(APPEND game_include ${dir}/${f})
    endforeach()
    # (the sound board's 68000: the side's copy, or the engine's for a side
    # on the kit's sound that names none)
    set(musashi)
    set(musashi_own TRUE)
    if(NICO_GAME_MUSASHI)
        set(musashi ${dir}/${NICO_GAME_MUSASHI})
    elseif("sound" IN_LIST NICO_GAME_KIT)
        set(musashi ${engine}/third_party/musashi)
        set(musashi_own FALSE)
    endif()
    if(musashi)
        list(APPEND game_include ${musashi})
        if(M_MUSASHI)
            # (its tables made by the game's own build, for its program: the
            # objects that hold them are the ones linked here, and the
            # folders they are compiled with are the sound board's too)
            get_target_property(given_include ${M_MUSASHI} INCLUDE_DIRECTORIES)
            if(given_include)
                list(APPEND game_include ${given_include})
            endif()
        else()
            set(musashi_gen ${work}/musashi)
            list(APPEND game_include ${musashi_gen})
            add_executable(nico_${id}_m68kmake ${musashi}/m68kmake.c)
            target_compile_definitions(nico_${id}_m68kmake PRIVATE _CRT_SECURE_NO_WARNINGS)
            if(MSVC)
                target_compile_options(nico_${id}_m68kmake PRIVATE /Od)   # (the generator misbehaves when optimised by MSVC)
            endif()
            add_custom_command(OUTPUT ${musashi_gen}/m68kops.c ${musashi_gen}/m68kops.h
                COMMAND ${CMAKE_COMMAND} -E make_directory ${musashi_gen}
                COMMAND $<TARGET_FILE:nico_${id}_m68kmake> ${musashi_gen} ${musashi}/m68k_in.c
                DEPENDS nico_${id}_m68kmake ${musashi}/m68k_in.c
                COMMENT "Musashi opcode tables (the module nico_${id})")
            list(APPEND c_sources ${musashi}/m68kcpu.c ${musashi}/softfloat/softfloat.c ${musashi_gen}/m68kops.c)
            # (its disassembler, where the game's own build has it)
            set(dasm)
            if(musashi_own)
                file(STRINGS ${dir}/CMakeLists.txt dasm REGEX "m68kdasm\\.c")
            endif()
            if(dasm)
                list(APPEND c_sources ${musashi}/m68kdasm.c)
            endif()
        endif()
    endif()
    set(live_include ${side} ${kit_include} ${engine}/model3 ${dir}/src/runtime ${video} ${gen} ${game_include}
        ${engine}/frame ${engine}/modules ${engine}/api ${engine}/host ${engine})
    if(NOT EXISTS ${video}/image_io.cpp)
        list(APPEND live_include ${engine}/render)
    endif()

    add_library(nico_${id}_adapter OBJECT ${adapter})
    target_include_directories(nico_${id}_adapter PRIVATE ${adapter_include})
    add_library(nico_${id} MODULE ${live} ${c_sources} ${program})
    target_include_directories(nico_${id} PRIVATE ${live_include})
    target_link_libraries(nico_${id} PRIVATE nico_${id}_adapter ${M_PROGRAM} ${M_MUSASHI} winmm ole32 windowscodecs ws2_32)
    if(MSVC)
        # (boot loops that never return leave unreachable code after them: harmless)
        set_source_files_properties(${program} PROPERTIES COMPILE_OPTIONS /wd4702)
    endif()
    foreach(target nico_${id}_adapter nico_${id})
        # The game's own code compiled as the engine compiles it: its sources
        # tell (NICO_IN_ENGINE); its table speaks for it (NICO_GAME_TABLE) and
        # its one name is the library's (NICO_GAME_MODULE)
        target_compile_definitions(${target} PRIVATE NICO_IN_ENGINE=1 NICO_GAME_TABLE NICO_GAME_MODULE NOMINMAX=)
        if(MSVC)
            # /bigobj: the recompiled files hold many functions. As the game builds them
            target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/bigobj /W4 /wd4146 /wd4102 /fp:strict /utf-8>)
            target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
        elseif(WIN32)
            # a*b+c stays two operations (the game's floating point must not
            # change), memory of any type is read as any other, integers wrap around
            target_compile_options(${target} PRIVATE -ffp-contract=off -fno-strict-aliasing -fwrapv)
            if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
                target_compile_options(${target} PRIVATE -Wa,-mbig-obj)
            endif()
        endif()
    endforeach()
    # nico_<id>.dll, where the game's nicoengine.toml names it, whatever the build's own folder
    set_target_properties(nico_${id} PROPERTIES PREFIX "" OUTPUT_NAME nico_${id}
        LIBRARY_OUTPUT_DIRECTORY "$<1:${out}>" RUNTIME_OUTPUT_DIRECTORY "$<1:${out}>")
    message(STATUS "The game's module: nico_${id}, into ${out}, with the engine's adapter of ${engine}")
endfunction()
