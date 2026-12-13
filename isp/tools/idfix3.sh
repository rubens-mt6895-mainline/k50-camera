#!/bin/bash
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=100 \
  TA_MIN_TPL=26 timeout 130 ./bin/ta_host.v199 ./ta/goodixfp_ta_idfix.ta enroll 3 > /root/idfix3.log 2>&1
echo "exit=$?"
echo "quality(threshold): $(grep -acoE 'image_quality\(threshold\)' /root/idfix3.log)"
echo "valid_area(thr)  : $(grep -acoE 'valid_area\(threshold\)' /root/idfix3.log)"
echo "key_point_num    : $(grep -acoE 'key_point_num' /root/idfix3.log)"
echo "check1 break     : $(grep -ac 'image_check1.*break' /root/idfix3.log)"
echo "--- values ---"
grep -aoE 'image_quality\(threshold\)=[-0-9]+\([0-9]+\)|valid_area\(threshold\)=[-0-9]+\([0-9]+\)|key_point_num=[0-9]+' /root/idfix3.log | head -24
echo "--- press/tpl ---"
grep -aE 'PRESS detected|tplcheck|ENROLL status=' /root/idfix3.log | head -10
