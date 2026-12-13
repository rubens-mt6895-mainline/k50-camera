#!/bin/bash
set -u
pkill -f ta_host.v188 2>/dev/null
sleep 1
sed -i 's/FP_VERIFY_SECS=60/FP_VERIFY_SECS=180/' /tmp/a8.sh
sed -i 's/timeout 90/timeout 210/' /tmp/a8.sh
grep -n 'FP_VERIFY_SECS\|timeout' /tmp/a8.sh
setsid nohup bash /tmp/a8.sh >/dev/null 2>&1 &
sleep 3
pgrep -af ta_host.v188 || echo none
