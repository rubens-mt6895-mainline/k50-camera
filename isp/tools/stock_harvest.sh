#!/bin/bash
# Harvest everything fingerprint-related from the stock HyperOS device.
export MSYS_NO_PATHCONV=1
A="D:/files/刷机工具/UotanToolbox_Windows_x64/Bin/platform-tools/adb.exe"
O="D:/K50-Debian/out/stock_harvest"
mkdir -p "$O"
cd "D:/files/刷机工具/UotanToolbox_Windows_x64/Bin/platform-tools" || exit 1

sh_() { ./adb.exe shell "$1" 2>&1; }

echo "### props" > "$O/props.txt"
sh_ "getprop | grep -iE 'fp|finger|goodix|thh|mfp'" >> "$O/props.txt"

echo "### spi3.0 sysfs" > "$O/spi3_sysfs.txt"
sh_ "ls -l /sys/bus/spi/devices/spi3.0/ /sys/bus/spi/devices/spi3.0/goodix_fp/ 2>&1" >> "$O/spi3_sysfs.txt"
for f in clk_enable wakeup_enable hw_reset irq screen power_ctrl fingerdown_wait; do
  v=$(sh_ "cat /sys/bus/spi/devices/spi3.0/goodix_fp/$f 2>&1 || cat /sys/bus/spi/devices/spi3.0/$f 2>&1")
  echo "$f = $v" >> "$O/spi3_sysfs.txt"
done

echo "### device-tree fingerprint node" > "$O/dt_fp.txt"
sh_ "ls /proc/device-tree/fingerprint/ 2>&1" >> "$O/dt_fp.txt"
for p in $(sh_ "ls /proc/device-tree/fingerprint/ 2>&1"); do
  echo "--- $p" >> "$O/dt_fp.txt"
  sh_ "od -An -tx1 /proc/device-tree/fingerprint/$p 2>&1 | head -4" >> "$O/dt_fp.txt"
done

echo "### persist / data dirs" > "$O/store_dirs.txt"
sh_ "ls -laR /mnt/vendor/persist/ /persist/ /data/vendor/goodix /data/vendor/gf_data /data/vendor/fingerprint /data/vendor/misc/mi_fp /data/vendor/fpdump 2>&1 | head -120" >> "$O/store_dirs.txt"
sh_ "ls -la /data/vendor/thh/ /data/vendor/thh/ta 2>&1 | head -60" >> "$O/store_dirs.txt"

echo "### vendor etc fingerprint files" > "$O/vendor_etc.txt"
sh_ "ls -l /vendor/etc/ | grep -iE 'fp|finger|goodix'; ls -l /vendor/etc/init/ | grep -iE 'fp|finger|goodix'; ls -l /vendor/bin/hw/ | grep -iE 'fp|finger'" >> "$O/vendor_etc.txt"

echo "### modules / kernel" > "$O/kernel.txt"
sh_ "ls -l /vendor/lib/modules/*.ko 2>/dev/null | head -30; getprop ro.boot.verifiedbootstate; uname -a" >> "$O/kernel.txt"
sh_ "cat /proc/interrupts | grep -iE 'spi|goodix|eint' | head -20" >> "$O/kernel.txt"

echo "#### pulling candidate files"
for p in /data/vendor/fpdump/fp_log.txt /data/vendor/fpdump/fp_init_log.txt /data/vendor/fpdump/gf_otp_info; do
  n=$(basename "$p"); ./adb.exe pull "$p" "$O/$n" 2>&1 | tail -1
done
for t in 7778c03fc30c4dd0a319ea29643d4d4b.ta 14498ace2a8f11e880c8509a4c146f4c.ta; do
  ./adb.exe pull "/vendor/thh/ta/$t" "$O/$t" 2>&1 | tail -1
done
echo DONE
ls -l "$O"
