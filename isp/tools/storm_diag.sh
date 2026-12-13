#!/bin/bash
# Device-side: show what the 1107 storm actually is + whether recovery ran.
echo "--- counts ---"
grep -ac 1107 /tmp/auto_enroll.log
echo "--- last 12 distinct 1107-ish lines ---"
grep -a '1107\|dac\|DAC' /tmp/auto_enroll.log | tail -12
echo "--- pgw / enroll tail ---"
grep -aE 'PGWATCH|press finger|reload|mode\(6\)|reset' /tmp/auto_enroll.log | tail -12
