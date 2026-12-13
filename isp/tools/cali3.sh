#!/bin/bash
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=100 \
  TA_MIN_TPL=26 timeout 130 ./bin/ta_host.v192 ./ta/goodixfp.ta enroll 3 > /root/cali3.log 2>&1
echo "exit=$?"
echo "gf_cali lines : $(grep -ac 'gf_cali' /root/cali3.log)"
echo "preprocess    : $(grep -ac 'gf_cali_preprocess' /root/cali3.log)"
echo "acquired_info : $(grep -ac 'get_acquired_info' /root/cali3.log)"
echo "quality lines : $(grep -ac 'image_quality' /root/cali3.log)"
echo "--- cali/quality ---"
grep -aE 'gf_cali|image_quality|valid_area|key_point' /root/cali3.log | head -14
echo "--- press ---"
grep -aE 'PRESS detected|tplcheck|ENROLL status=' /root/cali3.log | head -12
