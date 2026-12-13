#!/bin/bash
# v192 auth: ASP sidecars exist for fid 7, finger_0_4.so has 4 templates
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19[0-9] .*auth' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
echo "=== store before auth ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g'
echo "=== start v192 auth (fid=7, 180s window) ==="
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_FID_FIX=7 TA_POLL_MS=700 \
  timeout 200 ./bin/ta_host.v192 ./ta/goodixfp.ta auth 500 > /root/v192auth.log 2>&1
echo "exit=$?"
grep -aE 'ASP switch|asp_load_templates|add the finger|finger list@|auth\] IRQ status=|no match|authenticate success|finger_id=|score' /root/v192auth.log | tail -40
