#!/bin/bash
set -u
pkill -f 'ar20' 2>/dev/null
pkill -f 'ta_host.v18' 2>/dev/null
sleep 1
echo "--- procs left ---"
pgrep -af 'ta_host.v18|ar20' | head -3
echo "--- attempts this round ---"
grep -c '=== ATTEMPT' /tmp/auth3.log 2>/dev/null || echo 0
echo "--- store ---"
ls -l /var/lib/goodixta/ | grep -E 'finger|auth_token' || echo none
