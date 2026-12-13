#!/bin/bash
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_CHIP_ID=1 TA_PGWATCH=1 PGW_TIMEOUT=4 TA_MIN_TPL=26 \
  timeout 40 ./bin/ta_host.v199 ./ta/goodixfp.ta enroll 1 > /root/chipid.log 2>&1
echo "exit=$?"
grep -aE 'chipid:|INIT_FINISHED status=|PRE_ENROLL status=' /root/chipid.log | head -5
