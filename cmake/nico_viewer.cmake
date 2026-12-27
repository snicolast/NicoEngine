# The program that shows a game: the window, the renderer and the options over
# it (viewer/, render/, input/, modules/, host/), and the libraries it is made
# with. The engine's own CMakeLists.txt makes NicoEngine.exe with it, and a
# game its own program (cmake/nico_player.cmake): both compile the same files,
# listed here alone. Every path is the engine's, whichever project includes it.
#
#   include(cmake/nico_viewer.cmake)     # SDL3, Dear ImGui, FreeType, DLSS, the shaders (target `shaders`)
#   nico_viewer_program(<target> ...)    # the program (below)
include_guard(DIRECTORY)
get_filename_component(NICO_VIEWER_ENGINE "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(NICO_THIRD_PARTY ${NICO_VIEWER_ENGINE}/third_party)
# (as the engine's own CMakeLists.txt says it: no C++ modules anywhere)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# nico_downloaded(<out> <file> <url>...): the file as it was saved by hand (or
# by NicoLauncher) in third_party/downloads, the project's or the engine's;
# otherwise its URLs
function(nico_downloaded out file)
    foreach(dir ${CMAKE_SOURCE_DIR} ${NICO_VIEWER_ENGINE})
        if(EXISTS ${dir}/third_party/downloads/${file})
            set(${out} ${dir}/third_party/downloads/${file} PARENT_SCOPE)
            return()
        endif()
    endforeach()
    set(${out} ${ARGN} PARENT_SCOPE)
endfunction()

# SDL3, for the gamepads and the wheels only (no window, sound or drawing of
# its own), linked statically: the version the games use, as this
# repository's third_party/deps.txt names it (file, URL, SHA256). Downloaded
# once at configure time, or taken from third_party/downloads when it was
# saved there by hand
include(FetchContent)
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
nico_downloaded(sdl_url ${sdl_file} ${sdl_url})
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
set(imgui_SOURCE_DIR ${NICO_THIRD_PARTY}/imgui)

# The renderer's files and shaders (SPIR-V in headers), as a game's own
# program takes them too: render/render.cmake
include(${NICO_VIEWER_ENGINE}/render/render.cmake)
if(NOT TARGET shaders)   # (a game whose own program draws with the renderer makes them already)
    nico_render_shaders(shaders)
endif()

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
    nico_downloaded(freetype_url freetype-2.13.3.tar.xz
        https://downloads.sourceforge.net/project/freetype/freetype2/2.13.3/freetype-2.13.3.tar.xz
        https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.xz)
    FetchContent_Declare(freetype
        URL ${freetype_url}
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
# the program. NGX links with MSVC only: built with another compiler the
# engine looks for dlss_bridge.dll next to it instead (Sega Rally 2 Native's
# tools/dlss_bridge makes it). Without either, or on a graphics card without
# DLSS, those choices fall back to MSAA
option(NICO_DLSS "DLAA and DLSS (NVIDIA): download NVIDIA's DLSS SDK into the build folder" ON)
set(NICO_DLSS_SOURCE ${NICO_VIEWER_ENGINE}/render/dlss_stub.cpp)
set(NICO_DLSS_LIB "")
set(NICO_DLSS_INCLUDE "")
set(NICO_NGX_DLL "")
if(WIN32 AND NICO_DLSS AND NOT MSVC)
    set(NICO_DLSS_SOURCE ${NICO_VIEWER_ENGINE}/render/dlss_loader.cpp)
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
            # (a .part first: an interrupted download never leaves a cut file behind.
            # The hash is checked here: with EXPECTED_HASH a failed download ends
            # the configuration instead of building without DLSS)
            set(code 1)
            foreach(try 1 2 3)
                if(NOT code EQUAL 0)
                    file(DOWNLOAD ${NGX_URL}/${url} ${NGX_DIR}/${path}.part STATUS status)
                    list(GET status 0 code)
                endif()
            endforeach()
            if(code EQUAL 0)
                file(SHA256 ${NGX_DIR}/${path}.part got)
                if(NOT got STREQUAL sha256)
                    set(code 1)
                    set(status "its SHA-256 is ${got}")
                endif()
            endif()
            if(code EQUAL 0)
                file(RENAME ${NGX_DIR}/${path}.part ${NGX_DIR}/${path})
            else()
                file(REMOVE ${NGX_DIR}/${path}.part)
                message(WARNING "Could not download ${NGX_URL}/${url} (${status}): built without DLAA and DLSS")
                set(NGX_OK FALSE)
            endif()
        endif()
    endforeach()
    if(NGX_OK)
        set(NICO_DLSS_SOURCE ${NICO_VIEWER_ENGINE}/render/dlss.cpp)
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
        COMMAND ${CMAKE_COMMAND} -DIN=${NICO_VIEWER_ENGINE}/third_party/inter/Inter-${font}.otf -DOUT=${out}
                -DNAME=nico_inter_${name} -P ${NICO_VIEWER_ENGINE}/cmake/embed.cmake
        DEPENDS ${NICO_THIRD_PARTY}/inter/Inter-${font}.otf ${NICO_VIEWER_ENGINE}/cmake/embed.cmake
        COMMENT "Font Inter ${font}")
    list(APPEND NICO_FONT_SOURCES ${out})
endforeach()

# The letters of a game's own program's frontend (viewer/frontend_draw.cpp;
# third_party/fonts): its titles, its rows, its small headings, its prose and what the program is
foreach(pair title=SairaExtraCondensed-Bold row=BarlowCondensed-SemiBold medium=BarlowCondensed-Medium prose=Barlow-Regular mono=ShareTechMono-Regular)
    string(REPLACE "=" ";" pair ${pair})
    list(GET pair 0 name)
    list(GET pair 1 font)
    set(out ${CMAKE_BINARY_DIR}/fonts/front_${name}.cpp)
    add_custom_command(OUTPUT ${out}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/fonts
        COMMAND ${CMAKE_COMMAND} -DIN=${NICO_VIEWER_ENGINE}/third_party/fonts/${font}.ttf -DOUT=${out}
                -DNAME=nico_front_${name} -P ${NICO_VIEWER_ENGINE}/cmake/embed.cmake
        DEPENDS ${NICO_THIRD_PARTY}/fonts/${font}.ttf ${NICO_VIEWER_ENGINE}/cmake/embed.cmake
        COMMENT "Font ${font}")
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
        COMMAND ${CMAKE_COMMAND} -DIN=${NICO_VIEWER_ENGINE}/res/pad/${icon}.png -DOUT=${out}
                -DNAME=nico_pad_${name}_png -P ${NICO_VIEWER_ENGINE}/cmake/embed.cmake
        DEPENDS ${NICO_VIEWER_ENGINE}/res/pad/${icon}.png ${NICO_VIEWER_ENGINE}/cmake/embed.cmake
        COMMENT "Pad icon ${icon}")
    list(APPEND NICO_PAD_ICON_SOURCES ${out})
