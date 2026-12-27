# building chicago

we build everything from linux, windows and android included.

## 1. clone it

    git clone --recurse-submodules git@github.com:unconnected-labs/Chicago.git

forgot the flag? no worries: `git submodule update --init`

## 2. get the game ready

extract your own copy of webfishing (GDRE Tools does it) and drop the Chicago folder inside it as `engine/`. or leave it wherever and pass `-DGAME_DIR=/path/to/the/game`.

then the world and the character have to be exported once with godot 3.5.2. do this on a COPY of the extracted project, not your only one. remove the `[autoload]` section from its `project.godot` then run these. the first three say at the top what else to change and where the output goes, the last two go to `.chicago_export/guitar/` and `.chicago_export/bags/`:

- `tools/godot_export.gd` (title screen)
- `tools/godot_export_game.gd` (the zones)
- `tools/godot_export_character.gd` (the cat)
- `tools/godot_export_guitar.gd` and `tools/godot_export_bags.gd` (guitar and bag screens)

it all ends up in `.chicago_export/` in the game folder.

## 3. get the stuff

- cmake 3.24 or newer, ninja and a c++20 compiler
- vulkan headers and `glslc`
- SDL3 3.4 or newer
- freetype
- python 3 with Pillow
- FMOD Engine from [fmod.com](https://www.fmod.com/download) (free if you're not selling anything)

## linux

    export FMOD_ROOT=~/sdk/fmodstudioapi20316linux
    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    ./build/webfishing

wanna give it to a friend? `sh tools/package.sh` makes `dist/Chicago/`. it has game files in it, so only hand it to people who own webfishing.

## windows

you need mingw-w64 plus SDL3 (mingw devel), freetype's source and FMOD's `fmod.dll` under `~/sdk/windows`. build linux first, then:

    sh tools/build_windows.sh

it lands in `dist/Chicago-windows/`.

## android

you need a JDK, the NDK, build-tools, a platform, SDL3's aar and FMOD for android. build linux first, then:

    sh tools/build_android.sh

you get `dist/Chicago-android.apk`. 64-bit arm phones only.

the folder layouts both scripts expect are written at the top of each one.

## dedicated server

    sh tools/package_server.sh

or just run it yourself:

    ./webfishing_ds --name "my pond" --players 32 --port 47770

open UDP on that port or nobody's getting in. type stuff like `list`, `kick N`, `ban N`, `op N` and `quit` into its console.

## the mod stuff

the mods' art and models aren't in the repo, they're not ours to hand out. it builds fine without them (placeholders in `stubs/`), those items just show up blank and `game_test` will complain about missing pictures. got the mods yourself? the converters are `tools/mod_*.py` and `tools/nexus_models.py`.

heads up: a build without them counts as a different version, so it can't join a server that was built with them.
