#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Packs the installable release zip from the current build (tools/package-gyro4all.sh builds first):
# build/release/Gyro4All-v<version>.zip (version from project() in src/CMakeLists.txt), and build/release/SHA256SUMS.txt
# with its SHA256 (sha256sum format), published beside it. Extract the zip into the game's <Project>/Binaries/Win64 folder:
# it holds winmm.dll and the Gyro4All folder, the same files tools/deploy-gyro4all.sh installs, plus every profile and the
# user docs (README, TROUBLESHOOTING, ADVANCED, CREDITS, GAMES, in Gyro4All/readme). No gyrolib.ini: users keep theirs.
# RELEASE_NAME=<name> overrides the zip name (nightly builds: Gyro4All-nightly-<date>-<commit>).
# ARCH=x86: the 32-bit build's zip, <name>-x86.zip (build/Gyro4All-x86 and the Win32 GyroLib SDK), for 32-bit games.
# SHA256SUMS.txt lists every zip packed for this name (x64 and x86), one line each.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "$ROOT/tools/gyrolib-sdk.sh"
case "${ARCH:-x64}" in
  x64) SDK="$GYROLIB_SDK"; BUILD="$ROOT/build/Gyro4All"; SUFFIX="" ;;
  x86) SDK="$GYROLIB_SDK_X86"; BUILD="$ROOT/build/Gyro4All-x86"; SUFFIX="-x86" ;;
  *) echo "ARCH=${ARCH}: x64 or x86"; exit 1 ;;
esac
# Far Cry 3's diagnostic build (tools/build-gyro4all.sh): its own zip name, SHA256SUMS.txt left to the releases.
if [ "${FC3_DIAG:-0}" = 1 ]; then BUILD="$BUILD-fc3diag"; RELEASE_NAME="${RELEASE_NAME:-Gyro4All-FC3-diagnostic}"; fi
VERSION="$(sed -nE 's/^project\(Gyro4All VERSION ([0-9.]+).*/\1/p' "$ROOT/src/CMakeLists.txt")"
[ -n "$VERSION" ] || { echo "no version in project() of src/CMakeLists.txt"; exit 1; }

DLL="$BUILD/Release/winmm.dll"
# The DLL must carry this exact version (its log line), so a stale build can't be shipped under a new name.
grep -aq "Gyro4All $VERSION in " "$DLL" || { echo "$DLL is not version $VERSION (build failed?)"; exit 1; }

BASE="${RELEASE_NAME:-Gyro4All-v$VERSION}"
NAME="$BASE$SUFFIX"
OUT="$ROOT/build/release"
STAGE="$OUT/$NAME"
rm -rf "$STAGE" "$OUT/$NAME.zip"
mkdir -p "$STAGE/Gyro4All/profiles" "$STAGE/Gyro4All/licenses" "$STAGE/Gyro4All/readme"
cp "$DLL" "$STAGE/winmm.dll"
cp "$SDK/bin/gyrolib.dll" "$STAGE/Gyro4All/gyrolib.dll"
# The settings panel of D3D11/D3D10/D3D9 games (loaded by winmm.dll only there). Its ImGui is under GyroLib's ImGui.txt.
cp "$BUILD/panel/Release/gyro4all.dll" "$STAGE/Gyro4All/gyro4all.dll"
# Empty profiles are left out: they set nothing.
for f in "$ROOT/profiles/"*.ini; do
    if [ -s "$f" ]; then cp "$f" "$STAGE/Gyro4All/profiles/"; else echo "skipped empty profile: $(basename "$f")"; fi
done
# License notices that must ship with gyrolib.dll (GyroLib THIRD_PARTY.md), plus Gyro4All's own license.
cp "$SDK/share/doc/GyroLib/licenses/"* "$STAGE/Gyro4All/licenses/"
cp "$SDK/share/doc/GyroLib/sdl-changes/README-GyroLib.md" "$STAGE/Gyro4All/licenses/SDL-CHANGES.md"
cp "$ROOT/LICENSE.txt" "$STAGE/Gyro4All/licenses/Gyro4All-LICENSE.txt"
cp "$ROOT/COPYING.md" "$STAGE/Gyro4All/licenses/Gyro4All-COPYING.md"
cp "$ROOT/licenses/Gyro4All-MIT.txt" "$STAGE/Gyro4All/licenses/Gyro4All-MIT.txt"
cp "$ROOT/third_party/minhook-1.3.4/LICENSE.txt" "$STAGE/Gyro4All/licenses/MinHook-LICENSE.txt"  # linked into winmm.dll
# Same layout as the repository (README.md beside docs/), so the links between them keep working.
mkdir -p "$STAGE/Gyro4All/readme/docs"
cp "$ROOT/README.md" "$STAGE/Gyro4All/readme/README.md"
for doc in TROUBLESHOOTING ADVANCED CREDITS GAMES; do cp "$ROOT/docs/$doc.md" "$STAGE/Gyro4All/readme/docs/$doc.md"; done

# Python's zipfile writes forward-slash paths (PowerShell 5.1's Compress-Archive writes backslashes).
python -I - "$(cygpath -w "$STAGE")" "$(cygpath -w "$OUT/$NAME.zip")" <<'EOF'
import os, sys, zipfile
src, dst = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for d, _, files in sorted(os.walk(src)):
        for f in sorted(files):
            p = os.path.join(d, f)
            z.write(p, os.path.relpath(p, src).replace(os.sep, "/"))
EOF
rm -rf "$STAGE"
if [ "${FC3_DIAG:-0}" = 1 ]; then
    echo "diagnostic: build/release/$NAME.zip"
    sha256sum "$OUT/$NAME.zip" | cut -d' ' -f1
    exit 0
fi
# The checksum users compare with Get-FileHash or sha256sum -c (sha256sum's format: hash, two spaces, file name).
# One line per zip of this name (x64 and x86): this zip's line replaces its old one, other names' lines are dropped.
python -I - "$(cygpath -w "$OUT/$NAME.zip")" "$(cygpath -w "$OUT/SHA256SUMS.txt")" "$BASE" <<'EOF'
import hashlib, os, sys
zip_path, sums, base = sys.argv[1], sys.argv[2], sys.argv[3]
name = os.path.basename(zip_path)
lines = {}
if os.path.exists(sums):
    for line in open(sums, encoding="utf-8").read().splitlines():
        other = line.partition("  ")[2]
        if other in (base + ".zip", base + "-x86.zip") and other != name and os.path.exists(os.path.join(os.path.dirname(sums), other)):
            lines[other] = line
lines[name] = f"{hashlib.sha256(open(zip_path, 'rb').read()).hexdigest()}  {name}"
open(sums, "w", newline="\n").write("".join(lines[k] + "\n" for k in sorted(lines)))
EOF
echo "release: build/release/$NAME.zip"
echo "checksum: build/release/SHA256SUMS.txt"
python -I -c "import sys, zipfile; [print(f'  {i.file_size:>9}  {i.filename}') for i in zipfile.ZipFile(sys.argv[1]).infolist()]" "$(cygpath -w "$OUT/$NAME.zip")"
cat "$OUT/SHA256SUMS.txt"
