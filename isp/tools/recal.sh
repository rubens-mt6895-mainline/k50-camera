#!/bin/bash
# Re-calibrate: move the self-made calibration aside, let the TA rebuild it.
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
STAMP=$(date +%H%M%S)
mv /var/lib/goodixta/gf_calibration.so /root/gf_calibration.so.$STAMP 2>/dev/null && echo "moved cal -> /root/gf_calibration.so.$STAMP"
mv /var/lib/goodixta/gf_nav_base.so /root/gf_nav_base.so.$STAMP 2>/dev/null && echo "moved nav"
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip timeout 90 ./bin/ta_host.v195 ./ta/goodixfp.ta enroll 0 > /root/recal.log 2>&1
echo "exit=$?"
echo "=== calibration lines ==="
grep -aE 'cali|Calibration|CALI|base_b|BaseB' /root/recal.log | head -25
echo "=== init status ==="
grep -aE 'DETECT status|INIT status|INIT_FINISHED status|PRE_ENROLL status' /root/recal.log
echo "=== store ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g' | grep -aE 'calibration|nav_base|fdt_base'
