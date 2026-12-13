#!/bin/bash
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v1[0-9][0-9] ' 2>/dev/null
sleep 1
mkdir -p /root/aspbk
cp -a /var/lib/goodixta/asp_template_features_0_7.so /root/aspbk/ 2>/dev/null
cp -a /var/lib/goodixta/asp_template_score_0_7.so /root/aspbk/ 2>/dev/null
rm -f /var/lib/goodixta/asp_template_features_0_7.so /var/lib/goodixta/asp_template_score_0_7.so
echo "deleted; running repair attempt"
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_FID_FIX=7 TA_POLL_MS=700 \
  timeout 15 ./bin/ta_host.v192 /opt/goodixta/goodixfp_ta_idfix2.ta auth 1 > /root/repair.log 2>&1
echo "exit=$?"
echo "=== repair evidence ==="
grep -aE 'asp_init_new_module|asp_update_template_feature|asp_load_templates_features|ready save so' /root/repair.log | tail -12
echo "=== store ==="
ls -l /var/lib/goodixta | sed 's/  */ /g' | grep -a asp_template
