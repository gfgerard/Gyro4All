#!/usr/bin/env bash
# Builds the x64 SDL3.dll that Gyro4All gives GyroLib's sensor worker (the hidden helper that reads the real controller
# under Steam Input). GyroLib 1.4.0's release SDL3.dll carries only its mouse-filter patch, not the physical-origin
# patches its docs describe, so the worker reports no stick touch and no grip sensors (MODLOG 2026-12-05). This builds the
# same SDL the way GyroLib's tools/build_sdl.ps1 does (official tarball, SHA256-checked, GyroLib's four SDL patches and
# two headers), -A x64. Result: $SDL_WORKER_DLL (git-ignored), packed as Gyro4All/sensor_worker/SDL3.dll.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "$ROOT/tools/gyrolib-sdk.sh"
CMAKE="${CMAKE:-cmake}"
SRC="$GYROLIB_SRC"
W="$ROOT/build/sdl-worker-x64"
if [ -f "$SDL_WORKER_DLL" ] && [ -z "${REBUILD:-}" ]; then echo "have patched SDL for the sensor worker"; exit 0; fi

# GyroLib's source at the pinned tag (for its SDL pin and patches), checked against the x64 SDK's commit.
if [ ! -f "$SRC/CMakeLists.txt" ]; then
    git -c advice.detachedHead=false clone -q --depth 1 --branch "v$GYROLIB_VERSION" \
        https://github.com/lud-berthe/GyroLib "$SRC"
fi
WANT="$(sed -n 's/^Commit: //p' "$GYROLIB_SDK/BUILD_INFO.txt" | tr -d '\r')"
GOT="$(git -C "$SRC" rev-parse HEAD)"
[ "$GOT" = "$WANT" ] || { echo "GyroLib source at $GOT, the x64 SDK was built from $WANT"; exit 1; }

PS1="$SRC/tools/build_sdl.ps1"
SDL_URL="$(grep -oE "https://github.com/libsdl-org/SDL/releases/download/[^']+\.tar\.gz" "$PS1")"
SDL_SHA="$(grep -oE "gyroExpected='[0-9A-Fa-f]{64}'" "$PS1" | cut -d"'" -f2 | tr 'A-F' 'a-f')"
PATCHES="$(grep -oE "gyroPatches=@\([^)]*\)" "$PS1" | grep -oE "'[^']+'" | tr -d "'")"
SDL_TAR="${SDL_URL##*/}"
SDL_DIR="${SDL_TAR%.tar.gz}"
[ -n "$SDL_URL" ] && [ -n "$SDL_SHA" ] && [ -n "$PATCHES" ] || { echo "could not read the SDL pin from $PS1"; exit 1; }

mkdir -p "$W/downloads" "$W/sdl-source"
[ -f "$W/downloads/$SDL_TAR" ] || curl -fsSL -o "$W/downloads/$SDL_TAR" "$SDL_URL"
GOT_SHA="$(sha256sum "$W/downloads/$SDL_TAR" | cut -d' ' -f1)"
[ "$GOT_SHA" = "$SDL_SHA" ] || { echo "$SDL_TAR: SHA256 $GOT_SHA, expected $SDL_SHA"; exit 1; }
rm -rf "$W/sdl-source/$SDL_DIR" "$W/sdl-build"
tar -xzf "$W/downloads/$SDL_TAR" -C "$W/sdl-source"
# Inside another repository's work tree (ours: build/ is in it) git apply skips every path silently ("Skipped patch")
# and still succeeds; the ceiling keeps git from finding that repository, so the tarball's tree is patched as plain files.
for p in $PATCHES; do
    GIT_CEILING_DIRECTORIES="$W/sdl-source" git -C "$W/sdl-source/$SDL_DIR" apply "$SRC/third_party/patches/$p"
done
cp "$SRC/third_party/SDL/gyrolib_controls.h" "$W/sdl-source/$SDL_DIR/src/joystick/hidapi/"
cp "$SRC/third_party/SDL/gyrolib_mouse.h" "$W/sdl-source/$SDL_DIR/src/video/windows/"
"$CMAKE" -S "$W/sdl-source/$SDL_DIR" -B "$W/sdl-build" -A x64 -DSDL_SHARED=ON -DSDL_STATIC=OFF \
    -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF >/dev/null
"$CMAKE" --build "$W/sdl-build" --config Release --parallel 6 >/dev/null
# The origins patch must be in: its button names are string literals in the DLL.
grep -aq "Grip Sense" "$W/sdl-build/Release/SDL3.dll" || { echo "built SDL3.dll lacks the origins patch"; exit 1; }
mkdir -p "$(dirname "$SDL_WORKER_DLL")"
cp "$W/sdl-build/Release/SDL3.dll" "$SDL_WORKER_DLL"
echo "built patched $SDL_DIR (x64) for the sensor worker: $SDL_WORKER_DLL"
