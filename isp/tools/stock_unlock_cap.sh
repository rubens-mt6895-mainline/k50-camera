#!/bin/bash
# Capture stock unlock talog + IRQ counter for 240s.
export MSYS_NO_PATHCONV=1
cd "D:/files/刷机工具/UotanToolbox_Windows_x64/Bin/platform-tools" || exit 1
ADB=./adb.exe
OUT=D:/K50-Debian/out
$ADB shell "su -c 'setprop persist.vendor.sys.fp.dump_talog_data 1; setprop persist.vendor.sys.fp.dump_data 1'" >/dev/null 2>&1
$ADB logcat -c >/dev/null 2>&1
( $ADB logcat -v time | grep --line-buffered -E "talog:|irq_pre_process|gf_hal_authenticate|GF_IRQ|gf_hw_set_mode|dac" > "$OUT/stock_unlock_talog.txt" 2>&1 ) &
LP=$!
: > "$OUT/stock_unlock_irq.txt"
END=$((SECONDS+240))
while [ $SECONDS -lt $END ]; do
  c=$($ADB shell "grep -E 'goodix|spi' /proc/interrupts | head -2" 2>/dev/null | tr '\n' ';')
  echo "$(date +%H:%M:%S) $c" >> "$OUT/stock_unlock_irq.txt"
  sleep 0.3
done
kill $LP 2>/dev/null
echo done
