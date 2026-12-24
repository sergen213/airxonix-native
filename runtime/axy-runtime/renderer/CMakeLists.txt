# Renderer behind renderer.h. Shaders are compiled to SPIR-V here and embedded; nothing is read from disk at run time.
find_path(AXY_VULKAN_HEADERS vulkan/vulkan_core.h REQUIRED)
find_path(AXY_VMA_DIR NAMES vk_mem_alloc.h PATH_SUFFIXES vma REQUIRED)
find_program(AXY_GLSL_COMPILER NAMES glslc glslangValidator REQUIRED)
find_program(AXY_SPIRV_VAL NAMES spirv-val)

# name|source|definitions separated by commas
set(shaders
    WorldClassic|world.vert|CLASSIC WorldLit|world.vert| WorldPrepass|world.vert|PREPASS WorldShadow|world.vert|SHADOW WorldMirror|world.vert|MIRROR
    TlVertex|tl.vert| ParticlesVertex|particles.vert| ParticlesMirror|particles.vert|MIRROR Fullscreen|fullscreen.vert| SpriteVertex|sprite.vert|
    ClassicFragment|classic.frag| TlFragment|classic.frag|TL TlSceneFragment|classic.frag|TL,LINEAR ParticleClassicFragment|classic.frag|PARTICLE PrepassFragment|prepass.frag| LitFragment|lit.frag| WireFragment|wire.frag| InterfaceFragment|lit.frag|INTERFACE
    GlowFragment|glow.frag| ParticleFragment|glow.frag|PARTICLE MirrorFragment|mirror.frag| MirrorGlow|glow.frag|MIRROR MirrorParticle|glow.frag|PARTICLE,MIRROR PresentFragment|present.frag| SpriteFragment|sprite.frag|
    SmaaEdgeVertex|smaa.vert|PASS=0 SmaaWeightVertex|smaa.vert|PASS=1 SmaaBlendVertex|smaa.vert|PASS=2
    SmaaEdge|smaa.frag|PASS=0 SmaaWeight|smaa.frag|PASS=1 SmaaBlend|smaa.frag|PASS=2
    LinearDepth|linear_depth.comp| ShadowRange|shadow_range.comp| Sun|sun.comp| Ambient|ambient.comp| Reflect|reflect.comp| Mirror|mirror.comp| Temporal|temporal.comp| Spatial|spatial.comp|
    Resolve|resolve.comp| Taa|taa.comp| Downsample|downsample.comp| Upsample|upsample.comp| Tonemap|tonemap.comp|
    Fxaa|fxaa.comp| Easu|easu.comp| Rcas|rcas.comp| Pose|pose.comp| TraceSun|trace.comp|SUN TraceAmbient|trace.comp|AMBIENT TraceReflect|trace.comp|REFLECT
    RaygenSun|trace.rgen|SUN RaygenAmbient|trace.rgen|AMBIENT RaygenReflect|trace.rgen|REFLECT RayHit|trace.rchit| RayMiss|trace.rmiss|)
set(generated ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(GLOB shader_includes CONFIGURE_DEPENDS shaders/*.glsl)
list(APPEND shader_includes ${CMAKE_CURRENT_SOURCE_DIR}/third_party/smaa/SMAA.hlsl)
set(shader_list "")
set(shader_code "")
set(shader_files "")
foreach(entry IN LISTS shaders)
    string(REPLACE "|" ";" entry "${entry}")
    list(GET entry 0 name)
    list(GET entry 1 source)
    list(GET entry 2 definitions)
    string(REPLACE "," ";" definitions "${definitions}")
    list(TRANSFORM definitions PREPEND "-D")
    set(input ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${source})
    set(spv ${generated}/${name}.spv)
    if(AXY_GLSL_COMPILER MATCHES "glslc$")
        set(compile ${AXY_GLSL_COMPILER} --target-env=vulkan1.3 -O ${definitions})
    else()
        set(compile ${AXY_GLSL_COMPILER} -V --quiet --target-env vulkan1.3 ${definitions})
    endif()
    set(validate "")
    if(AXY_SPIRV_VAL)
        set(validate COMMAND ${AXY_SPIRV_VAL} --target-env vulkan1.3 --scalar-block-layout ${spv})
    endif()
    add_custom_command(OUTPUT ${spv}.inc
        COMMAND ${compile} -o ${spv} ${input} ${validate}
        COMMAND ${CMAKE_COMMAND} -DINPUT=${spv} -DOUTPUT=${spv}.inc -P ${CMAKE_CURRENT_SOURCE_DIR}/embed.cmake
        DEPENDS ${input} ${shader_includes} embed.cmake VERBATIM)
    string(APPEND shader_list "X(${name})\n")
    string(APPEND shader_code "constexpr uint32_t k${name}[] = {\n#include \"${name}.spv.inc\"\n};\n")
    list(APPEND shader_files ${spv}.inc)
endforeach()
file(CONFIGURE OUTPUT ${generated}/shader_list.inc CONTENT "${shader_list}")
file(CONFIGURE OUTPUT ${generated}/shader_code.inc CONTENT "${shader_code}")

# Enlarged textures on disk; also for programs without a renderer.
add_library(axy_texture_cache STATIC common/texture_cache.cpp)
target_include_directories(axy_texture_cache PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(axy_texture_cache PUBLIC axy_core PRIVATE Threads::Threads)

add_library(axy_renderer STATIC window.cpp
    common/mesh.cpp common/prepare.cpp common/device.cpp common/geometry.cpp common/textures.cpp common/frame_renderer.cpp
    vulkan/api.cpp vulkan/gpu.cpp vulkan/shaders.cpp vulkan/vma.cpp vulkan/raytracing.cpp vulkan/swapchain.cpp vulkan/device.cpp
    ${shader_files})
target_include_directories(axy_renderer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${generated})
target_include_directories(axy_renderer SYSTEM PRIVATE ${AXY_VULKAN_HEADERS} ${AXY_VMA_DIR})
# {.sType = ...} leaves the rest zero on purpose.
target_compile_options(axy_renderer PRIVATE -Wno-missing-field-initializers)
set_source_files_properties(vulkan/vma.cpp PROPERTIES COMPILE_OPTIONS -w)
target_link_libraries(axy_renderer PUBLIC SDL3::SDL3 axy_gfx axy_texture_cache PRIVATE axy_core Threads::Threads ${CMAKE_DL_LIBS})
include(opengl/opengl.cmake)

find_package(PNG)
if(PNG_FOUND)
    add_executable(axy-frame-view tools/frame_view.cpp)
    target_include_directories(axy-frame-view PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(axy-frame-view PRIVATE axy_renderer axy_core PNG::PNG)
endif()
