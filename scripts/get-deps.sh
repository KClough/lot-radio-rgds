#!/bin/bash
# Downloads the sources that build-deps.sh needs into .deps/dl, and checks them against deps.sha256.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$ROOT/.deps/dl"; cd "$ROOT/.deps/dl"
get() { [ -f "${1##*/}" ] || { echo "downloading ${1##*/}"; curl -fsSL --retry 5 --retry-all-errors -o "${1##*/}.part" "$1"; mv "${1##*/}.part" "${1##*/}"; }; }
get https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz
get https://ffmpeg.org/releases/ffmpeg-7.1.3.tar.xz
get https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2
get https://github.com/projectM-visualizer/projectm/releases/download/v4.1.8/libprojectM-4.1.8.tar.gz
for f in SDL2-2.32.10.tar.gz ffmpeg-7.1.3.tar.xz mbedtls-3.6.8.tar.bz2 libprojectM-4.1.8.tar.gz; do grep "  $f\$" "$ROOT/scripts/deps.sha256" | sha256sum -c -; done
