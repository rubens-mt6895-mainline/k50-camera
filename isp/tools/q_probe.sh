#!/bin/bash
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19[0-9] ' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
echo "=== v194: force quality/area thresholds high so the actual values get logged ==="
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=120 \
  TA_QUAL_THR=100 TA_AREA_THR=100 TA_FID_FIX=7 TA_MIN_TPL=26 \
  timeout 200 ./bin/ta_host.v194 ./ta/goodixfp.ta enroll 2 > /root/q.log 2>&1
echo "exit=$?"
echo "=== quality lines ==="
grep -aE 'image_quality|valid_area|select_quality' /root/q.log | head -20
echo "=== frames ==="
grep -a 'frame len=' /root/q.log | sed 's/.*frame len=\([0-9]*\).*/len=\1/' | sort | uniq -c
echo "=== tpl / press ==="
grep -aE 'PRESS detected|tplcheck|ENROLL status=' /root/q.log | tail -8
