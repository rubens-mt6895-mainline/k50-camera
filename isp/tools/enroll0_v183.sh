#!/bin/bash
# Device-side: v183 = v182 + slot-table diagnostics after INIT_FINISHED.
set -u
chmod 755 /opt/goodixta/bin/ta_host.v183 2>/dev/null
cd /opt/goodixta || exit 1
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
timeout 120 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip \
	TA_MIN_TPL=26 ./bin/ta_host.v183 ./ta/goodixfp.ta enroll 0 > /tmp/enroll0.log 2>&1
echo "exit=$?"
grep -aE 'seed:|\[slots\]|INIT   status|INIT_FINISHED|SAVE final|find_slot|finger list' /tmp/enroll0.log | head -20
