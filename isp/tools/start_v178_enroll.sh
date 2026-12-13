#!/bin/bash
# Device-side launcher: start a 12-round enrollment with the image press gate.
# Uses whichever binary is passed as $1 (default ta_host.v178).
set -u
BIN=${1:-./bin/ta_host.v178}
ROUNDS=${2:-12}
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
pkill -f 'ta_host.v17[0-9] .*enroll' 2>/dev/null
sleep 1
cd /opt/goodixta || exit 1
: > /tmp/auto_enroll.log
setsid nohup env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip \
  TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=600 TA_MIN_TPL=10 \
  "$BIN" ./ta/goodixfp.ta enroll "$ROUNDS" > /tmp/auto_enroll.log 2>&1 &
sleep 3
pgrep -f "$(basename "$BIN") .*enroll" >/dev/null && echo STARTED || { echo FAILED; tail -20 /tmp/auto_enroll.log; }
