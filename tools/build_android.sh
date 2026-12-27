#!/bin/sh
# apk for 64bit arm phones, no gradle
#   tools/build_android.sh [out.apk]      (default: engine/dist/Chicago-android.apk)
# needs a jdk, ndk, build-tools, a platform and SDL3s aar in $ANDROID_TOOLS
# (~/sdk/android), and FMOD for android in $FMOD_ANDROID (next to engine/)
# has the game files in it so only for ppl who own WEBFISHING
set -eu
cd "$(dirname "$0")/.."
root=$(pwd)
out=$(realpath -m "${1:-dist/Chicago-android.apk}")
tools=${ANDROID_TOOLS:-$HOME/sdk/android}
fmod=${FMOD_ANDROID:-$root/../fmodstudioapi20316android}
ndk=$(ls -d "$tools"/ndk/* | tail -1)
bt=$(ls -d "$tools"/build-tools/* | tail -1)
jar=$(ls "$tools"/platform/*/android.jar | tail -1)
export JAVA_HOME="$(ls -d "$tools"/jdk/* | tail -1)"
export PATH="$JAVA_HOME/bin:$PATH"
freetype_src=$(ls -d "${FREETYPE_SRC:-$HOME/sdk/windows/freetype-src}"/* | tail -1)
game=$(sed -n 's/^GAME_DIR:PATH=//p' build/CMakeCache.txt 2>/dev/null || true)
game=${game:-$(cd .. && pwd)}
[ -d "$game/.chicago_export" ] || { echo "no exported assets in $game" >&2; exit 1; }
[ -f "$game/.chicago_export/guitar/e.wav" ] || sh tools/make_guitar.sh "$game"
abi=arm64-v8a
work=$root/build-android
mkdir -p "$work"

rm -rf "$work/sdl" && mkdir -p "$work/sdl"
unzip -q "$tools"/sdl/SDL3-*.aar -d "$work/sdl/aar"
# laid out as the SDK its own CMake config expects
version=$(basename "$tools"/sdl/SDL3-*.aar .aar)
m=$work/sdl/aar/prefab/modules
p=$work/sdl/sdk
mkdir -p "$p/lib/$abi" "$p/lib/cmake/SDL3" "$p/share/java/SDL3"
cp -r "$m/SDL3-Headers/include" "$p/"
cp "$m/SDL3-shared/libs/android.$abi/libSDL3.so" "$m/SDL3_test/libs/android.$abi/libSDL3_test.a" "$p/lib/$abi/"
cp "$work/sdl/aar/cmake/"* "$p/lib/cmake/SDL3/"
cp "$work/sdl/aar/classes.jar" "$p/share/java/SDL3/$version.jar"
common="-G Ninja -DCMAKE_TOOLCHAIN_FILE=$ndk/build/cmake/android.toolchain.cmake -DANDROID_ABI=$abi
  -DANDROID_PLATFORM=android-28 -DCMAKE_BUILD_TYPE=Release"

if [ ! -f "$work/freetype/libfreetype.a" ]; then
    cmake -S "$freetype_src" -B "$work/freetype" $common -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON \
        -DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON >/dev/null
    cmake --build "$work/freetype" >/dev/null
fi

cmake -S . -B "$work/engine" $common -DBUILD_TESTING=OFF -DGAME_DIR="$game" \
    -DSDL3_DIR="$p/lib/cmake/SDL3" -DVulkan_GLSLC_EXECUTABLE="$(command -v glslc)" \
    -DFMOD_INCLUDE_DIR="$fmod/api/core/inc" -DFMOD_LIBRARY="$fmod/api/core/lib/$abi/libfmod.so" \
    -DFREETYPE_LIBRARY="$work/freetype/libfreetype.a" \
    -DFREETYPE_INCLUDE_DIR_ft2build="$freetype_src/include" \
    -DFREETYPE_INCLUDE_DIR_freetype2="$freetype_src/include" >/dev/null
cmake --build "$work/engine"

# what the APK holds, laid out as the folder beside a desktop build is
stage=$work/stage
rm -rf "$stage" && mkdir -p "$stage/assets/content/engine" "$stage/assets/content/Scenes/HUD/Shop" \
    "$stage/lib/$abi" "$stage/res/mipmap" "$stage/classes"
a=$stage/assets
cp "$work/engine/splash_chicago.png" "$work/engine/splash_fmod.png" "$a/content/"
cp -r "$work/engine/shaders" "$a/"
cp -r "$game/Assets" "$game/Resources" "$game/Sounds" "$game/.chicago_export" "$game/icon.png" "$a/content/"
cp -r "$game/Scenes/HUD/Shop/ShopSetups" "$a/content/Scenes/HUD/Shop/"
cp -r assets "$a/content/engine/"
python3 -I tools/texture_names.py "$a/content" "$a/content/.chicago_export/names.txt"
# Godot's import notes are nothing to us, and are most of the files
find "$a/content" -name '*.import' -delete
(cd "$a" && find . -type f ! -name files.txt ! -name files.list | sed 's|^\./||' | LC_ALL=C sort > files.list
 { cat files.list | while IFS= read -r f; do stat -c '%s %Y' "$f"; done; cat files.list; } | sha256sum | cut -c1-32 > files.txt
 cat files.list >> files.txt && rm files.list)

strip=$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip
"$strip" --strip-unneeded -o "$stage/lib/$abi/libmain.so" "$work/engine/libmain.so"
cp "$p/lib/$abi/libSDL3.so" "$fmod/api/core/lib/$abi/libfmod.so" "$stage/lib/$abi/"

javac -nowarn --release 11 -classpath "$jar:$work/sdl/aar/classes.jar:$fmod/api/core/lib/fmod.jar" -d "$stage/classes" \
    android/java/com/chicago/webfishing/*.java
"$bt/d8" --min-api 28 --lib "$jar" --output "$stage" "$work/sdl/aar/classes.jar" "$fmod/api/core/lib/fmod.jar" \
    $(find "$stage/classes" -name '*.class')

cp "$game/icon.png" "$stage/res/mipmap/icon.png"
"$bt/aapt2" compile --dir "$stage/res" -o "$stage/res.zip"
"$bt/aapt2" link -I "$jar" --manifest android/AndroidManifest.xml -o "$stage/unaligned.apk" "$stage/res.zip"
# added by hand: aapt2 would leave out names that start with a dot
(cd "$stage" && zip -q -r unaligned.apk classes.dex &&
 zip -q -r -0 unaligned.apk lib &&
 zip -q -r -n .png:.ogg:.mp3 unaligned.apk assets)
mkdir -p "$(dirname "$out")"
"$bt/zipalign" -f -P 16 4 "$stage/unaligned.apk" "$out"
# one key for as long as it is kept: Android only updates an app signed alike
key=$tools/chicago-debug.keystore
[ -f "$key" ] || keytool -genkeypair -keystore "$key" -storepass android -keypass android -alias chicago \
    -keyalg RSA -keysize 2048 -validity 10000 -dname CN=Chicago >/dev/null 2>&1
"$bt/apksigner" sign --ks "$key" --ks-pass pass:android --key-pass pass:android "$out"
rm -f "$out.idsig"
du -h "$out"
