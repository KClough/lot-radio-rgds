#!/bin/bash
# Starts The Lot Radio. run-store-app has set HOME, SDL_KMSDRM_FIRST and so on, and turned both panels on.
D=$(cd "$(dirname "$0")" && pwd)
DATA=/data/banana
[ -d "$DATA" ] || DATA=$HOME/banana
export LOT_RADIO_HOME=${LOT_RADIO_HOME:-$DATA/lotradio} LOT_RADIO_ASSETS=$D/share
mkdir -p "$LOT_RADIO_HOME"
LOG=$LOT_RADIO_HOME/log.txt
[ -f "$LOG" ] && mv -f "$LOG" "$LOT_RADIO_HOME/log-old.txt"
exec > "$LOG" 2>&1
echo "The Lot Radio $(cat "$D/VERSION") / $(sed -n 's/^PRETTY_NAME=//p' /etc/os-release 2>/dev/null) / $(tr -d '\0' < /proc/device-tree/model 2>/dev/null)"

# If the card's file system does not keep the executable bit, run a copy from memory
BIN=$D/bin/lot-radio
RUN=
if ! chmod +x "$BIN" 2>/dev/null || [ ! -x "$BIN" ]; then
	RUN=$(mktemp -d /tmp/lot-radio-XXXXXX) && cp "$BIN" "$RUN/lot-radio" && chmod +x "$RUN/lot-radio" && BIN=$RUN/lot-radio
fi
# The AirPlay sender, copied to memory in the same way when the card can't mark it as a program
SENDER=$D/bin/cliairplay
if [ -f "$SENDER" ] && { ! chmod +x "$SENDER" 2>/dev/null || [ ! -x "$SENDER" ]; }; then
	[ -n "$RUN" ] || RUN=$(mktemp -d /tmp/lot-radio-XXXXXX)
	cp "$SENDER" "$RUN/cliairplay" && chmod +x "$RUN/cliairplay" && SENDER=$RUN/cliairplay
fi
export LOT_RADIO_SENDER=$SENDER
export LD_LIBRARY_PATH=$D/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
# For tests: steps left in this file are played once (see src/main.cpp)
STEPS=$(cat "$LOT_RADIO_HOME/test-steps" 2>/dev/null) && rm -f "$LOT_RADIO_HOME/test-steps"
if [ -n "$STEPS" ]; then
	# A test makes no sound and leaves the user's own picks, place and settings alone
	export LOT_RADIO_HOME=${LOT_RADIO_TEST_HOME:-/tmp/lotradio-test} SDL_AUDIODRIVER=dummy
	mkdir -p "$LOT_RADIO_HOME"
	"$BIN" --script "$STEPS" --shots "$LOT_RADIO_HOME" &
else "$BIN" & fi
APP=$!
trap 'kill -TERM $APP 2>/dev/null' TERM INT HUP
wait $APP; S=$?
while kill -0 $APP 2>/dev/null; do wait $APP; S=$?; done
[ -n "$RUN" ] && rm -rf "$RUN"
echo "exit: $S"
exit $S
