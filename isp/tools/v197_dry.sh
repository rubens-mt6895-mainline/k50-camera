#!/bin/bash
# dry run v197 with TA_COL=102: check geometry is applied after INIT
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_COL=102 timeout 60 ./bin/ta_host.v197 ./ta/goodixfp.ta enroll 0 > /root/v197dry.log 2>&1
echo "exit=$?"
grep -aE 'geo:enroll|INIT |INIT_FINISHED|DETECT status|PRE_ENROLL' /root/v197dry.log | head -10
echo "=== big spi reads ==="
grep -aoE 'len=[0-9]+' /root/v197dry.log | sort | uniq -c | sort -rn | head -8
