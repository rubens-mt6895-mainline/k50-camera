#!/bin/bash
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
mkdir -p /root/fingers_1108
mv -f /var/lib/goodixta/finger_*.so /root/fingers_1108/ 2>/dev/null
mv -f /var/lib/goodixta/asp_template_*.so /root/fingers_1108/ 2>/dev/null
mv -f /var/lib/goodixta/auth_token_0.so /root/fingers_1108/ 2>/dev/null
echo "=== store now ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g'
echo "=== clean enroll 0 (no press) ==="
chown -R k50:k50 /var/lib/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_TIMEOUT=4 TA_MIN_TPL=26 timeout 40 ./bin/ta_host.v192 ./ta/goodixfp.ta enroll 1 > /root/e0_clean.log 2>&1
echo "exit=$?"
grep -aE 'PRE_ENROLL status=|INIT_FINISHED status=|up to the limit|g_enrolling_finger|POST_ENROLL|SAVE final' /root/e0_clean.log | head -10
