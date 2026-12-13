#!/bin/bash
# device-side: launch enroll with chip-id-fixed TA, log to /root/live.log
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v1[0-9][0-9] ' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
: > /root/live.log
setsid nohup env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip \
  TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=600 \
  TA_MIN_TPL=24 TA_FID_FIX=7 TA_POLL_MS=700 \
  timeout 1200 ./bin/ta_host.v192 /opt/goodixta/goodixfp_ta_idfix.ta enroll 30 \
  > /root/live.log 2>&1 &
echo "pid=$!"
sleep 2
head -3 /root/live.log 2>/dev/null
