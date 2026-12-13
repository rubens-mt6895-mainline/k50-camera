#!/bin/bash
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_CFG_DUMP=1 timeout 60 ./bin/ta_host.v195 ./ta/goodixfp.ta enroll 0 > /root/geo2.log 2>&1
echo "exit=$?"
grep -aE '\[geo2:|\[geo:' /root/geo2.log
echo "=== frames ==="
grep -a 'frame len=' /root/geo2.log | sed 's/.*frame len=\([0-9]*\).*/len=\1/' | sort | uniq -c
echo "=== milan/otp lines ==="
grep -aE 'chip_type|otp_parse|sensor_info' /root/geo2.log | head -10
