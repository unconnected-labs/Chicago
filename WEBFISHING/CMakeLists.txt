# the game, on top of Chicago

# what a client and the dedicated server share: the wire and the rules
add_library(webfishing_net STATIC net/net.cpp net/referee.cpp net/ledger.cpp net/sim.cpp net/spots.cpp
  fishing/fishing.cpp fishing/odds.cpp save/game_data.cpp hud/shop_load.cpp)  # the server rolls fish so it needs these
target_include_directories(webfishing_net PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(webfishing_net PUBLIC chicago_base uncnet)
# looked at on every build: what a client and server must agree on
add_custom_target(build_hash
  COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/build_hash.hpp
    -P ${PROJECT_SOURCE_DIR}/cmake/build_hash.cmake
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/build_hash.hpp" VERBATIM)
add_dependencies(webfishing_net build_hash)
target_include_directories(webfishing_net PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
if(CMAKE_CROSSCOMPILING)  # another machine: the content is only ever beside the exe
  target_compile_definitions(webfishing_net PUBLIC CHICAGO_GAME_DIR="content")
else()
  target_compile_definitions(webfishing_net PUBLIC CHICAGO_GAME_DIR="${GAME_DIR}")
endif()

add_library(webfishing_game STATIC
  game/game.cpp game/game_input.cpp game/game_movement.cpp game/game_view.cpp game/game_rank.cpp game/game_touch.cpp game/game_effects.cpp
  game/game_social.cpp game/game_voice.cpp game/events.cpp game/pad.cpp
  player/character.cpp player/extras.cpp player/packs.cpp items/game_skate.cpp
  items/game_items.cpp items/game_props.cpp items/game_buddies.cpp items/game_lantern.cpp items/game_detect.cpp items/game_trash.cpp
  items/scratch.cpp items/labeler.cpp items/letters.cpp items/guitar.cpp
  fishing/game_fishing.cpp fishing/ui_reel.cpp
  hud/ui.cpp hud/ui_hud.cpp hud/ui_bait.cpp hud/ui_rank.cpp hud/touch.cpp hud/ui_shop.cpp hud/ui_chat.cpp hud/ui_pause.cpp hud/speech.cpp
  hud/backpack.cpp hud/shop_data.cpp
  menus/menu.cpp menus/options.cpp menus/options_menu.cpp menus/save_menu.cpp menus/lobby_menu.cpp
  save/saves.cpp
  app/loading.cpp app/install.cpp)
target_link_libraries(webfishing_game PUBLIC chicago_engine webfishing_net)
# the games folder has to come first or the placeholders win over the real models
target_include_directories(webfishing_game PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/stubs")

if(ANDROID)  # SDL's Java side loads the game as libmain.so
  add_library(webfishing SHARED app/main.cpp)
  set_target_properties(webfishing PROPERTIES OUTPUT_NAME main LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
else()
  add_executable(webfishing app/main.cpp)
endif()
target_link_libraries(webfishing PRIVATE webfishing_game)
set_target_properties(webfishing PROPERTIES ENABLE_EXPORTS ON)  # names in crash.log
# where tools/package.sh puts the libraries it takes along
set_property(TARGET webfishing APPEND PROPERTY BUILD_RPATH "$ORIGIN/lib")

if(NOT ANDROID)
  add_executable(webfishing_ds server/server_main.cpp)
  target_link_libraries(webfishing_ds PRIVATE webfishing_net)
endif()

set(card "${CMAKE_BINARY_DIR}/splash_chicago.png")
set(fmod_card "${CMAKE_BINARY_DIR}/splash_fmod.png")
add_custom_command(OUTPUT "${card}" "${fmod_card}"
  COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/make_chicago_card.py"
    "${GAME_DIR}/Assets/Textures/UI/splash2.png" "${card}" "${fmod_card}"
  DEPENDS "${PROJECT_SOURCE_DIR}/tools/make_chicago_card.py" "${GAME_DIR}/Assets/Textures/UI/splash2.png" VERBATIM)
add_custom_target(cards DEPENDS "${card}")
add_dependencies(webfishing cards)

if(WIN32)
  enable_language(RC)
  set(icon "${CMAKE_CURRENT_BINARY_DIR}/chicago.ico")
  add_custom_command(OUTPUT "${icon}"
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/make_icon.py" "${GAME_DIR}/icon.png" "${icon}"
    DEPENDS "${PROJECT_SOURCE_DIR}/tools/make_icon.py" "${GAME_DIR}/icon.png" VERBATIM)
  add_custom_target(icon DEPENDS "${icon}")
  foreach(exe webfishing webfishing_ds)
    target_sources(${exe} PRIVATE app/chicago.rc)
    add_dependencies(${exe} icon)
  endforeach()
  set_source_files_properties(app/chicago.rc PROPERTIES
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR};${CMAKE_CURRENT_SOURCE_DIR}/app" OBJECT_DEPENDS "${icon}")
  set_target_properties(webfishing PROPERTIES WIN32_EXECUTABLE ON)  # no console window behind the game
endif()
