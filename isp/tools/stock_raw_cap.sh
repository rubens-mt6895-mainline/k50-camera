#!/bin/bash
# Unfiltered logcat capture (all buffers) for 15 min, rotated file.
export MSYS_NO_PATHCONV=1
cd "D:/files/刷机工具/UotanToolbox_Windows_x64/Bin/platform-tools" || exit 1
OUT=D:/K50-Debian/out
: > "$OUT/stock_raw.log"
: > "$OUT/stock_raw_progress.txt"
./adb.exe logcat -b all -v time -v threadtime > "$OUT/stock_raw.log" 2>&1 &
LP=$!
END=$((SECONDS+900))
while [ $SECONDS -lt $END ]; do
  n=$(grep -c . "$OUT/stock_raw.log" 2>/dev/null)
  g=$(grep -c "gf_ca_entry\|GF_HAL\|goodixFP" "$OUT/stock_raw.log" 2>/dev/null)
  echo "$(date +%H:%M:%S) lines=$n gf=$g" >> "$OUT/stock_raw_progress.txt"
  sleep 15
done
kill $LP 2>/dev/null
echo finished lines=$(grep -c . "$OUT/stock_raw.log") gf=$(grep -c "gf_ca_entry\|GF_HAL\|goodixFP" "$OUT/stock_raw.log")
