# the engine, nothing in this folder may include anything from WEBFISHING/

# what runs with no window, sound or graphics, so a sever can use it: data, packs
add_library(chicago_base STATIC core/variant.cpp core/packs.cpp mods/mods.cpp physics/level.cpp)
target_include_directories(chicago_base PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(chicago_base PUBLIC Threads::Threads PRIVATE lua)
target_compile_options(chicago_base PUBLIC ${CHICAGO_WARNINGS})

# drawing and soud
add_library(chicago_engine STATIC render/renderer.cpp render/renderer_world.cpp
  render/gpu_vulkan.cpp render/gpu_gl.cpp render/world.cpp render/text.cpp
  audio/audio.cpp audio/voice.cpp platform/discord.cpp)
target_link_libraries(chicago_engine PUBLIC chicago_base SDL3::SDL3 Vulkan::Vulkan FMOD::Core Freetype::Freetype)
target_link_libraries(chicago_engine PRIVATE opus)

set(outputs)
foreach(shader quad.vert quad.frag world.vert world.frag)
  set(out "${CMAKE_BINARY_DIR}/shaders/${shader}.spv")
  add_custom_command(OUTPUT "${out}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/shaders"
    COMMAND Vulkan::glslc "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}" -o "${out}"
    DEPENDS "shaders/${shader}" shaders/world.glsl VERBATIM)
  list(APPEND outputs "${out}")
endforeach()
# for chips that cannot bind a whole zone's textures at once (most phones)
foreach(shader world.vert world.frag)
  set(out "${CMAKE_BINARY_DIR}/shaders/${shader}.few.spv")
  add_custom_command(OUTPUT "${out}"
    COMMAND Vulkan::glslc -DFEW_TEXTURES "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}" -o "${out}"
    DEPENDS "shaders/${shader}" shaders/world.glsl "${CMAKE_BINARY_DIR}/shaders/${shader}.spv" VERBATIM)
  list(APPEND outputs "${out}")
endforeach()
# OpenGL compiles the sources itself, when the game starts
foreach(source quad.vert quad.frag world.vert world.frag world.glsl)
  set(out "${CMAKE_BINARY_DIR}/shaders/${source}")
  add_custom_command(OUTPUT "${out}"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${source}" "${out}"
    DEPENDS "shaders/${source}" VERBATIM)
  list(APPEND outputs "${out}")
endforeach()
add_custom_target(shaders DEPENDS ${outputs})
add_dependencies(chicago_engine shaders)
