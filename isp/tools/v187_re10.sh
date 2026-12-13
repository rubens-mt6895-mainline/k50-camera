#!/bin/bash
set -u
pkill -f 'ta_host.v188' 2>/dev/null
pkill -f 'ta_host.v18[0-9] .*enroll' 2>/dev/null
sleep 1
cd /opt/goodixta
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
cp -f /var/lib/goodixta/finger_0_0.so /root/finger_0_0.so.before 2>/dev/null
LOG=/root/v187_re10.log
: > "$LOG"
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=120 \
  TA_MIN_TPL=8 timeout 420 ./bin/ta_host.v187 ./ta/goodixfp.ta enroll 10 >>"$LOG" 2>&1
echo "=== store ===" >>"$LOG"
ls -l /var/lib/goodixta/ | grep finger >>"$LOG"
echo "=== done ==="
