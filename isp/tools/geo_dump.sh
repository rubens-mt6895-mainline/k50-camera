#!/bin/bash
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19[0-9] ' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_CFG_DUMP=1 timeout 60 ./bin/ta_host.v194 ./ta/goodixfp.ta enroll 0 > /root/geo.log 2>&1
echo "exit=$?"
grep -a '\[geo:' /root/geo.log
grep -a 'cfg:enroll\] +000' /root/geo.log
grep -ac 'frame len=' /root/geo.log
grep -a 'frame len=' /root/geo.log | sed 's/.*frame len=\([0-9]*\).*/len=\1/' | sort | uniq -c
