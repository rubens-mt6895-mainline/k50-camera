#!/bin/bash
set -u
cd /opt/goodixta
chmod 755 bin/ta_host.v186
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip timeout 40 ./bin/ta_host.v186 ./ta/goodixfp.ta auth 1 > /tmp/auth2.log 2>&1
echo "exit=$?"
echo "=== loader ==="
grep -n 'v186' /tmp/auth2.log
echo "=== finger load ==="
grep -nE 'add the finger|finger list@|load_finger|asp_template|enumerate fids|1034' /tmp/auth2.log | head -20
echo "=== tail ==="
tail -6 /tmp/auth2.log
