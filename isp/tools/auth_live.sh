#!/bin/bash
# device-side: 180s auth window with chip-id-fixed TA
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v1[0-9][0-9] ' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
: > /root/authlive.log
setsid nohup env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip \
  TA_FID_FIX=7 TA_POLL_MS=700 \
  timeout 180 ./bin/ta_host.v192 /opt/goodixta/goodixfp_ta_idfix.ta auth 500 \
  > /root/authlive.log 2>&1 &
echo "pid=$!"
sleep 3
grep -aE 'LOAD|loader' /root/authlive.log | head -3
