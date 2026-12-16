#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Builds the Win32 (x86) GyroLib SDK that 32-bit games need: GyroLib ships its SDK for Windows x64 only.
# Same GyroLib commit as the x64 SDK (tools/gyrolib-sdk.sh) and the same SDL3 it bundles, built the way GyroLib's own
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
# Built once per GyroLib commit (REBUILD=1 builds again, e.g. after changing tools/gyrolib-x86/*.patch).
if [ -f "$GYROLIB_SDK_X86/bin/gyrolib.dll" ] && [ -z "${REBUILD:-}" ]; then
    echo "have $GYROLIB_NAME Win32 SDK"; exit 0
fi

# A build folder is reused across GyroLib and SDL versions: drop it when its CMake cache belongs to another source, or
# to a compiler that is gone (a Visual Studio update replaces the MSVC folder the cache names).
fresh_build_dir() {  # build dir, source dir
    grep -qxF "CMAKE_HOME_DIRECTORY:INTERNAL=$(cygpath -m "$2")" "$1/CMakeCache.txt" 2>/dev/null || { rm -rf "$1"; return; }
    # The Visual Studio generator keeps the compiler's path in CMakeFiles/<cmake version>/CMakeCCompiler.cmake.
    local cc
    cc="$(sed -n 's/^set(CMAKE_C_COMPILER "\(.*\)")$/\1/p' "$1"/CMakeFiles/*/CMakeCCompiler.cmake 2>/dev/null | head -1)"
    [ -z "$cc" ] || [ -f "$cc" ] || rm -rf "$1"
}

fetch_gyrolib_src
# Our fixes for GyroLib's untested Win32 build (tools/gyrolib-x86/*.patch), applied once to the clone: the x86 name of
# the SDL loader's /INCLUDE symbol, and the Steam Input bridge for x86 games (steam_api.dll; x64-only upstream).
for p in "$ROOT"/tools/gyrolib-x86/*.patch; do
    git -C "$SRC" apply --reverse --check "$p" 2>/dev/null || git -C "$SRC" apply "$p"
done

# SDL: version and SHA256 read from GyroLib's build_sdl.ps1, so a GyroLib update brings its own SDL pin.
PS1="$SRC/tools/build_sdl.ps1"
SDL_VERSION="$(grep -oE "gyroVersion='[0-9.]+'" "$PS1" | cut -d"'" -f2)"
SDL_SHA="$(grep -oE "gyroExpected='[0-9A-Fa-f]{64}'" "$PS1" | cut -d"'" -f2 | tr 'A-F' 'a-f')"
PATCHES="$(grep -oE "gyroPatches=@\([^)]*\)" "$PS1" | grep -oE "'[^']+'" | tr -d "'")"
SDL_DIR="SDL3-$SDL_VERSION"
SDL_TAR="$SDL_DIR.tar.gz"
SDL_URL="https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/$SDL_TAR"
[ -n "$SDL_VERSION" ] && [ -n "$SDL_SHA" ] && [ -n "$PATCHES" ] || { echo "could not read the SDL pin from $PS1"; exit 1; }

if [ ! -f "$SDL_PREFIX/cmake/SDL3Config.cmake" ]; then
    mkdir -p "$W/downloads" "$W/sdl-source"
    [ -f "$W/downloads/$SDL_TAR" ] || curl -fsSL -o "$W/downloads/$SDL_TAR" "$SDL_URL"
    GOT_SHA="$(sha256sum "$W/downloads/$SDL_TAR" | cut -d' ' -f1)"
    [ "$GOT_SHA" = "$SDL_SHA" ] || { echo "$SDL_TAR: SHA256 $GOT_SHA, expected $SDL_SHA"; exit 1; }
    rm -rf "$W/sdl-source/$SDL_DIR"
    tar -xzf "$W/downloads/$SDL_TAR" -C "$W/sdl-source"
    # This tree is inside our own work tree, where git apply silently skips git-format patches and still succeeds: the
    # ceiling keeps git from finding that repository.
    for p in $PATCHES; do
        GIT_CEILING_DIRECTORIES="$W/sdl-source" git -C "$W/sdl-source/$SDL_DIR" apply "$SRC/third_party/patches/$p"
    done
    cp "$SRC/third_party/SDL/gyrolib_controls.h" "$W/sdl-source/$SDL_DIR/src/joystick/hidapi/"
    cp "$SRC/third_party/SDL/gyrolib_mouse.h" "$W/sdl-source/$SDL_DIR/src/video/windows/"
    fresh_build_dir "$W/sdl-build" "$W/sdl-source/$SDL_DIR"
    "$CMAKE" -S "$W/sdl-source/$SDL_DIR" -B "$W/sdl-build" -A Win32 -DSDL_SHARED=ON -DSDL_STATIC=OFF \
        -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF "-DCMAKE_INSTALL_PREFIX=$(cygpath -m "$SDL_PREFIX")" >/dev/null
    "$CMAKE" --build "$W/sdl-build" --config Release --parallel 6 >/dev/null
    "$CMAKE" "-DSDL_LIBRARY=$(cygpath -m "$W/sdl-build/Release/SDL3.dll")" -P "$SRC/tests/bundled_sdl_patches.cmake"  # the patches are in
    "$CMAKE" --install "$W/sdl-build" --config Release >/dev/null
    echo "built patched $SDL_DIR (Win32)"
fi

gyrolib_powershell
fresh_build_dir "$W/gyrolib-build" "$SRC"
"$CMAKE" -S "$SRC" -B "$W/gyrolib-build" -A Win32 "-DGL_POWERSHELL=$(cygpath -m "$GL_PWSH")" -DGL_SINGLE_DLL=ON -DGL_BUILD_SDL=ON -DGL_BUILD_PANEL=ON \
    -DGL_BUILD_OVERLAY=ON -DGL_USE_BUNDLED_SDL=OFF -DGL_BUILD_EXAMPLES=OFF \
    "-DSDL3_DIR=$(cygpath -m "$SDL_PREFIX/cmake")" "-DCMAKE_INSTALL_PREFIX=$(cygpath -m "$GYROLIB_SDK_X86")" >/dev/null
"$CMAKE" --build "$W/gyrolib-build" --config Release --parallel 6 2>&1 | grep -E " error |warning C" || true
[ "${SKIP_TESTS:-}" ] || ctest --test-dir "$W/gyrolib-build" -C Release --output-on-failure -E "$GL_SKIP_TESTS"
"$CMAKE" --install "$W/gyrolib-build" --config Release >/dev/null
echo "$GYROLIB_NAME Win32 SDK: $GYROLIB_SDK_X86"
