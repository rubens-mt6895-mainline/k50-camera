#!/bin/sh
# Device-side: run the stock bring-up with the v3 host (no DOWNLOAD_CFG) and
# show the status of every bring-up step.  Needs no finger press.
set -u
cd /opt/goodixta || exit 1
chmod 755 bin/ta_host.v3 2>/dev/null
LOG=/tmp/v3bringup.log
rm -f "$LOG"
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip ./bin/ta_host.v3 ./ta/goodixfp.ta presence "${1:-3}" > "$LOG" 2>&1
echo "host rc=$?"
echo "=== bring-up ==="
grep -nE "\[reinit\]|\[loader\]|DOWNLOAD_CFG|max_fingers" "$LOG" | head -30
echo "=== algo config seen by the trustlet ==="
grep -nE "gf_algo_common_init\] (max_fingers|max_fingers_per_user|enrolling_min_templates|valid_image)" "$LOG" | head -10
echo "=== errors from the trustlet ==="
grep -nE "\[GF_TA\]\[E\]" "$LOG" | head -20
echo "=== presence ==="
grep -nE "\[presence\]|press|chip event" "$LOG" | head -15
# keep the store owned by the desktop user so the self-service entry still works
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
cp -a "$LOG" /tmp/v3bringup.keep.log 2>/dev/null
echo "done"
