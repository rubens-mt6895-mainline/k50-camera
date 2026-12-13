#!/bin/sh
# Run the FDT press probe on the device, detached, and show its opening lines.
# usage: ssh root@dev 'bash -s' v158 120 < tools/run_fdtprobe.sh
V=${1:-v158}
SECS=${2:-120}
ENVS=${3:-}
B=/opt/goodixta/bin
TA=/opt/goodixta/ta/goodixfp.ta
LOG=/tmp/fp3.log

if pgrep -f "ta_host\.$V" >/dev/null 2>&1; then
	echo "already running: ta_host.$V"
	exit 1
fi
if [ ! -x "$B/ta_host.$V" ]; then
	echo "missing binary $B/ta_host.$V"
	exit 1
fi

: > "$LOG"
cd "$B" || exit 1
env GOODIXTA_QUIET=1 FDT_POLL_MS=50 $ENVS setsid nohup "./ta_host.$V" "$TA" fdtprobe "$SECS" >> "$LOG" 2>&1 < /dev/null &
sleep 12
echo "== pid =="
pgrep -f "ta_host\.$V" | head -3
echo "== probe lines =="
grep -aE 'fdtbase|fdtprobe|EVENT' "$LOG" | head -40
