#!/bin/bash
# dry run: col=102, no finger expected; shows whether the bigger read works at all
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
echo "=== dry TA_COL=102 ==="
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_COL=102 timeout 60 ./bin/ta_host.v196 ./ta/goodixfp.ta enroll 0 > /root/v196dry.log 2>&1
echo "exit=$?"
grep -aE 'v196 col|DETECT status|INIT status|INIT_FINISHED status|PRE_ENROLL status|POST_ENROLL|spi#|geo|frame len' /root/v196dry.log | head -20
echo "=== tail ==="
tail -5 /root/v196dry.log
