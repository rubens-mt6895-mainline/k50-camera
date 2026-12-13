#!/bin/bash
# real press test: 160x35 geometry, fresh nav base, 3 templates
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=120 \
  TA_MIN_TPL=3 timeout 240 ./bin/ta_host.v197 ./ta/goodixfp_ta_c35.ta enroll 5 > /root/c35real.log 2>&1
echo "exit=$?"
grep -aE 'PRESS detected|tplcheck|ready save so|v191 renamed|early SAVE|SAVE final|POST_ENROLL|image_quality' /root/c35real.log | tail -25
echo "=== store ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g' | grep -aE 'finger_0_|asp_template'
