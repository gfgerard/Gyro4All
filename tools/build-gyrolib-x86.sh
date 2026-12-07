#!/usr/bin/env bash
# Builds the Win32 (x86) GyroLib SDK that 32-bit games need: GyroLib ships its SDK for Windows x64 only.
# Same GyroLib tag as the x64 SDK (tools/gyrolib-sdk.sh) and the same SDL3 it bundles, built the way GyroLib's own
# tools/build_sdl.ps1 does (official SDL tarball, SHA256-checked, GyroLib's four SDL patches and two headers), only
# with -A Win32. GyroLib is built with the same options as its x64 SDK: its ImGui panel (gyro4all.dll draws it in
# DX9/10/11/GL/VK games) and its overlay. No 32-bit game is DX12, so the overlay's DX12 renderer goes unused, but the
# overlay also carries the Steam Input mouse bridge that the gyro4all.dll panel uses (overlay.cpp, attach_bridge).
# Result: $GYROLIB_SDK_X86, with the patched SDL in third_party/SDL3 as in the x64 SDK. Everything stays in git-ignored
# folders (third_party/, build/).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "$ROOT/tools/gyrolib-sdk.sh"
CMAKE="${CMAKE:-cmake}"
SRC="$GYROLIB_SRC"
W="$ROOT/build/gyrolib-x86"
SDL_PREFIX="$GYROLIB_SDK_X86/third_party/SDL3"
# Built once per GyroLib version (REBUILD=1 builds again, e.g. after changing tools/gyrolib-x86/*.patch).
if [ -f "$GYROLIB_SDK_X86/bin/gyrolib.dll" ] && [ -z "${REBUILD:-}" ]; then
    echo "have GyroLib $GYROLIB_VERSION Win32 SDK"; exit 0
fi

# A build folder is reused across GyroLib and SDL versions: drop it when its CMake cache belongs to another source.
fresh_build_dir() {  # build dir, source dir
    grep -qxF "CMAKE_HOME_DIRECTORY:INTERNAL=$(cygpath -m "$2")" "$1/CMakeCache.txt" 2>/dev/null || rm -rf "$1"
}

# GyroLib's source at the pinned tag, checked against the commit the x64 SDK was built from (its BUILD_INFO.txt).
if [ ! -f "$SRC/CMakeLists.txt" ]; then
    git -c advice.detachedHead=false clone -q --depth 1 --branch "v$GYROLIB_VERSION" \
        https://github.com/lud-berthe/GyroLib "$SRC"
fi
WANT="$(sed -n 's/^Commit: //p' "$GYROLIB_SDK/BUILD_INFO.txt" | tr -d '\r')"
GOT="$(git -C "$SRC" rev-parse HEAD)"
[ "$GOT" = "$WANT" ] || { echo "GyroLib source at $GOT, the x64 SDK was built from $WANT"; exit 1; }
# Our fixes for GyroLib's untested Win32 build (tools/gyrolib-x86/*.patch), applied once to the clone: the x86 name of
# the SDL loader's /INCLUDE symbol, and the Steam Input bridge for x86 games (steam_api.dll; x64-only upstream).
for p in "$ROOT"/tools/gyrolib-x86/*.patch; do
    git -C "$SRC" apply --reverse --check "$p" 2>/dev/null || git -C "$SRC" apply "$p"
done

# SDL: version, URL and SHA256 read from GyroLib's build_sdl.ps1, so a GyroLib update brings its own SDL pin.
PS1="$SRC/tools/build_sdl.ps1"
SDL_URL="$(grep -oE "https://github.com/libsdl-org/SDL/releases/download/[^']+\.tar\.gz" "$PS1")"
SDL_SHA="$(grep -oE "gyroExpected='[0-9A-Fa-f]{64}'" "$PS1" | cut -d"'" -f2 | tr 'A-F' 'a-f')"
PATCHES="$(grep -oE "gyroPatches=@\([^)]*\)" "$PS1" | grep -oE "'[^']+'" | tr -d "'")"
SDL_TAR="${SDL_URL##*/}"
SDL_DIR="${SDL_TAR%.tar.gz}"
[ -n "$SDL_URL" ] && [ -n "$SDL_SHA" ] && [ -n "$PATCHES" ] || { echo "could not read the SDL pin from $PS1"; exit 1; }

