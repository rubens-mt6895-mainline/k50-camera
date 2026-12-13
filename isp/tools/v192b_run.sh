#!/bin/bash
# v192 clean 3-template run: finalize at 3, then SAVE must write finger_0_7.so
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19[0-9] .*enroll' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
echo "=== start v192 clean (fid=7, min_tpl=3, rounds=3) ==="
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=180 \
  TA_MIN_TPL=2 TA_FID_FIX=7 TA_ASP_RENAME=1 timeout 400 ./bin/ta_host.v192 ./ta/goodixfp.ta enroll 4 > /root/v192b.log 2>&1
echo "exit=$?"
grep -aE 'v192 fid fix|PRESS detected|ENROLL status=|tplcheck|finger list@|v191 renamed|early SAVE gid=0 fid=7|SAVE try gid=0 fid=7|SAVE final|POST_ENROLL status|ready save so' /root/v192b.log | tail -30
echo "=== store ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g' | grep -aE 'asp_template|finger_0_7'
