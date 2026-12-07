# Sourced by build/deploy scripts: the GyroLib SDK this project builds and ships with.
GYROLIB_VERSION=1.4.1
# SHA256 of GyroLib-$GYROLIB_VERSION-sdk-windows-x64.zip (the release's SHA256SUMS.txt), checked by tools/fetch-deps.sh.
GYROLIB_SDK_SHA256=96da6ac6dced419f372600f7dc4ad81e87e4bcac2389bf63fc4c3bc9af5a3e0c
GYROLIB_SDK="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/third_party/GyroLib-$GYROLIB_VERSION/sdk/GyroLib-$GYROLIB_VERSION-sdk-windows-x64"
# GyroLib's source at the same tag and the Win32 SDK built from it by tools/build-gyrolib-x86.sh (no official x86 SDK).
GYROLIB_SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/third_party/GyroLib-$GYROLIB_VERSION/src"
GYROLIB_SDK_X86="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/third_party/GyroLib-$GYROLIB_VERSION/sdk/GyroLib-$GYROLIB_VERSION-sdk-windows-x86"
# The patched x64 SDL3.dll for GyroLib's sensor worker (tools/build-sdl-worker.sh), shipped as Gyro4All/sensor_worker/.
SDL_WORKER_DLL="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/third_party/GyroLib-$GYROLIB_VERSION/sdl-worker-x64/SDL3.dll"
