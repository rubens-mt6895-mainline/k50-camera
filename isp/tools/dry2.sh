#!/bin/bash
cd /opt/goodixta || exit 1
TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_FID_FIX=7 TA_POLL_MS=700 \
  timeout 20 ./bin/ta_host.v192 /opt/goodixta/goodixfp_ta_idfix2.ta auth 1 > /root/dry2.log 2>&1
echo "exit=$?"
echo "notleave=$(grep -ac 'finger is not leave' /root/dry2.log)"
echo "loadok=$(grep -ac 'load so' /root/dry2.log)"
echo "fdt1058=$(grep -ac '1058' /root/dry2.log)"
echo "--- tail ---"; tail -4 /root/dry2.log
