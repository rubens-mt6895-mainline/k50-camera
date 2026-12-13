#!/bin/bash
set -u
pkill -f 'ta_host.v18[0-9]' 2>/dev/null
sleep 1
cd /opt/goodixta
LOG=/root/v189_auth2.log
: > "$LOG"
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_MIN_TPL=8 FP_VERIFY_SECS=240 TA_POLL_MS=700 \
  timeout 260 ./bin/ta_host.v189 ./ta/goodixfp.ta auth 500 >>"$LOG" 2>&1
echo done >>"$LOG"
