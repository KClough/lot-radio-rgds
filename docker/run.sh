#!/bin/bash
# Runs a command in the build container (arm64). Without one: builds the app and runs its tests. DOCKER_ARGS: more options for docker run
set -e
cd "$(dirname "$0")/.."
docker build -q -t lot-radio-build docker > /dev/null
docker run --rm $DOCKER_ARGS -v "$PWD:/w" -v "${LOT_RADIO_VOLUME:-lot-radio-build-cache}:/tmp" -w /w lot-radio-build bash -c "${*:-scripts/build.sh aarch64 && /tmp/lot-radio-build/aarch64/app/core-test && /tmp/lot-radio-build/aarch64/app/sound-test}"
