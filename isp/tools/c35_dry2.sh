#!/bin/bash
# c35 with a fresh nav base (the restored one was built for 32 columns)
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
mv /var/lib/goodixta/gf_nav_base.so /root/gf_nav_base.so.c35bak 2>/dev/null && echo "nav base moved aside"
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip timeout 60 ./bin/ta_host.v197 ./ta/goodixfp_ta_c35.ta enroll 0 > /root/c35dry2.log 2>&1
echo "exit=$?"
grep -aE 'geo:enroll|DETECT status|INIT   status|INIT_FINISHED|PRE_ENROLL|FAULT|nav' /root/c35dry2.log | head -14
echo "=== store nav ==="
ls -l /var/lib/goodixta/gf_nav_base.so 2>&1
