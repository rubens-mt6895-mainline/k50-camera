#!/bin/bash
cd /mnt/d/K50-Debian/out
echo "=== irq_type names seen in stock captures ==="
grep -ahoE "irq_type=\[[A-Z_]+\], irq_type=0x[0-9a-f]+" stock_capture3.txt irqprobe_logcat.txt 2>/dev/null | sort | uniq -c | sort -rn
echo
echo "=== 0x1e820..0x1e8b0 (1004 site A) ==="
sed -n '2640,2690p' /tmp/hal.dis
echo
echo "=== 0x1eb90..0x1ec20 (1004 site B) ==="
sed -n '2890,2925p' /tmp/hal.dis
