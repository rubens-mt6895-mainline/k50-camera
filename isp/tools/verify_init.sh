#!/bin/bash
# Device-side: inspect the saved finger object, then a fresh init session.
set -u
cd /opt/goodixta
echo "=== objects ==="
ls -l /var/lib/goodixta/ | grep -E 'finger|auth_token'
echo "=== head of finger_0_0.so ==="
xxd -l 64 /var/lib/goodixta/finger_0_0.so
echo "=== head of auth_token_0.so ==="
xxd -l 32 /var/lib/goodixta/auth_token_0.so
echo "=== fresh init (no press) ==="
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip timeout 60 ./bin/ta_host.v185 ./ta/goodixfp.ta init 2>&1 | tail -40
