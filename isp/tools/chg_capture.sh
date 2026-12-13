#!/bin/bash
# chg_capture.sh -- log every charger / power-supply state change with sub-second
# timestamps, plus the kernel charger messages and UPower's view of the world.
# Used to pin down the "unplug -> hears the plugged-in sound" glitch on the K50.
#   usage: /tmp/chgcap.sh [seconds]   (default 1500)
#   output: /tmp/chgcap.log
DUR=${1:-1500}
L=/tmp/chgcap.log
: > "$L"
echo "CAPTURE START $(date -Is) (for ${DUR}s)" >>"$L"

( journalctl -k -f -o short-iso 2>&1 \
	| grep --line-buffered -E 'mt6375|tcpci|charger|bq28z610|usb0' \
	| sed 's/^/KLOG /' >>"$L" ) &
echo $! >/tmp/chgcap.klog.pid

( stdbuf -oL upower --monitor-detail 2>&1 | sed 's/^/UPWR /' >>"$L" ) &
echo $! >/tmp/chgcap.upwr.pid

prev=""
end=$((SECONDS + DUR))
while [ $SECONDS -lt $end ]; do
	ts=$(date +%H:%M:%S.%1N)
	ps_line=""
	for p in /sys/class/power_supply/*/; do
		n=$(basename "$p")
		on=$(cat "$p/online" 2>/dev/null)
		st=$(cat "$p/status" 2>/dev/null)
		[ -n "$on$st" ] && ps_line="$ps_line ${n}:on=${on:-?},st=${st:-?}"
	done
	if [ "$ps_line" != "$prev" ]; then
		echo "POLL $ts$ps_line" >>"$L"
		prev="$ps_line"
	fi
	sleep 0.25
done

kill "$(cat /tmp/chgcap.klog.pid 2>/dev/null)" 2>/dev/null
kill "$(cat /tmp/chgcap.upwr.pid 2>/dev/null)" 2>/dev/null
rm -f /tmp/chgcap.pid
echo "CAPTURE END $(date -Is)" >>"$L"
