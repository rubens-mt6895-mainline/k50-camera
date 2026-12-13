#!/bin/bash
echo "=== rb_2.log (dummy=2) tail-ish ==="
grep -aE 'frame len=|crc32|CRC|crc check|base|read image|nav|save' /root/rb_2.log | tail -25
echo "=== store ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g' | grep -aE 'nav_base|fdt_base|calibration'
echo "=== rb_3.log (dummy=3) ==="
grep -aE 'frame len=|crc check|read image failed' /root/rb_3.log | tail -8
