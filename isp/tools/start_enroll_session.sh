#!/bin/bash
# Start one long enroll session (12 rounds) with image-mean press gate, detached.
set -u
cd /opt/goodixta || exit 1
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
: > /tmp/auto_enroll.log
setsid nohup env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip \
  TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=600 TA_MIN_TPL=10 \
  ./bin/ta_host.v174 ./ta/goodixfp.ta enroll 12 \
  > /tmp/auto_enroll.log 2>&1 < /dev/null &
echo "started pid=$!"
sleep 8
tail -3 /tmp/auto_enroll.log
