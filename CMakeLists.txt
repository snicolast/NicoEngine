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

# The engine has no renderer of its own yet. Until it is taken out of the
# games (the plan's phase 1), the viewer is built with Sega Rally 2's scene
# builder and Vulkan renderer, read from a checkout of that game and compiled
# as they are: nothing of the game is copied into this repository.
set(SR2_DIR "${CMAKE_SOURCE_DIR}/../SegaRally2Native" CACHE PATH "A checkout of SegaRally2Native")
file(TO_CMAKE_PATH "${SR2_DIR}" SR2_DIR)
get_filename_component(SR2_DIR "${SR2_DIR}" ABSOLUTE)
if(NOT EXISTS ${SR2_DIR}/src/video/r3d_renderer.cpp)
    message(FATAL_ERROR "SegaRally2Native not found in ${SR2_DIR}: give its folder with -DSR2_DIR=...")
endif()
message(STATUS "Sega Rally 2's renderer: ${SR2_DIR}")
set(SR2_VIDEO ${SR2_DIR}/src/video)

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
add_subdirectory(${SR2_DIR}/third_party/glslang ${CMAKE_BINARY_DIR}/glslang EXCLUDE_FROM_ALL)

# The renderer's shaders, as the game's CMakeLists.txt builds them: each one,
# and three again with the ray traced effects (the renderer's code names them
# whether they are used or not)
set(SHADER_DIR ${SR2_VIDEO}/shaders)
set(SHADER_OUT ${CMAKE_BINARY_DIR}/shaders)
file(GLOB SHADER_SOURCES ${SHADER_DIR}/*.vert ${SHADER_DIR}/*.frag ${SHADER_DIR}/*.comp)
set(SHADER_HEADERS)
foreach(src ${SHADER_SOURCES})
    get_filename_component(name ${src} NAME)
    string(REPLACE "." "_" var ${name})
    set(out ${SHADER_OUT}/${name}.h)
    add_custom_command(OUTPUT ${out}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${SHADER_OUT}
        COMMAND $<TARGET_FILE:glslang-standalone> -V --target-env vulkan1.2 --vn spv_${var} --depfile ${out}.d -o ${out} ${src}
        DEPENDS ${src} glslang-standalone
        DEPFILE ${out}.d
        COMMENT "Shader ${name}")
    list(APPEND SHADER_HEADERS ${out})
endforeach()
foreach(rt r3d.frag ao.frag r3d.vert)
    string(REPLACE "." "_rt." name ${rt})
    string(REPLACE "." "_" var ${name})
    set(out ${SHADER_OUT}/${name}.h)
    add_custom_command(OUTPUT ${out}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${SHADER_OUT}
        COMMAND $<TARGET_FILE:glslang-standalone> -V --target-env vulkan1.2 -DRAY_TRACING --vn spv_${var} --depfile ${out}.d -o ${out} ${SHADER_DIR}/${rt}
        DEPENDS ${SHADER_DIR}/${rt} glslang-standalone
        DEPFILE ${out}.d
        COMMENT "Shader ${rt} (ray tracing)")
    list(APPEND SHADER_HEADERS ${out})
endforeach()
add_custom_target(shaders DEPENDS ${SHADER_HEADERS})

# The capture viewer (viewer/, docs/VIEWER.md): a snapshot of the game seen
# from a free camera. A console program: what it loads and what is selected
# is also printed
add_executable(NicoViewer
    viewer/viewer_main.cpp
    viewer/capture.cpp
    viewer/panel.cpp
    viewer/textures.cpp
    viewer/view_math.cpp
    ${SR2_VIDEO}/tilegen.cpp
    ${SR2_VIDEO}/texture_pack.cpp
    ${SR2_VIDEO}/pack2d.cpp
    ${SR2_VIDEO}/sky_pack.cpp
    ${SR2_VIDEO}/text_hd.cpp
    ${SR2_VIDEO}/image_io.cpp
    ${SR2_VIDEO}/dlss_stub.cpp
    ${SR2_VIDEO}/vk_presenter.cpp
    ${SR2_VIDEO}/ui_overlay.cpp
    ${SR2_VIDEO}/r3d_state.cpp
    ${SR2_VIDEO}/r3d_scene.cpp
    ${SR2_VIDEO}/r3d_screen.cpp
    ${SR2_VIDEO}/r3d_dust.cpp
    ${SR2_VIDEO}/r3d_world.cpp
    ${SR2_VIDEO}/r3d_renderer.cpp
    ${SR2_VIDEO}/r3d_raytrace.cpp
    ${SR2_DIR}/third_party/volk/volk.c
)
add_dependencies(NicoViewer shaders)
target_include_directories(NicoViewer PRIVATE
    ${SHADER_OUT}
    viewer
    ${SR2_VIDEO}
    ${SR2_DIR}/third_party/vulkan-headers/include
    ${SR2_DIR}/third_party/volk
    ${SR2_DIR}/third_party/ngx/include
)
# volk loads vulkan-1.dll at runtime: the SDK is not needed
target_compile_definitions(NicoViewer PRIVATE VK_NO_PROTOTYPES VK_USE_PLATFORM_WIN32_KHR)
target_link_libraries(NicoViewer PRIVATE winmm ole32 oleaut32 windowscodecs gdi32 dwmapi shell32 comdlg32)
if(MSVC)
    target_compile_options(NicoViewer PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /wd4146 /fp:strict /utf-8>)
    target_compile_definitions(NicoViewer PRIVATE _CRT_SECURE_NO_WARNINGS)
elseif(WIN32)
    # (the renderer's code as the game builds it)
    target_compile_options(NicoViewer PRIVATE -ffp-contract=off -fno-strict-aliasing -fwrapv)
endif()

# The viewer without its window (ctest): its own code and the game's scene builder
option(NICO_TESTS "Build the unit tests" ON)
if(NICO_TESTS)
    add_executable(viewer_test tests/viewer_test.cpp viewer/capture.cpp viewer/textures.cpp viewer/view_math.cpp
        ${SR2_VIDEO}/r3d_state.cpp ${SR2_VIDEO}/r3d_scene.cpp ${SR2_VIDEO}/r3d_screen.cpp ${SR2_VIDEO}/r3d_dust.cpp
        ${SR2_VIDEO}/r3d_world.cpp ${SR2_VIDEO}/texture_pack.cpp ${SR2_VIDEO}/image_io.cpp)
    target_include_directories(viewer_test PRIVATE viewer ${SR2_VIDEO})
    target_link_libraries(viewer_test PRIVATE ole32 windowscodecs)
    if(MSVC)
        target_compile_options(viewer_test PRIVATE /W4 /utf-8)
        target_compile_definitions(viewer_test PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
    enable_testing()
    add_test(NAME viewer COMMAND viewer_test)
endif()
