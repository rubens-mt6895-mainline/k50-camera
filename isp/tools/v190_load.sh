#!/bin/bash
# v190 no-press probe: does fingerlist_add's repair path create the ASP sidecar?
cd /opt/goodixta || exit 1
echo "=== store before ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g'
echo "=== load probe (25s, no press needed) ==="
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip timeout 25 ./bin/ta_host.v190 ./ta/goodixfp.ta auth 1 > /root/v190_load.log 2>&1
echo "exit=$?"
echo "=== asp/fingerlist lines ==="
grep -aE 'asp_|add the finger|load_templates|update_template|template_feature|asp_template' /root/v190_load.log | head -30
echo "=== store after ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g'
