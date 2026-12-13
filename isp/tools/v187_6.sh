#!/bin/bash
# v187 6-press run in MODE_IMAGE
set -u
cd /opt/goodixta
pkill -f 'ta_host.v18[0-9] .*enroll' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
LOG=/root/v187_6.log
: > "$LOG"
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=90 \
  TA_MIN_TPL=26 timeout 300 ./bin/ta_host.v187 ./ta/goodixfp.ta enroll 6 >>"$LOG" 2>&1
echo done
