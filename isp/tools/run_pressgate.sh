#!/bin/sh
# Run the pressgate subcommand on the device, detached, then show its lines.
# usage: ssh root@dev 'PG_DUMP=/tmp/pg bash -s' v166 30 /tmp/pg 8 < tools/run_pressgate.sh
#   $1 version  $2 seconds  $3 dump dir (empty = no dumps)  $4 initial wait
V=${1:-v166}
SECS=${2:-30}
DUMP=${3:-/tmp/pg}
WAIT=${4:-8}
B=/opt/goodixta/bin
TA=/opt/goodixta/ta/goodixfp.ta
LOG=/tmp/pg_$V.log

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
	env GOODIXTA_QUIET=1 PG_PERIOD_MS=${PG_PERIOD_MS:-50} PG_MAXPRESS=${PG_MAXPRESS:-3} \
		PG_ENTER=${PG_ENTER:-136.0} PG_EXIT=${PG_EXIT:-138.5} PG_DUMP="$DUMP" \
		setsid nohup "./ta_host.$V" "$TA" pressgate "$SECS" \
		>> "$LOG" 2>&1 < /dev/null &
else
	env GOODIXTA_QUIET=1 PG_PERIOD_MS=${PG_PERIOD_MS:-50} PG_MAXPRESS=${PG_MAXPRESS:-3} \
		PG_ENTER=${PG_ENTER:-136.0} PG_EXIT=${PG_EXIT:-138.5} \
		setsid nohup "./ta_host.$V" "$TA" pressgate "$SECS" \
		>> "$LOG" 2>&1 < /dev/null &
fi
sleep "$WAIT"
echo "== pid =="
pgrep -f "ta_host\.$V" | head -3
echo "== lines =="
grep -aE '\[pg\]' "$LOG" | tail -25
