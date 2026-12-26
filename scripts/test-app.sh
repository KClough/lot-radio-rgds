#!/bin/bash
# Runs the built app through its tests, without a screen or a network: scripts/test-app.sh. Needs scripts/build.sh aarch64 first.
set -euo pipefail
cd "$(dirname "$0")/.."
A=${LOT_RADIO_BUILD:-/tmp/lot-radio-build/aarch64/app}
export LD_LIBRARY_PATH=$PWD/.deps/aarch64/lib
python3 tests/visualizer_test.py "$A/bin/lot-radio" "$A/share"
python3 tests/bluetooth_test.py "$A/bin/lot-radio"
