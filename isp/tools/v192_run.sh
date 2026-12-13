#!/bin/bash
# v192: fixed finger id 7 -> ASP sidecar and SAVE must agree.
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19[0-9] .*enroll' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
rm -f /var/lib/goodixta/asp_template_features_0_-1.so /var/lib/goodixta/asp_template_score_0_-1.so \
      /var/lib/goodixta/asp_template_features_0_4294967295.so /var/lib/goodixta/asp_template_score_0_4294967295.so
echo "=== start v192 (fid=7, ASP on, min_tpl=3) ==="
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=120 \
  TA_MIN_TPL=3 TA_FID_FIX=7 TA_ASP_RENAME=1 timeout 300 ./bin/ta_host.v192 ./ta/goodixfp.ta enroll 6 > /root/v192.log 2>&1
echo "exit=$?"
grep -aE 'v192 fid fix|PRESS detected|ENROLL status=|tplcheck|finger list@|early SAVE|SAVE final|POST_ENROLL|ready save so|v191 renamed' /root/v192.log | tail -30
echo "=== store ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g'
