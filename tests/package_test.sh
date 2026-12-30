#!/bin/bash
# Unpacks the ZIP and runs the program in it, with its own libraries and no screen: tests/package_test.sh. Needs no network.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
python3 -m zipfile -e "$ROOT/dist/Lot-Radio-v$(cat "$ROOT/VERSION")-rgds.zip" "$T"
A=$T/store/apps/lotradio
for f in "$T/store/tiles/The Lot Radio.sh" "$T/store/tiles/media/box/The Lot Radio.png" $A/{run.sh,VERSION,README.md,bin/cliairplay,share/fonts,share/visuals/visuals.pack,share/index.json,licenses/NOTICE.txt,licenses/cliairplay-build.sh}; do
	[ -s "$f" ] || { echo "missing: ${f#"$T/"}"; exit 1; }
done
chmod +x $A/bin/*
mkdir "$T/home" "$T/sdl"; ln -s "$ROOT/.deps/aarch64/lib/libSDL2-2.0.so.0" "$T/sdl/"		# the handheld has its own SDL2
export LD_LIBRARY_PATH=$A/lib:$T/sdl SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy LOT_RADIO_ASSETS=$A/share LOT_RADIO_SENDER=$A/bin/cliairplay
timeout 60 $A/bin/lot-radio --dir "$T/home" --size 1024x768 --shots "$T/home" --script 'wait:800,state,R,R,R,R,R,wait:300,tap:67:292,state,shot:search,home,state,home,X,wait:200,state' | tee "$T/log"
grep -q 'tab=1 ask=0' "$T/log"; grep -q 'tab=6 .*query="a"' "$T/log"; grep -q 'tab=6 ask=1' "$T/log"
[ -s "$T/home/search-bottom.bmp" ]
# It starts at all, so nothing it needs is missing
S=0; timeout 10 $A/bin/cliairplay --help > "$T/sender" 2>&1 || S=$?
[ $S -lt 124 ] && ! grep -q 'error while loading' "$T/sender" || { cat "$T/sender"; exit 1; }
echo "package-test ok"