if [ ! -f "$SDL_PREFIX/cmake/SDL3Config.cmake" ]; then
    mkdir -p "$W/downloads" "$W/sdl-source"
    [ -f "$W/downloads/$SDL_TAR" ] || curl -fsSL -o "$W/downloads/$SDL_TAR" "$SDL_URL"
    GOT_SHA="$(sha256sum "$W/downloads/$SDL_TAR" | cut -d' ' -f1)"
    [ "$GOT_SHA" = "$SDL_SHA" ] || { echo "$SDL_TAR: SHA256 $GOT_SHA, expected $SDL_SHA"; exit 1; }
    rm -rf "$W/sdl-source/$SDL_DIR"
    tar -xzf "$W/downloads/$SDL_TAR" -C "$W/sdl-source"
    for p in $PATCHES; do
        git -C "$W/sdl-source/$SDL_DIR" apply "$SRC/third_party/patches/$p"
    done
    cp "$SRC/third_party/SDL/gyrolib_controls.h" "$W/sdl-source/$SDL_DIR/src/joystick/hidapi/"
    cp "$SRC/third_party/SDL/gyrolib_mouse.h" "$W/sdl-source/$SDL_DIR/src/video/windows/"
    fresh_build_dir "$W/sdl-build" "$W/sdl-source/$SDL_DIR"
    "$CMAKE" -S "$W/sdl-source/$SDL_DIR" -B "$W/sdl-build" -A Win32 -DSDL_SHARED=ON -DSDL_STATIC=OFF \
        -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF "-DCMAKE_INSTALL_PREFIX=$(cygpath -m "$SDL_PREFIX")" >/dev/null
    "$CMAKE" --build "$W/sdl-build" --config Release --parallel 6 >/dev/null
    "$CMAKE" --install "$W/sdl-build" --config Release >/dev/null
    echo "built patched $SDL_DIR (Win32)"
fi

# GyroLib's bundled-runtime packaging test (runtime_three_file_distribution) needs PowerShell 7. Without pwsh the build
# points GL_POWERSHELL at Windows PowerShell only to configure, and that one test is skipped (the rest run).
PWSH="$(command -v pwsh || true)"
SKIP_RE='^$'
if [ -z "$PWSH" ]; then PWSH="$(command -v powershell)"; SKIP_RE='^runtime_three_file_distribution$'; fi
fresh_build_dir "$W/gyrolib-build" "$SRC"
"$CMAKE" -S "$SRC" -B "$W/gyrolib-build" -A Win32 "-DGL_POWERSHELL=$(cygpath -m "$PWSH")" -DGL_SINGLE_DLL=ON -DGL_BUILD_SDL=ON -DGL_BUILD_PANEL=ON \
    -DGL_BUILD_OVERLAY=ON -DGL_USE_BUNDLED_SDL=OFF -DGL_BUILD_EXAMPLES=OFF \
    "-DSDL3_DIR=$(cygpath -m "$SDL_PREFIX/cmake")" "-DCMAKE_INSTALL_PREFIX=$(cygpath -m "$GYROLIB_SDK_X86")" >/dev/null
"$CMAKE" --build "$W/gyrolib-build" --config Release --parallel 6 2>&1 | grep -E " error |warning C" || true
[ "${SKIP_TESTS:-}" ] || ctest --test-dir "$W/gyrolib-build" -C Release --output-on-failure -E "$SKIP_RE"
"$CMAKE" --install "$W/gyrolib-build" --config Release >/dev/null
echo "GyroLib $GYROLIB_VERSION Win32 SDK: $GYROLIB_SDK_X86"
