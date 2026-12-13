#!/bin/bash
set -u
cd /opt/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip timeout 45 ./bin/ta_host.v185 ./ta/goodixfp.ta auth 1 > /tmp/auth1.log 2>&1
echo "exit=$?"
grep -nE 'load_finger|finger_0_0|auth_token|ENUMERATE|enumerate|finger list@|add the finger|INIT_FINISHED|wait|press|AUTH|score' /tmp/auth1.log | head -40
echo "=== tail ==="
tail -15 /tmp/auth1.log
