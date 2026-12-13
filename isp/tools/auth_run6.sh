#!/bin/bash
# Device-side: run 6 sequential auth attempts (each waits for a frame) in background.
set -u
cd /opt/goodixta
: > /tmp/auth3.log
for i in 1 2 3 4 5 6; do
  echo "=== ATTEMPT $i $(date +%T) ===" >> /tmp/auth3.log
  TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip timeout 30 ./bin/ta_host.v186 ./ta/goodixfp.ta auth 1 >> /tmp/auth3.log 2>&1
  echo "=== EXIT $i $? ===" >> /tmp/auth3.log
done
echo "=== ALL DONE ===" >> /tmp/auth3.log
