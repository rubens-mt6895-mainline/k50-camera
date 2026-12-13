#!/bin/bash
# Device-side: deploy v182 (already scp'd) and verify slot seeding in the enroll path.
set -u
chown root:root /opt/goodixta/bin/ta_host.v182 2>/dev/null
chmod 755 /opt/goodixta/bin/ta_host.v182 2>/dev/null
md5sum /opt/goodixta/bin/ta_host.v182
cd /opt/goodixta || exit 1
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
timeout 120 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip \
	TA_MIN_TPL=26 ./bin/ta_host.v182 ./ta/goodixfp.ta enroll 0 > /tmp/enroll0.log 2>&1
echo "exit=$?"
grep -aE 'seed:|INIT|SAVE final|find_slot|finger list' /tmp/enroll0.log | head -20
