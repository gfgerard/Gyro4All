#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

# Packs Gyro4All Manager from the current build and the release zips already packed (tools/package-only-gyro4all.sh,
# x64 and, when there, x86): build/release/Gyro4All-v<version>-manager.zip, with its line in SHA256SUMS.txt. The zip
# holds Gyro4AllManager.exe and payload/x64, payload/x86: the release zips' own files, which the manager copies into
# the games, and payload/files.txt, their list: the manager checks it at start. Extract it anywhere but a game's folder. RELEASE_NAME=<name> as in package-only-gyro4all.sh.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VERSION="$(sed -nE 's/^project\(Gyro4All VERSION ([0-9.]+).*/\1/p' "$ROOT/src/CMakeLists.txt")"
BASE="${RELEASE_NAME:-Gyro4All-v$VERSION}"
OUT="$ROOT/build/release"
EXE="$ROOT/build/manager/publish/Gyro4AllManager.exe"
[ -f "$EXE" ] || { echo "no Gyro4AllManager.exe: run tools/build-manager.sh first"; exit 1; }
EXE_VERSION="$(EXE="$(cygpath -w "$EXE")" powershell.exe -NoProfile -Command '(Get-Item -LiteralPath $env:EXE).VersionInfo.ProductVersion' | tr -d '\r')"
[ "$EXE_VERSION" = "$VERSION" ] || { echo "Gyro4AllManager.exe is $EXE_VERSION, not $VERSION: run tools/build-manager.sh again"; exit 1; }
[ -f "$OUT/$BASE.zip" ] || { echo "no $BASE.zip: run tools/package-only-gyro4all.sh first"; exit 1; }
[ -f "$OUT/$BASE-x86.zip" ] || echo "no $BASE-x86.zip: this manager will not install into 32-bit games"

python -I - "$(cygpath -w "$EXE")" "$(cygpath -w "$OUT")" "$BASE" "$(cygpath -w "$ROOT")" <<'EOF'
import hashlib, os, sys, zipfile
exe, out, base, root = sys.argv[1:5]
name = base + "-manager.zip"
with zipfile.ZipFile(os.path.join(out, name), "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    z.write(exe, "Gyro4AllManager.exe")
    for name_in_repo in ("LICENSE.txt", "COPYING.md"):
        z.write(os.path.join(root, name_in_repo), name_in_repo)
    files = []
    for arch, suffix in (("x64", ""), ("x86", "-x86")):
        source = os.path.join(out, base + suffix + ".zip")
        if os.path.exists(source):
            with zipfile.ZipFile(source) as release:
                for item in release.infolist():
                    z.writestr(f"payload/{arch}/{item.filename}", release.read(item))
                    if not item.is_dir():
                        files.append(f"{arch}/{item.filename}")
    z.writestr("payload/files.txt", "".join(f + "\n" for f in files))
sums = os.path.join(out, "SHA256SUMS.txt")
lines = [l for l in (open(sums, encoding="utf-8").read().splitlines() if os.path.exists(sums) else []) if not l.endswith("  " + name)]
lines.append(f"{hashlib.sha256(open(os.path.join(out, name), 'rb').read()).hexdigest()}  {name}")
open(sums, "w", newline="\n").write("".join(l + "\n" for l in sorted(lines, key=lambda l: l.partition("  ")[2])))
EOF
echo "manager: build/release/$BASE-manager.zip"
cat "$OUT/SHA256SUMS.txt"
