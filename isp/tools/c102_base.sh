#!/bin/bash
# c102 geometry: base capture without finger
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
mv /var/lib/goodixta/gf_nav_base.so /root/nav_prev.so 2>/dev/null
TA_LOG_LEVEL=5 timeout 60 ./bin/ta_host.v198 ./ta/goodixfp_ta_c102.ta readbase > /root/c102base.log 2>&1
echo "exit=$?"
grep -aE 'geo:enroll|geo\] v198|frame len=|crc check|read image failed|base_check|readbase\]' /root/c102base.log | tail -20
echo "=== store ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g' | grep -aE 'nav_base|fdt_base'
