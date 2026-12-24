#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Runs Gyro4All Manager's unit tests (tests/manager) and builds it (src/manager) as one self-contained exe:
# build/manager/publish/Gyro4AllManager.exe. Needs the .NET SDK 10 or later; NuGet fetches Avalonia.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
command -v dotnet >/dev/null || { echo "no .NET SDK found: install .NET SDK 10 or later"; exit 1; }
export DOTNET_CLI_UI_LANGUAGE=en DOTNET_NOLOGO=1
dotnet test "$(cygpath -w "$ROOT/tests/manager/ManagerTests.csproj")" --nologo -v quiet
rm -rf "$ROOT/build/manager/publish"
dotnet publish "$(cygpath -w "$ROOT/src/manager/Gyro4AllManager.csproj")" -c Release -o "$(cygpath -w "$ROOT/build/manager/publish")" --nologo -v quiet
