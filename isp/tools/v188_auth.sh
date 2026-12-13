#!/bin/bash
set -u
cd /opt/goodixta
LOG=/root/v188_auth.log
: > "$LOG"
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SCORE_THR=1 FP_VERIFY_SECS=60 TA_POLL_MS=700 \
  timeout 90 ./bin/ta_host.v188 ./ta/goodixfp.ta auth 1 >>"$LOG" 2>&1
echo "=== done ==="
