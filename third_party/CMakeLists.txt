# UncNet (RakNet) and Lua, warnings off: other people's code
file(GLOB UNCNET_SOURCES CONFIGURE_DEPENDS UncNet/Source/*.cpp)
add_library(uncnet STATIC ${UNCNET_SOURCES})
target_include_directories(uncnet SYSTEM PUBLIC UncNet/Source)
target_compile_options(uncnet PRIVATE -w)
if(MINGW)
  target_include_directories(uncnet SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/cmake/mingw-include")
  # DR_SHA1.h defines TCHAR itself, which breaks windows.h if that comes after it
  target_compile_options(uncnet PRIVATE "SHELL:-include winsock2.h" "SHELL:-include windows.h")
endif()
if(ANDROID)
  target_include_directories(uncnet SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/cmake/android-include")
endif()
if(WIN32)
  target_link_libraries(uncnet PUBLIC ws2_32 iphlpapi)
endif()
# our messages are at most 16 KB: a packet claiming more pieces is hostile
target_compile_definitions(uncnet PRIVATE UNCNET_MAX_SPLIT_PACKETS=64 UNCNET_MAX_SPLIT_CHANNELS=8)
target_link_libraries(uncnet PRIVATE Threads::Threads)

# Lua, for mods: without its file, process and module libraries
file(GLOB LUA_SOURCES CONFIGURE_DEPENDS lua/*.c)
# the submodule is all of Lua: leave out those libraries, the standalone interpreter
list(FILTER LUA_SOURCES EXCLUDE REGEX "/(ldblib|linit|liolib|loadlib|loslib|ltests|lua|onelua)\\.c$")
add_library(lua STATIC ${LUA_SOURCES})
target_include_directories(lua SYSTEM PUBLIC lua)
target_compile_options(lua PRIVATE -w)

# Opus 1.5.2 (xiph's repository, unchanged), the voice chat's codec
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF)  # here only: else Opus turns its own tests on
add_subdirectory(opus EXCLUDE_FROM_ALL)
