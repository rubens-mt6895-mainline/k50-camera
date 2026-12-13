#!/bin/bash
# dry run with the 35-column TA build (correct path)
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip timeout 60 ./bin/ta_host.v197 ./ta/goodixfp_ta_c35.ta enroll 0 > /root/c35dry.log 2>&1
echo "exit=$?"
grep -aE 'geo:enroll|DETECT status|INIT   status|INIT_FINISHED|PRE_ENROLL|FAULT|chip_type' /root/c35dry.log | head -12
echo "=== read sizes ==="
grep -aoE 'len=[0-9]+' /root/c35dry.log | sort | uniq -c | sort -rn | head -6
