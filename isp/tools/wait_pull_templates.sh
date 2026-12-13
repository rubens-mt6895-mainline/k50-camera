#!/bin/bash
# Wait for the stock device to reappear, then pull the plaintext template dump + dbs.
export MSYS_NO_PATHCONV=1
cd "D:/files/刷机工具/UotanToolbox_Windows_x64/Bin/platform-tools" || exit 1
O="D:/K50-Debian/out/stock_harvest"
mkdir -p "$O"
for i in $(seq 1 120); do
  if ./adb.exe devices | grep -q "device$"; then
    echo "$(date +%H:%M:%S) device back, pulling"
    ./adb.exe pull /data/vendor/fpdump/gf_data/templates "$O/templates" 2>&1 | tail -2
    ./adb.exe pull /data/vendor/gf_data "$O/gf_data" 2>&1 | tail -2
    ./adb.exe pull /mnt/vendor/persist/LOG.ini "$O/persist_LOG.ini" 2>&1 | tail -1
    ./adb.exe shell "su -c 'ls -la /data/vendor/thh/ /mnt/vendor/persist/goodix/'" > "$O/thh_listing.txt" 2>&1
    echo DONE
    exit 0
  fi
  sleep 10
done
echo "TIMEOUT: device never came back"
