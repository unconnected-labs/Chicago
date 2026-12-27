#!/bin/sh
# a folder that runs by itself, for playtesters
#   tools/package.sh [out]      (default: engine/dist/Chicago)
# build first. has game files in it, only for ppl who own WEBFISHING
set -eu
cd "$(dirname "$0")/.."
out=${1:-dist/Chicago}
game=$(sed -n 's/^GAME_DIR:PATH=//p' build/CMakeCache.txt)
[ -x build/webfishing ] || { echo "build first: cmake --build build" >&2; exit 1; }
[ -d "$game/.chicago_export" ] || { echo "no exported assets in $game" >&2; exit 1; }

[ -f "$game/.chicago_export/guitar/e.wav" ] || sh tools/make_guitar.sh "$game"

kept=$(mktemp -d)  # a server's world saved beside it outlives a repackage
for f in "$out"/*.sav "$out"/texturepacks "$out"/mods; do [ -e "$f" ] && cp -r "$f" "$kept/"; done
rm -rf "$out"
mkdir -p "$out/lib" "$out/content/engine" "$out/content/Scenes/HUD/Shop"
cp build/webfishing build/webfishing_ds "$out/"
cp build/splash_chicago.png build/splash_fmod.png "$out/content/"
cp -r licenses "$out/"
mkdir -p "$out/texturepacks" "$out/mods"
cp -r modding/. "$out/"
for f in "$kept"/*.sav "$kept"/texturepacks "$kept"/mods; do [ -e "$f" ] && cp -r "$f" "$out/"; done
rm -rf "$kept"
cp -r build/shaders "$out/"
cp -r "$game/Assets" "$game/Resources" "$game/Sounds" "$game/.chicago_export" "$game/icon.png" "$out/content/"
cp -r "$game/Scenes/HUD/Shop/ShopSetups" "$out/content/Scenes/HUD/Shop/"
cp -r assets "$out/content/engine/"
python3 tools/texture_names.py "$out/content" "$out/content/.chicago_export/names.txt"
# FMOD and SDL3 are not on every system
ldd build/webfishing | awk '/libfmod|libSDL3/ {print $3}' | while read -r lib; do
    cp -L "$lib" "$out/lib/$(basename "$lib")"
done
du -sh "$out"
