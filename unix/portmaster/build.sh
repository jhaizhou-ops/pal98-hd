#!/bin/sh
# Run from any directory. The caller supplies a native or cross pkg-config setup.
set -eu
src=$(cd "$(dirname "$0")" && pwd)
runtime=${1:?Usage: build.sh RUNTIME}
make -C "$src/.." -j"${JOBS:-4}" HOST="${CROSS_COMPILE:-}" GLES=1 DIRECT_PAK=1 USE_ALSA=0 all
bash "$src/test_launcher.sh"
"$src/package.sh" "$runtime"
