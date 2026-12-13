#!/bin/bash
# Device-side: run the Oct-30 pressgate probe (frame-mean based) for up to 60s.
set -u
HOST=/opt/goodixta/bin/ta_host.v174
TA=/opt/goodixta/ta/goodixfp.ta
LOG=/tmp/pg2.log

pkill -f "fp_enroll_client[.]py" 2>/dev/null
pkill -f "ta_host .*enroll" 2>/dev/null
systemctl stop goodix-fprintd 2>/dev/null
sleep 2
rm -rf /tmp/pg2; mkdir -p /tmp/pg2
: > "$LOG"

env GOODIXTA_QUIET=1 PG_MAXPRESS=1 PG_DUMP=/tmp/pg2 timeout 90 "$HOST" "$TA" pressgate 60 > "$LOG" 2>&1
rc=$?
echo "pressgate rc=$rc"
echo "--- mean trajectory (every 10th line) ---"
grep -aE 'mean=' "$LOG" | awk 'NR % 10 == 1' | tail -12
echo "--- press / result ---"
grep -aE 'PRESS|RELEASE|done:' "$LOG"
echo "--- saved frames ---"
ls -l /tmp/pg2/ 2>/dev/null | tail -5
for f in /tmp/pg2/*.raw; do [ -f "$f" ] && md5sum "$f"; done 2>/dev/null
echo "--- last lines ---"
tail -5 "$LOG"
