#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Configures (if needed) and builds Gyro4All (winmm.dll) against the pinned GyroLib SDK.
# ARCH=x86: the 32-bit build (build/Gyro4All-x86), against the Win32 GyroLib SDK that tools/build-gyrolib-x86.sh builds
# (run first, once per GyroLib version). FC3_DIAG=1 with ARCH=x86: Far Cry 3's diagnostic build (src/engines/dunia/
# dunia_diag.hpp), in a folder of its own (build/Gyro4All-x86-fc3diag); never a release.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "$ROOT/tools/gyrolib-sdk.sh"
# CMake: $CMAKE if set, else the one on PATH, else the copy bundled with the latest Visual Studio (via vswhere).
if [ -z "${CMAKE:-}" ]; then
  if command -v cmake >/dev/null; then CMAKE=cmake
  else
    VSWHERE="$(cygpath -u "$(printenv 'ProgramFiles(x86)')")/Microsoft Visual Studio/Installer/vswhere.exe"
    VSDIR="$("$VSWHERE" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 \
             -property installationPath | tr -d '\r')"
    [ -n "$VSDIR" ] || { echo "no Visual Studio with the MSVC x64 tools found (or set CMAKE=<path to cmake>)"; exit 1; }
    CMAKE="$(cygpath -u "$VSDIR")/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
  fi
fi
SRC="$ROOT/src"
case "${ARCH:-x64}" in
  x64) B="$ROOT/build/Gyro4All"; PLATFORM=x64; PREFIX="$(cygpath -w "$GYROLIB_SDK")" ;;
  x86) B="$ROOT/build/Gyro4All-x86"; PLATFORM=Win32
       [ -f "$GYROLIB_SDK_X86/bin/gyrolib.dll" ] || { echo "no Win32 GyroLib SDK: run tools/build-gyrolib-x86.sh first"; exit 1; }
       PREFIX="$(cygpath -w "$GYROLIB_SDK_X86");$(cygpath -w "$GYROLIB_SDK_X86/third_party/SDL3")" ;;
  *) echo "ARCH=${ARCH}: x64 or x86"; exit 1 ;;
esac
DIAG=OFF
if [ "${ARCH:-x64}" = x86 ] && [ "${FC3_DIAG:-0}" = 1 ]; then B="$B-fc3diag"; DIAG=ON; fi
# A new GyroLib, or a cache configured from another source folder (an older layout, or a copied checkout): reconfigure.
if ! grep -q "$GYROLIB_NAME/" "$B/CMakeCache.txt" 2>/dev/null ||
   ! grep -qiF "CMAKE_HOME_DIRECTORY:INTERNAL=$(cygpath -m "$SRC")" "$B/CMakeCache.txt" 2>/dev/null; then rm -rf "$B"; fi
"$CMAKE" -S "$SRC" -B "$B" -A "$PLATFORM" "-DCMAKE_PREFIX_PATH=$PREFIX" "-DGYRO4ALL_FC3_DIAG=$DIAG" >/dev/null
"$CMAKE" --build "$B" --config Release 2>&1 | grep -E "error|warning C|-> " | sed -E 's/\[C:.*\]//'
