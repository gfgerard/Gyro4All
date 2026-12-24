# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Sourced by the dependency, build and deploy scripts: the GyroLib this project builds and ships with. Its source at a
# pinned commit, built by tools/build-gyrolib-x64.sh and tools/build-gyrolib-x86.sh.
GYROLIB_VERSION=1.5.0
GYROLIB_REPO=https://github.com/gfgerard/GyroLib
GYROLIB_COMMIT=4ab558723b359bc5b3e1a2cdae1a44c5b811d7b5
GYROLIB_NAME="GyroLib-$GYROLIB_VERSION-${GYROLIB_COMMIT:0:7}"
GYROLIB_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/third_party/$GYROLIB_NAME"
GYROLIB_SRC="$GYROLIB_DIR/src"
GYROLIB_SDK="$GYROLIB_DIR/sdk-x64"
GYROLIB_SDK_X86="$GYROLIB_DIR/sdk-x86"

# GyroLib's source at that commit, kept when it is already there.
fetch_gyrolib_src() {
    if [ ! -f "$GYROLIB_SRC/CMakeLists.txt" ]; then
        rm -rf "$GYROLIB_SRC"
        git init -q "$GYROLIB_SRC"
        git -C "$GYROLIB_SRC" fetch -q --depth 1 "$GYROLIB_REPO" "$GYROLIB_COMMIT"
        git -C "$GYROLIB_SRC" -c advice.detachedHead=false checkout -q FETCH_HEAD
    fi
    local got
    got="$(git -C "$GYROLIB_SRC" rev-parse HEAD)"
    [ "$got" = "$GYROLIB_COMMIT" ] || { echo "GyroLib source at $got, expected $GYROLIB_COMMIT (tools/gyrolib-sdk.sh)"; return 1; }
}

# GyroLib's build and its bundled-runtime packaging test (runtime_three_file_distribution) want PowerShell 7. Without pwsh
# Windows PowerShell configures the build and that one test is skipped (the rest run).
gyrolib_powershell() {
    GL_PWSH="$(command -v pwsh || true)"
    GL_SKIP_TESTS='^$'
    if [ -z "$GL_PWSH" ]; then GL_PWSH="$(command -v powershell)"; GL_SKIP_TESTS='^runtime_three_file_distribution$'; fi
}
