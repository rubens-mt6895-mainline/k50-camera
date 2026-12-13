#!/bin/bash
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v1[0-9][0-9] ' 2>/dev/null
sleep 1
: > /root/auth5.log
setsid nohup env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip \
  TA_FID_FIX=7 TA_POLL_MS=700 TA_ASP_STUB=1 \
  timeout 180 ./bin/ta_host.v192 /opt/goodixta/goodixfp_ta_idfix2.ta auth 500 \
  > /root/auth5.log 2>&1 &
echo "pid=$!"
sleep 2
grep -ac 'asp loader stub' /root/auth5.log
