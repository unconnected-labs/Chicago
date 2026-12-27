# Chicago is the engine, WEBFISHING is the game built on it
cmake_minimum_required(VERSION 3.24)
project(Chicago LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
# programs, shaders and splash cards all land at the top of the build folder
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

find_package(Vulkan REQUIRED COMPONENTS glslc)
find_package(SDL3 3.4 REQUIRED CONFIG)  # 3.4 for SDL_LoadPNG
find_package(FMOD REQUIRED)
find_package(Freetype REQUIRED)
find_package(Threads REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)  # needs Pillow

if(MSVC)
  set(CHICAGO_WARNINGS /W4)
else()
  set(CHICAGO_WARNINGS -Wall -Wextra -Wno-missing-field-initializers)
endif()

# art and soud are read from the extracted game
set(GAME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE PATH "Extracted WEBFISHING project")
if(NOT EXISTS "${GAME_DIR}/Assets/Textures/UI/splash1.png")
  message(FATAL_ERROR "GAME_DIR does not contain the extracted game: ${GAME_DIR}")
endif()

include(CTest)
add_subdirectory(third_party)
add_subdirectory(Chicago)
add_subdirectory(WEBFISHING)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
