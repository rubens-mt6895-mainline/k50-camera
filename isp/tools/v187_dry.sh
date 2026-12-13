#!/bin/bash
# v187 dry test: no finger needed, just check the mode switch lands.
set -u
cd /opt/goodixta
pkill -f 'ta_host.v18[0-9] .*enroll' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
LOG=/root/v187dry.log
: > "$LOG"
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=5 \
  TA_MIN_TPL=26 timeout 45 ./bin/ta_host.v187 ./ta/goodixfp.ta enroll 1 >>"$LOG" 2>&1
echo "=== v187 lines ==="; grep -n 'v187' "$LOG" | head
echo "=== mode lines ==="; grep -n 'set mode\|MODE_IMAGE\|chip_state' "$LOG" | head -20
echo "=== 1107 count ==="; grep -c '1107' "$LOG"
echo "=== enroll lines ==="; grep -n 'ENROLL status\|PRE_ENROLL\|PRESS detected\|PGWATCH' "$LOG" | head
echo "=== tail ==="; tail -6 "$LOG"
