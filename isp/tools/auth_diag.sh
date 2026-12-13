#!/bin/bash
# One diagnostic auth run: capture recogflag / quality / reject counters.
set -u
BIN=/opt/goodixta/bin/ta_host.v186
cd /opt/goodixta || exit 1
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
rm -f /root/auth_diag.log
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip timeout 40 "$BIN" ./ta/goodixfp.ta auth 1 > /root/auth_diag.log 2>&1
echo "exit=$? lines=$(wc -l < /root/auth_diag.log)"
echo "--- recogflag / counters ---"
grep -nE 'g_recogflag|nConRec|nConRej|nLasIsRec|match_score' /root/auth_diag.log | head -20
echo "--- image quality / area ---"
grep -nE 'image_quality|valid_area|template_feature is null' /root/auth_diag.log | head -20
echo "--- irq sequence ---"
grep -nE 'irq_type' /root/auth_diag.log | head -12
