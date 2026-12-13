#!/bin/bash
# device-side: N fresh-process auth attempts (one press each)
cd /opt/goodixta || exit 1
N=${1:-6}
: > /root/authloop.log
for i in $(seq 1 $N); do
  echo "===== attempt $i/$N : PRESS NOW =====" >> /root/authloop.log
  TA_LOG_LEVEL=7 GOODIXTA_PRESENCE=chip TA_FID_FIX=7 TA_POLL_MS=700 \
    timeout 22 ./bin/ta_host.v192 /opt/goodixta/goodixfp_ta_idfix.ta auth 1 >> /root/authloop.log 2>&1
  echo "----- attempt $i exit=$? -----" >> /root/authloop.log
  sleep 1
done
echo "ALLDONE" >> /root/authloop.log
