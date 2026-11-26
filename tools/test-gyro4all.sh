#!/usr/bin/env bash
# Builds Gyro4All and its unit tests, then runs the tests (tests/profile_tests.cpp: the Unreal profile's views, the
# Match=Camera choice; tests/proxy_tests.cpp: the system-DLL forwarding). ARCH=x86: the 32-bit build's.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
bash "$ROOT/tools/build-gyro4all.sh"
B="$ROOT/build/Gyro4All"
if [ "${ARCH:-x64}" = x86 ]; then B="$ROOT/build/Gyro4All-x86"; fi
"$B/Release/gyro4all_tests.exe" | tail -1
"$B/Release/gyro4all_proxy_tests.exe"
