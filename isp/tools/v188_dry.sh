#!/bin/bash
# dry auth: confirm the v188 score-threshold knob reaches the trustlet
set -u
cd /opt/goodixta
LOG=/root/v188_dry.log
: > "$LOG"
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SCORE_THR=1 FP_VERIFY_SECS=6 \
  timeout 40 ./bin/ta_host.v188 ./ta/goodixfp.ta auth 1 >>"$LOG" 2>&1
echo "=== knobs ==="
grep -E '\[thr:|valid_image_quality_threshold' "$LOG"
echo "=== result ==="
grep -E 'AUTHENTICATE|not match|success|finger list@|EXIT' "$LOG" | tail -6
