#!/bin/bash
# dry run v197 with TA_COL=35 (match the 8405-byte frame the sensor actually sends)
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_COL=35 timeout 60 ./bin/ta_host.v197 ./ta/goodixfp.ta enroll 0 > /root/v197c35.log 2>&1
echo "exit=$?"
grep -aE 'geo:enroll|DETECT status|INIT   status|INIT_FINISHED|PRE_ENROLL|FAULT' /root/v197c35.log | head -12
echo "=== read sizes ==="
grep -aoE 'len=[0-9]+' /root/v197c35.log | sort | uniq -c | sort -rn | head -6
