#!/bin/sh
# Run the presswatch subcommand on the device, detached, then show its lines.
# usage: ssh root@dev 'bash -s' v165 30 air /tmp/pw_air 15 < tools/run_presswatch.sh
#   $1 version  $2 seconds  $3 label  $4 dump dir (empty = no dumps)  $5 initial wait
V=${1:-v165}
SECS=${2:-30}
LABEL=${3:-na}
DUMP=${4:-}
WAIT=${5:-15}
B=/opt/goodixta/bin
TA=/opt/goodixta/ta/goodixfp.ta
LOG=/tmp/pw_$V.log

if [ ! -x "$B/ta_host.$V" ]; then
	echo "missing binary $B/ta_host.$V"
	exit 1
fi
if pgrep -f "ta_host\.$V" >/dev/null 2>&1; then
	echo "already running: ta_host.$V"
	exit 1
fi

: > "$LOG"
cd "$B" || exit 1
if [ -n "$DUMP" ]; then
	mkdir -p "$DUMP"
	env GOODIXTA_QUIET=1 PW_PERIOD_MS=${PW_PERIOD_MS:-100} PW_LABEL="$LABEL" \
		PW_DUMP_DIR="$DUMP" setsid nohup "./ta_host.$V" "$TA" presswatch "$SECS" \
		>> "$LOG" 2>&1 < /dev/null &
else
	env GOODIXTA_QUIET=1 PW_PERIOD_MS=${PW_PERIOD_MS:-100} PW_LABEL="$LABEL" \
		setsid nohup "./ta_host.$V" "$TA" presswatch "$SECS" \
		>> "$LOG" 2>&1 < /dev/null &
fi
sleep "$WAIT"
echo "== pid =="
pgrep -f "ta_host\.$V" | head -3
echo "== lines =="
grep -aE '\[pw\]' "$LOG" | tail -25
