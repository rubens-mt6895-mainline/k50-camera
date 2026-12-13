#!/bin/bash
# v190 ASP-ON enrollment test: only 3 templates -> finalize fast.
# Goal: does gf_algo_enroll now compute + save asp_template_features_<gid>_<fid>.so ?
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v1[0-9]+ .*enroll' 2>/dev/null
sleep 1
rm -rf /root/store_before_asp
cp -a /var/lib/goodixta /root/store_before_asp
chown -R k50:k50 /var/lib/goodixta
echo "=== start (ASP left ON, min_tpl=3) ==="
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=120 \
  TA_MIN_TPL=3 timeout 300 ./bin/ta_host.v190 ./ta/goodixfp.ta enroll 6 > /root/asp_on3.log 2>&1
echo "exit=$?"
echo "=== milestones ==="
grep -aE 'ASP switch|PRESS detected|ENROLL status=|tplcheck|finger list@|early SAVE|SAVE final|POST_ENROLL|asp_template|ready save so|fail to save' /root/asp_on3.log | tail -30
echo "=== store ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g'
