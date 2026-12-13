#!/bin/bash
# Filtered, long capture of fingerprint HAL/TEE logs only (for enrollment analysis).
export MSYS_NO_PATHCONV=1
cd "D:/files/刷机工具/UotanToolbox_Windows_x64/Bin/platform-tools" || exit 1
OUT=D:/K50-Debian/out
: > "$OUT/gf_enroll.log"
: > "$OUT/gf_enroll_progress.txt"
( ./adb.exe logcat -b all -v time 2>&1 | grep --line-buffered -E "gf_ca_entry|GF_HAL|goodixFP|mfp_service|mfp-daemon|FingerprintEngine" > "$OUT/gf_enroll.log" ) &
CPID=$!
END=$((SECONDS+1200))
while [ $SECONDS -lt $END ]; do
  echo "$(date +%H:%M:%S) lines=$(wc -l < "$OUT/gf_enroll.log")" >> "$OUT/gf_enroll_progress.txt"
  sleep 20
done
pkill -f "adb.exe logcat" 2>/dev/null
kill $CPID 2>/dev/null
echo finished $(wc -l < "$OUT/gf_enroll.log")
