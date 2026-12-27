# where stuff is

two projects. **Chicago** is the engine, **WEBFISHING** is the game on top of it. the engine never includes game stuff, keep it that way.

    Chicago/                 the engine
      core/                  godot-ish data, threads, texture packs
      physics/               bumping into the map
      render/                vulkan + opengl, world loading, text
      audio/                 fmod and voice
      mods/                  lua, locked in a box
      shaders/               glsl

    WEBFISHING/              the game
      app/                   main(), splash, loading screens
      menus/                 title, settings, saves, lobbies
      game/                  you walking around: input, movement, camera, other people
      player/                the cat, clothes, animatons
      fishing/               cast, catch, reel
      items/                 things you hold or put down: guitar, board, lantern, detector...
      hud/                   panels, chat, backpack, shops
      save/                  save files, items, quests
      net/                   protocol, what the sever decides, shared movement
      server/                main() of webfishing_ds

    tests/                   ctest
    tools/                   packaging, godot exporters, asset makers
    third_party/             UncNet, lua, opus (all submodules)
    modding/                 how to make texture packs and mods

## programs

| program | starts at | needs |
| --- | --- | --- |
| `build/webfishing` | `WEBFISHING/app/main.cpp` | a window, vulkan or opengl, fmod |
| `build/webfishing_ds` | `WEBFISHING/server/server_main.cpp` | just the map files |

## how we do stuff

- includes go from the project root, so `#include "render/renderer.hpp"` or `#include "game/game.hpp"`
- new file? add it to the CMakeLists.txt or it wont build
- `Game` is one big class chopped into a bunch of files, its all declared in `game/game.hpp`
- both programs have a hash of the code in them, different code = they wont talk

## what the sever decides

movement, drowning, doors, day and weather, fish spots, clouds, meteors, where you can chalk, where props go, punches, names, bans and spam. also the dice: bites, what you catch, lure money, digs, scratch tickets, chests and buddies.

not the severs: your inventory, money, xp and catches. thats in your own save.
