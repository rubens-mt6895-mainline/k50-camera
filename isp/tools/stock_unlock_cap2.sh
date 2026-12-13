#!/bin/bash
export MSYS_NO_PATHCONV=1
cd "D:/files/刷机工具/UotanToolbox_Windows_x64/Bin/platform-tools" || exit 1
OUT=D:/K50-Debian/out
./adb.exe logcat -c >/dev/null 2>&1
./adb.exe logcat -v time gf_ca_entry:V GF_HAL:V '*:S' > "$OUT/stock_unlock_talog.txt" 2>&1 &
LP=$!
END=$((SECONDS+900))
while [ $SECONDS -lt $END ]; do
  n=$(grep -c . "$OUT/stock_unlock_talog.txt" 2>/dev/null)
  echo "$(date +%H:%M:%S) lines=$n" >> "$OUT/stock_unlock_progress.txt"
  sleep 10
done
kill $LP 2>/dev/null
echo finished lines=$(grep -c . "$OUT/stock_unlock_talog.txt")
