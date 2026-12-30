# The renderer's files, for a game's own program (its exe) that draws with it,
# and for the engine itself. The game compiles them from the engine it pins:
#
#   include(${NICO_ENGINE_DIR}/render/render.cmake)
#   nico_render_shaders(shaders)              # a target that makes the shaders
#   add_executable(MyGame ... ${NICO_RENDER_SOURCES} ...)
#   add_dependencies(MyGame shaders)
#   target_include_directories(MyGame PRIVATE ${NICO_RENDER_INCLUDE} ...)
#
# NICO_RENDER_SOURCES: the 3D renderer, the window and its Vulkan device, the
# start-up picture. DLSS (dlss.cpp, dlss_loader.cpp or dlss_stub.cpp), volk and
# the Vulkan headers stay the game's to choose, as before.
# NICO_RENDER_INCLUDE: the folders its headers are asked for from
# (<render/...>, and frame/, which the renderer asks for a few things).
# NICO_RENDER_SHADER_OUT: where nico_render_shaders writes the shaders' headers
# (r3d.frag.h, r3d_rt.frag.h...), for the game's include folders.
#
# So a file the renderer gains, splits or loses, or a shader it wants a second
# time with a word defined, changes here alone: a game takes it by pinning the
# newer engine, without touching its own CMakeLists.txt.
get_filename_component(nico_render_dir "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
get_filename_component(nico_render_engine_dir "${nico_render_dir}/.." ABSOLUTE)
set(NICO_RENDER_SOURCES
    ${nico_render_dir}/r3d_renderer.cpp   # (and its parts, r3d_renderer_internal.h:)
    ${nico_render_dir}/r3d_pipelines.cpp
    ${nico_render_dir}/r3d_targets.cpp
    ${nico_render_dir}/r3d_uploads.cpp
    ${nico_render_dir}/r3d_atmosphere.cpp
    ${nico_render_dir}/r3d_world.cpp
    ${nico_render_dir}/r3d_post.cpp
    ${nico_render_dir}/r3d_timing.cpp
    ${nico_render_dir}/r3d_raytrace.cpp
    ${nico_render_dir}/r3d_rain.cpp
    ${nico_render_dir}/r3d_shelter.cpp
    ${nico_render_dir}/switches.cpp
    ${nico_render_dir}/sky_motion.cpp
    ${nico_render_dir}/image_io.cpp
    ${nico_render_dir}/vk_presenter.cpp
    ${nico_render_dir}/ui_overlay.cpp
    ${nico_render_dir}/wait_picture.cpp   # (what the window shows at start-up and while the pipelines are compiled)
    ${nico_render_dir}/logo_png.cpp)
set(NICO_RENDER_INCLUDE ${nico_render_engine_dir} ${nico_render_engine_dir}/frame)
set(NICO_RENDER_SHADER_OUT ${CMAKE_BINARY_DIR}/shaders)

# The shaders the renderer wants a second time with a word defined:
# <shader>:<word>:<suffix> (r3d.frag:RAY_TRACING:rt is r3d_rt.frag.h)
set(NICO_RENDER_SHADER_VARIANTS
    r3d.frag:RAY_TRACING:rt
    ao.frag:RAY_TRACING:rt
    r3d.vert:RAY_TRACING:rt
    resident.comp:RIGID:rigid
    r3d.vert:RIGID:rigid
    r3d.vert:RIGID_RT:rigid_rt
    car_probe.frag:RAY_TRACING:rt)

# A target named `target` that compiles every shader of render/shaders, and
# their variants, to SPIR-V in headers in NICO_RENDER_SHADER_OUT. glslang
# does it during the build (no SDK needed): the project's own
# glslang-standalone when it has one, otherwise the engine's third_party/glslang
function(nico_render_shaders target)
    if(NOT TARGET glslang-standalone)
        set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
        set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
        set(ENABLE_GLSLANG_BINARIES ON CACHE BOOL "" FORCE)
        set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
        set(ENABLE_SPVREMAPPER OFF CACHE BOOL "" FORCE)
        set(SKIP_GLSLANG_INSTALL ON CACHE BOOL "" FORCE)
        add_subdirectory(${nico_render_engine_dir}/third_party/glslang ${CMAKE_BINARY_DIR}/nico_glslang EXCLUDE_FROM_ALL)
    endif()
    set(shader_dir ${nico_render_dir}/shaders)
    set(shader_out ${NICO_RENDER_SHADER_OUT})
    file(GLOB shader_sources ${shader_dir}/*.vert ${shader_dir}/*.frag ${shader_dir}/*.comp)
    set(entries)
    foreach(src ${shader_sources})
        get_filename_component(name ${src} NAME)
        list(APPEND entries "${name}::")
    endforeach()
    list(APPEND entries ${NICO_RENDER_SHADER_VARIANTS})
    set(headers)
    foreach(entry ${entries})
        string(REPLACE ":" ";" parts "${entry}")
        list(LENGTH parts count)
        list(GET parts 0 src)
        set(define "")
        set(suffix "")
        if(count GREATER 2)
            list(GET parts 1 define)
            list(GET parts 2 suffix)
        endif()
        if(define)
            string(REPLACE "." "_${suffix}." name ${src})
            set(flags -D${define})
            set(comment "Shader ${src} (${define})")
        else()
            set(name ${src})
            set(flags)
            set(comment "Shader ${src}")
        endif()
        string(REPLACE "." "_" var ${name})
        set(out ${shader_out}/${name}.h)
        # glslang writes the files each shader #includes to ${out}.d, so a change
        # in any of them rebuilds it (no list of includes to keep by hand)
        add_custom_command(OUTPUT ${out}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${shader_out}
            COMMAND $<TARGET_FILE:glslang-standalone> -V --target-env vulkan1.2 ${flags} --vn spv_${var} --depfile ${out}.d -o ${out} ${shader_dir}/${src}
            DEPENDS ${shader_dir}/${src} glslang-standalone
            DEPFILE ${out}.d
            COMMENT "${comment}")
        list(APPEND headers ${out})
    endforeach()
    add_custom_target(${target} DEPENDS ${headers})
endfunction()
