#!/bin/bash
set -u
cd /opt/goodixta
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip timeout 90 ./bin/ta_host.v185 ./ta/goodixfp.ta init > /tmp/init2.log 2>&1
echo "exit=$?"
grep -nE 'load_finger|ENUMERATE|enumerate|finger_id|add the finger|finger list@|object size|szprobe|INIT_FINISHED|status=' /tmp/init2.log | tail -40
