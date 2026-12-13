#!/bin/bash
# Device-side: 15s presence probe. Run while a finger is held on the sensor.
# Counts chip IRQ types; 0x02 = finger-down, 0x80 = image-ready, 0x04 = lift.
set -u
HOST=/opt/goodixta/bin/ta_host
TA=/opt/goodixta/ta/goodixfp.ta
LOG=/tmp/prest.log

pkill -f "fp_enroll_client[.]py" 2>/dev/null
pkill -f "ta_host .*enroll" 2>/dev/null
systemctl stop goodix-fprintd 2>/dev/null
sleep 2
: > "$LOG"

echo "PROBE: hold a finger on the sensor for the next 15s"
env GOODIXTA_QUIET=0 TA_LOG_LEVEL=3 timeout 25 "$HOST" "$TA" presence 15 >> "$LOG" 2>&1
echo "PROBE done rc=$?"

echo "--- irq types ---"
grep -ao 'irq_type=0x[0-9a-f]*' "$LOG" | sort | uniq -c | sort -rn
echo "--- presence lines ---"
grep -aE 'presence|FP_STATE|finger' "$LOG" | tail -20
