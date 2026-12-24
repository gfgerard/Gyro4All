#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Fills third_party/ with what the build needs (git-ignored, never committed): MinHook, ImGui (backends of
# GyroLib's ImGui tag) and Vulkan-Headers, then the x64 and Win32 GyroLib SDKs, built from GyroLib's source at the commit
# pinned in tools/gyrolib-sdk.sh (tools/build-gyrolib-x64.sh, tools/build-gyrolib-x86.sh).
# Anything already there is kept. Used by the GitHub Actions workflows and on fresh clones.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "$ROOT/tools/gyrolib-sdk.sh"
TP="$ROOT/third_party"
mkdir -p "$TP"

clone() {  # url, tag, folder
    if [ -d "$TP/$3" ]; then echo "have $3"; return; fi
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$2" "$1" "$TP/$3"
    echo "cloned $3"
}
clone https://github.com/TsudaKageyu/minhook v1.3.4 minhook-1.3.4
clone https://github.com/ocornut/imgui v1.92.9b imgui-1.92.9b
clone https://github.com/KhronosGroup/Vulkan-Headers v1.4.309 Vulkan-Headers-1.4.309

bash "$ROOT/tools/build-gyrolib-x64.sh"
bash "$ROOT/tools/build-gyrolib-x86.sh"
