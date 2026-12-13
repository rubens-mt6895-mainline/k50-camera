#!/bin/bash
# Pull stock TEE store (thh) and all vendor TAs.
export MSYS_NO_PATHCONV=1
cd "D:/files/刷机工具/UotanToolbox_Windows_x64/Bin/platform-tools" || exit 1
O="D:/K50-Debian/out/stock_harvest"
mkdir -p "$O"

echo "== packing thh store"
./adb.exe shell "su -c 'rm -f /data/local/tmp/thh.tgz; tar czf /data/local/tmp/thh.tgz -C /data/vendor thh 2>/dev/null; chmod 644 /data/local/tmp/thh.tgz; ls -l /data/local/tmp/thh.tgz'" 2>&1 | tail -2
./adb.exe pull /data/local/tmp/thh.tgz "$O/thh_store.tgz" 2>&1 | tail -1

echo "== packing vendor/thh/ta"
./adb.exe shell "su -c 'rm -f /data/local/tmp/thhta.tgz; tar czf /data/local/tmp/thhta.tgz -C /vendor/thh ta 2>/dev/null; chmod 644 /data/local/tmp/thhta.tgz; ls -l /data/local/tmp/thhta.tgz'" 2>&1 | tail -2
./adb.exe pull /data/local/tmp/thhta.tgz "$O/vendor_thh_ta.tgz" 2>&1 | tail -1

echo "== listing"
ls -l "$O"/thh_store.tgz "$O"/vendor_thh_ta.tgz 2>&1
md5sum "$O"/thh_store.tgz "$O"/vendor_thh_ta.tgz 2>/dev/null
echo DONE
