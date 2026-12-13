#!/bin/bash
# Device-side: keep running auth attempts for ~10 minutes.
set -u
cd /opt/goodixta
: > /tmp/auth3.log
for i in $(seq 1 20); do
  echo "=== ATTEMPT $i $(date +%T) ===" >> /tmp/auth3.log
  TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip timeout 28 ./bin/ta_host.v186 ./ta/goodixfp.ta auth 1 >> /tmp/auth3.log 2>&1
  echo "=== EXIT $i $? ===" >> /tmp/auth3.log
done
echo "=== ALL DONE ===" >> /tmp/auth3.log
