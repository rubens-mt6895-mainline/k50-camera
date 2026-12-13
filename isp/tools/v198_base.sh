#!/bin/bash
# v198: does dummy_col change the length/CRC of a base (no-finger) capture?
cd /opt/goodixta || exit 1
pkill -f 'ta_host.v19' 2>/dev/null
sleep 1
chown -R k50:k50 /var/lib/goodixta
for D in 0 2 3; do
  echo "########## TA_DUMMY_COL=$D ##########"
  TA_LOG_LEVEL=5 TA_DUMMY_COL=$D timeout 45 ./bin/ta_host.v198 ./ta/goodixfp.ta readbase > /root/rb_$D.log 2>&1
  echo "exit=$?"
  grep -aE 'geo\] v198|frame len=|crc|CRC|read image failed|nav|base' /root/rb_$D.log | head -8
done
