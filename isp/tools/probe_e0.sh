#!/bin/bash
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_TIMEOUT=5 TA_MIN_TPL=26 timeout 40 ./bin/ta_host.v192 ./ta/goodixfp.ta enroll 1 > /root/e0_probe.log 2>&1
echo "exit=$?"
echo "gf_cali:        $(grep -ac 'gf_cali' /root/e0_probe.log)"
echo "acquired_info:  $(grep -ac 'get_acquired_info' /root/e0_probe.log)"
echo "preprocess:     $(grep -ac 'preprocess' /root/e0_probe.log)"
echo "image_quality:  $(grep -ac 'image_quality' /root/e0_probe.log)"
echo "--- samples ---"
grep -aE 'gf_cali|get_acquired_info|preprocess|image_quality' /root/e0_probe.log | head -10
echo "--- irq/frames ---"
grep -acE 'irq_type=' /root/e0_probe.log
grep -aE 'frame len=' /root/e0_probe.log | head -5
