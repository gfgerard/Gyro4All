#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Builds the x64 GyroLib SDK from the pinned source (tools/gyrolib-sdk.sh), with the options of GyroLib's official SDK and
# the patched SDL3.dll that GyroLib keeps in its repository. Result: $GYROLIB_SDK (git-ignored).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "$ROOT/tools/gyrolib-sdk.sh"
CMAKE="${CMAKE:-cmake}"
B="$ROOT/build/gyrolib-x64"
# Built once per GyroLib commit (REBUILD=1 builds again).
if [ -f "$GYROLIB_SDK/bin/gyrolib.dll" ] && [ -z "${REBUILD:-}" ]; then echo "have $GYROLIB_NAME x64 SDK"; exit 0; fi

fetch_gyrolib_src
gyrolib_powershell
rm -rf "$B"
"$CMAKE" -S "$GYROLIB_SRC" -B "$B" -A x64 "-DGL_POWERSHELL=$(cygpath -m "$GL_PWSH")" -DGL_SINGLE_DLL=ON -DGL_BUILD_SDL=ON \
    -DGL_BUILD_PANEL=ON -DGL_BUILD_OVERLAY=ON -DGL_BUILD_EXAMPLES=OFF \
    "-DCMAKE_INSTALL_PREFIX=$(cygpath -m "$GYROLIB_SDK")" >/dev/null
"$CMAKE" --build "$B" --config Release --parallel 6 >/dev/null
[ "${SKIP_TESTS:-}" ] || ctest --test-dir "$B" -C Release --output-on-failure -E "$GL_SKIP_TESTS"
"$CMAKE" --install "$B" --config Release >/dev/null
echo "$GYROLIB_NAME x64 SDK: $GYROLIB_SDK"
