#!/bin/bash
# Device-side launcher: v183, stock 26-template minimum, slot seeding active.
# $1 = binary (default ./bin/ta_host.v183), $2 = max rounds (default 36).
set -u
BIN=${1:-./bin/ta_host.v183}
ROUNDS=${2:-36}
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
pkill -f 'ta_host.v18[0-9] .*enroll' 2>/dev/null
sleep 1
cd /opt/goodixta || exit 1
: > /tmp/auto_enroll.log
setsid nohup env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip \
  TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=600 TA_MIN_TPL=26 \
  "$BIN" ./ta/goodixfp.ta enroll "$ROUNDS" > /tmp/auto_enroll.log 2>&1 &
sleep 4
pgrep -f "$(basename "$BIN") .*enroll" >/dev/null && echo STARTED || { echo FAILED; tail -20 /tmp/auto_enroll.log; }
grep -aE 'seed:|\[slots\]|INIT_FINISHED' /tmp/auto_enroll.log | head -5