endforeach()

# The game API's frames, for a project that has not made them (the engine has:
# its CMakeLists.txt)
if(NOT TARGET nico_frames)
    add_library(nico_frames STATIC ${NICO_VIEWER_ENGINE}/frame/frame_view.cpp ${NICO_VIEWER_ENGINE}/frame/frame_tables.cpp)
    target_include_directories(nico_frames PUBLIC ${NICO_VIEWER_ENGINE}/frame ${NICO_VIEWER_ENGINE}/api)
    if(MSVC)
        target_compile_options(nico_frames PRIVATE /W4 /utf-8)
    endif()
endif()

# nico_viewer_program(<target> PROGRAM <source> GENERATED <folder> RC <file>)
# The program <target>. PROGRAM: the source that says which program it is
# (viewer/program.h). GENERATED: the folder of its nico_games.h, the games
# compiled into it. RC: its resources (the icon, resource 1)
function(nico_viewer_program target)
    cmake_parse_arguments(V "" "PROGRAM;GENERATED;RC" "" ${ARGN})
    set(sources
        viewer/viewer_main.cpp
        viewer/editor_window.cpp
        viewer/panel_scene.cpp
        viewer/panel_inspector.cpp
        viewer/picture_overlays.cpp
        viewer/options_window.cpp
        viewer/frontend_draw.cpp
        viewer/living_picture.cpp
        viewer/media_player.cpp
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
        input/raw_mice.cpp
        input/sdl_devices.cpp
        input/pad_icons.cpp)
    list(TRANSFORM sources PREPEND ${NICO_VIEWER_ENGINE}/)
    add_executable(${target} ${sources} ${V_PROGRAM} ${V_RC} ${NICO_FONT_SOURCES} ${NICO_PAD_ICON_SOURCES}
                   ${NICO_DLSS_SOURCE} ${NICO_RENDER_SOURCES} ${NICO_THIRD_PARTY}/volk/volk.c)
    add_dependencies(${target} shaders)
    set(include viewer frame render input modules api host)
    list(TRANSFORM include PREPEND ${NICO_VIEWER_ENGINE}/)
    target_include_directories(${target} PRIVATE ${NICO_RENDER_SHADER_OUT} ${V_GENERATED} ${include}
        ${NICO_THIRD_PARTY}/vulkan-headers/include ${NICO_THIRD_PARTY}/volk ${NICO_DLSS_INCLUDE})
    # volk loads vulkan-1.dll at runtime: the SDK is not needed
    target_compile_definitions(${target} PRIVATE VK_NO_PROTOTYPES VK_USE_PLATFORM_WIN32_KHR)
    # (mfplat: the frontend's splash and music, viewer/media_player.cpp)
    # (ws2_32: the light guns' force feedback speaks to its programs over TCP, modules/light_gun_outputs.cpp)
    target_link_libraries(${target} PRIVATE nico_frames imgui SDL3::SDL3-static winmm ole32 oleaut32 windowscodecs gdi32 dwmapi
        shell32 comdlg32 hid ws2_32 mfplat mfuuid)
    if(NICO_DLSS_LIB)
        target_link_libraries(${target} PRIVATE ${NICO_DLSS_LIB})
        # (NGX loads NVIDIA's DLL from the program's own folder)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${NICO_NGX_DLL} $<TARGET_FILE_DIR:${target}>)
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /wd4146 /fp:strict /utf-8>)
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    elseif(WIN32)
        # (the renderer's code as the game it comes from builds it)
        target_compile_options(${target} PRIVATE -ffp-contract=off -fno-strict-aliasing -fwrapv)
    endif()
endfunction()
