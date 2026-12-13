#!/bin/bash
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19[0-9] ' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_CFG_DUMP=1 timeout 60 ./bin/ta_host.v193 ./ta/goodixfp.ta enroll 0 > /root/cfg.log 2>&1
echo "exit=$?"
grep -a '^\[cfg:' /root/cfg.log
