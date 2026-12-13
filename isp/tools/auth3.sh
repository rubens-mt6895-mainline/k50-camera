#!/bin/bash
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v1[0-9][0-9] ' 2>/dev/null
sleep 1
: > /root/auth3.log
setsid nohup env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip \
  TA_FID_FIX=7 TA_POLL_MS=700 \
  timeout 200 ./bin/ta_host.v192 /opt/goodixta/goodixfp_ta_idfix2.ta auth 500 \
  > /root/auth3.log 2>&1 &
echo "pid=$!"
sleep 3
grep -ac 'put the ENROLLED finger' /root/auth3.log
