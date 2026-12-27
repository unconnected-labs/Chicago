#!/bin/sh
# windows build from linux, goes to dist/Chicago-windows
# needs mingw-w64, and in $DEPS (default ~/sdk/windows):
#   sdl/SDL3-*/            SDL3-devel-*-mingw unpacked
#   freetype-src/*/        freetype source unpacked
# fmod headers come from FMOD_HEADERS (any platform is fine). put windows
# fmod.dll in $DEPS/fmod/ (api/core/lib/x64) and it gets packed too
set -eu
cd "$(dirname "$0")/.."
here=$PWD
DEPS=${DEPS:-$HOME/sdk/windows}
FMOD_HEADERS=${FMOD_HEADERS:-$(sed -n 's/^FMOD_INCLUDE_DIR:PATH=//p' build/CMakeCache.txt)}
game=${GAME_DIR:-$(cd .. && pwd)}
tc=$here/cmake/mingw.cmake
sdl=$(ls -d "$DEPS"/sdl/SDL3-*/x86_64-w64-mingw32 | tail -1)
made=$DEPS/made
mkdir -p "$made/include" "$made/lib"

if [ ! -f "$made/lib/libfreetype.a" ]; then
    cmake -S "$(ls -d "$DEPS"/freetype-src/*/ | tail -1)" -B "$DEPS/freetype-build" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$tc" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$made" \
        -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON -DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON \
        -DFT_DISABLE_BROTLI=ON >/dev/null
    cmake --build "$DEPS/freetype-build" >/dev/null
    cmake --install "$DEPS/freetype-build" >/dev/null
fi

# import libraries: the DLLs themselves come with the graphics driver and FMOD
cp -r /usr/include/vulkan /usr/include/vk_video /usr/include/KHR "$made/include/"
mkdir -p "$made/include/GL" && cp /usr/include/GL/glcorearb.h "$made/include/GL/"
{ echo "LIBRARY vulkan-1.dll"; echo EXPORTS
  nm -D "$(ldconfig -p | awk '/libvulkan.so.1 .*x86-64/ {print $NF; exit}')" | awk '$2 == "T" && $3 ~ /^vk/ {sub(/@.*/, "", $3); print $3}'
} > "$made/vulkan.def"
x86_64-w64-mingw32-dlltool -d "$made/vulkan.def" -l "$made/lib/libvulkan-1.a"
{ echo "LIBRARY fmod.dll"; echo EXPORTS
  grep -oh 'FMOD_[A-Za-z]*_[A-Za-z]*(' Chicago/audio/audio.cpp | tr -d '(' | sort -u
} > "$made/fmod.def"
x86_64-w64-mingw32-dlltool -d "$made/fmod.def" -l "$made/lib/libfmod.a"

cmake -S . -B build-windows -G Ninja -DCMAKE_TOOLCHAIN_FILE="$tc" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
    -DGAME_DIR="$game" -DCMAKE_PREFIX_PATH="$sdl;$made" \
    -DVulkan_INCLUDE_DIR="$made/include" -DVulkan_LIBRARY="$made/lib/libvulkan-1.a" \
    -DVulkan_GLSLC_EXECUTABLE="$(command -v glslc)" \
    -DFMOD_INCLUDE_DIR="$FMOD_HEADERS" -DFMOD_LIBRARY="$made/lib/libfmod.a" \
    -DFREETYPE_INCLUDE_DIR_freetype2="$made/include/freetype2" -DFREETYPE_INCLUDE_DIR_ft2build="$made/include/freetype2" \
    -DFREETYPE_LIBRARY="$made/lib/libfreetype.a"
cmake --build build-windows

out=${1:-dist/Chicago-windows}
[ -f "$game/.chicago_export/guitar/e.wav" ] || sh tools/make_guitar.sh "$game"
kept=$(mktemp -d)  # worlds and saves beside the exe outlive a repackage
for f in "$out"/*.sav "$out"/texturepacks "$out"/mods; do [ -e "$f" ] && cp -r "$f" "$kept/"; done
rm -rf "$out"
mkdir -p "$out/content/engine" "$out/content/Scenes/HUD/Shop"
cp build-windows/webfishing.exe build-windows/webfishing_ds.exe "$sdl/bin/SDL3.dll" "$out/"
# not stripped: bare exes are what defender's guesswork tends to flag
[ -f "$DEPS/fmod/fmod.dll" ] && cp "$DEPS/fmod/fmod.dll" "$out/"
for f in "$kept"/*.sav "$kept"/texturepacks "$kept"/mods; do [ -e "$f" ] && cp -r "$f" "$out/"; done
rm -rf "$kept"
cp build-windows/splash_chicago.png build-windows/splash_fmod.png "$out/content/"
cp -r licenses "$out/"
# newer vulkan loader (some windows ones are so old the game dont even start)
# and mesa cpu driver for pcs with no card
#   $DEPS/vulkan-loader/   x64/vulkan-1.dll and VulkanRT-License.txt from LunarGs
#                          VulkanRT components zip
#   $DEPS/lavapipe/        x64/vulkan_lvp.dll and lvp_icd.x86_64.json from
#                          pal1000/mesa-dist-win
cp "$DEPS/vulkan-loader/vulkan-1.dll" "$out/"
cp "$DEPS/vulkan-loader/VulkanRT-License.txt" "$out/licenses/"
mkdir -p "$out/software"
cp "$DEPS/lavapipe/vulkan_lvp.dll" "$DEPS/lavapipe/lvp_icd.x86_64.json" "$out/software/"
printf '@start "" "%%~dp0webfishing.exe" --software\r\n' > "$out/Software rendering.bat"
printf '@start "" "%%~dp0webfishing.exe" --opengl\r\n' > "$out/OpenGL.bat"
mkdir -p "$out/texturepacks" "$out/mods"
cp -r modding/. "$out/"
cp -r build-windows/shaders "$out/"
cp -r "$game/Assets" "$game/Resources" "$game/Sounds" "$game/.chicago_export" "$game/icon.png" "$out/content/"
cp -r "$game/Scenes/HUD/Shop/ShopSetups" "$out/content/Scenes/HUD/Shop/"
cp -r assets "$out/content/engine/"
python3 tools/texture_names.py "$out/content" "$out/content/.chicago_export/names.txt"
du -sh "$out"
[ -f "$out/fmod.dll" ] || echo "NOTE: fmod.dll is missing: the game will not start without it."
