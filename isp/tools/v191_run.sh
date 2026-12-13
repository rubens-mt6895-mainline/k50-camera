#!/bin/bash
# v191: ASP on + rename features to real fid; 3 templates -> finalize fast.
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19[0-9] .*enroll' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
rm -f /var/lib/goodixta/asp_template_features_0_-1.so /var/lib/goodixta/asp_template_score_0_-1.so
echo "=== start v191 (ASP on, rename on, min_tpl=3) ==="
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=120 \
  TA_MIN_TPL=3 TA_ASP_RENAME=1 timeout 300 ./bin/ta_host.v191 ./ta/goodixfp.ta enroll 6 > /root/v191.log 2>&1
echo "exit=$?"
echo "=== milestones ==="
grep -aE 'PRESS detected|ENROLL status=|tplcheck|finger list@|v191 renamed|early SAVE|SAVE final|POST_ENROLL|ready save so' /root/v191.log | tail -30
echo "=== store ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g'
