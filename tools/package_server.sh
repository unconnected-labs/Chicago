#!/bin/sh
# dedicated sever for a linux vps, one static program (x86_64, any distro)
# plus the zones. makes dist/webfishing_ds.tar.gz
set -eu
cd "$(dirname "$0")/.."
game=$(sed -n 's/^GAME_DIR:PATH=//p' build/CMakeCache.txt)
cmake -S . -B build-server -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCMAKE_EXE_LINKER_FLAGS=-static \
    -DGAME_DIR="$game" -DFMOD_ROOT="${FMOD_ROOT:-}" \
    -DFMOD_INCLUDE_DIR="$(sed -n 's/^FMOD_INCLUDE_DIR:PATH=//p' build/CMakeCache.txt)" \
    -DFMOD_LIBRARY="$(sed -n 's/^FMOD_LIBRARY:FILEPATH=//p' build/CMakeCache.txt)" >/dev/null
cmake --build build-server --target webfishing_ds

out=dist/webfishing_ds
mkdir -p "$out/content/.chicago_export"
cp build-server/webfishing_ds "$out/"
# not stripped: a crash log's addresses are read back against it
rm -rf "$out/content/.chicago_export/zones"
cp -r "$game/.chicago_export/zones" "$out/content/.chicago_export/"
cp -r licenses "$out/"
# the item files, the server rolls the fish
rm -rf "$out/content/Resources"
(cd "$game" && find Resources -name '*.tres' | tar -cf - -T -) | tar -xf - -C "$out/content"
# what the server needs of the skate park: its solid shapes, the map's own ground
mkdir -p "$out/content/engine/assets/mods"
# shop scenes and our own cosmetics list, for the prices
(cd "$game" && find Scenes/HUD/Shop/ShopSetups -name '*.tscn' | tar -cf - -T -) | tar -xf - -C "$out/content"
cp "$game/engine/assets/mods/wardrobe.txt" "$out/content/engine/assets/mods/"
cp assets/mods/skate_shapes.txt assets/mods/skate_map.txt "$out/content/engine/assets/mods/"
mkdir -p "$out/mods"
cp modding/MODDING.md "$out/"
cp -r modding/examples "$out/"
# never a world file: unpacking over an old server must not wipe its chalk
tar -C dist --exclude='*.sav' -czf dist/webfishing_ds.tar.gz webfishing_ds
du -h dist/webfishing_ds.tar.gz
