#!/bin/bash
# Device-side: bring-up only (enroll 0) to verify the v181 slot seeding. Run as root.
cd /opt/goodixta || exit 1
timeout 120 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip \
	TA_MIN_TPL=26 ./bin/ta_host.v181 ./ta/goodixfp.ta enroll 0 > /tmp/enroll0.log 2>&1
echo "exit=$?"
grep -aE 'reinit|seed:|SAVE final|find_slot|finger list' /tmp/enroll0.log | head -20
echo "=== tail ==="; tail -5 /tmp/enroll0.log
