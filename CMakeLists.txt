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

if(WIN32 AND NOT MSVC)
    # clang or GCC for Windows: their C++ runtime goes inside each program
    add_link_options(-static)
endif()

# The engine's own code is frame/: Nico Frame, the frame of a game as the
# engine holds it, and the tools that work on it. It is compiled with no game.
#
# The engine has no renderer of its own yet. Until it is taken out of the
# games, the viewer is built with each game's own scene builder and Vulkan
# renderer, read from a checkout of that game and compiled as they are:
# nothing of a game is copied into this repository. One viewer per game that
# is found, from the same code (viewer/), with what differs from game to game
# in viewer/games/<game>/.
set(SR2_DIR "${CMAKE_SOURCE_DIR}/../SegaRally2Native" CACHE PATH "A checkout of SegaRally2Native")
set(SWT_DIR "${CMAKE_SOURCE_DIR}/../StarWarsTrilogyNative" CACHE PATH "A checkout of StarWarsTrilogyNative")
option(NICO_TESTS "Build the unit tests" ON)
if(NICO_TESTS)
    enable_testing()
endif()

# glslang compiles the GLSL shaders to SPIR-V during the build (no SDK
# needed): the copy of the first game found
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

set(NICO_GAMES)

# nico_game(<id> <folder> SOURCES <the game's own files, from its src/video>...
#           VARIANTS <shader>:<define>:<suffix>...)
# The viewer for one game: NicoViewer-<ID>.exe and the test viewer_test_<id>.
# VARIANTS: the shaders the game's renderer wants compiled a second time (as
# the game's CMakeLists.txt does): r3d.frag:RAY_TRACING:rt is r3d_rt.frag.h
function(nico_game id dir)
    cmake_parse_arguments(G "" "" "SOURCES;VARIANTS" ${ARGN})
    if("${dir}" STREQUAL "")   # (-DSR2_DIR= : without this game)
        message(STATUS "Viewer for ${id}: not built (no folder given)")
        return()
    endif()
    file(TO_CMAKE_PATH "${dir}" dir)
    get_filename_component(dir "${dir}" ABSOLUTE)
    if(NOT EXISTS ${dir}/src/video/r3d_renderer.cpp)
        message(STATUS "Viewer for ${id}: not built (no game in ${dir})")
        return()
    endif()
    message(STATUS "Viewer for ${id}: with the renderer of ${dir}")
    string(TOUPPER ${id} ID)
    set(video ${dir}/src/video)
    set(adapter ${CMAKE_SOURCE_DIR}/viewer/games/${id})
    if(NOT TARGET glslang-standalone)
        add_subdirectory(${dir}/third_party/glslang ${CMAKE_BINARY_DIR}/glslang EXCLUDE_FROM_ALL)
    endif()

    set(shader_dir ${video}/shaders)
    set(shader_out ${CMAKE_BINARY_DIR}/shaders-${id})
    file(GLOB shader_sources ${shader_dir}/*.vert ${shader_dir}/*.frag ${shader_dir}/*.comp)
    set(shader_headers)
    foreach(src ${shader_sources})
        get_filename_component(name ${src} NAME)
        string(REPLACE "." "_" var ${name})
        set(out ${shader_out}/${name}.h)
        add_custom_command(OUTPUT ${out}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${shader_out}
            COMMAND $<TARGET_FILE:glslang-standalone> -V --target-env vulkan1.2 --vn spv_${var} --depfile ${out}.d -o ${out} ${src}
            DEPENDS ${src} glslang-standalone
            DEPFILE ${out}.d
            COMMENT "Shader ${name} (${id})")
        list(APPEND shader_headers ${out})
    endforeach()
    foreach(variant ${G_VARIANTS})
        string(REPLACE ":" ";" parts ${variant})
        list(GET parts 0 src)
        list(GET parts 1 define)
        list(GET parts 2 suffix)
        string(REPLACE "." "_${suffix}." name ${src})
        string(REPLACE "." "_" var ${name})
        set(out ${shader_out}/${name}.h)
        add_custom_command(OUTPUT ${out}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${shader_out}
            COMMAND $<TARGET_FILE:glslang-standalone> -V --target-env vulkan1.2 -D${define} --vn spv_${var} --depfile ${out}.d -o ${out} ${shader_dir}/${src}
            DEPENDS ${shader_dir}/${src} glslang-standalone
            DEPFILE ${out}.d
            COMMENT "Shader ${src} (${id}, ${define})")
        list(APPEND shader_headers ${out})
    endforeach()
    add_custom_target(shaders-${id} DEPENDS ${shader_headers})

    set(own)
    foreach(f ${G_SOURCES})
        list(APPEND own ${video}/${f})
    endforeach()
    # What the scene builder needs (the test has no more), then the renderer
    set(scene_sources
        frame/free_view.cpp
        viewer/capture.cpp
        viewer/real3d_frame.cpp
        viewer/textures.cpp
        viewer/view_backs.cpp
        ${video}/r3d_state.cpp
        ${video}/r3d_scene.cpp
        ${video}/r3d_screen.cpp
        ${video}/r3d_world.cpp
        ${video}/texture_pack.cpp
        ${video}/image_io.cpp
        ${own}
    )
    # A console program: what it loads and what is selected is also printed
    set(exe NicoViewer-${ID})
    add_executable(${exe}
        viewer/viewer_main.cpp
        viewer/panel.cpp
        ${scene_sources}
        ${video}/tilegen.cpp
        ${video}/pack2d.cpp
        ${video}/sky_pack.cpp
        ${video}/text_hd.cpp
        ${video}/dlss_stub.cpp
        ${video}/vk_presenter.cpp
        ${video}/ui_overlay.cpp
        ${video}/r3d_renderer.cpp
        ${video}/r3d_raytrace.cpp
        ${dir}/third_party/volk/volk.c
    )
    add_dependencies(${exe} shaders-${id})
    target_include_directories(${exe} PRIVATE
        ${shader_out}
        ${adapter}
        viewer
        frame
        ${video}
        ${dir}/third_party/vulkan-headers/include
        ${dir}/third_party/volk
        ${dir}/third_party/ngx/include
    )
    # volk loads vulkan-1.dll at runtime: the SDK is not needed
    target_compile_definitions(${exe} PRIVATE VK_NO_PROTOTYPES VK_USE_PLATFORM_WIN32_KHR)
    target_link_libraries(${exe} PRIVATE winmm ole32 oleaut32 windowscodecs gdi32 dwmapi shell32 comdlg32)
    if(MSVC)
        target_compile_options(${exe} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /wd4146 /fp:strict /utf-8>)
        target_compile_definitions(${exe} PRIVATE _CRT_SECURE_NO_WARNINGS)
    elseif(WIN32)
        # (the renderer's code as the game builds it)
        target_compile_options(${exe} PRIVATE -ffp-contract=off -fno-strict-aliasing -fwrapv)
    endif()

    # The viewer without its window: its own code and the game's scene builder
    if(NICO_TESTS)
        set(test viewer_test_${id})
        add_executable(${test} tests/viewer_test.cpp ${scene_sources})
        target_include_directories(${test} PRIVATE ${adapter} viewer frame ${video})
        target_link_libraries(${test} PRIVATE ole32 windowscodecs)
        if(MSVC)
            target_compile_options(${test} PRIVATE /W4 /utf-8)
            target_compile_definitions(${test} PRIVATE _CRT_SECURE_NO_WARNINGS)
        endif()
        add_test(NAME viewer_${id} COMMAND ${test})
    endif()
    list(APPEND NICO_GAMES ${id})
    set(NICO_GAMES ${NICO_GAMES} PARENT_SCOPE)
endfunction()

nico_game(sr2 "${SR2_DIR}"
    SOURCES r3d_dust.cpp
    VARIANTS r3d.frag:RAY_TRACING:rt ao.frag:RAY_TRACING:rt r3d.vert:RAY_TRACING:rt)
nico_game(swt "${SWT_DIR}"
    SOURCES r3d_explosions.cpp ../audio/explosion_sound.cpp
    VARIANTS r3d.frag:RAY_TRACING:rt ao.frag:RAY_TRACING:rt r3d.frag:FEW_IMAGES:few compose.frag:FEW_IMAGES:few)

# Nico Frame and its tools by themselves: no game is compiled in
if(NICO_TESTS)
    add_executable(frame_test tests/frame_test.cpp frame/free_view.cpp)
    target_include_directories(frame_test PRIVATE frame)
    if(MSVC)
        target_compile_options(frame_test PRIVATE /W4 /utf-8)
    endif()
    add_test(NAME frame COMMAND frame_test)
endif()

if(NOT NICO_GAMES)
    message(FATAL_ERROR "No game found. The viewer is built with a game's renderer: give the folder of SegaRally2Native "
                        "(-DSR2_DIR=...) or StarWarsTrilogyNative (-DSWT_DIR=...), or put them next to this one.")
endif()
