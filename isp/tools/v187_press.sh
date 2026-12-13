#!/bin/bash
# v187 single-press quality probe: one enroll press with MODE_IMAGE forced.
set -u
cd /opt/goodixta
pkill -f 'ta_host.v18[0-9] .*enroll' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
LOG=/root/v187press.log
: > "$LOG"
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=60 \
  TA_MIN_TPL=26 timeout 90 ./bin/ta_host.v187 ./ta/goodixfp.ta enroll 1 >>"$LOG" 2>&1
echo "=== v187 ==="; grep -n 'v187' "$LOG"
echo "=== press ==="; grep -n 'PRESS detected\|PGWATCH' "$LOG" | head
echo "=== quality ==="; grep -n 'image_quality\|valid_image_quality' "$LOG" | head -20
echo "=== enroll ==="; grep -n 'ENROLL status\|tplcheck' "$LOG" | head
echo "=== 1107 ==="; grep -c '1107' "$LOG"
echo "=== frames ==="; grep -o 'frame len=[0-9]*' "$LOG" | sort | uniq -c | sort -rn | head -5
